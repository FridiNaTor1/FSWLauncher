#pragma once
// What a program on the PS Vita has open stays open while it is in the background (the PS button, another application, sleep), but
// the system has lost the file behind each handle: whatever is done with one then gives LOST. A file that is only read is opened
// again here, by the first access that finds it so, and goes on where it was; so do a folder and a file that is only added to
// (boot.log). Anything else that is being written fails, and whole_file.h writes it again from its beginning. So does reading
// if another file stands there by now, one of another size or time.
//
// The place in a file is counted here: while nothing is lost, reading takes not one call of the system more than without this,
// and opening a file for it takes one.
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace fsw::vita {

// `System` has the system's calls as static functions, and its lock (vita_open_files.cpp; the test has a system of its own).
// Constant from its first moment and without a destructor: the C library opens files before any constructor has run
template <class System>
class OpenFiles {
public:
    int Open(const char* path, int flags, int mode) {
        const int handle = System::Open(path, flags, mode);
        const Kind kind = !(flags & System::WRITE) ? Kind::Read : (flags & System::APPEND) && !(flags & System::READ) ? Kind::Add : Kind::Other;
        if (handle >= 0) Remember(handle, kind, path, flags & ~System::CREATE);
        return handle;
    }
    int OpenFolder(const char* path) {
        const int handle = System::OpenFolder(path);
        if (handle >= 0) Remember(handle, Kind::Folder, path, 0);
        return handle;
    }
    int Close(int handle) { return Close(handle, false); }
    int CloseFolder(int handle) { return Close(handle, true); }

    int Read(int handle, void* to, unsigned size) {
        return With(handle, [&](int now, int64_t& place) {
            const int got = System::Read(now, to, size);
            if (got > 0) place += got;
            return got;
        });
    }
    int64_t Seek(int handle, int64_t by, int from) {
        return With(handle, [&](int now, int64_t& place) {
            const int64_t to = System::Seek(now, by, from);
            if (to >= 0) place = to;
            return to;
        });
    }
    int ReadFolder(int handle, typename System::Entry* entry) {
        return With(handle, [&](int now, int64_t& place) {
            const int got = System::ReadFolder(now, entry);
            if (got > 0) place++;
            return got;
        });
    }
    int ReadAt(int handle, void* to, unsigned size, int64_t place) {
        return With(handle, [&](int now, int64_t&) { return System::ReadAt(now, to, size, place); });
    }
    int Write(int handle, const void* from, unsigned size) {
        return With(handle, [&](int now, int64_t&) { return System::Write(now, from, size); });
    }
    int Stat(int handle, typename System::Status* status) {
        return With(handle, [&](int now, int64_t&) { return System::Stat(now, status); });
    }

private:
    enum class Kind { Other, Read, Add, Folder };
    struct File {
        std::atomic<int> handle{0};  // the one that the program has for it; 0: none, -1: about to be one
        typename System::Lock mutex;  // whoever uses the file has it: two threads may, and one of them opens it again
        int now = 0;                  // the system's handle
        Kind kind = Kind::Other;
        int flags = 0;
        int64_t place = 0;  // of the next read; in a folder: so many entries have been read
        typename System::Status status{};
        bool known = false;  // `status`: what stood there when it was opened
        char path[256] = "";
    };

    void Remember(int handle, Kind kind, const char* path, int flags) {
        const size_t length = std::strlen(path);
        if (length >= sizeof File::path) return;
        for (File& file : m_files) {
            int none = 0;
            if (!file.handle.compare_exchange_strong(none, -1)) continue;
            file.mutex.Make();
            const std::lock_guard lock(file.mutex);
            std::memcpy(file.path, path, length + 1);
            file.now = handle;
            file.kind = kind;
            file.flags = flags;
            file.place = 0;
            file.known = kind == Kind::Read && System::Stat(handle, &file.status) >= 0;
            file.handle.store(handle);
            return;
        }
    }
    File* Find(int handle) {
        if (handle > 0)
            for (File& file : m_files)
                if (file.handle.load() == handle) return &file;
        return nullptr;
    }

    template <class Call>
    auto With(int handle, Call call) {
        int64_t place = 0;
        File* const file = Find(handle);
        if (!file) return call(handle, place);
        const std::lock_guard lock(file->mutex);
        for (int tries = 0;; tries++) {
            const auto result = call(file->now, file->place);
            if (result != System::LOST || tries == 8 || !OpenAgain(*file)) return result;  // (it may be lost once more at once)
        }
    }
    bool OpenAgain(File& file) {
        System::Lost();
        if (file.kind == Kind::Other) return false;
        const bool folder = file.kind == Kind::Folder;
        int handle;
        do handle = folder ? System::OpenFolder(file.path) : System::Open(file.path, file.flags, 0);
        while (handle < 0 && System::Wait());
        if (handle < 0) return false;
        if (file.kind == Kind::Read) {
            typename System::Status status{};
            const int result = System::Stat(handle, &status);
            if (result < 0 || (file.known && !System::Same(status, file.status))) {
                CloseOne(handle, false);
                return result == System::LOST;  // (into the background once more)
            }
            file.status = status;
            file.known = true;
        }
        typename System::Entry entry;
        for (int64_t i = 0; folder && i < file.place && System::ReadFolder(handle, &entry) > 0; i++) {
        }
        if (const int64_t place = file.kind == Kind::Read && file.place ? System::Seek(handle, file.place, 0) : file.place; place != file.place) {
            CloseOne(handle, false);
            return place == System::LOST;
        }
        // The program's own handle stays taken until it closes the file, or the system gives the number to another one
        if (file.now != file.handle.load()) CloseOne(file.now, folder);
        file.now = handle;
        System::Again();
        return true;
    }
    static int CloseOne(int handle, bool folder) { return folder ? System::CloseFolder(handle) : System::Close(handle); }
    int Close(int handle, bool folder) {
        File* const file = Find(handle);
        if (!file) return CloseOne(handle, folder);
        int now;
        bool lost;
        {
            const std::lock_guard lock(file->mutex);
            now = file->now;
            // The system closes a lost handle without a word. Whoever has written a file has to know: it may not be whole
            lost = file->kind == Kind::Other && System::Seek(now, 0, System::HERE) == System::LOST;
            file->handle.store(0);  // before it is closed: the system may give the number to the next file at once
        }
        const int result = CloseOne(now, folder);
        if (now != handle) CloseOne(handle, folder);
        if (!lost) return result;
        System::Lost();
        return System::LOST;
    }

    File m_files[64];
};

}  // namespace fsw::vita
