#include <jni.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "prepare.h"
#include "settings.h"
#include "assets.h"

// The picker URI is handled entirely by Android. Only a fixed private path reaches the archive readers.
extern "C" JNIEXPORT jstring JNICALL
Java_org_fswlauncher_android_LauncherActivity_install(JNIEnv* env, jobject activity, jstring folder, jboolean check,
                                                    jboolean gog, jboolean russian) {
    using namespace fsw::install;
    const char* name = env->GetStringUTFChars(folder, nullptr);
    if (!name) return nullptr;
    const fs::path root(name);
    env->ReleaseStringUTFChars(folder, name);
    const auto dest = root / "game";
    try {
        if (check) {
            const auto report = quickCheck(dest, installedManifest(dest));
            if (report.kind != VerifyReport::Kind::Ok && !russian) return env->NewStringUTF(describe(report).c_str());
            switch (report.kind) {
            case VerifyReport::Kind::Ok:
                if (!fsw::launcher::loadGameSettings(root / "fsw.ini").prepared || preparedCurrent(dest)) return nullptr;
                break;
            case VerifyReport::Kind::NotInstalled: return env->NewStringUTF("Выберите файл для установки игры.");
            case VerifyReport::Kind::Incomplete: return env->NewStringUTF("Установка не завершена. Выберите исходный файл ещё раз.");
            case VerifyReport::Kind::Damaged: return env->NewStringUTF("Файлы игры повреждены. Повторите установку.");
            default: return env->NewStringUTF("Проверка отменена.");
            }
        }
        const auto update = env->GetMethodID(env->GetObjectClass(activity), "progress", "(IZ)V");
        if (!update) return nullptr;
        // The install reports progress from its worker threads, which are not attached to the VM: they only store the
        // percentage, and this (attached) thread forwards it to the activity while the install runs.
        std::atomic<int> percent{0};
        std::atomic<bool> done{false};
        Result result;
        std::thread worker([&] {
            try {
                auto progress = [&](const Progress& p) {
                    percent.store(p.bytesTotal ? int(100 * p.bytesDone / p.bytesTotal) : 0, std::memory_order_relaxed);
                    return true;
                };
                if (check) {
                    // The picker copy was deleted before this call. A failed cache write
                    // must leave Play available for a verified install.
                    result = prepare(dest, progress);
                } else {
                    InstallOptions options;
                    options.prepareGraphics = false;
                    result = installPacked(root / (gog ? "import.exe" : "import.iso"), dest, options, progress);
                }
            } catch (const std::exception& e) {
                result.status = Status::IoError;
                result.message = e.what();
            }
            done.store(true, std::memory_order_release);
        });
        int last = -1;
        while (!done.load(std::memory_order_acquire)) {
            const int now = percent.load(std::memory_order_relaxed);
            if (now != last && !env->ExceptionCheck()) env->CallVoidMethod(activity, update, last = now, check);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        worker.join();
        if (env->ExceptionCheck() || check || result.status == Status::Ok) return nullptr;
        if (!russian) return env->NewStringUTF(result.message.c_str());
        switch (result.status) {
        case Status::Cancelled: return env->NewStringUTF("Установка отменена.");
        case Status::DiscRejected: return env->NewStringUTF("Не удалось распознать игру. Выберите поддерживаемую версию.");
        case Status::NoSpace: return env->NewStringUTF("Недостаточно места для установки.");
        case Status::BadData: return env->NewStringUTF("Исходные файлы повреждены или не соответствуют версии игры.");
        case Status::Busy: return env->NewStringUTF("Установка уже идёт.");
        default: return env->NewStringUTF("Ошибка чтения или записи. Проверьте исходный файл и свободное место.");
        }
    } catch (const std::exception&) {
        return env->NewStringUTF(russian ? "Не удалось открыть папку игры." : "Could not access the private installation.");
    }
}
