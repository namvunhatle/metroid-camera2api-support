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
// With the full list visible, the first camera is still the standalone back
// camera (ID "0"), so apps that pick the first camera never reach the logical
// multi-camera (ID "4"). This module therefore also hooks
// android.hardware.camera2.CameraManager.getCameraIdList() through LSPlant and
// moves the logical multi-camera (the id whose getPhysicalCameraIds() has more
// than one entry) to the front. IDs are not remapped or hidden.
//
// The ART hook lives in a separate, self-contained shared library
// (hook/<abi>.so) because LSPlant needs a C++23/libc++ toolchain and the
// vendored dependencies. The main Zygisk library only dlopen()s it from a
// memfd, after reading both files while the module directory is accessible.
//
// Both hooks are installed only from postAppSpecialize, i.e. only after the
// process has been specialized as an app. onLoad does not hook anything, so
// system_server and zygote are never touched. A file named "disabled" in the
// module directory turns it off.

#include <android/dlext.h>
#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <jni.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "zygisk.hpp"

#define LOG_TAG "CameraAuxUnlock"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif

#if !defined(SYS_memfd_create)
#if defined(__aarch64__)
#define SYS_memfd_create 279
#elif defined(__arm__)
#define SYS_memfd_create 385
#endif
#endif

namespace {

constexpr const char *kAuxProperty = "vendor.camera.aux.packagelist";
constexpr const char *kDisableFile = "disabled";
constexpr const char *kHookClass = "dev.cameraaux.CameraIdListHook";

#if defined(__LP64__)
constexpr const char *kRuntimeLibrary = "/system/lib64/libandroid_runtime.so";
constexpr const char *kHookLibraryName = "hook/arm64-v8a.so";
#else
constexpr const char *kRuntimeLibrary = "/system/lib/libandroid_runtime.so";
constexpr const char *kHookLibraryName = "hook/armeabi-v7a.so";
#endif

using PropertyValueCallback = void (*)(void *, const char *, const char *, uint32_t);
using ReadCallback = void (*)(const prop_info *, PropertyValueCallback, void *);
using HookInit = bool (*)(JNIEnv *);
using HookInstall = jobject (*)(JNIEnv *, jobject, jobject, jobject);

ReadCallback original_read_callback = nullptr;
std::atomic<bool> hook_enabled{true};
std::string process_package;

// Filled in preAppSpecialize (module dir is still readable there) and used in
// postAppSpecialize.
std::vector<uint8_t> hook_dex;
void *hook_library = nullptr;
HookInit hook_init = nullptr;
HookInstall hook_install = nullptr;
std::atomic<bool> reorder_installed{false};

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
           name == "usap32" || name == "usap" || name == "system_server" ||
           name.empty();
}

std::string process_name_from_args(JNIEnv *env, const zygisk::AppSpecializeArgs *args) {
    if (env == nullptr || args == nullptr || args->nice_name == nullptr) return {};
    const char *chars = env->GetStringUTFChars(args->nice_name, nullptr);
    std::string name = chars != nullptr ? chars : "";
    if (chars != nullptr) env->ReleaseStringUTFChars(args->nice_name, chars);
    return name;
}

