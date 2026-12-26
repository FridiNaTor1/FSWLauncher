#pragma once
// The pipelines of both games' renderers (vk_gs, vk_gpu). A driver compiles one when it is made, for up to a tenth of a second
// on a tile GPU, too long for a picture: all that a game may draw with, a list that comes with it, are made before it begins,
// on several threads. What a picture had to wait for all the same is saved, and made ahead from the next start on.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "platform/log.h"
#include "platform/made_ahead.h"
#include "platform/vk_internal.h"

namespace fsw::vk::internal {

// FSW_DEV_PIPELINES=0: none ahead, and all go into the cache file, in the order in which pictures asked for them, to make the
// lists from (tools/pipeline_list.py)
bool recordingPipelines();
unsigned pipelineThreads();  // the device's cores, less one

// The cache file: its name, 8 letters, the last one the version; the number of records and the records; the size of the driver's
// data and the data; a CRC-32 of both. The data of another GPU or driver are dropped, the records stay. Of a file of another
// version, or a broken one (a driver takes its data as they are), nothing is used: all is made again.
class PipelineFile {
public:
    // `log`: the renderer's name there
    PipelineFile(const char* log, const char* name, size_t recordSize) : m_log(log), m_name(name), m_recordSize(recordSize) {}
    void Set(const std::filesystem::path& file) { m_file = file; }
    std::vector<char> Open(const Context& context);  // the records
    void Close();
    VkPipelineCache cache() const { return m_cache; }
    size_t Bytes() const;                           // of the driver's data
    void Write(const void* records, size_t count);  // from any thread
    // When it was read or written last
    size_t WrittenBytes() const { return m_bytes; }
    size_t WrittenRecords() const { return m_records; }

private:
    const char *m_log, *m_name;
    size_t m_recordSize;
    std::filesystem::path m_file;
    VkDevice m_device = VK_NULL_HANDLE;
    VkPipelineCache m_cache = VK_NULL_HANDLE;
    std::atomic<size_t> m_bytes = 0, m_records = 0;
};

// `Key`: a pipeline in this run. `Record`: the same in every run
template<class Key, class Record = Key, class Hash = std::hash<Key>>
class Pipelines {
    static_assert(std::is_trivially_copyable_v<Record>);

public:
    Pipelines(const char* log, const char* name) : m_log(log), m_file(log, name, sizeof(Record)) {}

    void SetFile(const std::filesystem::path& file) { m_file.Set(file); }
    void Open(const Context& context) {
        const std::vector<char> data = m_file.Open(context);
        m_records.resize(data.size() / sizeof(Record));
        if (!data.empty()) std::memcpy(static_cast<void*>(m_records.data()), data.data(), data.size());
    }
    void Close(VkDevice device) {
        Stop();
        Save();
        if (m_all) log::print("%s: %d pipeline%s made while the game ran, %zu in all", m_log, m_late, m_late == 1 ? "" : "s", m_made.size());
        for (auto& [key, pipeline] : m_made)
            if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        m_made.clear();
        m_file.Close();
        m_all = false;
    }
    VkPipelineCache cache() const { return m_file.cache(); }
    size_t count() const { return m_made.size(); }

    // One that is drawn with now. `make`: when no thread has made it. `text`: its name in the log
    template<class Make, class Text>
    VkPipeline Of(const Key& key, const Record& record, Make&& make, Text&& text) {
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        const auto ahead = m_ahead.Take(key);
        const VkPipeline pipeline = ahead ? *ahead : make();
        if (!ahead && (m_all || recordingPipelines())) {
            ++m_late;
            log::print("%s: pipeline %s was not made ahead, the picture waited %.1f ms", m_log, std::string(text()).c_str(),
                       std::chrono::duration<double, std::milli>(Clock::now() - start).count());
            const auto same = [&](const Record& r) { return !std::memcmp(&r, &record, sizeof r); };
            if (pipeline && std::none_of(m_records.begin(), m_records.end(), same)) m_records.push_back(record);
        }
        return m_made[key] = pipeline;
    }
    const VkPipeline* Find(const Key& key) const {
        const auto it = m_made.find(key);
        return it != m_made.end() ? &it->second : nullptr;
    }
    // Those that pictures had to wait for in earlier runs and in this one
    const std::vector<Record>& records() const { return m_records; }

