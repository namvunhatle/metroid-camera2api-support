// Camera Aux Unlock - ART hook bridge.
//
// This translation unit is built into a self-contained shared library that is
// loaded by the Zygisk module at runtime. It links:
//   - LSPlant (LGPL-3.0) for the Java ART hook,
//   - ShadowHook (MIT) as LSPlant's inline hook backend,
//   - xDL (MIT) to resolve libart symbols including .symtab/.gnu_debugdata.
//
// The Zygisk module itself does not link any ART library; it only dlopen()s
// this file (from a memfd) and calls the two small C entry points below.

#include <android/log.h>
#include <jni.h>

#include <atomic>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "lsplant.hpp"
#include "shadowhook.h"
#include "xdl.h"

#define LOG_TAG "CameraAuxUnlock"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

std::mutex g_stub_lock;
std::unordered_map<void *, void *> g_stubs;

void *ArtResolve(void *handle, std::string_view symbol, bool prefix) {
    // LSPlant hands us a string_view that is not guaranteed to be
    // NUL-terminated; xDL uses C string APIs.
    std::string name(symbol);
    if (void *exact = xdl_sym(handle, name.c_str(), nullptr)) return exact;
    if (prefix) return xdl_dsym_prefix(handle, name.c_str(), nullptr);
    return xdl_dsym(handle, name.c_str(), nullptr);
}

void *InlineHooker(void *target, void *hooker) {
    void *backup = nullptr;
    void *stub = shadowhook_hook_func_addr(target, hooker, &backup);
    if (stub == nullptr) {
        LOGE("shadowhook_hook_func_addr(%p) failed: %d (%s)", target,
             shadowhook_get_errno(), shadowhook_to_errmsg(shadowhook_get_errno()));
        return nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(g_stub_lock);
        g_stubs[target] = stub;
    }
    return backup;
}

bool InlineUnhooker(void *target) {
    void *stub = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_stub_lock);
        auto it = g_stubs.find(target);
        if (it == g_stubs.end()) return false;
        stub = it->second;
        g_stubs.erase(it);
    }
    return shadowhook_unhook(stub) == SHADOWHOOK_ERRNO_OK;
}

}  // namespace

extern "C" {

// Initialise LSPlant once per process. Returns false and logs instead of
// crashing when the runtime layout is not supported.
[[gnu::visibility("default")]] bool cameraaux_hook_init(JNIEnv *env) {
    static std::atomic<int> state{0};  // 0 = untouched, 1 = ok, -1 = failed
    const int previous = state.load(std::memory_order_acquire);
    if (previous == 1) return true;
    if (previous == -1) return false;

    if (env == nullptr) {
        LOGE("lsplant init: null JNIEnv");
        state.store(-1, std::memory_order_release);
        return false;
    }

    const int shadowhook = shadowhook_init(SHADOWHOOK_MODE_SHARED, false);
    if (shadowhook != SHADOWHOOK_ERRNO_OK) {
        LOGE("shadowhook_init failed: %d (%s)", shadowhook,
             shadowhook_to_errmsg(shadowhook));
        state.store(-1, std::memory_order_release);
        return false;
    }

    void *art = xdl_open("libart.so", XDL_DEFAULT);
    if (art == nullptr) {
        LOGE("xdl_open(libart.so) failed");
        state.store(-1, std::memory_order_release);
        return false;
    }

    lsplant::InitInfo info{
        .inline_hooker = InlineHooker,
        .inline_unhooker = InlineUnhooker,
        .art_symbol_resolver =
            [art](std::string_view symbol) { return ArtResolve(art, symbol, false); },
        .art_symbol_prefix_resolver =
            [art](std::string_view symbol) { return ArtResolve(art, symbol, true); },
    };

    bool ok = false;
    try {
        ok = lsplant::Init(env, info);
    } catch (const std::exception &e) {
        LOGE("lsplant::Init threw: %s", e.what());
    } catch (...) {
        LOGE("lsplant::Init threw an unknown exception");
    }
    if (!ok) {
        LOGE("lsplant::Init failed");
        state.store(-1, std::memory_order_release);
        return false;
    }
    LOGI("lsplant initialised");
    state.store(1, std::memory_order_release);
    return true;
}

// Install the hook. target_method, hooker_object and callback_method are all
// local/global JNI references owned by the caller. Returns the backup
// java.lang.reflect.Method on success, or null.
[[gnu::visibility("default")]] jobject cameraaux_hook_install(
    JNIEnv *env, jobject target_method, jobject hooker_object, jobject callback_method) {
    if (env == nullptr || target_method == nullptr || hooker_object == nullptr ||
        callback_method == nullptr) {
        LOGE("lsplant::Hook: null argument");
        return nullptr;
    }
    jobject backup = nullptr;
    try {
        backup = lsplant::Hook(env, target_method, hooker_object, callback_method);
    } catch (const std::exception &e) {
        LOGE("lsplant::Hook threw: %s", e.what());
    } catch (...) {
        LOGE("lsplant::Hook threw an unknown exception");
    }
    if (backup == nullptr) {
        LOGE("lsplant::Hook failed");
    } else {
        LOGI("getCameraIdList hook installed");
    }
    return backup;
}

}  // extern "C"
