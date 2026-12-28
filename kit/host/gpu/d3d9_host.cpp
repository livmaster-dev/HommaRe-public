// d3d9_host.cpp - the Direct3D 9 device's host entry points (dx/host_d9.h),
// over whichever GPU backend the host's device belongs to (d3d9_backend.h).
//
// Draws, clears, blits and buffer writes are encoded on a thread of their own
// while the game carries on; everything that answers the game (a read, a query
// result) or hands a frame on (present) first lets that thread finish, then
// runs here. The draw's variable data is copied into the batch, because the
// device state it points at changes as soon as the call returns.
// RECOMP_D3D9_THREAD=0 encodes on the game thread instead.
//
// On the web the GPU belongs to the browser's main thread. Each hand-over asks
// that thread to drain the queue as soon as it is free (and its animation-frame
// loop drains it too, host_d9_pump); the game runs on a worker and waits there
// for anything it needs answered.
#include "d3d9_backend.h"

#include "../../dx/d3d9_shader.h"
#include "../../platform/os.h"
#include "../../platform/ab_phase.h"
#include "../d3d_render.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>
#endif

#if defined(__APPLE__) || defined(__linux__)
#include <pthread.h>
#endif

#ifdef __APPLE__
void d9_autorelease_run(void (*fn)(void *), void *arg); // d3d9_metal.mm
#endif

