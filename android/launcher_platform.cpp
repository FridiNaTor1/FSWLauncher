// The launcher on a phone or tablet: launcher/ui/platform.h and ChildProcess through MainActivity (Java), the native
// entry point, and what the APK leaves out of launcher/core.
#include "ui/platform.h"

#include <SDL.h>
#include <SDL_main.h>
#include <jni.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>

#include "core/process.h"
#include "core/settings.h"
#include "core/update.h"
#include "core/vita.h"
#include "glfw_sdl.h"
#include "platform/android_files.h"
#include "platform/iso9660.h"
#include "ui/app.h"

namespace {
// Calls on the activity from any native thread (SDL attaches it to the VM). An exception counts as no answer.
class Activity {
public:
    // (or on another object from the activity)
    explicit Activity(jobject on = nullptr) : env(static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())) {
        env->PushLocalFrame(16);
        object = on ? on : static_cast<jobject>(SDL_AndroidGetActivity());
        type = object ? env->GetObjectClass(object) : nullptr;
    }
    ~Activity() {
        env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    }
    Activity(const Activity&) = delete;
    Activity& operator=(const Activity&) = delete;

    template <class... A> void run(const char* name, const char* signature, A... args) {
        if (const auto id = method(name, signature)) env->CallVoidMethod(object, id, args...);
    }
    template <class... A> int number(const char* name, const char* signature, int failed, A... args) {
        const auto id = method(name, signature);
        const int value = id ? env->CallIntMethod(object, id, args...) : failed;
        return env->ExceptionCheck() ? failed : value;
    }
    int64_t count(const char* name) {
        const auto id = method(name, "()J");
        const int64_t value = id ? env->CallLongMethod(object, id) : -1;
        return env->ExceptionCheck() ? -1 : value;
    }
    bool flag(const char* name) {
        const auto id = method(name, "()Z");
        return id && env->CallBooleanMethod(object, id) == JNI_TRUE && !env->ExceptionCheck();
    }
    template <class... A> jobject get(const char* name, const char* signature, A... args) {
        const auto id = method(name, signature);
        const jobject value = id ? env->CallObjectMethod(object, id, args...) : nullptr;
        return env->ExceptionCheck() ? nullptr : value;
    }
    std::string text(jobject value) {
        const auto string = static_cast<jstring>(value);
        const char* chars = string ? env->GetStringUTFChars(string, nullptr) : nullptr;
        std::string out = chars ? chars : "";
        if (chars) env->ReleaseStringUTFChars(string, chars);
        return out;
    }
    JNIEnv* env;

private:
    jmethodID method(const char* name, const char* signature) {
        return type && !env->ExceptionCheck() ? env->GetMethodID(type, name, signature) : nullptr;
    }
    jobject object;
    jclass type;
};

int openDocument(const char* address) {
    Activity a;
    return a.number("openDocument", "(Ljava/lang/String;)I", -1, a.env->NewStringUTF(address));
}

std::string checkPackage(const std::string& file) {
    Activity a;
    const jobject answer = a.get("checkUpdate", "(Ljava/lang/String;)Ljava/lang/String;", a.env->NewStringUTF(file.c_str()));
    return answer ? a.text(answer) : "The update package is damaged. Nothing was changed.";
}

// Download.java
struct HttpConnection final : fsw::net::Connection {
    explicit HttpConnection(const fsw::net::Request& r) {
        Activity a;
        const jobject made = a.get("newDownload", "()Lorg/fswlauncher/android/Download;");
        if (!made) return;
        object = a.env->NewGlobalRef(made);
        Activity d(object);
        status = d.number("open", "(Ljava/lang/String;ZLjava/lang/String;)I", kNoConnection, d.env->NewStringUTF(r.url.c_str()),
                          jboolean(r.api), d.env->NewStringUTF(fsw::net::userAgent().c_str()));
        length = d.count("length");
    }
    ~HttpConnection() override {
        if (!object) return;
        Activity d(object);
        d.run("close", "()V");
        if (buffer) d.env->DeleteGlobalRef(buffer);
        d.env->DeleteGlobalRef(object);
    }
    int read(char* data, int size) override {
        Activity d(object);
        if (!buffer) buffer = static_cast<jbyteArray>(d.env->NewGlobalRef(d.env->NewByteArray(size)));
        const int n = std::min(d.number("read", "([B)I", kInterrupted, buffer), size);
        if (n > 0) d.env->GetByteArrayRegion(buffer, 0, n, reinterpret_cast<jbyte*>(data));
        return n;
    }
    jobject object = nullptr;
    jbyteArray buffer = nullptr;  // (all reads have the same size)
};

