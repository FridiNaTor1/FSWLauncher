#pragma once
// What takes long to make and is wanted at once (a renderer's pipelines), made ahead by threads of their own, in the order of
// a list. Whoever wants one takes it when it is ready, waits for it when a thread is just at it, and otherwise makes it
// himself: the threads then leave it out.
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace fsw {

template<class Key, class Thing>
class MadeAhead {
public:
    MadeAhead() = default;
    MadeAhead(const MadeAhead&) = delete;
    MadeAhead& operator=(const MadeAhead&) = delete;
    ~MadeAhead() { Stop(); }

    // `make` runs on `threads` threads at once, `begin` first on each of them, `end` on the last one after the last of the
    // list (not when it was stopped before)
    void Start(std::vector<Key> keys, unsigned threads, std::function<Thing(Key)> make, std::function<void()> begin = {},
               std::function<void()> end = {}) {
        Stop();
        std::reverse(keys.begin(), keys.end());  // (the next one is the last)
        m_waiting = std::move(keys);
        m_stop = false;
        m_working = std::clamp<unsigned>(unsigned(m_waiting.size()), 1, std::max(1u, threads));
        for (unsigned i = m_working; i; --i) m_threads.emplace_back([this, make, begin, end] { Work(make, begin, end); });
    }
    // Returns when those that are being made are there. What is ready stays for Collect.
    void Stop() {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        for (std::thread& thread : m_threads) thread.join();
        m_threads.clear();
        m_waiting.clear();
    }
    bool Working() const {
        std::lock_guard lock(m_mutex);
        return m_working;
    }
    // True when all is made, false after `most`
    bool Wait(std::chrono::milliseconds most) {
        std::unique_lock lock(m_mutex);
        return m_changed.wait_for(lock, most, [&] { return !m_working; });
    }
    // Those not yet made
    size_t Left() const {
        std::lock_guard lock(m_mutex);
        return m_waiting.size() + m_at.size();
    }
    // One that is wanted now. Nothing: the caller has to make it.
    std::optional<Thing> Take(const Key& key) {
        std::unique_lock lock(m_mutex);
        m_changed.wait(lock, [&] { return std::find(m_at.begin(), m_at.end(), key) == m_at.end(); });
        for (auto it = m_ready.begin(); it != m_ready.end(); ++it)
            if (it->first == key) {
                std::optional<Thing> thing(std::move(it->second));
                m_ready.erase(it);
                return thing;
            }
        std::erase(m_waiting, key);
        return std::nullopt;
    }
    // What has become ready since the last time: each(key, thing)
    template<class Each>
    void Collect(Each&& each) {
        std::vector<std::pair<Key, Thing>> ready;
        {
            std::lock_guard lock(m_mutex);
            ready.swap(m_ready);
        }
        for (auto& [key, thing] : ready) each(key, std::move(thing));
    }

private:
    void Work(const std::function<Thing(Key)>& make, const std::function<void()>& begin, const std::function<void()>& end) {
        if (begin) begin();
        std::unique_lock lock(m_mutex);
        while (!m_stop && !m_waiting.empty()) {
            const Key key = m_waiting.back();
            m_waiting.pop_back();
            m_at.push_back(key);
            lock.unlock();
            Thing thing = make(key);
            lock.lock();
            m_ready.emplace_back(key, std::move(thing));
            std::erase(m_at, key);
            m_changed.notify_all();
        }
        if (m_working == 1 && !m_stop && end) {
            lock.unlock();
            end();
            lock.lock();
        }
        --m_working;
        m_changed.notify_all();
    }

    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    std::vector<Key> m_waiting, m_at;  // the next one last; being made
    std::vector<std::pair<Key, Thing>> m_ready;
    bool m_stop = false;
    unsigned m_working = 0;  // threads
    std::vector<std::thread> m_threads;
};

}  // namespace fsw