namespace {

D9Backend *g_test_backend = nullptr;

// The backend for the host's device: the first factory that takes it.
D9Backend *make_backend(gpu::Device *device) {
    if (!device)
        return nullptr;
#ifdef __APPLE__
    if (D9Backend *b = d9_metal_create(device))
        return b;
#endif
#ifdef __EMSCRIPTEN__
    if (D9Backend *b = d9_webgpu_create(device))
        return b;
#endif
#ifdef RECOMP_D9_VULKAN
    if (D9Backend *b = d9_vulkan_create(device))
        return b;
#endif
    return nullptr;
}

#ifdef __EMSCRIPTEN__
std::atomic<D9Backend *> g_web_backend{nullptr};
#endif

// Event query id -> its mark (D9Backend::event_mark); the render thread's alone.
std::unordered_map<uint32_t, uint64_t> g_event_marks;

D9Backend *backend() {
    if (g_test_backend)
        return g_test_backend;
#ifdef __EMSCRIPTEN__
    return g_web_backend.load(); // made on the main thread by host_d9_web_start
#endif
    static D9Backend *b = nullptr;
    static bool tried = false;
    if (tried)
        return b;
    D3DRenderer *shared = D3DRenderer::shared();
    if (!shared)
        return nullptr; // the host has not made its device yet; ask again later
    tried = true;
    if (recomp_env("D3D9_CPU"))
        return nullptr;
    b = make_backend(shared->device());
    if (b)
        fprintf(stderr, "d3d9: rendering on %s\n", b->name());
    else
        fprintf(stderr, "d3d9: no GPU renderer for this device; drawing on the CPU\n");
    return b;
}

// Bounded reads (host_d9_texture_read_async): one mailbox slot per ticket, filled by the backend
// when the GPU has run the copy (a Metal completion thread), read by the game without waiting.
// Only this small table is locked - never the render thread or the GPU.
struct Readback {
    uint64_t request = 0; // the newest request for the ticket
    bool done = false, failed = false;
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> bytes;
};
std::mutex &readback_mutex() {
    static std::mutex m;
    return m;
}
std::unordered_map<uint32_t, Readback> &readbacks() {
    static std::unordered_map<uint32_t, Readback> r;
    return r;
}
std::atomic<uint64_t> g_readback_requests{0};
void deliver_readback(uint32_t ticket, uint64_t request, const uint8_t *bytes, uint32_t w,
                      uint32_t h) {
    std::lock_guard<std::mutex> lock(readback_mutex());
    auto it = readbacks().find(ticket);
    if (it == readbacks().end() || it->second.request != request)
        return; // superseded or forgotten
    Readback &r = it->second;
    r.done = true;
    r.failed = !bytes;
    r.w = w;
    r.h = h;
    if (bytes)
        r.bytes.assign(bytes, bytes + (size_t)w * h * 4u);
}

// Producer writes entries/forwarding; consumer writes receipt. Present's existing
// sync barrier drains all batches before taking a cross-thread snapshot.
static HostD9Accounting admission_totals{};

enum class Op : uint8_t {
    Draw,
    RejectedDraw,
    Clear,
    Stretch,
    Define,
    Drop,
    BufferUpload,
    BufferDrop,
    TextureUpload,
    QueryBegin,
    QueryEnd,
    QueryDrop,
    EventEnd,
    EventDrop,
    Probe,
    ReadAsync,
    Call,
    SceneEnd
};

struct Command {
    Op op;
    uint32_t a = 0, b = 0, c = 0, d = 0;
    size_t at = 0;       // payload offset in the batch's bytes
    size_t state_at = 0; // a draw's sampler and render states, in the bytes
    HostD9Draw draw{};
    HostD9TextureDesc desc{};
    HostD9Target target{};
    HostD9Surface s0{}, s1{};
    int32_t r0[4] = {}, r1[4] = {};
    float z = 0;
    std::function<void()> *call = nullptr; // Op::Call: run on the render thread
};

// Test71 (RECOMP_D3D9_STATS only): what the game thread copies into the render batch per frame,
// how many batches it hands over, how many of those had to be made new and how often a batch's
// byte buffer had to grow (a reallocation and copy on the game thread).
static struct {
    uint64_t draws, bytes, const_bytes, state_puts, state_bytes, batches, fresh, grows;
} g_queue_stats;

// Leaves new bytes uninitialised, so a resize before a memcpy writes them once.
// (vector::insert from a pointer range copied byte by byte here: ~4% of the
// game thread on a busy map.)
template <class T> struct DefaultInitAllocator : std::allocator<T> {
    template <class U> struct rebind {
        using other = DefaultInitAllocator<U>;
    };
    DefaultInitAllocator() = default;
    template <class U> DefaultInitAllocator(const DefaultInitAllocator<U> &) {}
    template <class U> void construct(U *p) {
        ::new ((void *)p) U;
    }
    template <class U, class... A> void construct(U *p, A &&...a) {
        ::new ((void *)p) U(std::forward<A>(a)...);
    }
};

struct Batch {
    std::vector<Command> commands;
    std::vector<uint8_t, DefaultInitAllocator<uint8_t>> bytes;
    // The last draw's state tables in `bytes`, reused while the version holds.
    uint64_t state_version = 0;
    size_t state_at = 0;
    void clear() {
        commands.clear();
        bytes.clear();
        state_version = 0;
    }
    size_t put(const void *p, size_t n) {
        size_t at = bytes.size();
        if (n) {
            const uint8_t *s = (const uint8_t *)p;
            if (bytes.capacity() - at < n)
                ++g_queue_stats.grows;
            bytes.resize(at + n);
            memcpy(bytes.data() + at, s, n);
        }
        return at;
    }
};

// Runs `f` inside an Objective-C autorelease pool of its own. Backend calls made
// on the game's thread (a present's command buffer and blit encoder, an upload)
// would otherwise land in that thread's outermost pool, which never drains: on
// iOS the game runs inside the launch callback's pool, and the simulator's
// footprint grew ~70 MB/s, a command buffer with its resource lists every frame,
// until the system killed the game.
template <class F> auto autoreleased(F &f) -> decltype(f()) {
#ifdef __APPLE__
    using R = decltype(f());
    if constexpr (std::is_void<R>::value) {
        d9_autorelease_run([](void *p) { (*static_cast<F *>(p))(); }, &f);
    } else {
        R result{};
        auto job = [&] { result = f(); };
        d9_autorelease_run([](void *p) { (*static_cast<decltype(job) *>(p))(); }, &job);
        return result;
    }
#else
    return f();
#endif
}

class RenderThread {
  public:
    explicit RenderThread(D9Backend *r) : r_(r) {
        const char *env = recomp_env("D3D9_THREAD");
        threaded_ = !(env && !strcmp(env, "0"));
        // RECOMP_D3D9_SYNC_DRAIN=0/1: sync() runs the still-queued batches on the calling thread
        // instead of waiting for the worker (on a phone the worker sits on slow cores while the game's
        // thread, on the fastest one, waits for it at every Present).
        const char *drain = recomp_env("D3D9_SYNC_DRAIN");
#ifdef __APPLE__
        caller_drains_ = drain && !strcmp(drain, "1");
#else
        caller_drains_ = !(drain && !strcmp(drain, "0"));
#endif
#ifdef __EMSCRIPTEN__
        threaded_ = true;
        pumped_ = true; // the browser's main loop drains the queue
#endif
        if (threaded_ && !pumped_)
            worker_ = std::thread([this] { run(); });
    }

