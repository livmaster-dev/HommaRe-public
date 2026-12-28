// dxt_astc.h - Direct3D's DXT1-3 blocks as ASTC 4x4 blocks, for a GPU that samples ASTC and not BC
// (phones). Not a compressor: a DXT block already is two colours and a weight a texel, and an ASTC block
// can hold the same two colours, in full, and the same weights (0, 1/3, 2/3, 1). So the colours come out
// as they were, to the rounding. What can differ is the alpha of a DXT3 or DXT5 block where it varies:
// four steps between the block's lowest and highest (see alpha_error).
#pragma once

#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstring>

namespace dxt_astc {

struct Bits {
    uint64_t w[2] = {0, 0};
    uint32_t at = 0;
    void put(uint32_t v, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i, ++at)
            if (v >> i & 1)
                w[at >> 6] |= 1ull << (at & 63);
    }
};

// Five base-3 digits in eight bits, as ASTC packs them (the format's section on integer sequences).
struct Trits {
    uint8_t code[243];
    Trits() {
        for (int t = 255; t >= 0; --t) { // the lowest code wins: a short block's upper bits must be 0
            int d[5], c;
            if ((t >> 2 & 7) == 7) {
                c = (t >> 5 & 7) << 2 | (t & 3);
                d[4] = d[3] = 2;
            } else {
                c = t & 31;
                if ((t >> 5 & 3) == 3)
                    d[4] = 2, d[3] = t >> 7;
                else
                    d[4] = t >> 7, d[3] = t >> 5 & 3;
            }
            if ((c & 3) == 3)
                d[2] = 2, d[1] = c >> 4, d[0] = (c >> 3 & 1) << 1 | ((c >> 2 & 1) & ~(c >> 3 & 1));
            else if ((c >> 2 & 3) == 3)
                d[2] = 2, d[1] = 2, d[0] = c & 3;
            else
                d[2] = c >> 4, d[1] = c >> 2 & 3, d[0] = (c >> 1 & 1) << 1 | ((c & 1) & ~(c >> 1 & 1));
            if (d[0] < 3 && d[1] < 3 && d[2] < 3 && d[3] < 3)
                code[d[0] + 3 * d[1] + 9 * d[2] + 27 * d[3] + 81 * d[4]] = (uint8_t)t;
        }
    }
};
inline const Trits &trits() {
    static const Trits t;
    return t;
}
// n values of a trit above `bits` plain bits each.
inline void put_trits(Bits &b, const uint8_t *v, uint32_t n, uint32_t bits) {
    static const uint8_t from[5] = {0, 2, 4, 5, 7}, len[5] = {2, 2, 1, 2, 1};
    const uint32_t mask = (1u << bits) - 1;
    for (uint32_t i = 0; i < n; i += 5) {
        uint32_t sum = 0;
        for (uint32_t k = 5; k-- > 0;)
            sum = sum * 3 + (i + k < n ? v[i + k] >> bits : 0);
        const uint32_t t = trits().code[sum];
        for (uint32_t k = 0; k < 5 && i + k < n; ++k) {
            b.put(v[i + k] & mask, bits);
            b.put(t >> from[k], len[k]);
        }
    }
}
inline uint64_t reversed(uint64_t v) {
    uint64_t r = 0;
    for (int i = 0; i < 64; ++i)
        r |= (v >> i & 1) << (63 - i);
    return r;
}

// The 48 levels of a colour value kept in a trit and four bits: the nearest to each byte, and its value.
struct Levels48 {
    uint8_t code[256], value[256];
    Levels48() {
        uint8_t is[48];
        for (int v = 0; v < 48; ++v) {
            const int a = v & 1, b = v >> 1 & 1, c = v >> 2 & 1, d = v >> 3 & 1, trit = v >> 4;
            const int A = a ? 0x1ff : 0, B = d << 8 | c << 7 | b << 6 | d << 2 | c << 1 | b;
            const int T = (trit * 22 + B) ^ A;
            is[v] = (uint8_t)((A & 0x80) | T >> 2);
        }
        for (int x = 0; x < 256; ++x) {
            int best = 0;
            for (int v = 1; v < 48; ++v)
                if (std::abs(is[v] - x) < std::abs(is[best] - x))
                    best = v;
            code[x] = (uint8_t)best;
            value[x] = is[best];
        }
    }
};
inline const Levels48 &levels48() {
    static const Levels48 l;
    return l;
}