std::mutex gNamesMutex;
std::map<std::string, std::string> gNames;  // the documents' names
}  // namespace

namespace fsw::ui::platform {
Metrics metrics() {
    Activity a;
    Metrics m{1};
    if (const auto values = static_cast<jfloatArray>(a.get("metrics", "()[F"))) {
        jfloat v[6];
        a.env->GetFloatArrayRegion(values, 0, 6, v);
        m = {v[0], v[1], v[2], v[3], v[4], v[5]};
    }
    return m;
}
void pickFile() { Activity().run("pickDocument", "()V"); }
std::optional<Picked> picked() {
    Activity a;
    const auto values = static_cast<jobjectArray>(a.get("takeDocument", "()[Ljava/lang/String;"));
    if (!values) return {};
    const auto item = [&](int i) { return a.text(a.env->GetObjectArrayElement(values, i)); };
    Picked p{item(0), item(2)};
    std::lock_guard lock(gNamesMutex);
    gNames[p.path] = item(1);
    return p;
}
std::optional<Copy> copying() {
    Activity a;
    const auto values = static_cast<jlongArray>(a.get("copying", "()[J"));
    if (!values) return {};
    jlong v[2];
    a.env->GetLongArrayRegion(values, 0, 2, v);
    return Copy{uint64_t(v[0]), uint64_t(v[1])};
}
void cancelCopy() { Activity().run("cancelCopy", "()V"); }
void dropCopy() { Activity().run("dropCopies", "()V"); }
std::string displayName(const std::string& path) {
    std::lock_guard lock(gNamesMutex);
    auto [it, unknown] = gNames.try_emplace(path);
    if (unknown && iso::isDocument(path)) {
        Activity a;
        it->second = a.text(a.get("documentName", "(Ljava/lang/String;)Ljava/lang/String;", a.env->NewStringUTF(path.c_str())));
    }
    if (it->second.empty()) it->second = path.substr(path.find_last_of('/') + 1);
    return it->second;
}
void installUpdate(const std::string& file) {
    Activity a;
    a.run("installUpdate", "(Ljava/lang/String;)V", a.env->NewStringUTF(file.c_str()));
}
std::string installState() {
    Activity a;
    return a.text(a.get("installState", "()Ljava/lang/String;"));
}
void openInstallSetting() { Activity().run("openInstallSetting", "()V"); }
void keepAwake(bool on) { Activity().run("keepAwake", "(Z)V", jboolean(on)); }
void background() { Activity().run("background", "()V"); }
bool takeContextLost() { return shim::takeContextLost(); }
bool touch() { return shim::touchLast(); }
}  // namespace fsw::ui::platform

// The game is GameActivity in its own process, which knows each game's arguments: it runs until the activity is closed.
namespace fsw::launcher {
ChildProcess::~ChildProcess() = default;
bool ChildProcess::start(const std::filesystem::path& game, const std::vector<std::string>&, std::string*) {
    Activity a;
    a.run("startGame", "(Ljava/lang/String;)V", a.env->NewStringUTF(game.c_str()));
    m_pid = 1;
    return true;
}
bool ChildProcess::running() {
    if (m_pid < 0) return false;
    Activity a;
    if (a.flag("gameRunning")) return true;
    m_pid = -1;
    m_exitCode = a.number("gameExit", "()I", 0);
    return false;
}
bool openFolder(const std::filesystem::path&) { return false; }
}  // namespace fsw::launcher

// A phone does not prepare a Vita's files (ui/platform.h vita).
namespace fsw::vita {
install::Result vpk(const Application&, const std::filesystem::path&, const std::filesystem::path&, const std::string&, std::string,
                    const install::ProgressFn&) {
    return {};
}
install::Result prepare(const std::filesystem::path&, const std::filesystem::path&, const install::ProgressFn&) { return {}; }
}  // namespace fsw::vita

extern "C" int SDL_main(int, char**) {
    fsw::platform::setFilesFolder();
    std::freopen((fsw::launcher::configDir() / "launcher.log").c_str(), "w", stderr);
    fsw::iso::openDocument = openDocument;
    fsw::update::checkPackage = checkPackage;
    fsw::net::connect = [](const fsw::net::Request& r) -> std::unique_ptr<fsw::net::Connection> { return std::make_unique<HttpConnection>(r); };
    return fsw::ui::runApp({});
}