    // ---- the game's side ----
    Batch &batch() {
        return *filling_;
    }
    void submitted() {
        if (!threaded_) {
            execute_pooled(*filling_);
            filling_->clear();
            return;
        }
        // Hand work over often enough that the worker keeps pace with the game.
        if (filling_->commands.size() >= 48 || filling_->bytes.size() >= (1u << 20))
            hand_over();
    }
    // Everything queued has been encoded; the caller may use the backend.
    template <class F> auto sync(F &&f) -> decltype(f()) {
        if (!threaded_) {
            execute_pooled(*filling_);
            filling_->clear();
            return autoreleased(f);
        }
        if (pumped_)
            return sync_on_pump(std::forward<F>(f));
        hand_over();
        std::unique_lock<std::mutex> lock(m_);
        if (caller_drains_) {
            // The worker finishes the batch it has; what is still queued runs here, in order.
            caller_draining_ = true;
            idle_cv_.wait(lock, [this] { return !busy_; });
            while (!queue_.empty()) {
                std::unique_ptr<Batch> b = std::move(queue_.front());
                queue_.pop_front();
                busy_ = true;
                lock.unlock();
                execute_pooled(*b);
                b->clear();
                lock.lock();
                busy_ = false;
                keep_spare(b);
            }
            caller_draining_ = false;
        } else {
            idle_cv_.wait(lock, [this] { return queue_.empty() && !busy_; });
        }
        return autoreleased(f); // the worker waits on m_ for new work, so it cannot run now
    }

    // The pumped queue: `f` runs on the pumping thread, after everything
    // queued before it, while the caller waits.
    template <class F> auto sync_on_pump(F &&f) -> decltype(f()) {
        using R = decltype(f());
        if constexpr (std::is_void<R>::value) {
            std::function<void()> job = [&] { f(); };
            run_on_pump(&job);
        } else {
            R result{};
            std::function<void()> job = [&] { result = f(); };
            run_on_pump(&job);
            return result;
        }
    }
    void run_on_pump(std::function<void()> *job) {
        Command c{Op::Call};
        c.call = job;
        filling_->commands.push_back(c);
        hand_over();
        std::unique_lock<std::mutex> lock(m_);
        idle_cv_.wait(lock, [this] { return queue_.empty() && !busy_; });
    }

#ifdef __EMSCRIPTEN__
    // The main thread: inside its frame or a drain, where locks may be held.
    void frame(bool inside) {
        main_depth_ += inside ? 1 : -1;
        if (!main_depth_ && pump_missed_) {
            pump_missed_ = false;
            pump();
        }
    }
    void asked_pump() {
        pump_asked_.store(false);
        if (main_depth_) {
            pump_missed_ = true; // drained when the frame ends
            return;
        }
        pump();
    }
#endif

    // Runs what is queued on the calling thread (pumped mode).
    void pump() {
#ifdef __EMSCRIPTEN__
        ++main_depth_;
        struct Leave {
            int &depth;
            ~Leave() {
                --depth;
            }
        } leave{main_depth_};
#endif
        std::unique_lock<std::mutex> lock(m_);
        while (!queue_.empty()) {
            std::unique_ptr<Batch> b = std::move(queue_.front());
            queue_.pop_front();
            busy_ = true;
            lock.unlock();
            execute(*b);
            b->clear();
            lock.lock();
            busy_ = false;
            keep_spare(b);
        }
        idle_cv_.notify_all();
    }

  private:
    void hand_over() {
        if (filling_->commands.empty())
            return;
        std::unique_ptr<Batch> next;
        bool wake;
        {
            std::lock_guard<std::mutex> lock(m_);
            // A wake-up is a system call: only for a worker that sleeps, once.
            wake = waiting_;
            waiting_ = false;
            queue_.push_back(std::move(filling_));
            if (!spare_.empty()) {
                next = std::move(spare_.back());
                spare_.pop_back();
            }
        }
        if (wake)
            work_cv_.notify_one();
        ++g_queue_stats.batches;
        if (!next)
            ++g_queue_stats.fresh;
        filling_ = next ? std::move(next) : std::make_unique<Batch>();
#ifdef __EMSCRIPTEN__
        if (pumped_ && !pump_asked_.exchange(true))
            // The proxied call only asks for a timeout. The main thread runs
            // proxied calls wherever it is blocked, including inside a browser
            // lock that drawing would take again (a queue's completion callback
            // waiting on the allocator, say); a timeout runs from the event loop
            // instead, where nothing of ours is part-way through.
            emscripten_proxy_async(
                emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
                [](void *self) {
                    emscripten_async_call([](void *s) { ((RenderThread *)s)->asked_pump(); }, self,
                                          0);
                },
                this);
#endif
    }