inline void finish(Bits &b, const Bits &weights, uint8_t out[16]) {
    // The weights lie from the block's top bit down.
    b.w[1] |= reversed(weights.w[0]);
    b.w[0] |= reversed(weights.w[1]);
    memcpy(out, b.w, 16);
}

// One 4x4 block: colour from a DXT colour block, alpha given a texel (null: opaque).
// four: the block has four colours whatever their order (DXT2-5).
inline void block(const uint8_t *color, const uint8_t *alpha, bool four, uint8_t out[16]) {
    uint16_t c[2];
    uint32_t index;
    memcpy(c, color, 4);
    memcpy(&index, color + 4, 4);
    four = four || c[0] > c[1];
    int e[2][4];
    for (int i = 0; i < 2; ++i) {
        const int r = c[i] >> 11, g = c[i] >> 5 & 63, b = c[i] & 31;
        e[i][0] = r << 3 | r >> 2;
        e[i][1] = g << 2 | g >> 4;
        e[i][2] = b << 3 | b >> 2;
        e[i][3] = 255;
    }
    uint8_t w[16], a[16], lo = 255, hi = 255;

    static const uint8_t w4[4] = {0, 3, 1, 2}, w3[4] = {0, 2, 1, 1};
    if (!four) {
        // A DXT1 block's fourth index is black with no alpha, and some textures use it for the black alone.
        // Where that is far from the line between the two colours, the line goes from black instead.
        uint32_t uses[4] = {};
        for (int i = 0; i < 16; ++i)
            ++uses[index >> (2 * i) & 3];
        if (uses[3]) {
            const int *bright = e[0][0] + e[0][1] + e[0][2] > e[1][0] + e[1][1] + e[1][2] ? e[0] : e[1];
            uint8_t near[4] = {}, level[4] = {};
            long as_is = 0, from_black = 0;
            for (int k = 0; k < 4; ++k) {
                int own[3], best = 1 << 30, line = 0;
                for (int j = 0; j < 3; ++j) {
                    own[j] = k == 0 ? e[0][j] : k == 1 ? e[1][j] : k == 2 ? (e[0][j] + e[1][j]) / 2 : 0;
                    line += k == 3 ? ((e[0][j] + e[1][j]) / 2) * ((e[0][j] + e[1][j]) / 2) : 0;
                }
                for (int l = 0; l < 4; ++l) {
                    int d = 0;
                    for (int j = 0; j < 3; ++j)
                        d += (own[j] - bright[j] * l / 3) * (own[j] - bright[j] * l / 3);
                    if (d < best)
                        best = d, near[k] = (uint8_t)l;
                }
                level[k] = near[k];
                as_is += (long)line * uses[k];
                from_black += (long)best * uses[k];
            }
            if (from_black < as_is) {
                const Levels48 &l = levels48();
                Bits b, weights;
                b.put(0x442, 11);
                b.put(0, 2);
                b.put(12, 4);
                uint8_t v[8];
                for (int k = 0; k < 3; ++k) {
                    v[2 * k] = l.code[0];
                    v[2 * k + 1] = l.code[bright[k]];
                }
                const bool solid = uses[3] == 16;
                v[6] = l.code[0];
                v[7] = l.code[solid ? 0 : 255];
                put_trits(b, v, 8, 4);
                for (int i = 0; i < 16; ++i) {
                    const uint32_t k = index >> (2 * i) & 3;
                    weights.put(level[k], 2);
                    weights.put(k == 3 ? 0 : 3, 2);
                }
                weights.put(3, 2);
                finish(b, weights, out);
                return;
            }
        }
    }
    for (int i = 0; i < 16; ++i) {
        const uint32_t k = index >> (2 * i) & 3;
        w[i] = four ? w4[k] : w3[k];
        a[i] = alpha ? alpha[i] : !four && k == 3 ? 0 : 255;

        lo = i ? std::min(lo, a[i]) : a[i];
        hi = i ? std::max(hi, a[i]) : a[i];
    }
    const int top = four ? 3 : 2;
    auto turn = [&] { // the format takes the darker colour first
        for (int k = 0; k < 3; ++k)
            std::swap(e[0][k], e[1][k]);
        for (uint8_t &x : w)
            x = (uint8_t)(top - x);
    };
    Bits b, weights;
    const uint32_t mode = four ? 0x42 : 0x51; // a 4x4 grid of weights, of four levels or three
    if (lo == hi) {
        if (e[1][0] + e[1][1] + e[1][2] < e[0][0] + e[0][1] + e[0][2])
            turn();
        b.put(mode, 11);
        b.put(0, 2);
        b.put(lo == 255 ? 8 : 12, 4); // two colours: RGB, or RGBA
        for (int k = 0; k < (lo == 255 ? 3 : 4); ++k) {
            b.put(k < 3 ? (uint32_t)e[0][k] : lo, 8);
            b.put(k < 3 ? (uint32_t)e[1][k] : lo, 8);
        }
        if (four)
            for (uint8_t x : w)
                weights.put(x, 2);
        else
            put_trits(weights, w, 16, 0);
        finish(b, weights, out);
        return;
    }
    // Alpha has weights of its own.
    uint8_t both[32];
    b.put(mode | 0x400, 11);
    b.put(0, 2);
    b.put(12, 4);
    if (four) {
        const Levels48 &l = levels48();
        for (int i = 0; i < 2; ++i)
            for (int k = 0; k < 3; ++k)
                e[i][k] = l.value[e[i][k]];
        if (e[1][0] + e[1][1] + e[1][2] < e[0][0] + e[0][1] + e[0][2])
            turn();
        uint8_t v[8];
        for (int k = 0; k < 3; ++k) {
            v[2 * k] = l.code[e[0][k]];
            v[2 * k + 1] = l.code[e[1][k]];
        }
        v[6] = l.code[lo];
        v[7] = l.code[hi];
        put_trits(b, v, 8, 4);
        for (int i = 0; i < 16; ++i) {
            both[2 * i] = w[i];
            both[2 * i + 1] = (uint8_t)(((a[i] - lo) * 6 + (hi - lo)) / (2 * (hi - lo)));
        }
        for (uint8_t x : both)
            weights.put(x, 2);
    } else {
        for (int i = 0; i < 2; ++i)
            for (int k = 0; k < 3; ++k)
                e[i][k] >>= 1;
        if (e[1][0] + e[1][1] + e[1][2] < e[0][0] + e[0][1] + e[0][2])
            turn();
        for (int k = 0; k < 4; ++k) {
            b.put(k < 3 ? (uint32_t)e[0][k] : lo >> 1, 7);
            b.put(k < 3 ? (uint32_t)e[1][k] : hi >> 1, 7);
        }
        for (int i = 0; i < 16; ++i) {
            both[2 * i] = w[i];
            both[2 * i + 1] = a[i] == lo ? 0 : 2;
        }
        put_trits(weights, both, 32, 0);
    }
    weights.put(3, 2); // whose are the second weights: alpha's (read below them, high bit first: 3 either way)
    finish(b, weights, out);

}

