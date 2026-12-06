// Camera Aux Unlock — Zygisk module for KernelSU + ZygiskNext.
//
// Nothing OS hides camera IDs >= 2 from app processes in framework code:
//   CameraManager$CameraManagerGlobal.onStatusChangedLocked()
// compares ActivityThread.currentOpPackageName() with the comma separated
// "vendor.camera.aux.packagelist" property and drops every ID >= 2 when the
// caller is not listed.
//
// Android 17 reads that property through __system_property_find() +
// __system_property_read_callback() (not __system_property_get()). This module
// hooks the callback in libandroid_runtime.so and, only for that property,
// reports the current process package name. The framework then treats every
// app as allowlisted; the camera service already exposes IDs 0..4.
//
// The hook is installed in every app process Zygisk loads into. A file named
// "disabled" in the module directory turns it off.

#include <android/log.h>
#include <fcntl.h>
#include <jni.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <string>

#include "zygisk.hpp"

#define LOG_TAG "CameraAuxUnlock"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

constexpr const char *kAuxProperty = "vendor.camera.aux.packagelist";
constexpr const char *kDisableFile = "disabled";

#if defined(__LP64__)
constexpr const char *kRuntimeLibrary = "/system/lib64/libandroid_runtime.so";
#else
constexpr const char *kRuntimeLibrary = "/system/lib/libandroid_runtime.so";
#endif

using PropertyValueCallback = void (*)(void *, const char *, const char *, uint32_t);
using ReadCallback = void (*)(const prop_info *, PropertyValueCallback, void *);

ReadCallback original_read_callback = nullptr;
std::atomic<bool> hook_enabled{true};
std::string process_package;

std::string package_from_cmdline() {
    int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    char buffer[256] = {};
    ssize_t length = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    if (length <= 0) return {};
    std::string name(buffer);
    const auto colon = name.find(':');
    if (colon != std::string::npos) name.resize(colon);
    return name;
}

std::string package_from_activity_thread(JNIEnv *env) {
    if (env == nullptr) return {};
    jclass activity_thread = env->FindClass("android/app/ActivityThread");
    if (activity_thread == nullptr) {
        env->ExceptionClear();
        return {};
    }
    jmethodID method = env->GetStaticMethodID(
            activity_thread, "currentOpPackageName", "()Ljava/lang/String;");
    if (method == nullptr) {
        env->ExceptionClear();
        return {};
    }
    auto value = static_cast<jstring>(
            env->CallStaticObjectMethod(activity_thread, method));
    if (value == nullptr) {
        env->ExceptionClear();
        return {};
    }
    const char *chars = env->GetStringUTFChars(value, nullptr);
    std::string package = chars != nullptr ? chars : "";
    if (chars != nullptr) env->ReleaseStringUTFChars(value, chars);
    env->DeleteLocalRef(value);
    return package;
}

bool disabled_flag_present(int module_dir_fd) {
    if (module_dir_fd < 0) return false;
    return faccessat(module_dir_fd, kDisableFile, F_OK, 0) == 0;
}

bool is_special_process(const std::string &name) {
    return name == "zygote64" || name == "zygote" || name == "usap64" ||
           name == "usap32" || name.empty();
}

std::string current_package_name() {
    std::string package = package_from_cmdline();
    if (is_special_process(package)) package.clear();
    return package;
}

void hook_read_callback(const prop_info *info, PropertyValueCallback callback, void *cookie) {
    if (hook_enabled.load(std::memory_order_relaxed) &&
        info != nullptr && callback != nullptr) {
        const prop_info *aux = __system_property_find(kAuxProperty);
        if (aux != nullptr && aux == info) {
            std::string package = current_package_name();
            if (package.empty()) package = process_package;
            if (!package.empty()) {
                static std::atomic<bool> logged{false};
                if (!logged.exchange(true)) {
                    LOGI("intercepting aux property for %s", package.c_str());
                }
                callback(cookie, kAuxProperty, package.c_str(), 0);
                return;
            }
        }
    }
    if (original_read_callback != nullptr) {
        original_read_callback(info, callback, cookie);
    }
}

}  // namespace

class CameraAuxUnlock : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
        process_package = package_from_cmdline();

        struct stat info {};
        if (stat(kRuntimeLibrary, &info) != 0) {
            LOGE("cannot stat %s: %s", kRuntimeLibrary, std::strerror(errno));
            return;
        }
        api->pltHookRegister(
                info.st_dev, info.st_ino, "__system_property_read_callback",
                reinterpret_cast<void *>(hook_read_callback),
                reinterpret_cast<void **>(&original_read_callback));
        if (!api->pltHookCommit()) {
            LOGE("pltHookCommit failed");
        } else {
            LOGI("hook installed, package=%s", process_package.c_str());
        }
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        const int module_dir = api->getModuleDir();
        hook_enabled.store(!disabled_flag_present(module_dir), std::memory_order_relaxed);
        LOGI("enabled=%d", hook_enabled.load());
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs *args) override {
        std::string package = package_from_activity_thread(env);
        if (is_special_process(package)) package = package_from_cmdline();
        if (is_special_process(package)) package.clear();
        if (!package.empty()) process_package = package;
        LOGI("postAppSpecialize: %s", process_package.c_str());
    }

private:
    zygisk::Api *api = nullptr;
    JNIEnv *env = nullptr;
};

REGISTER_ZYGISK_MODULE(CameraAuxUnlock)