    void run() {
        os_thread_prefer_performance();
#if defined(__APPLE__)
        pthread_setname_np("d3d9 render");
#elif defined(__linux__)
        pthread_setname_np(pthread_self(), "d3d9 render");
#endif
        std::unique_lock<std::mutex> lock(m_);
        for (;;) {
            while (queue_.empty() || caller_draining_) {
                waiting_ = true;
                work_cv_.wait(lock);
            }
            waiting_ = false;
            std::unique_ptr<Batch> b = std::move(queue_.front());
            queue_.pop_front();
            busy_ = true;
            lock.unlock();
            execute_pooled(*b);
            b->clear();
            lock.lock();
            busy_ = false;
            keep_spare(b);
            if (queue_.empty() || caller_draining_)
                idle_cv_.notify_all();
        }
    }
    void execute_pooled(Batch &b);

  public:
    void execute(Batch &b) {
        for (Command &cmd : b.commands) {
            const uint8_t *base = b.bytes.data();
            switch (cmd.op) {
            case Op::RejectedDraw:
            case Op::Draw: {
                HostD9Draw &d = cmd.draw;
                if (d.admission.serial) {
                    ++admission_totals.received;
                    admission_totals.received_rejected += cmd.op == Op::RejectedDraw;
                    admission_totals.received_serial_sum += d.admission.serial;
                    admission_totals.last_received = d.admission.serial;
                }
                size_t at = cmd.at;
                auto take = [&](size_t n) -> const uint8_t * {
                    const uint8_t *p = n ? base + at : nullptr;
                    at += n;
                    return p;
                };
                d.decl = take(d.decl_size);
                d.vconst = (const float *)take(d.vconst_count * 16u);
                d.pconst = (const float *)take(d.pconst_count * 16u);
                d.inline_vertices = take(d.inline_bytes);
                d.inline_indices = take(d.inline_index_bytes);
                d.sampler_state = (const uint32_t *)(base + cmd.state_at);
                d.render_state = (const uint32_t *)(base + cmd.state_at + 16 * 14 * 4);
                d.render_state_set = base + cmd.state_at + 16 * 14 * 4 + 256 * 4;
                d.label = cmd.a ? (const char *)take(cmd.a) : nullptr;
                if (cmd.op == Op::RejectedDraw)
                    r_->rejected_draw(d);
                else
                    r_->draw(d);
                break;
            }
            case Op::Clear:
                r_->clear(cmd.target, cmd.r0, cmd.a,
                          cmd.a ? (const int32_t *)(base + cmd.at) : nullptr, cmd.b, cmd.c, cmd.z,
                          cmd.d);
                break;
            case Op::Stretch:
                r_->stretch(cmd.s0, cmd.r0, cmd.s1, cmd.r1, cmd.a);
                break;
            case Op::Define:
                r_->define(cmd.desc);
                break;
            case Op::Drop:
                r_->drop(cmd.a);
                break;
            case Op::BufferUpload:
                if (cmd.b & HOST_D9_UPLOAD_INPLACE)
                    r_->buffer_upload_inplace(cmd.a, cmd.b & ~HOST_D9_UPLOAD_INPLACE, cmd.c,
                                              base + cmd.at, cmd.d);
                else
                    r_->buffer_upload(cmd.a, cmd.b, cmd.c, base + cmd.at, cmd.d);
                break;
            case Op::BufferDrop:
                r_->buffer_drop(cmd.a);
                break;
            case Op::TextureUpload:
                r_->upload(cmd.a, cmd.b, cmd.c, base + cmd.at, cmd.d);
                break;
            case Op::QueryBegin:
                r_->query_begin(cmd.a);
                break;
            case Op::QueryEnd:
                r_->query_end(cmd.a);
                break;
            case Op::QueryDrop:
                r_->query_drop(cmd.a);
                break;
            case Op::EventEnd:
                g_event_marks[cmd.a] = r_->event_mark();
                break;
            case Op::EventDrop:
                g_event_marks.erase(cmd.a);
                break;
            case Op::Probe:
                r_->probe_next(cmd.a ? (const char *)(base + cmd.at) : nullptr);
                break;
            case Op::ReadAsync:
                r_->read_async(cmd.a, cmd.b, cmd.c, cmd.d, (uint64_t)cmd.at, deliver_readback);
                break;
            case Op::Call:
                (*cmd.call)();
                break;
            case Op::SceneEnd:
                r_->scene_end();
                break;
            }
        }
    }

