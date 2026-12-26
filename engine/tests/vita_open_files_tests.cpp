// platform/vita_open_files.h with a system of the test's own that forgets every handle at any moment, as the console does while a
// program is in the background: what is read is what would have been read, and nothing half written goes on.
#include "platform/vita_open_files.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            g_failures++; \
        } \
    } while (0)

struct Fake {
    class Lock : std::mutex {
    public:
        void Make() { m_made = true; }
        void lock() {
            CHECK(m_made);
            std::mutex::lock();
        }
        using std::mutex::unlock;

    private:
        bool m_made = false;
    };
    enum { READ = 1, WRITE = 2, APPEND = 4, CREATE = 8, HERE = 1, END = 2 };
    static constexpr int LOST = -9, BAD = -22, NONE = -2, BROKEN = -5;
    struct Status {
        int64_t size;
        int time;
    };
    using Entry = std::string;

    struct Handle {
        std::string path;
        int flags = 0;
        size_t place = 0;
        bool lost = false, folder = false;
    };
    static inline std::mutex mutex;
    static inline std::map<std::string, std::string> disk;
    static inline std::map<std::string, int> times;
    static inline std::map<int, Handle> handles;
    static inline int calls, lost, again;
    static inline bool broken;  // the card gives another error
    static inline int away, patience;  // it is there again after so many waits; so many are allowed
    static inline int every;           // a trip to the background at each so-manieth call; 0: only by Background()

    static void Background() {
        for (auto& [number, handle] : handles) handle.lost = true;
    }
    static std::string Data(const std::string& path) {
        const std::lock_guard lock(mutex);
        return disk[path];
    }
    static void Lost() {
        const std::lock_guard lock(mutex);
        lost++;
    }
    static void Again() {
        const std::lock_guard lock(mutex);
        again++;
    }
    static bool Wait() {
        const std::lock_guard lock(mutex);
        if (!patience) return false;
        patience--;
        away -= away > 0;
        return true;
    }

    // The lowest free number, so that one which is given back too early belongs to another file at once
    static int Add(Handle handle) {
        int number = 1;
        while (handles.count(number)) number++;
        handles[number] = std::move(handle);
        return number;
    }
    static int Open(const char* path, int flags, int) {
        const std::lock_guard lock(mutex);
        calls++;
        if (flags & CREATE) disk[path].clear();
        return disk.count(path) && !away ? Add({path, flags}) : NONE;
    }
    static int OpenFolder(const char* path) {
        const std::lock_guard lock(mutex);
        calls++;
        return away ? NONE : Add({path, 0, 0, false, true});
    }
    static int Close(int number) {
        const std::lock_guard lock(mutex);
        calls++;
        const auto it = handles.find(number);
        if (it == handles.end()) return BAD;
        handles.erase(it);  // (a lost one, too, without a word)
        return 0;
    }
    static int CloseFolder(int number) { return Close(number); }

