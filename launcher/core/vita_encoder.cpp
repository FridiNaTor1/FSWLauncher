#include "vita_encoder.h"
#include "platform/fs_util.h"
#include <array>
#include <fstream>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fsw::vita {
std::filesystem::path encoderPath() {
    const auto dir = executableDir();
    return dir.empty() ? dir : dir / executableName("ffmpeg");
}

// x264 emits one slice per picture. A new access unit starts at the SPS on IDRs
// (including the first frame), otherwise at the P slice. Keep PPS and SEI with
// the IDR. No AUD in front of the SPS: AvcDecoder::keyBefore checks the first NAL.
bool indexMovie(std::istream& video, std::ostream& index, const Movie& info) {
    if (!info.valid() || !index.write(reinterpret_cast<const char*>(&info), sizeof info)) return false;
    uint64_t offset = 0, start = 0;
    uint32_t frames = 0;
    auto boundary = [&](uint64_t next) {
        if (!frames) return next == 0;
        if (next <= start || next - start > 8 * 1024 * 1024) return false;
        const auto size = uint32_t(next - start);
        start = next;
        return bool(index.write(reinterpret_cast<const char*>(&size), sizeof size));
    };
    bool sps = false, pps = false, header = false;
    unsigned zeros = 0, prefix = 0;
    std::array<uint8_t, 65536> buffer;
    do {
        video.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
        for (std::streamsize i = 0; i < video.gcount(); ++i, ++offset) {
            const auto byte = buffer[i];
            if (header) {
                header = false;
                const unsigned type = byte & 31;
                if (type == 7) {
                    if (sps || !boundary(offset - prefix)) return false;
                    sps = true;
                } else if (type == 8) {
                    if (!sps || pps) return false;
                    pps = true;
                } else if (type == 1 || type == 5) {
                    if (type == 5) {
                        if (!sps || !pps) return false;
                    } else if (sps || !frames || !boundary(offset - prefix)) return false;
                    if (++frames > info.frames) return false;
                    sps = pps = false;
                } else if (type != 6 || !sps) return false;
            } else if (byte == 1 && zeros >= 2) {
                prefix = zeros >= 3 ? 4 : 3;
                header = true;
            }
            zeros = byte ? 0 : zeros + 1;
        }
    } while (video);
    return video.eof() && !video.bad() && !header && !sps && frames == info.frames && boundary(offset);
}

struct Encoder::Process {
#ifdef _WIN32
    HANDLE input = nullptr, process = nullptr;

    bool start(const fs::path& program, const fs::path& output, const std::vector<std::string>& args) {
        // All options are single ASCII words. Both user paths go directly to wide Windows APIs.
        std::wstring command = L"ffmpeg";
        for (const auto& a : args) command.append(L" ").append(a.begin(), a.end());
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        if (!CreatePipe(&si.hStdInput, &input, &sa, 0)) return false;
        si.hStdOutput = CreateFileW(output.c_str(), GENERIC_WRITE, 0, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        si.hStdError = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, nullptr);
        PROCESS_INFORMATION pi{};
        const bool ok = si.hStdOutput != INVALID_HANDLE_VALUE && si.hStdError != INVALID_HANDLE_VALUE &&
            SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0) &&
            CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &si, &pi);
        CloseHandle(si.hStdInput);
        if (si.hStdOutput != INVALID_HANDLE_VALUE) CloseHandle(si.hStdOutput);
        if (si.hStdError != INVALID_HANDLE_VALUE) CloseHandle(si.hStdError);
        if (!ok) return false;
        CloseHandle(pi.hThread);
        process = pi.hProcess;
        return true;
    }
    bool write(const uint8_t* data, size_t size) {
        DWORD written;
        return WriteFile(input, data, DWORD(size), &written, nullptr) && written == size;
    }
    bool close() {
        if (input) CloseHandle(input);
        input = nullptr;
        if (!process) return false;
        DWORD code;
        const bool ok = WaitForSingleObject(process, INFINITE) == WAIT_OBJECT_0 &&
                        GetExitCodeProcess(process, &code) && code == 0;
        CloseHandle(process);
        process = nullptr;
        return ok;
    }