  private:
    D9Backend *r_;
    bool threaded_ = false;
    bool pumped_ = false;
    std::atomic<bool> pump_asked_{false}; // a main-thread pump is on its way
    int main_depth_ = 0;                  // main thread only
    bool pump_missed_ = false;            // main thread only
    std::thread worker_;
    std::mutex m_;
    std::condition_variable work_cv_, idle_cv_;
    std::deque<std::unique_ptr<Batch>> queue_;
    std::vector<std::unique_ptr<Batch>> spare_;
    std::unique_ptr<Batch> filling_ = std::make_unique<Batch>();
    bool busy_ = false;
    // m_ held. Keeps a batch for reuse: a busy frame queues more than eight, and
    // the ones over went back to the system, a megabyte mapped and unmapped each time.
    void keep_spare(std::unique_ptr<Batch> &b) {
        if (spare_.size() < 8 || (spare_.size() < 32 && b->bytes.capacity() <= (2u << 20)))
            spare_.push_back(std::move(b));
    }
    bool waiting_ = false; // m_ held: the worker sleeps and nobody has woken it yet
    bool caller_drains_ = false;  // sync(): the caller runs what is queued (set once at start)
    bool caller_draining_ = false; // m_ held: a sync() caller is running the queue; the worker takes nothing
};

RenderThread *render_thread() {
    static RenderThread *t = nullptr;
    static D9Backend *for_backend = nullptr;
    D9Backend *r = backend();
    if (!r)
        return nullptr;
    if (r != for_backend) {
        // A test swapped the backend: the old thread (if any) is idle; leave it.
        for_backend = r;
        t = new RenderThread(r);
    }
    return t;
}

// The d9 caches decode a program once for everyone; decoding it here means the
// render thread only ever looks it up, so the bytes need not travel.
// Fills in any key the caller left out.
void predecode(HostD9Draw &d) {
    if (!d.vs_key)
        d.vs_key = d9sh::code_key(d.vs, d.vs ? d.vs_size : 0);
    if (!d.ps_key)
        d.ps_key = d9sh::code_key(d.ps, d.ps ? d.ps_size : 0);
    d9sh::program_for_key(d.vs_key, d.vs, d.vs ? d.vs_size : 0);
    d9sh::program_for_key(d.ps_key, d.ps, d.ps ? d.ps_size : 0);
}

void push(Op op, uint32_t a) {
    if (RenderThread *t = render_thread()) {
        Command c{op};
        c.a = a;
        t->batch().commands.push_back(c);
        t->submitted();
    }
}

} // namespace

#ifdef __APPLE__
// Objective-C objects a batch creates are released as it finishes.
void RenderThread::execute_pooled(Batch &b) {
    std::pair<RenderThread *, Batch *> job(this, &b);
    d9_autorelease_run(
        [](void *p) {
            auto *j = static_cast<std::pair<RenderThread *, Batch *> *>(p);
            j->first->execute(*j->second);
        },
        &job);
}
#else
void RenderThread::execute_pooled(Batch &b) {
    execute(b);
}
#endif