    template <class Work>
    static auto Use(int number, Work work) -> decltype(work(handles[0], disk[""])) {
        const std::lock_guard lock(mutex);
        if (++calls && every && calls % every == 0) Background();
        const auto it = handles.find(number);
        if (it == handles.end()) return BAD;
        if (it->second.lost) return LOST;
        if (broken) return BROKEN;
        return work(it->second, disk[it->second.path]);
    }
    static int Copy(const std::string& data, size_t place, void* to, unsigned size) {
        const size_t there = place < data.size() ? std::min<size_t>(size, data.size() - place) : 0;
        std::memcpy(to, data.data() + std::min(place, data.size()), there);
        return int(there);
    }
    static int Read(int number, void* to, unsigned size) {
        return Use(number, [&](Handle& handle, std::string& data) {
            const int got = Copy(data, handle.place, to, size);
            handle.place += size_t(got);
            return got;
        });
    }
    static int ReadAt(int number, void* to, unsigned size, int64_t place) {
        return Use(number, [&](Handle&, std::string& data) { return Copy(data, size_t(place), to, size); });
    }
    static int Write(int number, const void* from, unsigned size) {
        return Use(number, [&](Handle& handle, std::string& data) {
            if (!(handle.flags & WRITE)) return int(BAD);
            const size_t place = handle.flags & APPEND ? data.size() : handle.place;
            data.resize(std::max(data.size(), place + size));
            data.replace(place, size, static_cast<const char*>(from), size);
            handle.place = place + size;
            return int(size);
        });
    }
    static int64_t Seek(int number, int64_t by, int from) {
        return Use(number, [&](Handle& handle, std::string& data) -> int64_t {
            const int64_t place = by + (from == HERE ? int64_t(handle.place) : from == END ? int64_t(data.size()) : 0);
            if (place < 0) return BAD;
            handle.place = size_t(place);
            return place;
        });
    }
    static int Stat(int number, Status* status) {
        return Use(number, [&](Handle& handle, std::string& data) {
            *status = {int64_t(data.size()), times[handle.path]};
            return 0;
        });
    }
    static bool Same(const Status& a, const Status& b) { return a.size == b.size && a.time == b.time; }
    static int ReadFolder(int number, std::string* entry) {
        const std::lock_guard lock(mutex);
        calls++;
        Handle& handle = handles.at(number);
        if (handle.lost) return LOST;
        size_t i = 0;
        for (const auto& [path, data] : disk)
            if (path.starts_with(handle.path) && i++ == handle.place) {
                *entry = path;
                handle.place++;
                return 1;
            }
        return 0;
    }
};
using Files = fsw::vita::OpenFiles<Fake>;

std::string Noise(size_t size, unsigned seed) {
    std::mt19937 random(seed);
    std::string data(size, '\0');
    for (char& c : data) c = char(random());
    return data;
}

void Start() {
    Fake::disk.clear();
    Fake::times.clear();
    Fake::handles.clear();
    Fake::calls = Fake::lost = Fake::again = 0;
    Fake::broken = false;
    Fake::away = Fake::patience = Fake::every = 0;
}

// Whatever is done with eight files, in any order: with and without trips to the background the program sees the same
void Same(bool trips) {
    Start();
    auto files = std::make_unique<Files>();
    std::mt19937 random(trips ? 7 : 8);
    struct Open {
        std::string path;
        int handle = 0;
        int64_t place = 0;
    };
    std::vector<Open> open(8);
    for (size_t i = 0; i < open.size(); i++) Fake::disk[open[i].path = "folder/" + std::to_string(i)] = Noise(1000 + 5000 * i, unsigned(i));
    int calls = 0;
    std::string buffer(3000, '\0');
    for (int i = 0; i < 200000; i++) {
        if (trips && random() % 50 == 0) Fake::Background();
        Open& file = open[random() % open.size()];
        const std::string& data = Fake::disk[file.path];
        calls++;
        if (!file.handle) {
            calls++;  // (its size and time)
            file.handle = files->Open(file.path.c_str(), Fake::READ, 0);
            file.place = 0;
            CHECK(file.handle > 0);
            for (const Open& other : open) CHECK(&other == &file || other.handle != file.handle);
            continue;
        }
        const unsigned size = random() % unsigned(buffer.size());
        const size_t there = std::min<size_t>(size, data.size() - std::min(size_t(file.place), data.size()));
        switch (random() % 8) {
        case 0:
        case 1:
        case 2: {
            CHECK(files->Read(file.handle, buffer.data(), size) == int(there));
            CHECK(!data.compare(std::min(size_t(file.place), data.size()), there, buffer, 0, there));
            file.place += int64_t(there);
            break;
        }
        case 3: {
            const size_t place = random() % data.size(), part = std::min<size_t>(size, data.size() - place);
            CHECK(files->ReadAt(file.handle, buffer.data(), size, int64_t(place)) == int(part) && !data.compare(place, part, buffer, 0, part));
            break;
        }
        case 4: {
            const int64_t place = random() % (data.size() + 100);
            CHECK(files->Seek(file.handle, place, 0) == place);
            file.place = place;
            break;
        }
        case 5: {
            const int64_t by = int64_t(random() % 2000) - 1000;
            const bool end = random() % 2;
            const int64_t place = by + (end ? int64_t(data.size()) : file.place);
            CHECK(files->Seek(file.handle, by, end ? Fake::END : Fake::HERE) == (place < 0 ? Fake::BAD : place));
            if (place >= 0) file.place = place;
            break;
        }
        case 6: {
            Fake::Status status{};
            CHECK(files->Stat(file.handle, &status) == 0 && status.size == int64_t(data.size()));
            break;
        }
        default:
            CHECK(files->Close(file.handle) == 0);
            file.handle = 0;
        }
    }
    for (Open& file : open)
        if (file.handle) {
            files->Close(file.handle);
            calls++;
        }
    CHECK(Fake::handles.empty());
    if (trips) {
        std::printf("%d handles lost, %d files opened again\n", Fake::lost, Fake::again);
        CHECK(Fake::again > 3000);
    } else {
        CHECK(Fake::calls == calls && !Fake::lost);  // reading: not one call of the system more
    }
}

