// gog_android.cpp - GOG.com's platform on Android (gog.h): HTTPS, the
// sign-in's safe place and GOG's sign-in page, all RecompActivity's (Java).
// Called from the launcher's worker threads, so the activity's class and
// methods are resolved once on the main thread: FindClass from a worker sees
// only the system's class loader.
#include "gog.h"

#include <SDL3/SDL.h>
#include <jni.h>

namespace launcher::native::gogcom {
namespace {

jclass g_class = nullptr;
jmethodID g_http = nullptr, g_save = nullptr, g_load = nullptr, g_erase = nullptr, g_sign_in = nullptr;

JNIEnv *env() {
    return static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
}

bool cleared(JNIEnv *e) {
    if (!e->ExceptionCheck())
        return true;
    e->ExceptionDescribe();
    e->ExceptionClear();
    return false;
}

std::string text(JNIEnv *e, jstring s) {
    if (!s)
        return "";
    const char *c = e->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c)
        e->ReleaseStringUTFChars(s, c);
    return out;
}

Response get(const std::string &url, const Headers &headers) {
    JNIEnv *e = env();
    Response r;
    if (!e || !g_http) {
        r.error = "no Java";
        return r;
    }
    jclass string_class = e->FindClass("java/lang/String");
    jobjectArray h = e->NewObjectArray(jsize(headers.size() * 2), string_class, nullptr);
    for (size_t i = 0; i < headers.size(); ++i) {
        jstring k = e->NewStringUTF(headers[i].first.c_str()), v = e->NewStringUTF(headers[i].second.c_str());
        e->SetObjectArrayElement(h, jsize(i * 2), k);
        e->SetObjectArrayElement(h, jsize(i * 2 + 1), v);
        e->DeleteLocalRef(k);
        e->DeleteLocalRef(v);
    }
    jstring u = e->NewStringUTF(url.c_str());
    auto out = static_cast<jbyteArray>(e->CallStaticObjectMethod(g_class, g_http, u, h));
    e->DeleteLocalRef(u);
    e->DeleteLocalRef(h);
    e->DeleteLocalRef(string_class);
    if (!cleared(e) || !out) {
        r.error = "Java";
        return r;
    }
    const jsize n = e->GetArrayLength(out);
    std::string bytes(size_t(n), '\0');
    e->GetByteArrayRegion(out, 0, n, reinterpret_cast<jbyte *>(bytes.data()));
    e->DeleteLocalRef(out);
    if (n < 4)
        return r;
    r.status = int(uint8_t(bytes[0])) << 24 | int(uint8_t(bytes[1])) << 16 | int(uint8_t(bytes[2])) << 8 |
               int(uint8_t(bytes[3]));
    (r.status ? r.body : r.error) = bytes.substr(4);
    return r;
}

} // namespace

void platform_init() {
    if (g_class)
        return;
    JNIEnv *e = env();
    jclass local = e ? e->FindClass("dev/recompkit/RecompActivity") : nullptr;
    if (!e || !cleared(e) || !local)
        return;
    g_class = static_cast<jclass>(e->NewGlobalRef(local));
    e->DeleteLocalRef(local);
    g_http = e->GetStaticMethodID(g_class, "gogHttp", "(Ljava/lang/String;[Ljava/lang/String;)[B");
    g_save = e->GetStaticMethodID(g_class, "gogVaultSave", "(Ljava/lang/String;)Z");
    g_load = e->GetStaticMethodID(g_class, "gogVaultLoad", "()Ljava/lang/String;");
    g_erase = e->GetStaticMethodID(g_class, "gogVaultErase", "()V");
    g_sign_in = e->GetStaticMethodID(g_class, "gogSignIn", "(Ljava/lang/String;)V");
    if (!cleared(e) || !g_http || !g_save || !g_load || !g_erase || !g_sign_in) {
        fprintf(stderr, "[launcher] gog: RecompActivity has no GOG methods\n");
        return;
    }
    http = get;
    vault.save = [](const std::string &json) {
        JNIEnv *e = env();
        jstring s = e->NewStringUTF(json.c_str());
        const bool ok = e->CallStaticBooleanMethod(g_class, g_save, s);
        e->DeleteLocalRef(s);
        return cleared(e) && ok;
    };
    vault.load = [] {
        JNIEnv *e = env();
        auto s = static_cast<jstring>(e->CallStaticObjectMethod(g_class, g_load));
        std::string out = cleared(e) ? text(e, s) : "";
        if (s)
            e->DeleteLocalRef(s);
        return out;
    };
    vault.erase = [] {
        JNIEnv *e = env();
        e->CallStaticVoidMethod(g_class, g_erase);
        cleared(e);
    };
    start_sign_in = [] {
        JNIEnv *e = env();
        jstring u = e->NewStringUTF(login_url().c_str());
        e->CallStaticVoidMethod(g_class, g_sign_in, u);
        e->DeleteLocalRef(u);
        cleared(e);
    };
}

} // namespace launcher::native::gogcom

extern "C" JNIEXPORT void JNICALL Java_dev_recompkit_RecompActivity_nativeGogCode(JNIEnv *e, jclass,
                                                                                  jstring code) {
    const std::string c = launcher::native::gogcom::text(e, code);
    if (launcher::native::gogcom::on_code)
        launcher::native::gogcom::on_code(c);
}
