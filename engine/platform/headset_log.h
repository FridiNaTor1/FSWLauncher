#pragma once
// headset.csv, beside the log: what a headset's pictures were like while somebody played, for whoever wants to know afterwards (on its
// battery, without a cable). A line every five seconds and one for each picture of the world that stood for four refreshes or longer;
// nothing about the player. It goes on from session to session until it has a megabyte, then it becomes headset-old.csv. tools/headset_log.py reads it.
//
//   # DATE, PROGRAM, SETTINGS          a session
//   # mission NAME
//   world|theatre, seconds since the start, the mission's tick, then HeadsetCosts::row, heat (openxr.h), pipelines made so far, the GPU's
//     MHz, the battery's temperature in degrees, its charge in per cent, charging
//   stood, seconds, tick, refreshes, ms of work for this picture and for the one before, pipelines made between the two
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fsw::vk {

class HeadsetLog {
public:
    static constexpr uintmax_t kMost = 1 << 20;  // bytes
    static constexpr int kStood = 300;           // lines of that kind in a session
    // `clock`: the GPU's in MHz (0: unknown), `power`: the last three values. Both are asked by the log's own thread, which also waits
    // for the storage: neither may hold up a picture.
    using Clock = double (*)();
    using Power = std::string (*)();
    HeadsetLog(Clock clock, Power power) : m_ask(clock), m_power(power) {}
    ~HeadsetLog() { close(); }
    HeadsetLog(const HeadsetLog&) = delete;

    void open(const std::filesystem::path& file, const std::string& session) {
        close();
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (const auto size = std::filesystem::file_size(file, ec); !ec && size > kMost) {
            auto old = file;
            old.replace_filename(file.stem().string() + "-old" + file.extension().string());
            std::filesystem::rename(file, old, ec);
        }
#ifdef _WIN32
        m_file = _wfopen(file.c_str(), L"a");
#else
        m_file = std::fopen(file.c_str(), "a");
#endif
        if (!m_file) return;
        char date[32] = "";
        const std::time_t now = std::time(nullptr);
        if (const std::tm* t = std::localtime(&now)) std::strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", t);
        m_start = std::chrono::steady_clock::now();
        m_stood = 0;
        m_end = false;
        m_lines.assign(1, {std::string("# ") + date + ", " + session, false});
        m_thread = std::thread([this] { run(); });
    }
    void close() {
        if (!m_thread.joinable()) return;
        {
            std::lock_guard lock(m_mutex);
            m_end = true;
        }
        m_changed.notify_one();
        m_thread.join();
        std::fclose(m_file);
        m_file = nullptr;
    }
    bool isOpen() const { return m_file != nullptr; }
    // The GPU's clock a moment ago
    double clock() const { return m_clock.load(std::memory_order_relaxed); }

    // One thread calls these.
    void note(const std::string& text) { add("# " + text, false); }
    void row(const char* what, int tick, const std::string& costs, int heat, unsigned pipelines) {
        char head[64], tail[48];
        std::snprintf(head, sizeof head, "%s,%.1f,%d,", what, seconds(), tick);
        std::snprintf(tail, sizeof tail, ",%d,%u", heat, pipelines);
        add(head + costs + tail, true);
    }
    void stood(int tick, long refreshes, double workMs, double beforeMs, unsigned pipelines) {
        if (++m_stood > kStood) return;
        char text[128];
        std::snprintf(text, sizeof text, "stood,%.1f,%d,%ld,%.1f,%.1f,%u", seconds(), tick, refreshes, workMs, beforeMs, pipelines);
        add(text, false);
    }

private:
    struct Line {
        std::string text;
        bool state;  // the GPU's clock and the battery's state go behind it
    };
    double seconds() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count(); }
    void add(std::string text, bool state) {
        if (!m_file) return;
        {
            std::lock_guard lock(m_mutex);
            m_lines.push_back({std::move(text), state});
        }
        m_changed.notify_one();
    }
    void run() {
        std::vector<Line> lines;
        double sum = 0;
        int count = 0;
        std::unique_lock lock(m_mutex);
        for (;;) {
            m_changed.wait_for(lock, std::chrono::milliseconds(200), [this] { return m_end || !m_lines.empty(); });
            const bool end = m_end;
            lines.swap(m_lines);
            lock.unlock();
            if (const double mhz = m_ask(); mhz > 0) {
                m_clock.store(mhz, std::memory_order_relaxed);
                sum += mhz, ++count;
            }
            for (Line& line : lines) {
                if (line.state) {
                    char mhz[16];
                    std::snprintf(mhz, sizeof mhz, ",%.0f,", count ? sum / count : 0);
                    line.text += mhz + m_power();
                    sum = 0, count = 0;
                }
                line.text += '\n';
                std::fwrite(line.text.data(), 1, line.text.size(), m_file);
            }
            if (!lines.empty()) std::fflush(m_file);
            lines.clear();
            lock.lock();
            if (end && m_lines.empty()) return;
        }
    }

    Clock m_ask;
    Power m_power;
    std::FILE* m_file = nullptr;
    std::chrono::steady_clock::time_point m_start;
    int m_stood = 0;
    std::atomic<double> m_clock{0};
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::vector<Line> m_lines;
    bool m_end = false;
    std::thread m_thread;
};

}  // namespace fsw::vk