int host_d9_active(void) {
    return backend() != nullptr;
}
static std::string &vfetch_prelude_text() {
    static std::string s;
    return s;
}
int host_d9_vfetch_supported(void) {
    D9Backend *b = backend();
    return b ? b->vfetch() : 0;
}
void host_d9_vfetch_set_prelude(const char *source) {
    if (source && vfetch_prelude_text().empty())
        vfetch_prelude_text() = source;
}
const char *host_d9_vfetch_prelude(void) {
    return vfetch_prelude_text().empty() ? nullptr : vfetch_prelude_text().c_str();
}
void host_d9_vfetch_check(HostD9VFetchVisit visit, void *user) {
    RenderThread *t = render_thread();
    if (t && visit)
        t->sync([&] { backend()->vfetch_check(visit, user); });
}
void host_d9_texture_define(const HostD9TextureDesc *desc) {
    RenderThread *t = render_thread();
    if (!t || !desc)
        return;
    Command c{Op::Define};
    c.desc = *desc;
    t->batch().commands.push_back(c);
    t->submitted();
}
void host_d9_texture_drop(uint32_t id) {
    push(Op::Drop, id);
}
void host_d9_texture_upload(uint32_t id, uint32_t face, uint32_t level, const uint8_t *bytes,
                            uint32_t pitch) {
    // The size is the backend's to know, so this one runs in step.
    if (RenderThread *t = render_thread())
        t->sync([&] { backend()->upload(id, face, level, bytes, pitch); });
}
// The bytes travel in the batch, so the game's thread does not wait for the
// render thread to encode everything queued before it (5-7 ms a texture on the
// zoomed-out ToE map, 2026-10-20). `size` covers every row the backend reads.
void host_d9_texture_upload_queued(uint32_t id, uint32_t face, uint32_t level, const uint8_t *bytes,
                                   uint32_t pitch, uint32_t size) {
    RenderThread *t = render_thread();
    if (!t || !bytes)
        return;
    Batch &b = t->batch();
    Command c{Op::TextureUpload};
    c.a = id;
    c.b = face;
    c.c = level;
    c.d = pitch;
    c.at = b.put(bytes, size);
    b.commands.push_back(c);
    t->submitted();
}
int host_d9_texture_read(uint32_t id, uint32_t face, uint32_t level, uint8_t *bytes,
                         uint32_t pitch) {
    RenderThread *t = render_thread();
    return t && t->sync([&] { return backend()->read(id, face, level, bytes, pitch); }) ? 1 : 0;
}
void host_d9_texture_read_async(uint32_t id, uint32_t face, uint32_t level, uint32_t ticket) {
    RenderThread *t = render_thread();
    if (!t || !ticket)
        return;
    const uint64_t request = ++g_readback_requests;
    {
        std::lock_guard<std::mutex> lock(readback_mutex());
        Readback &r = readbacks()[ticket];
        r = Readback{};
        r.request = request;
    }
    Command c{Op::ReadAsync};
    c.a = id;
    c.b = face;
    c.c = level;
    c.d = ticket;
    c.at = (size_t)request;
    t->batch().commands.push_back(c);
    t->submitted();
}
int host_d9_texture_read_poll(uint32_t ticket, uint8_t *bytes, uint32_t pitch, uint32_t w,
                              uint32_t h) {
    std::lock_guard<std::mutex> lock(readback_mutex());
    auto it = readbacks().find(ticket);
    if (it == readbacks().end())
        return -1;
    const Readback &r = it->second;
    if (!r.done)
        return 0;
    if (r.failed || r.w != w || r.h != h || !bytes || pitch < w * 4u)
        return -1;
    for (uint32_t y = 0; y < h; ++y)
        memcpy(bytes + (size_t)y * pitch, r.bytes.data() + (size_t)y * w * 4u, (size_t)w * 4u);
    return 1;
}
void host_d9_texture_read_forget(uint32_t ticket) {
    std::lock_guard<std::mutex> lock(readback_mutex());
    readbacks().erase(ticket);
}
void host_d9_buffer_upload(uint32_t id, uint32_t total, uint32_t offset, const uint8_t *bytes,
                           uint32_t size) {
    RenderThread *t = render_thread();
    if (!t || !bytes)
        return;
    Batch &b = t->batch();
    Command c{Op::BufferUpload};
    c.a = id;
    c.b = total;
    c.c = offset;
    c.d = size;
    c.at = b.put(bytes, size);
    b.commands.push_back(c);
    t->submitted();
}
void host_d9_buffer_drop(uint32_t id) {
    push(Op::BufferDrop, id);
}
void host_d9_admission_entry(uint64_t serial) {
    ++admission_totals.entries;
    admission_totals.entry_serial_sum += serial;
    admission_totals.last_entry = serial;
}
int host_d9_admission_enabled(void) {
    static const bool enabled = [] {
        const char *a = recomp_env("D3D9_ADMISSION");
        const char *t = recomp_env("D3D9_TRACE");
        return a && !strcmp(a, "1") && t && !strcmp(t, "1");
    }();
    return enabled;
}
static void queue_draw(const HostD9Draw *draw, bool rejected);
void host_d9_draw(const HostD9Draw *draw) {
    queue_draw(draw, false);
}
void host_d9_rejected_draw(const HostD9Draw *draw) {
    queue_draw(draw, true);
}
static void queue_draw(const HostD9Draw *draw, bool rejected) {
    RenderThread *t = render_thread();
    if (!t || !draw) {
        if (draw && draw->admission.serial)
            ++admission_totals.unforwarded;
        return;
    }
    Batch &b = t->batch();
    const size_t bytes_before = b.bytes.size();
    Command &c = b.commands.emplace_back();
    c.op = rejected ? Op::RejectedDraw : Op::Draw;
    c.draw = *draw;
    if (!rejected)
        predecode(c.draw);
    c.at = b.put(draw->decl, draw->decl ? draw->decl_size : 0);
    c.draw.decl_size = draw->decl ? draw->decl_size : 0;
    b.put(draw->vconst, draw->vconst ? draw->vconst_count * 16u : 0);
    c.draw.vconst_count = draw->vconst ? draw->vconst_count : 0;
    b.put(draw->pconst, draw->pconst ? draw->pconst_count * 16u : 0);
    c.draw.pconst_count = draw->pconst ? draw->pconst_count : 0;
    b.put(draw->inline_vertices, draw->inline_vertices ? draw->inline_bytes : 0);
    c.draw.inline_bytes = draw->inline_vertices ? draw->inline_bytes : 0;
    b.put(draw->inline_indices, draw->inline_indices ? draw->inline_index_bytes : 0);
    c.draw.inline_index_bytes = draw->inline_indices ? draw->inline_index_bytes : 0;
    // The consumer walks the per-draw payload through the label. Keep it
    // contiguous: state tables below may be inserted or reused by version.
    if (draw->label) {
        size_t n = strlen(draw->label) + 1;
        b.put(draw->label, n);
        c.a = (uint32_t)n;
    }
    static const uint32_t zero_samplers[16 * 14] = {};
    static const uint32_t zero_states[256] = {};
    static const uint8_t zero_set[256] = {};
    if (!draw->state_version || draw->state_version != b.state_version) {
        b.state_at = b.put(draw->sampler_state ? draw->sampler_state : zero_samplers, 16 * 14 * 4);
        b.put(draw->render_state ? draw->render_state : zero_states, 256 * 4);
        b.put(draw->render_state_set ? draw->render_state_set : zero_set, 256);
        b.state_version = draw->state_version;
        ++g_queue_stats.state_puts;
        g_queue_stats.state_bytes += 16 * 14 * 4 + 256 * 4 + 256;
    }
    c.state_at = b.state_at;
    ++g_queue_stats.draws;
    g_queue_stats.bytes += b.bytes.size() - bytes_before;
    g_queue_stats.const_bytes += (draw->vconst ? draw->vconst_count * 16u : 0) + (draw->pconst ? draw->pconst_count * 16u : 0);
    // Programs are found by key on the render thread.
    c.draw.vs = nullptr;
    c.draw.ps = nullptr;
    if (draw->admission.serial) {
        ++admission_totals.forwarded;
        admission_totals.rejected += rejected;
        admission_totals.forwarded_serial_sum += draw->admission.serial;
    }
    t->submitted();
}
void host_d9_clear(const HostD9Target *target, const int32_t viewport[4], uint32_t count,
                   const int32_t *rects, uint32_t flags, uint32_t color, float z,
                   uint32_t stencil) {
    RenderThread *t = render_thread();
    if (!t || !target)
        return;
    Batch &b = t->batch();
    Command c{Op::Clear};
    c.target = *target;
    if (viewport)
        memcpy(c.r0, viewport, sizeof c.r0);
    c.a = rects ? count : 0;
    c.at = b.put(rects, rects ? count * 16u : 0);
    c.b = flags;
    c.c = color;
    c.z = z;
    c.d = stencil;
    b.commands.push_back(c);
    t->submitted();
}
void host_d9_stretch(HostD9Surface src, const int32_t src_rect[4], HostD9Surface dst,
                     const int32_t dst_rect[4], uint32_t filter) {
    RenderThread *t = render_thread();
    if (!t)
        return;
    Command c{Op::Stretch};
    c.s0 = src;
    c.s1 = dst;
    if (src_rect)
        memcpy(c.r0, src_rect, sizeof c.r0);
    if (dst_rect)
        memcpy(c.r1, dst_rect, sizeof c.r1);
    c.a = filter;
    t->batch().commands.push_back(c);
    t->submitted();
}
void host_d9_scene_end(void) {
    RenderThread *t = render_thread();
    if (!t)
        return;
    t->batch().commands.push_back(Command{Op::SceneEnd});
    t->submitted();
}
// runtime/native_seam.h: a game's native code marks the end of its 3D.
extern "C" void host_render_scene_end(void) {
    host_d9_scene_end();
}
void host_d9_present(uint32_t backbuffer, uint32_t width, uint32_t height) {
    recomp_ab::tick(); // TEST ONLY phase of an in-run A/B; nothing unless RECOMP_AB_PERIOD is set
    {
        static const bool stats = recomp_env("D3D9_STATS") != nullptr;
        static uint64_t presents = 0;
        if (stats && ++presents % 600 == 0) {
            const double f = 600.0;
            fprintf(stderr,
                    "d3d9 host: per frame %.0f draws, %.0f KB copied into the batch (constants %.0f KB, state "
                    "tables %.0f KB in %.0f puts); %.1f batches, %.2f new, %.2f buffer growths\n",
                    g_queue_stats.draws / f, g_queue_stats.bytes / f / 1024.0, g_queue_stats.const_bytes / f / 1024.0,
                    g_queue_stats.state_bytes / f / 1024.0, g_queue_stats.state_puts / f, g_queue_stats.batches / f,
                    g_queue_stats.fresh / f, g_queue_stats.grows / f);
            g_queue_stats = {};
        }
    }
    if (RenderThread *t = render_thread())
        t->sync([&] {
            if (host_d9_admission_enabled()) {
                HostD9Accounting snapshot = admission_totals;
                snapshot.enabled = snapshot.drained = 1;
                backend()->admission_accounting(snapshot);
            }
            backend()->present(backbuffer, width, height);
        });
}
int host_d9_read_presented(uint8_t *rgb, uint32_t cap, uint32_t *w, uint32_t *h) {
    RenderThread *t = render_thread();
    return t && t->sync([&] { return backend()->read_presented(rgb, cap, w, h); }) ? 1 : 0;
}