    // Threads make these from now on. `make` is called on any of them. The file is written every three seconds meanwhile: a game
    // that is ended in the middle has most of them the next time
    void Ahead(std::vector<Key> keys, std::function<VkPipeline(Key)> make, bool quietly) {
        if (keys.empty() || recordingPipelines()) return;
        using Clock = std::chrono::steady_clock;
        constexpr auto EVERY = std::chrono::seconds(3);
        const auto start = Clock::now();
        const size_t n = m_first = keys.size(), before = m_file.WrittenBytes();
        const unsigned threads = pipelineThreads();
        const auto records = std::make_shared<const std::vector<Record>>(m_records);
        m_due = (start + EVERY).time_since_epoch().count();
        m_ahead.Start(std::move(keys), threads, [this, records, EVERY, make = std::move(make)](Key key) {
            const VkPipeline pipeline = make(key);
            const auto now = Clock::now();
            if (auto due = m_due.load(); now.time_since_epoch().count() >= due &&
                                         m_due.compare_exchange_strong(due, (now + EVERY).time_since_epoch().count()))
                m_file.Write(records->data(), records->size());
            return pipeline;
        }, quietly ? inBackground : nullptr, [=, this] {
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            const size_t now = m_file.Bytes();
            if (now != m_file.WrittenBytes()) m_file.Write(records->data(), records->size());
            log::print("%s: %zu pipelines made ahead in %.0f ms on %u threads, %zu bytes of driver data more", m_log, n, ms, threads,
                       now - std::min(before, now));
        });
    }
    // Before what they are made with goes. What is ready stays
    void Stop() {
        m_ahead.Stop();
        Take();
    }
    // Once a picture: what the threads have made, and the file ten seconds after something new came
    void Collect() {
        Take();
        const auto now = std::chrono::steady_clock::now();
        if (now - m_looked < std::chrono::seconds(10) || m_ahead.Working()) return;
        m_looked = now;
        if (m_records.size() == m_file.WrittenRecords()) return;
        m_ahead.Start({}, 1, {}, inBackground, [this, records = m_records] {
            m_file.Write(records.data(), records.size());
            log::print("%s: pipeline cache written", m_log);
        });
    }
    // Before the game begins. True: all are there, what is made from now on is late
    bool Ready(std::chrono::milliseconds most) {
        if (!m_ahead.Wait(most)) return false;
        Take();
        return m_all = true;
    }
    bool ready() const { return m_all; }
    float Done() const { return m_first ? 1 - float(m_ahead.Left()) / float(m_first) : 1; }
    int late() const { return m_late; }
    // Writes the file when there is something new
    bool Save() {
        if (!m_file.cache() || (m_records.size() == m_file.WrittenRecords() && m_file.Bytes() == m_file.WrittenBytes())) return false;
        m_file.Write(m_records.data(), m_records.size());
        return true;
    }

private:
    void Take() {
        m_ahead.Collect([this](const Key& key, VkPipeline pipeline) { m_made[key] = pipeline; });
    }

    const char* m_log;
    PipelineFile m_file;
    std::unordered_map<Key, VkPipeline, Hash> m_made;
    std::vector<Record> m_records;
    bool m_all = false;
    int m_late = 0;
    size_t m_first = 0;  // so many were to be made ahead
    std::atomic<std::chrono::steady_clock::rep> m_due = 0;  // when the file is written next, while threads work
    std::chrono::steady_clock::time_point m_looked;
    MadeAhead<Key, VkPipeline> m_ahead;  // (the last member: its threads use the others)
};

}  // namespace fsw::vk::internal
