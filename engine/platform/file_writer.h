#pragma once
// Small files written behind the game's back: down to the disk takes seconds when the disk is busy, and nothing else may
// wait for that in a mission, least of all the other players' machines. One thread, strictly in the order of the calls,
// each file whole or not at all (whole_file.h). What still waits can be read from memory.
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "whole_file.h"

namespace fsw {

class FileWriter {
public:
    struct File {
        std::filesystem::path path;
        std::vector<unsigned char> data;
        uint32_t group = 0;  // files that belong together: after one that fails, those that follow are left out
        bool remove = false;  // the file is to go
    };

    FileWriter() = default;
    FileWriter(const FileWriter&) = delete;
    ~FileWriter() {
        Wait();
        {
            std::lock_guard lock(m_mutex);
            m_finished = true;
        }
        m_changed.notify_all();
        if (m_thread.joinable()) m_thread.join();
    }

    void Add(File file) {
        std::unique_lock lock(m_mutex);
        if (!m_thread.joinable()) try {
                m_thread = std::thread([this] { Run(); });
            } catch (const std::system_error&) {  // no thread to be had: at once, then
                if (!(file.group && file.group == m_failedGroup) && !Write(file)) Fail(file);
                return;
            }
        m_waiting.push_back(std::move(file));
        lock.unlock();
        m_changed.notify_all();
    }
    // What the file will be when all is written; Unknown: nothing waits for it
    enum class Will { Unknown, BeThere, BeGone };
    Will Find(const std::filesystem::path& path, std::vector<unsigned char>* data) const {
        std::lock_guard lock(m_mutex);
        for (auto file = m_waiting.rbegin(); file != m_waiting.rend(); ++file)
            if (file->path == path) {
                if (file->remove) return Will::BeGone;
                if (data) *data = file->data;
                return Will::BeThere;
            }
        return Will::Unknown;
    }
    void Wait() const {
        std::unique_lock lock(m_mutex);
        m_changed.wait(lock, [this] { return m_waiting.empty(); });
    }
    // The next file that couldn't be written; without its bytes if newer ones for it wait or are written
    bool TakeFailure(File& file) {
        std::lock_guard lock(m_mutex);
        if (m_failed.empty()) return false;
        file = std::move(m_failed.front());
        m_failed.pop_front();
        for (const File& waiting : m_waiting)
            if (waiting.path == file.path) file.data.clear();
        return true;
    }

private:
    // Without the lock
    static bool Write(const File& file) {
        std::error_code ec;
        if (file.remove) {
            std::filesystem::remove(file.path, ec);
            return !ec;
        }
        if (IsThere(file)) return true;
        std::filesystem::create_directories(file.path.parent_path(), ec);
        return writeWholeFile(file.path, file.data.data(), file.data.size());
    }
    // With it
    void Fail(const File& file) {
        m_failedGroup = file.group;
        std::erase_if(m_failed, [&](const File& before) { return before.path == file.path; });
        m_failed.push_back(file);
    }
    static bool IsThere(const File& file) {
        std::ifstream in(file.path, std::ios::binary | std::ios::ate);
        if (!in || static_cast<size_t>(in.tellg()) != file.data.size()) return false;
        std::vector<unsigned char> before(file.data.size());
        in.seekg(0);
        in.read(reinterpret_cast<char*>(before.data()), static_cast<std::streamsize>(before.size()));
        return in && before == file.data;
    }
    void Run() {
        std::unique_lock lock(m_mutex);
        for (;;) {
            m_changed.wait(lock, [this] { return m_finished || !m_waiting.empty(); });
            if (m_waiting.empty()) return;
            // It stays in the list until it is written. Only this thread takes from the list, and what is added goes behind it.
            const File& file = m_waiting.front();
            if (!file.group || file.group != m_failedGroup) {
                lock.unlock();
                const bool written = Write(file);
                lock.lock();
                if (written) {
                    for (File& failed : m_failed)
                        if (failed.path == file.path) failed.data.clear();
                } else {
                    Fail(file);
                }
            }
            m_waiting.pop_front();
            m_changed.notify_all();
        }
    }

    mutable std::mutex m_mutex;
    mutable std::condition_variable m_changed;
    std::deque<File> m_waiting;
    std::deque<File> m_failed;
    bool m_finished = false;
    uint32_t m_failedGroup = 0;
    std::thread m_thread;
};

}  // namespace fsw