void host_d9_query_begin(uint32_t id) {
    push(Op::QueryBegin, id);
}
void host_d9_query_end(uint32_t id) {
    push(Op::QueryEnd, id);
}
int host_d9_query_result(uint32_t id, uint32_t *count) {
    RenderThread *t = render_thread();
    return t && count ? t->sync([&] { return backend()->query_result(id, count); }) : -1;
}
void host_d9_query_drop(uint32_t id) {
    push(Op::QueryDrop, id);
}

// Only a backend with a GPU timeline (D9Backend::events) marks events: on the
// others every event is done at once, without a round trip to the render
// thread on each of the game's polls.
static bool backend_events() {
    D9Backend *b = backend();
    return b && b->events();
}
void host_d9_event_end(uint32_t id) {
    if (backend_events())
        push(Op::EventEnd, id);
}
int host_d9_event_done(uint32_t id) {
    RenderThread *t = render_thread();
    return !t || !backend_events() || t->sync([&] {
        auto it = g_event_marks.find(id);
        return it == g_event_marks.end() || backend()->event_done(it->second);
    });
}
void host_d9_event_drop(uint32_t id) {
    if (backend_events())
        push(Op::EventDrop, id);
}

bool host_d9_use_device_for_test(gpu::Device *device) {
    delete g_test_backend;
    g_test_backend = make_backend(device);
    return g_test_backend != nullptr;
}
void host_d9_probe_next_frame(const char *tag) {
    RenderThread *t = render_thread();
    if (!t)
        return;
    Batch &b = t->batch();
    Command c{Op::Probe};
    if (tag) {
        size_t n = strlen(tag) + 1;
        c.at = b.put(tag, n);
        c.a = (uint32_t)n;
    }
    b.commands.push_back(c);
    t->submitted();
}

#ifdef __EMSCRIPTEN__
bool host_d9_web_start(gpu::Device *device) {
    D9Backend *b = make_backend(device);
    g_web_backend.store(b);
    if (b)
        fprintf(stderr, "d3d9: rendering on %s\n", b->name());
    return b != nullptr;
}
void host_d9_pump(void) {
    if (!g_web_backend.load())
        return;
    if (RenderThread *t = render_thread())
        t->pump();
}
void host_d9_frame(bool inside) {
    if (!g_web_backend.load())
        return;
    if (RenderThread *t = render_thread())
        t->frame(inside);
}
#endif
