#include "platform/vk_pipelines.h"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <span>
#include <thread>

#include <zlib.h>

#include "dev_switch.h"
#include "platform/fs_util.h"

namespace fsw::vk::internal {

bool recordingPipelines() {
    static const bool on = [] { const char* v = DevSwitch("FSW_DEV_PIPELINES"); return v && !std::strcmp(v, "0"); }();
    return on;
}

unsigned pipelineThreads() { return std::clamp(std::thread::hardware_concurrency(), 2u, 17u) - 1; }

static uint32_t checksum(std::span<const char> records, std::span<const char> data) {
    const auto over = [](uLong so_far, std::span<const char> bytes) {
        return bytes.empty() ? so_far : crc32(so_far, reinterpret_cast<const Bytef*>(bytes.data()), uInt(bytes.size()));
    };
    return uint32_t(over(over(0, records), data));
}

std::vector<char> PipelineFile::Open(const Context& context) {
    m_device = context.device;
    std::vector<char> records, data;
    if (!m_file.empty()) {
        std::ifstream in(m_file, std::ios::binary);
        const auto number = [&] {
            uint32_t n = 0;
            return in.read(reinterpret_cast<char*>(&n), 4) ? n : 0;
        };
        char name[8]{};
        bool whole = in.read(name, 8) && !std::memcmp(name, m_name, 8);
        if (whole) {
            if (const uint32_t count = number(); count < 65536) records.resize(count * m_recordSize);
            whole = bool(in.read(records.data(), std::streamsize(records.size())));
        }
        if (whole) {
            if (const uint32_t size = number(); size < (64u << 20)) data.resize(size);
            whole = in.read(data.data(), std::streamsize(data.size())) && number() == checksum(records, data);
        }
        if (!whole) records.clear(), data.clear();
        if (data.size() < 32) data.clear();
        // VkPipelineCacheHeaderVersionOne: length, version, vendor, device, pipelineCacheUUID
        uint32_t header[4];
        VkPhysicalDeviceProperties here{};
        vkGetPhysicalDeviceProperties(context.physical, &here);
        if (!data.empty()) std::memcpy(header, data.data(), 16);
        if (!data.empty() && (header[1] != VK_PIPELINE_CACHE_HEADER_VERSION_ONE || header[2] != here.vendorID ||
                              header[3] != here.deviceID || std::memcmp(data.data() + 16, here.pipelineCacheUUID, VK_UUID_SIZE)))
            data.clear();
    }
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    ci.initialDataSize = data.size();
    ci.pInitialData = data.empty() ? nullptr : data.data();
    if (vkCreatePipelineCache(m_device, &ci, nullptr, &m_cache) != VK_SUCCESS) {
        ci.initialDataSize = 0;
        ci.pInitialData = nullptr;
        if (vkCreatePipelineCache(m_device, &ci, nullptr, &m_cache) != VK_SUCCESS) m_cache = VK_NULL_HANDLE;
    }
    m_bytes = Bytes(), m_records = records.size() / m_recordSize;
    if (!m_file.empty())
        log::print("%s: pipeline cache %s: %zu records, %zu bytes of driver data", m_log, pathToUtf8(m_file).c_str(),
                   records.size() / m_recordSize, data.size());
    return records;
}

void PipelineFile::Close() {
    if (m_cache) vkDestroyPipelineCache(m_device, m_cache, nullptr);
    m_cache = VK_NULL_HANDLE;
}

size_t PipelineFile::Bytes() const {
    size_t size = 0;
    return m_cache && vkGetPipelineCacheData(m_device, m_cache, &size, nullptr) == VK_SUCCESS ? size : 0;
}

void PipelineFile::Write(const void* records, size_t count) {
    static std::mutex one;
    std::lock_guard lock(one);
    size_t size = Bytes();
    m_bytes = size, m_records = count;
    if (m_file.empty() || !m_cache) return;
    std::vector<char> data(size);
    // (VK_INCOMPLETE: more has come since; what fits is whole)
    if (const VkResult r = size ? vkGetPipelineCacheData(m_device, m_cache, &size, data.data()) : VK_SUCCESS; r != VK_SUCCESS && r != VK_INCOMPLETE) size = 0;
    data.resize(std::min(size, data.size()));
    std::error_code ec;
    std::filesystem::create_directories(m_file.parent_path(), ec);
    std::filesystem::path temporary = m_file;
    temporary += ".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        const uint32_t n = uint32_t(count), bytes = uint32_t(data.size());
        out.write(m_name, 8);
        out.write(reinterpret_cast<const char*>(&n), 4);
        out.write(static_cast<const char*>(records), std::streamsize(count * m_recordSize));
        out.write(reinterpret_cast<const char*>(&bytes), 4);
        out.write(data.data(), std::streamsize(data.size()));
        const uint32_t sum = checksum({static_cast<const char*>(records), count * m_recordSize}, data);
        out.write(reinterpret_cast<const char*>(&sum), 4);
        if (!out) return;
    }
    atomicReplace(temporary, m_file);
}

}  // namespace fsw::vk::internal