std::string package_from_process_name(const std::string &process) {
    std::string package = process;
    const auto colon = package.find(':');
    if (colon != std::string::npos) package.resize(colon);
    return package;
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
            // postAppSpecialize stores the app package here; prefer it over
            // /proc/self/cmdline, which can still say usap64 under ReZygisk.
            std::string package = process_package;
            if (is_special_process(package)) package.clear();
            if (package.empty()) package = current_package_name();
            if (is_special_process(package)) package.clear();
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

bool read_whole_file_at(int dir_fd, const char *name, std::vector<uint8_t> &out) {
    int fd = openat(dir_fd, name, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        LOGE("openat(%s) failed: %s", name, std::strerror(errno));
        return false;
    }
    struct stat info {};
    if (fstat(fd, &info) != 0 || info.st_size <= 0) {
        LOGE("fstat(%s) failed: %s", name, std::strerror(errno));
        close(fd);
        return false;
    }
    out.resize(static_cast<size_t>(info.st_size));
    size_t offset = 0;
    while (offset < out.size()) {
        ssize_t count = read(fd, out.data() + offset, out.size() - offset);
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (count == 0) break;
        offset += static_cast<size_t>(count);
    }
    close(fd);
    if (offset != out.size()) {
        LOGE("short read of %s (%zu/%zu)", name, offset, out.size());
        out.clear();
        return false;
    }
    return true;
}

// android_dlopen_ext() from a memfd avoids SELinux/exec restrictions on
// /data/adb/modules and works in the zygote context.
void *load_hook_library(int module_dir_fd) {
    std::vector<uint8_t> bytes;
    if (!read_whole_file_at(module_dir_fd, kHookLibraryName, bytes)) return nullptr;

    int fd = static_cast<int>(syscall(SYS_memfd_create, "cameraaux_hook", MFD_CLOEXEC));
    if (fd < 0) {
        LOGE("memfd_create failed: %s", std::strerror(errno));
        return nullptr;
    }
    size_t offset = 0;
    while (offset < bytes.size()) {
        ssize_t count = write(fd, bytes.data() + offset, bytes.size() - offset);
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (count == 0) break;
        offset += static_cast<size_t>(count);
    }
    lseek(fd, 0, SEEK_SET);

    android_dlextinfo info {};
    info.flags = ANDROID_DLEXT_USE_LIBRARY_FD;
    info.library_fd = fd;
    void *handle = android_dlopen_ext("libcameraaux_hook.so", RTLD_NOW, &info);
    const char *error = dlerror();
    const int saved_errno = errno;
    close(fd);
    if (handle == nullptr) {
        LOGE("android_dlopen_ext(%s) failed: %s", kHookLibraryName,
             error != nullptr ? error : std::strerror(saved_errno));
    }
    return handle;
}

jclass load_hook_class(JNIEnv *env) {
    if (hook_dex.empty()) {
        LOGE("hook.dex is empty");
        return nullptr;
    }
    jclass imdc = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    if (imdc == nullptr) {
        LOGE("InMemoryDexClassLoader not found");
        env->ExceptionClear();
        return nullptr;
    }
    jmethodID ctor = env->GetMethodID(
            imdc, "<init>", "([Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    if (ctor == nullptr) {
        env->ExceptionClear();
        return nullptr;
    }

    jclass byte_buffer = env->FindClass("java/nio/ByteBuffer");
    jobject buffer = env->NewDirectByteBuffer(
            hook_dex.data(), static_cast<jlong>(hook_dex.size()));
    jobjectArray buffers = env->NewObjectArray(1, byte_buffer, buffer);

    jclass class_loader = env->FindClass("java/lang/ClassLoader");
    jmethodID system_loader = env->GetStaticMethodID(
            class_loader, "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    jobject parent = env->CallStaticObjectMethod(class_loader, system_loader);
    jobject loader = env->NewObject(imdc, ctor, buffers, parent);
    if (loader == nullptr || env->ExceptionCheck()) {
        LOGE("InMemoryDexClassLoader construction failed");
        env->ExceptionDescribe();
        env->ExceptionClear();
        return nullptr;
    }

    jmethodID load_class = env->GetMethodID(
            class_loader, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring name = env->NewStringUTF(kHookClass);
    auto hook_class = static_cast<jclass>(env->CallObjectMethod(loader, load_class, name));
    if (hook_class == nullptr || env->ExceptionCheck()) {
        LOGE("cannot load %s", kHookClass);
        env->ExceptionDescribe();
        env->ExceptionClear();
        return nullptr;
    }
    return hook_class;
}

jobject get_camera_id_list_method(JNIEnv *env) {
    jclass camera_manager = env->FindClass("android/hardware/camera2/CameraManager");
    if (camera_manager == nullptr) {
        env->ExceptionClear();
        return nullptr;
    }
    jmethodID target = env->GetMethodID(
            camera_manager, "getCameraIdList", "()[Ljava/lang/String;");
    if (target == nullptr) {
        env->ExceptionClear();
        return nullptr;
    }

    jclass class_class = env->FindClass("java/lang/Class");
    jmethodID get_method = env->GetMethodID(
            class_class, "getMethod",
            "(Ljava/lang/String;[Ljava/lang/Class;)Ljava/lang/reflect/Method;");
    jobjectArray no_args = env->NewObjectArray(0, class_class, nullptr);
    jstring name = env->NewStringUTF("getCameraIdList");
    jobject method = env->CallObjectMethod(camera_manager, get_method, name, no_args);
    if (method == nullptr || env->ExceptionCheck()) {
        LOGE("CameraManager.getCameraIdList reflection failed");
        env->ExceptionDescribe();
        env->ExceptionClear();
        return nullptr;
    }
    return method;
}

bool install_property_hook(zygisk::Api *api, const std::string &package) {
    if (api == nullptr) {
        LOGE("property hook: null Zygisk API");
        return false;
    }
    struct stat info {};
    if (stat(kRuntimeLibrary, &info) != 0) {
        LOGE("cannot stat %s: %s", kRuntimeLibrary, std::strerror(errno));
        return false;
    }
    api->pltHookRegister(
            info.st_dev, info.st_ino, "__system_property_read_callback",
            reinterpret_cast<void *>(hook_read_callback),
            reinterpret_cast<void **>(&original_read_callback));
    if (!api->pltHookCommit()) {
        LOGE("property hook: pltHookCommit failed");
        return false;
    }
    LOGI("property hook active, package=%s", package.c_str());
    return true;
}

void install_camera_reorder(JNIEnv *env) {
    if (env == nullptr || hook_library == nullptr || hook_init == nullptr ||
        hook_install == nullptr) {
        LOGE("ART hook unavailable (library not loaded)");
        return;
    }
    if (reorder_installed.load(std::memory_order_acquire)) return;
    if (!hook_init(env)) {
        LOGE("ART hook initialisation failed; leaving camera list unchanged");
        return;
    }

    jclass hook_class = load_hook_class(env);
    if (hook_class == nullptr) return;

    jmethodID ctor = env->GetMethodID(hook_class, "<init>", "()V");
    jfieldID backup_field = env->GetFieldID(
            hook_class, "backup", "Ljava/lang/reflect/Method;");
    if (ctor == nullptr || backup_field == nullptr) {
        LOGE("hook class is missing <init>/backup");
        env->ExceptionClear();
        return;
    }

    // LSPlant needs the callback as a java.lang.reflect.Method, not a
    // jmethodID. Ask Class.getDeclaredMethod("callback", Object[].class).
    jclass class_class = env->FindClass("java/lang/Class");
    jmethodID get_declared_method = env->GetMethodID(
            class_class, "getDeclaredMethod",
            "(Ljava/lang/String;[Ljava/lang/Class;)Ljava/lang/reflect/Method;");
    jclass object_array_class = env->FindClass("[Ljava/lang/Object;");
    if (class_class == nullptr || get_declared_method == nullptr ||
        object_array_class == nullptr || env->ExceptionCheck()) {
        LOGE("cannot prepare callback reflection");
        env->ExceptionClear();
        return;
    }
    jobjectArray parameter_types = env->NewObjectArray(1, class_class, object_array_class);
    jstring callback_name = env->NewStringUTF("callback");
    jobject callback_method = env->CallObjectMethod(
            hook_class, get_declared_method, callback_name, parameter_types);
    if (callback_method == nullptr || env->ExceptionCheck()) {
        LOGE("cannot find the callback Method");
        env->ExceptionDescribe();
        env->ExceptionClear();
        return;
    }

    jobject hooker = env->NewObject(hook_class, ctor);
    jobject target = get_camera_id_list_method(env);
    if (hooker == nullptr || target == nullptr || env->ExceptionCheck()) {
        LOGE("cannot prepare hook objects");
        env->ExceptionClear();
        return;
    }

    jobject backup = hook_install(env, target, hooker, callback_method);
    if (env->ExceptionCheck()) {
        LOGE("ART hook installation raised a Java exception");
        env->ExceptionDescribe();
        env->ExceptionClear();
        return;
    }
    if (backup == nullptr) {
        LOGE("ART hook installation failed; leaving camera list unchanged");
        return;
    }
    env->SetObjectField(hooker, backup_field, backup);
    reorder_installed.store(true, std::memory_order_release);
    LOGI("camera reorder hook active");
}

}  // namespace

class CameraAuxUnlock : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
        process_package = package_from_cmdline();
        // No hooks here: onLoad runs in every process, including system_server.
        LOGI("onLoad: process=%s (no hooks installed)", process_package.c_str());
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        const std::string args_name = process_name_from_args(env, args);
        const int module_dir = api->getModuleDir();
        bool enabled = false;

        if (module_dir < 0) {
            LOGE("getModuleDir failed: %d", module_dir);
        } else {
            enabled = !disabled_flag_present(module_dir);
            if (enabled) {
                // Both files must be read here: the module directory is
                // readable before specialization, not necessarily afterwards.
                read_whole_file_at(module_dir, "hook.dex", hook_dex);
                hook_library = load_hook_library(module_dir);
                if (hook_library != nullptr) {
                    hook_init = reinterpret_cast<HookInit>(
                            dlsym(hook_library, "cameraaux_hook_init"));
                    hook_install = reinterpret_cast<HookInstall>(
                            dlsym(hook_library, "cameraaux_hook_install"));
                    if (hook_init == nullptr || hook_install == nullptr) {
                        LOGE("hook library is missing its entry points");
                    }
                }
            }
            if (close(module_dir) != 0) {
                LOGE("close(module_dir=%d) failed: %s", module_dir,
                     std::strerror(errno));
            } else {
                LOGI("closed module dir fd %d", module_dir);
            }
        }

        hook_enabled.store(enabled, std::memory_order_relaxed);
        LOGI("preAppSpecialize: nice_name=%s uid=%d enabled=%d", args_name.c_str(),
             args != nullptr ? args->uid : -1, enabled);
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs *args) override {
        const std::string args_name = process_name_from_args(env, args);
        const std::string activity_name = package_from_activity_thread(env);
        const std::string cmdline_name = package_from_cmdline();
        const std::string source = !args_name.empty()
                                       ? args_name
                                       : (!activity_name.empty() ? activity_name
                                                                 : cmdline_name);
        const std::string package = package_from_process_name(source);
        const jint uid = args != nullptr ? args->uid : -1;

        LOGI("postAppSpecialize: nice_name=%s activity=%s cmdline=%s uid=%d",
             args_name.c_str(), activity_name.c_str(), cmdline_name.c_str(), uid);

        // postAppSpecialize is the app-specialization callback. Never hook
        // system_server, zygote, or an unspecialized USAP.
        if (source == "system_server" || source == "zygote" || source == "zygote64" ||
            (is_special_process(source) && uid <= 0) || package.empty()) {
            LOGI("skipping non-app process: %s", source.c_str());
            return;
        }

        if (is_special_process(package)) {
            // ReZygisk can still report usap64 here even though this is the
            // app-specialization callback. Leave process_package empty so the
            // property hook falls back to /proc/self/cmdline at read time,
            // when the process name has been updated.
            process_package.clear();
            LOGI("postAppSpecialize: app package unresolved (%s); using cmdline at read time",
                 package.c_str());
        } else {
            process_package = package;
            LOGI("postAppSpecialize: app package=%s", package.c_str());
        }

        if (!hook_enabled.load(std::memory_order_relaxed)) {
            LOGI("module disabled; no hooks installed");
            return;
        }

        // Order matters: the property hook must be active before app code
        // reads vendor.camera.aux.packagelist; the reorder hook runs after it.
        install_property_hook(api, package);
        install_camera_reorder(env);
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs *args) override {
        LOGI("preServerSpecialize: system_server (no hooks)");
    }

    void postServerSpecialize(const zygisk::ServerSpecializeArgs *args) override {
        LOGI("postServerSpecialize: system_server (no hooks)");
    }

private:
    zygisk::Api *api = nullptr;
    JNIEnv *env = nullptr;
};

REGISTER_ZYGISK_MODULE(CameraAuxUnlock)
