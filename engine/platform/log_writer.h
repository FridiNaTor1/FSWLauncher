#pragma once
// A log written by a thread of its own. On the Vita a write to the memory card takes about 10 ms, however short the text,
// so the thread that logs only hands the text over.
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <new>
#include <string>
#include <thread>

namespace fsw {

class LogWriter {
public:
    using Write = void (*)(const char* text, size_t length);
    explicit LogWriter(Write write) : m_write(write), m_thread([this] { Run(); }) {}
    ~LogWriter() { Finish(); }
    LogWriter(const LogWriter&) = delete;

    // From any thread; what one thread adds is written in its order.
    void Add(const char* text, size_t length) {
        {
            std::lock_guard lock(m_mutex);
            if (!m_finished) try {
                    m_waiting.append(text, length);
                    m_changed.notify_all();
                    return;
                } catch (const std::bad_alloc&) {
                }
        }
        m_write(text, length);
    }
    // Returns when everything added so far is written.
    void Drain() {
        if (std::this_thread::get_id() == m_thread.get_id()) return;
        std::unique_lock lock(m_mutex);
        m_changed.wait(lock, [this] { return m_waiting.empty() && !m_writing; });
    }
    // The same, but no longer than this: a card that doesn't answer any more keeps nobody.
    void DrainFor(std::chrono::milliseconds most) {
        std::unique_lock lock(m_mutex);
        m_changed.wait_for(lock, most, [this] { return m_waiting.empty() && !m_writing; });
    }
    // Everything is written, and from now on Add writes the text itself.
    void Finish() {
        const bool own = std::this_thread::get_id() == m_thread.get_id();
        {
            std::lock_guard lock(m_mutex);
            m_finished = true;
            m_changed.notify_all();
        }
        if (!own && m_thread.joinable()) m_thread.join();
    }

private:
    void Run() {
        std::string text;
        std::unique_lock lock(m_mutex);
        for (;;) {
            m_changed.wait(lock, [this] { return m_finished || !m_waiting.empty(); });
            if (m_waiting.empty()) return;
            text.clear();
            text.swap(m_waiting);
            m_writing = true;
            lock.unlock();
            m_write(text.data(), text.size());
            lock.lock();
            m_writing = false;
            m_changed.notify_all();
        }
    }

    Write m_write;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::string m_waiting;
    bool m_writing = false, m_finished = false;
    std::thread m_thread;  // (last: it starts with everything above in place)
};

}  // namespace fsw