// Two threads read one file, each its own way, and four more their own files, while everything is lost again and again
void Threads() {
    Start();
    auto files = std::make_unique<Files>();
    for (int i = 0; i < 5; i++) Fake::disk[std::to_string(i)] = Noise(200000, unsigned(i));
    const int shared = files->Open("0", Fake::READ, 0);
    Fake::every = 300;
    std::atomic<int> wrong{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 6; t++)
        threads.emplace_back([&, t] {
            std::mt19937 random{unsigned(t)};
            std::string piece(4000, '\0');
            const std::string name = std::to_string(std::max(0, t - 1));
            const std::string data = Fake::Data(name);
            const int handle = t < 2 ? shared : files->Open(name.c_str(), Fake::READ, 0);
            for (int round = 0; round < 40; round++) {
                if (t) files->Seek(handle, 0, 0);
                for (size_t at = 0; at < data.size();) {
                    const unsigned size = 1 + random() % unsigned(piece.size());
                    const int got = t ? files->Read(handle, piece.data(), size) : files->ReadAt(handle, piece.data(), size, int64_t(at));
                    if (got != int(std::min<size_t>(size, data.size() - at)) || data.compare(at, size_t(got), piece, 0, size_t(got))) {
                        wrong++;
                        break;
                    }
                    at += size_t(got);
                }
            }
            if (t > 1) files->Close(handle);
        });
    for (std::thread& thread : threads) thread.join();
    files->Close(shared);
    std::printf("threads: %d opened again, %d wrong, %zu left open\n", Fake::again, wrong.load(), Fake::handles.size());
    CHECK(!wrong && Fake::again > 50 && Fake::handles.empty());
}

void Written() {
    Start();
    auto files = std::make_unique<Files>();
    // A new file, or one that is changed: it fails, and what is there stays as it is
    for (const int flags : {Fake::WRITE | Fake::CREATE, Fake::WRITE | Fake::READ, int(Fake::WRITE)}) {
        Fake::disk["save"] = "the old one";
        const int save = files->Open("save", flags, 0);
        CHECK(files->Write(save, "half", 4) == 4);
        const std::string half = Fake::disk["save"];
        Fake::Background();
        const int calls = Fake::calls;
        CHECK(files->Write(save, " of it", 6) == Fake::LOST);
        CHECK(files->Seek(save, 0, 0) == Fake::LOST && files->Write(save, "x", 1) == Fake::LOST);
        CHECK(Fake::disk["save"] == half && Fake::calls == calls + 3 && !Fake::again && Fake::lost);
        CHECK(files->Close(save) == Fake::LOST);  // so that whoever writes a file hears of it at its end at the latest
        CHECK(Fake::handles.empty());
    }
    // A log goes on
    std::string text;
    const int log = files->Open("log", Fake::WRITE | Fake::APPEND | Fake::CREATE, 0);
    for (int i = 0; i < 100; i++) {
        if (i % 7 == 6) Fake::Background();
        const std::string line = "line " + std::to_string(i) + "\n";
        CHECK(files->Write(log, line.data(), unsigned(line.size())) == int(line.size()));
        text += line;
    }
    CHECK(Fake::disk["log"] == text && Fake::again == 14);
    CHECK(files->Close(log) == 0);
}