inline void alpha_of(const uint8_t *src, uint32_t kind, uint8_t a[16]) {
    if (kind == 3) {
        for (int i = 0; i < 16; ++i)
            a[i] = (uint8_t)((src[i / 2] >> (i & 1 ? 4 : 0) & 15) * 17);
        return;
    }
    uint8_t v[8] = {src[0], src[1]};
    for (int k = 1; k < (v[0] > v[1] ? 7 : 5); ++k)
        v[k + 1] = v[0] > v[1] ? (uint8_t)(((7 - k) * v[0] + k * v[1]) / 7) : (uint8_t)(((5 - k) * v[0] + k * v[1]) / 5);
    if (v[0] <= v[1])
        v[6] = 0, v[7] = 255;
    uint64_t bits = 0;
    memcpy(&bits, src + 2, 6);
    for (int i = 0; i < 16; ++i)
        a[i] = v[bits >> (3 * i) & 7];
}

// Rows of blocks, `pitch` bytes apart, to tightly packed ASTC blocks. kind: 1, 3 or 5 (DXT2 and 4 are 3 and 5).
inline void transcode(const uint8_t *src, uint32_t pitch, uint32_t blocks_w, uint32_t blocks_h, uint32_t kind,
                      uint8_t *out) {
    const uint32_t size = kind == 1 ? 8 : 16;
    for (uint32_t y = 0; y < blocks_h; ++y)
        for (uint32_t x = 0; x < blocks_w; ++x, out += 16) {
            const uint8_t *s = src + (size_t)y * pitch + (size_t)x * size;
            uint8_t a[16];
            if (kind != 1)
                alpha_of(s, kind, a);
            block(kind == 1 ? s : s + 8, kind == 1 ? nullptr : a, kind != 1, out);
        }
}

} // namespace dxt_astc