#else
    int input = -1;
    pid_t pid = -1;

    bool start(const fs::path& program, const fs::path& output, std::vector<std::string> args) {
        std::vector<char*> argv{const_cast<char*>(program.c_str())};
        for (auto& a : args) argv.push_back(a.data());
        argv.push_back(nullptr);
        // A stream socket lets a broken pipe fail just this write without changing the GUI's SIGPIPE handler.
        int ends[2];
#ifdef SOCK_CLOEXEC
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends)) return false;
#else
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends)) return false;
#endif
        input = ends[0];
        posix_spawn_file_actions_t actions;
        bool ok = false;
        if (posix_spawn_file_actions_init(&actions) == 0) {
            ok = !posix_spawn_file_actions_addclose(&actions, input) &&
                 !posix_spawn_file_actions_adddup2(&actions, ends[1], STDIN_FILENO) &&
                 !posix_spawn_file_actions_addclose(&actions, ends[1]) &&
                 !posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output.c_str(),
                                                   O_CREAT | O_TRUNC | O_WRONLY, 0644) &&
                 !posix_spawn(&pid, program.c_str(), &actions, nullptr, argv.data(), environ);
            posix_spawn_file_actions_destroy(&actions);
        }
        ::close(ends[1]);
        if (!ok) pid = -1;
        return ok;
    }
    bool write(const uint8_t* data, size_t size) {
        while (size) {
            const auto n = send(input, data, size, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            data += n;
            size -= n;
        }
        return true;
    }
    bool close() {
        if (input >= 0) ::close(input);
        input = -1;
        if (pid <= 0) return false;
        int status;
        pid_t result;
        do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
        pid = -1;
        return result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
#endif
    ~Process() { close(); }
};

Encoder::Encoder(const fs::path& base, int qp) : base(base), qp(qp) {}
Encoder::~Encoder() = default;

bool Encoder::frame(const MMI::YuvFrame& f) {
    if (!child) {
        info.width = f.width;
        info.height = f.height;
        // I420 needs even dimensions. Loose PC menu panels are 180x130, unlike the
        // 16-aligned full-screen movies that the Vita hardware player opens.
        if (!info.rate || !info.scale || !info.width || !info.height || info.width > 1920 || info.height > 1088 ||
            ((info.width | info.height) & 1)) return false;
        child = std::make_unique<Process>();
        // The originals are at most 640x480 at 30 fps (level 3.0). Three references fit the
        // four decoder slots. Keep delivery in display order and restartable every 60 pictures.
        if (!child->start(encoderPath(), fs::path(base) += ".h264", {
                "-nostdin", "-loglevel", "error", "-f", "rawvideo", "-pixel_format", "yuv420p",
                "-video_size", std::to_string(f.width) + "x" + std::to_string(f.height),
                "-framerate", std::to_string(info.rate) + "/" + std::to_string(info.scale), "-i", "pipe:0",
                "-c:v", "libx264", "-profile:v", "baseline", "-preset", "medium", "-tune", "psnr",
                "-qp", std::to_string(qp), "-threads", "4", "-x264-params",
                "ref=3:bframes=0:annexb=1:scenecut=0:keyint=60:repeat-headers=1:slices=1:aud=0",
                "-f", "h264", "pipe:1"})) return false;
    }
    if (unsigned(f.width) != info.width || unsigned(f.height) != info.height) return false;
    auto plane = [&](const uint8_t* data, int stride, int w, int h) {
        if (!data || stride < w) return false;
        if (stride == w) return child->write(data, size_t(w) * h);
        for (int row = 0; row < h; ++row)
            if (!child->write(data + row * stride, w)) return false;
        return true;
    };
    if (!plane(f.y, f.yStride, f.width, f.height) || !plane(f.cb, f.cStride, f.width / 2, f.height / 2) ||
        !plane(f.cr, f.cStride, f.width / 2, f.height / 2)) return false;
    ++info.frames;
    return true;
}

bool Encoder::finish() {
    if (!child || !child->close()) return false;
    std::ifstream video(fs::path(base) += ".h264", std::ios::binary);
    std::ofstream index(fs::path(base) += ".avc", std::ios::binary);
    if (!indexMovie(video, index, info)) return false;
    index.close();
    return bool(index);
}
}