void Others() {
    Start();
    auto files = std::make_unique<Files>();
    for (int i = 0; i < 20; i++) Fake::disk["a/" + std::to_string(i)] = "x";
    // A folder goes on with the entry that comes next
    const int folder = files->OpenFolder("a/");
    std::string entry;
    int count = 0;
    for (const auto& [path, data] : Fake::disk) {
        if (++count % 6 == 0) Fake::Background();
        CHECK(files->ReadFolder(folder, &entry) == 1 && entry == path);
    }
    CHECK(files->ReadFolder(folder, &entry) == 0 && files->CloseFolder(folder) == 0);
    // Another error is no lost handle, and a file that is no longer there stays lost
    char c;
    const int file = files->Open("a/1", Fake::READ, 0);
    const int again = Fake::again;
    Fake::broken = true;
    CHECK(files->Read(file, &c, 1) == Fake::BROKEN && files->ReadAt(file, &c, 1, 0) == Fake::BROKEN && files->Seek(file, 0, 0) == Fake::BROKEN);
    CHECK(Fake::again == again);
    Fake::broken = false;
    Fake::disk.erase("a/1");
    Fake::Background();
    CHECK(files->Read(file, &c, 1) == Fake::LOST);
    Fake::disk["a/1"] = "y";
    CHECK(files->Read(file, &c, 1) == 1 && c == 'y');
    // Another file stands there by now, of the same size or not: neither goes on in it
    for (const bool same : {true, false}) {
        Fake::disk["map"] = "the old map";
        const int map = files->Open("map", Fake::READ, 0);
        CHECK(files->Read(map, &c, 1) == 1 && c == 't');
        Fake::Background();
        CHECK(files->Read(map, &c, 1) == 1 && c == 'h');
        Fake::Background();
        const int before = Fake::again;
        Fake::disk["map"] = same ? "another map" : "another one";
        Fake::disk["map"] += same ? "" : " that is longer";
        Fake::times["map"] += same;
        CHECK(files->Read(map, &c, 1) == Fake::LOST && files->Seek(map, 0, 0) == Fake::LOST && Fake::again == before);
        CHECK(files->Close(map) == 0);
    }
    // The card needs a moment, and then it doesn't come back in time
    Fake::Background();
    Fake::away = 5;
    Fake::patience = 20;
    CHECK(files->Read(file, &c, 1) == 0 && files->ReadAt(file, &c, 1, 0) == 1 && Fake::patience == 15);
    Fake::Background();
    Fake::away = 50;
    CHECK(files->Read(file, &c, 1) == Fake::LOST && !Fake::patience && files->Seek(file, 0, 0) == Fake::LOST);
    Fake::away = 0;
    CHECK(files->Seek(file, 0, 0) == 0 && files->Read(file, &c, 1) == 1);
    CHECK(files->Close(file) == 0 && files->Close(file) == Fake::BAD);
    // More files than there is room for, or a name too long: as without this
    std::vector<int> many;
    for (int i = 0; i < 100; i++) many.push_back(files->Open("a/2", Fake::READ, 0));
    for (const int one : many) CHECK(files->Read(one, &c, 1) == 1 && files->Close(one) == 0);
    Fake::disk[std::string(300, 'n')] = "z";
    const int longest = files->Open(std::string(300, 'n').c_str(), Fake::READ, 0);
    CHECK(files->Read(longest, &c, 1) == 1 && c == 'z' && files->Close(longest) == 0);
    CHECK(files->Open("none", Fake::READ, 0) == Fake::NONE && Fake::handles.empty());
}

}  // namespace

int main() {
    Same(false);
    Same(true);
    Threads();
    Written();
    Others();
    std::printf("%d failures\n", g_failures);
    return g_failures != 0;
}
