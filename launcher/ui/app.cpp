// The launcher window: a rail with the games (Full Spectrum Warrior, Ten Hammers) and the Settings / About pages, the
// game page (Install / Verify / Play / Open folder / Uninstall), the install page (disc image, destination, progress),
// and the prompt bar. The layout follows SafeHouse's launcher (rail + page + prompt bar, launcher/ui/shell.h); the look
// is this launcher's own (theme.h). Everything that changes files runs on a worker thread (Job).
#include "app.h"
#include "network/warriorspy.h"

#include "platform/video_driver.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>
#include <stb_image_write.h>

#include "assets.h"
#include "core/install.h"
#include "core/languages.h"
#include "core/assets.h"
#include "core/epilogue3.h"
#include "core/prepare.h"
#include "core/upgrade.h"
#include "assets/vfs.h"
#include "core/vita.h"
#include "core/xbox_manifest.h"
#include "core/process.h"
#include "core/settings.h"
#include "core/update.h"
#include "game/display_modes.h"
#include "input.h"
#include "l10n.h"
#include "platform.h"
#include "platform/iso9660.h"
#include "platform/fs_util.h"
#include "theme.h"
#include "touch_scroll.h"
#include "version.h"

namespace fsw::ui {
namespace {
namespace fs = std::filesystem;
using launcher::l10n::tr;
using launcher::GameSettings;
using launcher::LauncherSettings;

std::string formatBytes(uint64_t bytes) {
    char b[64];
    if (bytes >= (1ull << 30)) std::snprintf(b, sizeof b, "%.2f GB", double(bytes) / double(1ull << 30));
    else if (bytes >= (1ull << 20)) std::snprintf(b, sizeof b, "%.1f MB", double(bytes) / double(1ull << 20));
    else std::snprintf(b, sizeof b, "%llu KB", static_cast<unsigned long long>((bytes + 1023) >> 10));
    return b;
}
std::string formatDuration(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) return "--:--";
    const int s = int(seconds + 0.5);
    char b[32];
    std::snprintf(b, sizeof b, "%02d:%02d", s / 60, s % 60);
    return b;
}

// ---------------------------------------------------------------- background work
// One install / repair / verify at a time, on its own thread; the UI reads a snapshot of its progress.
class Job {
public:
    enum class Kind { None, Install, Verify, Vita, Pack, Upgrade };
    ~Job() { join(); }
    bool busy() const { return m_kind != Kind::None && !m_done; }
    bool finished() const { return m_kind != Kind::None && m_done; }
    Kind kind() const { return m_kind; }
    void cancel() { m_cancel = true; }
    bool cancelling() const { return m_cancel; }
    bool packAfter() const { return m_packAfter; }
    bool repairing() const { return m_repair; }  // the Install job repairs an upgraded install (upgrade.h repair)
    void setPackAfter(bool on) { m_packAfter = on; }  // (screenshot fixture)  // an install / import that ends with the pack step
    install::Progress progress() {
        std::lock_guard lock(m_mutex);
        return m_progress;
    }
    double elapsed() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count(); }
    // Bytes per second of the work so far (0 at the start); an install's pack step counts from its own start.
    double rate() {
        std::lock_guard lock(m_mutex);
        const auto from = m_progress.packing && m_packStart > m_start ? m_packStart : m_start;
        const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        return t > 0.5 ? double(m_progress.bytesDone) / t : 0.0;
    }
    // An install or repair, then the pack step unless the user keeps plain files (assets.h installPacked).
    void startInstall(const fs::path& image, const fs::path& dest, const install::InstallOptions& options) {
        begin(Kind::Install);
        m_packAfter = !options.keepPlain && !options.prepareGraphics;
        m_repair = install::hasUpgradeRecord(dest);
        m_thread = std::thread([this, image, dest, options] {
            auto progress = [this](const install::Progress& p) { return report(p); };
            // an upgraded install (upgrade.h) is repaired from every source it was made from; the chosen one is one of them
            if (m_repair)
                m_install = install::repair(dest, image.empty() ? std::vector<fs::path>{} : std::vector<fs::path>{ image }, options,
                                            progress, &m_packNote);
            else
                m_install = install::installPacked(image, dest, options, progress, install::defaultManifest(), &m_packNote);
            m_done = true;
        });
    }
    // Ten Hammers: the plain files, and its levels prepared
    void startInstallTh(const fs::path& source, const fs::path& dest, bool graphics) {
        begin(Kind::Install);
        m_th = true;
        m_repair = install::hasUpgradeRecord(dest);  // from every release it was made from
        m_thread = std::thread([this, source, dest, graphics] {
            const auto progress = [this](const install::Progress& p) { return report(p); };
            if (m_repair) {
                install::InstallOptions options;
                options.prepareGraphics = graphics;
                m_install = install::repair(dest, source.empty() ? std::vector<fs::path>{} : std::vector<fs::path>{source}, options, progress, &m_packNote);
            } else {
                m_install = install::install(source, dest, progress, install::thManifest());
                if (graphics) m_install = install::finishPrepared(std::move(m_install), dest, progress, &m_packNote);
            }
            m_done = true;
        });
    }
    bool th() const { return m_th; }  // the job works on the Ten Hammers install
    void startVita(fs::path source, fs::path output) {
        begin(Kind::Vita);
        m_thread = std::thread([this, source, output] {
            m_install = vita::prepare(source, output, [this](const auto& p) { return report(p); });
            m_done = true;
        });
    }
    void startVpk(bool th, fs::path output, fs::path local, LauncherSettings settings) {
        begin(Kind::Vita);
        m_thread = std::thread([this, th, output, local, settings] {
            m_install = vita::vpk(th ? vita::kTh : vita::kFsw, output, local, th ? settings.vitaThUrl : settings.vitaUrl,
                                  th ? settings.vitaThSha256 : settings.vitaSha256,
                                  [this](const auto& p) { return report(p); });
            m_done = true;
        });
    }
    // notes/ASSETS.md: the plain install into the native packages
    void startPack(const fs::path& dest, bool graphics) {
        begin(Kind::Pack);
        m_thread = std::thread([this, dest, graphics] {
            auto progress = [this](const install::Progress& p) { return report(p); };
            const auto r = install::pack(dest, {}, progress);
            m_install = {r.status, r.message};
            if (graphics) m_install = install::finishPrepared(std::move(m_install), dest, progress);
            m_done = true;
        });
    }
    void startPrepare(const fs::path& dest, bool th = false) {
        begin(Kind::Pack);
        m_th = th;
        m_thread = std::thread([this, dest] {
            m_install = install::prepare(dest, [this](const auto& p) { return report(p); });
            m_done = true;
        });
    }
    // upgrade.h: the one install upgraded with another release (then packed)
    void startUpgradeWith(const fs::path& source, const fs::path& dest, const install::InstallOptions& options) {
        begin(Kind::Upgrade);
        m_th = install::holdsTh(dest);
        m_packAfter = !m_th && !options.keepPlain && !options.prepareGraphics;
        m_bytesBefore = install::installBytes(dest);
        m_thread = std::thread([this, source, dest, options] {
            auto progress = [this](const install::Progress& p) { return report(p); };
            m_install = install::upgrade(source, dest, options, progress, &m_plan, &m_packNote);
            m_bytesAfter = install::installBytes(dest);
            m_done = true;
        });
    }
    const install::UpgradePlan& plan() const { return m_plan; }
    uint64_t bytesBefore() const { return m_bytesBefore; }
    uint64_t bytesAfter() const { return m_bytesAfter; }
    void startVerify(const fs::path& dest, const install::Manifest& manifest) {
        begin(Kind::Verify);
        m_th = install::isTh(manifest);
        m_thread = std::thread([this, dest, &manifest] {
            const auto progress = [this](const install::Progress& p) { return report(p); };
            m_verify = m_th ? install::verifyAll(dest, progress) : install::verify(dest, progress, manifest);
            m_done = true;
        });
    }
    // Takes the result once the thread ended; the job is idle afterwards.
    void collect(install::Result* installResult, install::VerifyReport* verifyReport, std::string* packNote = nullptr) {
        join();
        if (packNote) *packNote = m_packNote;
        if (installResult) *installResult = m_install;
        if (verifyReport) *verifyReport = m_verify;
        m_kind = Kind::None;
    }
    // Screenshot fixture: a job that shows the given progress without running.
    void showFixture(Kind kind, const install::Progress& p, double seconds) {
        m_kind = kind;
        m_done = false;
        m_progress = p;
        m_start = std::chrono::steady_clock::now() - std::chrono::milliseconds(int64_t(seconds * 1000));
    }

private:
    void begin(Kind kind) {
        join();
        m_kind = kind;
        m_packAfter = false;
        m_repair = false;
        m_th = false;
        m_packNote.clear();
        m_cancel = false;
        m_done = false;
        m_progress = {};
        m_install = {};
        m_verify = {};
        m_start = std::chrono::steady_clock::now();
    }
    bool report(const install::Progress& p) {
        std::lock_guard lock(m_mutex);
        if (p.packing && !m_progress.packing) m_packStart = std::chrono::steady_clock::now();  // rate / ETA per step
        m_progress = p;
        return !m_cancel;
    }
    void join() {
        if (m_thread.joinable()) m_thread.join();
    }
    std::thread m_thread;
    std::mutex m_mutex;
    install::Progress m_progress;
    std::atomic<bool> m_cancel{ false }, m_done{ false };
    Kind m_kind = Kind::None;
    bool m_packAfter = false;
    bool m_repair = false, m_th = false;
    install::Result m_install;
    std::string m_packNote;  // the pack step's sentence after an install / import (finishPacked)
    install::UpgradePlan m_plan;  // the upgrade that ran (its gains: the result summary)
    uint64_t m_bytesBefore = 0, m_bytesAfter = 0;
    install::VerifyReport m_verify;
    std::chrono::steady_clock::time_point m_start, m_packStart;
};

// Disc images found in the usual folders (Downloads, Games, Documents, the home folder; three levels deep).
struct Candidate {
    fs::path path;
    uint64_t size = 0;
    install::DiscCheck check;
};
std::vector<Candidate> scanForImages(bool th) {
    std::vector<Candidate> out;
    std::vector<fs::path> roots;
    if (const char* home = std::getenv(
#ifdef _WIN32
            "USERPROFILE"
#else
            "HOME"
#endif
            )) {
        const fs::path h = home;
        for (const char* sub : { "Downloads", "Games", "Documents", "Desktop", "ROMs", "roms", "Emulation" }) roots.push_back(h / sub);
        roots.push_back(h);
    }
    std::vector<fs::path> seen;
    for (const fs::path& root : roots) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) continue;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        size_t visited = 0;
        for (; it != end && !ec && visited < 20000; it.increment(ec), ++visited) {
            const fs::path& p = it->path();
            const std::string name = p.filename().string();
            if (it->is_directory(ec)) {
                if (it.depth() >= 3 || (!name.empty() && name[0] == '.')) it.disable_recursion_pending();
                continue;
            }
            std::string ext = p.extension().string();
            for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (ext != ".iso" && !(ext == ".exe" && name.starts_with("setup_full_spectrum_warrior_"))) continue;
            const uint64_t size = it->file_size(ec);
            if (ec || size < (1ull << 30)) continue;
            const fs::path canonical = fs::weakly_canonical(p, ec);
            if (std::find(seen.begin(), seen.end(), canonical) != seen.end()) continue;
            seen.push_back(canonical);
            Candidate c{ p, size, th ? install::checkDisc(p, install::thManifest()) : install::checkDisc(p) };
            if (c.check.kind == install::DiscCheck::Kind::Supported || c.check.kind == install::DiscCheck::Kind::OtherBuild ||
                c.check.kind == install::DiscCheck::Kind::Incomplete)
                out.push_back(std::move(c));
        }
    }
    return out;
}

// ---------------------------------------------------------------- widgets
// A row of a list: as high as a finger needs on a touch screen.
bool listRow(const char* label, bool selected = false) { return ImGui::Selectable(label, selected, 0, { 0, theme().touch }); }

// What a setting does, while the pointer rests (or a finger lies) on its name.
void help(const char* text) {
    if (!ImGui::IsItemHovered()) return;
    if (!platform::phone) return ImGui::SetTooltip("%s", tr(text));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { px(12), px(8) });
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(px(420));
    ImGui::TextUnformatted(tr(text));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
    ImGui::PopStyleVar();
}

enum class Style { Normal, Cta, Danger };
// A stencil-labelled button; brackets show focus (pad / keyboard) and hover.
bool hudButton(const char* label, ImVec2 size, Style style, bool enabled = true) {
    const char* id = label;  // the same id in every language
    label = tr(label);
    ImGui::PushFont(fonts().button);
    ImVec2 text = ImGui::CalcTextSize(label, nullptr, true);
    if (size.x <= 0) size.x = text.x + px(40);
    if (size.y <= 0) size.y = px(46);
    size.y = std::max(size.y, theme().touch);
    if (platform::phone && text.x > size.x - px(12)) {  // (a narrow page: a long word in smaller letters)
        ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale * (size.x - px(12)) / text.x);
        text = ImGui::CalcTextSize(label, nullptr, true);
    }
    ImGui::BeginDisabled(!enabled);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    const bool focused = ImGui::IsItemFocused() && Input::instance().lastDevice() != Device::Mouse;
    const ImVec2 b{ a.x + size.x, a.y + size.y };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    uint32_t fill = color::primary, fillHover = color::primaryHover, fillActive = color::primaryActive, textColor = color::text;
    if (style == Style::Cta) fill = color::cta, fillHover = color::ctaHover, fillActive = color::ctaActive, textColor = color::ctaText;
    if (style == Style::Danger) fill = 0x4A2218, fillHover = 0x6A2E1E, fillActive = 0x3A1A12;
    const uint32_t c = held ? fillActive : (hovered || focused) ? fillHover : fill;
    // a cut corner (top right), like a stencilled plate
    const float cut = px(10);
    const ImVec2 poly[5] = { a, { b.x - cut, a.y }, { b.x, a.y + cut }, b, { a.x, b.y } };
    dl->AddConvexPolyFilled(poly, 5, ink(c));
    dl->AddPolyline(poly, 5, ink(style == Style::Cta ? color::ctaActive : color::borderStrong), ImDrawFlags_Closed, 1.0f);
    if (focused || hovered) drawBrackets(dl, { a.x - px(5), a.y - px(5) }, { b.x + px(5), b.y + px(5) }, px(9), ink(color::focus), px(2));
    dl->AddText({ a.x + (size.x - text.x) * 0.5f, a.y + (size.y - text.y) * 0.5f + px(1) }, ink(textColor), label,
                ImGui::FindRenderedTextEnd(label));
    ImGui::EndDisabled();
    ImGui::SetWindowFontScale(1);
    ImGui::PopFont();
    return pressed && enabled;
}

// "01  SECTION NAME ------" heading.
void sectionHeading(const char* index, const char* title) {
    title = tr(title);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushFont(fonts().monoSmall);
    const ImVec2 idx = ImGui::CalcTextSize(index);
    ImGui::PopFont();
    ImGui::PushFont(fonts().heading);
    const ImVec2 t = ImGui::CalcTextSize(title);
    ImGui::PopFont();
    const float h = std::max(t.y, idx.y);
    dl->AddText(fonts().monoSmall, fonts().monoSmall->FontSize * fonts().monoSmall->Scale, { pos.x, pos.y + (h - idx.y) * 0.5f },
                u32(color::accent), index);
    const float x = pos.x + idx.x + px(10);
    dl->AddText(fonts().heading, fonts().heading->FontSize * fonts().heading->Scale, { x, pos.y }, u32(color::text), title);
    const float lineX = x + t.x + px(14), right = pos.x + ImGui::GetContentRegionAvail().x;
    if (lineX < right) {
        dl->AddLine({ lineX, pos.y + h * 0.55f }, { right, pos.y + h * 0.55f }, u32(color::border), 1.0f);
        dl->AddRectFilled({ right - px(6), pos.y + h * 0.55f - px(2) }, { right, pos.y + h * 0.55f + px(2) }, u32(color::accent));
    }
    ImGui::Dummy({ 1, h + px(6) });
}

// "LABEL ........ value" readout line in mono.
void readout(const char* label, const std::string& value, uint32_t valueColor = color::text, float labelWidth = 0) {
    label = tr(label);
    ImGui::PushFont(fonts().mono);
    if (labelWidth <= 0) labelWidth = px(150);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(pos, u32(color::muted), label);
    ImGui::SetCursorScreenPos({ pos.x + labelWidth, pos.y });
    ImGui::PushStyleColor(ImGuiCol_Text, vec(valueColor));
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(tr(value.c_str()));
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// A segmented progress bar with tick marks.
void progressBar(float fraction, ImVec2 size, uint32_t fillColor = color::accent) {
    const ImVec2 a = ImGui::GetCursorScreenPos(), b{ a.x + size.x, a.y + size.y };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, u32(color::input));
    const float inset = px(3);
    const float fillW = (size.x - inset * 2) * std::clamp(fraction, 0.0f, 1.0f);
    dl->AddRectFilled({ a.x + inset, a.y + inset }, { a.x + inset + fillW, b.y - inset }, u32(fillColor));
    // segment gaps every 2%
    const int segments = 50;
    for (int i = 1; i < segments; ++i) {
        const float x = std::round(a.x + inset + (size.x - inset * 2) * float(i) / segments);
        dl->AddLine({ x, a.y + inset }, { x, b.y - inset }, u32(color::bg, 0.85f), std::max(1.0f, px(2)));
    }
    dl->AddRect(a, b, u32(color::borderStrong));
    drawBrackets(dl, { a.x - px(4), a.y - px(4) }, { b.x + px(4), b.y + px(4) }, px(8), u32(color::accent), 1.0f);
    // tick labels under the bar every 25%
    ImGui::PushFont(fonts().monoSmall);
    for (int i = 0; i <= 4; ++i) {
        char t[8];
        std::snprintf(t, sizeof t, "%d", i * 25);
        const float x = a.x + size.x * float(i) / 4.0f;
        const float w = ImGui::CalcTextSize(t).x;
        dl->AddLine({ x, b.y + px(5) }, { x, b.y + px(10) }, u32(color::muted));
        dl->AddText({ std::clamp(x - w * 0.5f, a.x, b.x - w), b.y + px(12) }, u32(color::muted), t);
    }
    ImGui::PopFont();
    ImGui::Dummy({ size.x, size.y + px(30) });
}

void wrappedText(ImFont* font, uint32_t rgb, const std::string& text) {
    ImGui::PushFont(font);
    ImGui::PushStyleColor(ImGuiCol_Text, vec(rgb));
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(tr(text.c_str()));
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// A logo fitted (aspect kept) into a box, cropped to its opaque part.
void drawLogo(ImDrawList* dl, const Texture& t, ImVec2 a, ImVec2 b, float alpha = 1.0f) {
    if (!t.id) return;
    const float w = (t.u1 - t.u0) * float(t.width), h = (t.v1 - t.v0) * float(t.height);
    const float s = std::min((b.x - a.x) / w, (b.y - a.y) / h);
    const ImVec2 size{ w * s, h * s };
    const ImVec2 p{ std::round(a.x + (b.x - a.x - size.x) * 0.5f), std::round(a.y + (b.y - a.y - size.y) * 0.5f) };
    dl->AddImage(reinterpret_cast<ImTextureID>(static_cast<intptr_t>(t.id)), p, { p.x + size.x, p.y + size.y }, { t.u0, t.v0 },
                 { t.u1, t.v1 }, IM_COL32(255, 255, 255, int(alpha * 255)));
}

// THIRD_PARTY_NOTICES.md as plain blocks for the About page: headings, bullets (their continuation lines joined),
// paragraphs; the Markdown marks (** and `) removed.
struct NoticeBlock {
    bool heading = false, bullet = false;
    std::string text;
};
std::vector<NoticeBlock> noticeBlocks(const std::string& markdown) {
    std::vector<NoticeBlock> out;
    bool open = false;
    size_t at = 0;
    while (at <= markdown.size()) {
        size_t end = markdown.find('\n', at);
        if (end == std::string::npos) end = markdown.size();
        std::string line = markdown.substr(at, end - at);
        at = end + 1;
        std::string clean;
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '`' || (line[i] == '*' && i + 1 < line.size() && line[i + 1] == '*')) {
                if (line[i] == '*') ++i;
                continue;
            }
            clean += line[i];
        }
        if (clean.find_first_not_of(" \t\r") == std::string::npos) {
            open = false;
        } else if (clean[0] == '#') {
            out.push_back({ true, false, clean.substr(clean.find_first_not_of("# ")) });
            open = false;
        } else if (clean.rfind("- ", 0) == 0) {
            out.push_back({ false, true, clean.substr(2) });
            open = true;
        } else if (open) {
            out.back().text += " " + clean.substr(clean.find_first_not_of(' '));
        } else {
            out.push_back({ false, false, clean });
            open = true;
        }
        if (end == markdown.size()) break;
    }
    for (NoticeBlock& block : out)  // [text](file): the text, the files are not here
        for (size_t mid = block.text.find("]("); mid != std::string::npos; mid = block.text.find("](", mid)) {
            const size_t begin = block.text.rfind('[', mid), end = block.text.find(')', mid);
            if (begin == std::string::npos || end == std::string::npos) break;
            block.text.erase(mid, end + 1 - mid);
            block.text.erase(begin, 1);
            --mid;
        }
    // the document's own title is the section heading already
    if (!out.empty() && out.front().heading) out.erase(out.begin());
    return out;
}

// ---------------------------------------------------------------- the application
enum class Page { Fsw, TenHammers, Install, Upgrade, Vita, Settings, About };

struct Options {
    std::string screenshot;  // output PNG; empty: interactive
    std::string page = "game";
    int width = 1280, height = 720;
    std::string device = "pad";
    std::string iso;
};

class App {
public:
    explicit App(const Options& options) : m_options(options) {}
    int run();

private:
    // state
    void prepareIfNeeded();
    void refreshInstallState();
    void startInstall();
    void startRepair();   // REPAIR: an upgraded install from its recorded sources, else the Install page
    void startUpgrade();  // UPGRADE (in place of PLAY): the install into the current format
    void startUpgradeWith();  // UPGRADE WITH...: the one install upgraded with another release (upgrade.h)
    void pageUpgrade();
    // the language of the launcher's own text (the upgrade lists included)
    std::string gameLanguage() const { return launcher::launcherLanguage(m_settings); }
    void pollJob();
    void pollPlay();
    void goTo(Page page);
    // After a change by the player: what the status line says of the save (`text`: when all is well; empty: nothing)
    void saved(bool ok, const char* text = "");
    // frame
    void frame(float width, float height);
    void drawTopBar(ImVec2 a, ImVec2 b);
    void drawRail(ImVec2 a, ImVec2 b);
    void drawPromptBar(ImVec2 a, ImVec2 b);
    void drawBackground(ImVec2 a, ImVec2 b);
    void loadImages();
    // a phone's source row: the chosen file's name and the button of the system's picker
    void pickedFile(char (&path)[2048]);
    bool takePicked(char (&path)[2048]);
    void pageFsw();
    void pageTenHammers();
    void pageInstall();
    void pageVita();
    char m_vitaOutput[2048] = {};
    std::string m_vitaResult;
    bool m_vitaTh = false;  // the page is about Ten Hammers
    char m_thAssetUrl[1024] = {}, m_thExpected[66] = {};
    char m_assetUrl[1024] = {}, m_expected[66] = {};
    void pageSettings();
    void pageAbout();
    // the launcher's self-update (core/update.h): the check at start / CHECK FOR UPDATES, the dialog, the download
    void startUpdateCheck(bool manual);
    void startUpdateDownload();
    void pollUpdate();
    void updatePopup();
    void updatesSection();
    void settingLabel(const char* text, const char* about = nullptr);
    std::string updateBlocker() const;  // why UPDATE NOW has to wait ("" when it can start)
    void jobPanel(bool large);
    void browserPopup();
    void uninstallPopup();
    std::vector<Hint> hints() const;
    void updateScale(float logicalW, float logicalH, float rasterScale);
    bool screenshotMode() const { return !m_options.screenshot.empty(); }

    Options m_options;
    GLFWwindow* m_window = nullptr;
    Texture m_logoFsw, m_logoTh, m_logoSpy;
    float m_scale = 0, m_rasterScale = 0;
    std::string m_fontLanguage;  // the launcher language the font atlas was built for

    LauncherSettings m_settings;
    GameSettings m_game;
    std::vector<assets::LanguagePack> m_languages;  // the game's languages (the install's and its mods')
    install::InstallState m_install;    // the one install: its release, PS2 levels, upgrade record (upgrade.h)
    std::vector<fs::path> m_legacy;     // older launchers' per-release installs under the install folder
    install::VerifyReport m_state;     // quick check of the install folder
    install::InstallFormat m_format = install::InstallFormat::Current;  // its files' format (UPGRADE in place of PLAY)
    std::vector<install::RepairSource> m_repairSources;  // upgraded install: the sources it was made from
    uint64_t m_diskBytes = 0;  // what the install takes on disk (packed: the packages, not the files' plain sizes)
    std::string m_lastVerify;          // result line of the last full verify
    bool m_lastVerifyOk = false;
    fs::path m_runtime;
    launcher::ChildProcess m_child;
    bool m_playing = false;
    // Ten Hammers: its install and runtime, the source field of its page
    install::VerifyReport m_thState;
    install::InstallState m_thInstall;
    uint64_t m_thBytes = 0;
    bool m_upgradeTh = false;  // whose upgrade page it is
    void openUpgrade(bool th);
    const install::InstallState& upgradeInstall() const { return m_upgradeTh ? m_thInstall : m_install; }
    fs::path upgradeDir() const { return m_upgradeTh ? launcher::thInstallDir(m_settings) : launcher::dataDir(m_settings); }
    const install::ThRelease* m_thRelease = &install::thReleases()[0];
    fs::path m_thRuntime;
    int m_thRate = -1;  // of display::rates, -1: not read yet
    char m_thPath[2048] = {};
    bool m_thLooked = false;  // for Steam's copy
    std::string m_thChecked;
    install::DiscCheck m_thCheck;
    bool m_thReinstall = false;  // REPAIR pressed: ask for the source again
    // game files section (notes/ASSETS.md): the runtime extracting / rebuilding assets
    void gameFilesSection(const fs::path& dest);
    launcher::ChildProcess m_assetTool;
    bool m_assetToolRunning = false;
    std::string m_assetToolWhat;

    Page m_page = Page::Fsw;
    Page m_previous = Page::Fsw;
    bool m_focusPrimary = true;        // put focus on the page's main button next frame
    std::string m_status;              // prompt-bar status line
    uint32_t m_statusColor = color::text2;

    Job m_job;
    std::string m_jobResult;           // after a job: what happened
    bool m_jobResultOk = false;

    // upgrade page (of either game): the source, its preview (a worker: identifying a disc hashes its executable), the result
    char m_upgradePath[2048] = {};
    std::string m_previewPath;
    std::future<std::pair<install::UpgradeSource, install::UpgradePlan>> m_previewFuture;
    install::UpgradeSource m_previewSource;
    install::UpgradePlan m_preview;
    std::vector<std::string> m_resultLines;  // what the last upgrade added (the result summary)
    std::string m_resultSizes;
    // install page
    char m_imagePath[2048] = {};
    std::string m_checkedPath;
    std::future<install::DiscCheck> m_checkFuture;
    install::DiscCheck m_check;
    std::future<std::vector<Candidate>> m_scanFuture;
    std::vector<Candidate> m_candidates;
    bool m_scanned = false;

    // file browser
    struct Browser {
        bool open = false, folders = false, hidden = false;  // hidden: those that begin with a dot too
        fs::path dir;
        std::vector<fs::directory_entry> entries;
        int target = 0;  // 0: disc image, 1: install folder, 2: runtime, 5: upgrade source, 6: Ten Hammers source
    } m_browser;
    std::string m_pickError;
    bool m_confirmUninstall = false;
    // a phone (platform.h metrics): what a camera covers, and whether the window is a small one
    platform::Metrics m_metrics;
    bool m_compact = false;
    bool m_back = false;   // Back in this frame, for the dialogs
    bool m_awake = false;
    TouchScroll m_touchScroll;
    char m_installDirEdit[2048] = {};
    char m_runtimeEdit[2048] = {};

    struct Updates {
        enum class Phase { Idle, Checking, UpToDate, Available, Downloading, Ready, Failed };
        Phase phase = Phase::Idle;
        bool manual = false;       // CHECK FOR UPDATES: say what came out (the check at start is silent when it fails)
        bool openDialog = false;   // open the dialog next frame
        update::Install install;   // this copy: AppImage, Windows portable, or why it cannot update itself
        update::Release release;
        std::string error;          // why the check failed (Failed)
        std::string downloadError;  // why the last download failed (the dialog says so; still Available)
        std::future<update::Release> check;
        std::future<update::Plan> download;
        std::shared_ptr<std::atomic<uint64_t>> done = std::make_shared<std::atomic<uint64_t>>(0);
        std::shared_ptr<std::atomic<uint64_t>> total = std::make_shared<std::atomic<uint64_t>>(0);
        std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
        std::optional<update::Plan> plan;  // downloaded and checked: applied once the window closed
        bool installing = false;           // Android: its installer has the package, installState() says how it goes
        std::string installState;
        float dialogRest = 0;              // the dialog's height without the notes, as of the last frame
    } m_update;
    bool m_restartForUpdate = false;
    int m_scrollToUpdates = 0;  // (screenshot fixture settings-updates: frames left to scroll the Settings page to UPDATES)
};

GameSettings loadGame() {
    const auto* mode = glfwGetPrimaryMonitor() ? glfwGetVideoMode(glfwGetPrimaryMonitor()) : nullptr;
    return launcher::loadGameSettings(launcher::gameIniPath(), mode ? mode->height : 0);
}

// Check on launch or when the user changes installs or enables the setting.
// Never retry from pollJob after a cancellation or a failed write.
void App::prepareIfNeeded() {
    if (screenshotMode() || m_playing || m_job.busy() || !m_game.prepared || m_assetToolRunning) return;
    const auto dest = launcher::dataDir(m_settings), th = launcher::thInstallDir(m_settings);
    if (m_state.kind == install::VerifyReport::Kind::Ok && !install::preparedCurrent(dest)) m_job.startPrepare(dest);
    else if (m_thState.kind == install::VerifyReport::Kind::Ok && !install::preparedCurrent(th))
        m_job.startPrepare(th, true);
}

void App::refreshInstallState() {
    const fs::path dir = launcher::dataDir(m_settings);
    m_state = install::quickCheckAll(dir);  // with the PS2 levels an upgraded install took from another release
    m_repairSources = install::hasUpgradeRecord(dir) ? install::repairSources(dir) : std::vector<install::RepairSource>{};
    m_format = install::installFormat(dir);
    m_install = install::installState(dir);
    m_languages = install::playableLanguages(dir);
    m_legacy = install::legacyInstalls(launcher::installDir(m_settings));
    m_diskBytes = install::installBytes(dir);
    m_runtime = launcher::findRuntime(m_settings);
    m_thRelease = &install::installedThRelease(launcher::thInstallDir(m_settings));
    m_thState = install::holdsTh(launcher::thInstallDir(m_settings)) ? install::quickCheckAll(launcher::thInstallDir(m_settings))
                                                                     : install::quickCheck(launcher::thInstallDir(m_settings), m_thRelease->manifest);
    m_thInstall = install::installState(launcher::thInstallDir(m_settings));
    m_thBytes = m_thInstall.primary ? install::installBytes(launcher::thInstallDir(m_settings)) : 0;
    m_thRuntime = launcher::findThRuntime(m_settings);
}

void App::goTo(Page page) {
    if (page == m_page) return;
    if ((page == Page::TenHammers || m_page == Page::TenHammers) && !m_job.busy()) m_jobResult.clear();  // the other game's
    m_previous = m_page;
    m_page = page;
    m_focusPrimary = true;
    if ((page == Page::Install || page == Page::Upgrade) && platform::folders && !m_scanned && !screenshotMode()) {
        m_scanned = true;
        m_scanFuture = std::async(std::launch::async, scanForImages, page == Page::Upgrade && m_upgradeTh);
    }
}

void App::openUpgrade(bool th) {
    if (th != m_upgradeTh) m_upgradePath[0] = 0, m_resultLines.clear(), m_candidates.clear(), m_scanned = false;
    m_upgradeTh = th;
    m_jobResult.clear();
    goTo(Page::Upgrade);
}

void App::startInstall() {
    const fs::path image = m_imagePath;
    if (m_check.kind != install::DiscCheck::Kind::Supported) return;
    m_lastVerify.clear();
    if (platform::folders || iso::isDocument(image)) m_settings.lastImage = image;  // (not the copy of a stream)
    launcher::saveLauncherSettings(m_settings);
    m_jobResult.clear();
    m_focusPrimary = true;  // onto Cancel
    install::InstallOptions options;
    options.prepareGraphics = m_game.prepared;
    options.keepPlain = m_settings.keepPlainFiles;
    m_job.startInstall(image, launcher::dataDir(m_settings), options);
}

// REPAIR on the game page: an upgraded install whose sources are all still where they were is repaired from them at
// once; otherwise the Install page asks for a source.
void App::startRepair() {
    bool known = !m_repairSources.empty();
    for (const auto& s : m_repairSources) known = known && !s.path.empty() && install::sourceExists(s.path);
    if (!known) return goTo(Page::Install);
    m_lastVerify.clear();
    m_jobResult.clear();
    m_focusPrimary = true;  // onto Cancel
    install::InstallOptions options;
    options.prepareGraphics = m_game.prepared;
    options.keepPlain = m_settings.keepPlainFiles;
    m_job.startInstall({}, launcher::dataDir(m_settings), options);
}

void App::startUpgrade() {
    m_jobResult.clear();
    m_focusPrimary = true;  // onto Cancel
    if (m_format == install::InstallFormat::Plain) m_job.startPack(launcher::dataDir(m_settings), m_game.prepared);
    else goTo(Page::Install);  // older packages: a repair from the original source
}

void App::startUpgradeWith() {
    if (!m_preview.worthwhile()) return;
    m_jobResult.clear();
    m_resultLines.clear();
    m_focusPrimary = true;  // onto Cancel
    install::InstallOptions options;
    options.prepareGraphics = m_game.prepared;
    options.keepPlain = m_settings.keepPlainFiles;
    m_job.startUpgradeWith(pathFromUtf8(m_upgradePath), upgradeDir(), options);
}

void App::pollJob() {
    if (!m_job.finished()) return;
    const Job::Kind kind = m_job.kind();
    install::Result r;
    install::VerifyReport v;
    std::string packNote;
    m_job.collect(&r, &v, &packNote);
    if (!platform::folders && r.status == install::Status::Ok && (kind == Job::Kind::Install || kind == Job::Kind::Upgrade)) {
        platform::dropCopy();
        for (char* path : { m_imagePath, m_upgradePath, m_thPath })
            if (!iso::isDocument(path)) *path = 0;
        if (m_page == Page::Install || m_page == Page::Upgrade) goTo(m_page == Page::Upgrade && m_upgradeTh ? Page::TenHammers : Page::Fsw);  // (PLAY, and what the task did)
    }
    if (kind == Job::Kind::Vita) {
        m_jobResultOk = r.status == install::Status::Ok;
        m_vitaResult = m_jobResult = r.message;
    } else if (kind == Job::Kind::Upgrade) {
        m_jobResultOk = r.status == install::Status::Ok;
        m_jobResult = r.message;
        if (m_jobResultOk) {
            m_resultLines = install::describeGains(m_job.plan(), gameLanguage());
            m_resultSizes = formatBytes(m_job.bytesBefore()) + "  ->  " + formatBytes(m_job.bytesAfter());
            m_previewPath.clear();  // the preview again: now there is nothing to gain
        }
    } else if (kind == Job::Kind::Pack) {
        m_jobResultOk = r.status == install::Status::Ok;
        m_jobResult = r.message;
    } else if (kind == Job::Kind::Install) {
        m_jobResultOk = r.status == install::Status::Ok;
        m_jobResult = r.message;
        if (m_jobResultOk && !m_job.repairing()) {  // a repair's message names what it repaired (and the pack step)
            m_jobResult = r.filesWritten ? "Install complete: " + std::to_string(r.filesWritten) + " files written, " +
                                               std::to_string(r.filesKept) + " already in place."
                                         : "Every file was already in place and correct.";
            if (!packNote.empty()) m_jobResult += " " + packNote;
        }
    } else {
        m_jobResultOk = v.kind == install::VerifyReport::Kind::Ok;
        m_jobResult = install::describe(v);
        if (!m_job.th()) m_lastVerifyOk = m_jobResultOk, m_lastVerify = m_jobResult;
    }
    m_status = m_jobResult;
    m_statusColor = m_jobResultOk ? color::success : color::warning;
    refreshInstallState();
    if (m_page != Page::Settings && m_page != Page::About) m_focusPrimary = true;  // Cancel, which had the focus, is gone
}

void App::saved(bool ok, const char* text) {
    if (!ok) m_status = "Cannot save the settings. This change won't be kept.", m_statusColor = color::danger;
    else if (*text) m_status = text, m_statusColor = color::text2;
}

void App::pollPlay() {
    if (m_playing && !m_child.running()) {
        m_playing = false;
        m_status = "Game closed (exit code " + std::to_string(m_child.exitCode()) + ").";
        m_game = loadGame();  // the game's own menus save fsw.ini too (language, video, audio)
        m_statusColor = color::text2;
    }
}

std::vector<Hint> App::hints() const {
    std::vector<Hint> h;
    h.push_back({ Button::LB, GLFW_KEY_PAGE_UP, "" });
    h.push_back({ Button::RB, GLFW_KEY_PAGE_DOWN, tr("Switch") });
    h.push_back({ Button::South, GLFW_KEY_ENTER, tr("Select") });
    const bool installRunning = m_page == Page::Install && m_job.busy() && m_job.kind() == Job::Kind::Install;
    if (m_page != Page::Fsw && !installRunning) h.push_back({ Button::East, GLFW_KEY_ESCAPE, tr("Back") });
    return h;
}

// ---------------------------------------------------------------- frame layout
void App::drawBackground(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilledMultiColor(a, b, u32(color::bgTop), u32(color::bgTop), u32(color::bg), u32(color::bg));
    drawGrid(dl, a, b, px(32), 0.035f);
}

void App::drawTopBar(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float right = ImGui::GetIO().DisplaySize.x;
    dl->AddRectFilled({ 0, 0 }, { right, b.y }, u32(color::rail, 0.92f));
    dl->AddLine({ 0, b.y }, { right, b.y }, u32(color::border));
    dl->AddLine({ 0, b.y }, { a.x + px(280), b.y }, u32(color::accent), px(2));
    const float cy = (a.y + b.y) * 0.5f;
    // emblem: a small chevron in a box
    const ImVec2 e{ a.x + px(24), cy - px(12) };
    dl->AddRect(e, { e.x + px(24), e.y + px(24) }, u32(color::accent), 0, 0, px(2));
    dl->AddTriangleFilled({ e.x + px(6), e.y + px(15) }, { e.x + px(12), e.y + px(8) }, { e.x + px(18), e.y + px(15) }, u32(color::accent));
    ImFont* f = fonts().heading;
    const float fs = f->FontSize * f->Scale;
    dl->AddText(f, fs, { e.x + px(38), cy - fs * 0.5f }, u32(color::text), "FSW");
    const float fswW = f->CalcTextSizeA(fs, FLT_MAX, 0, "FSW").x;
    dl->AddText(f, fs, { e.x + px(38) + fswW + px(10), cy - fs * 0.5f }, u32(color::text2), "LAUNCHER");
    // right: readouts
    ImFont* m = fonts().monoSmall;
    const float ms = m->FontSize * m->Scale;
    char clock[64];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    std::strftime(clock, sizeof clock, m_compact ? "%H:%M" : "%Y-%m-%d  %H:%M", &tm);
    const Input& in = Input::instance();
    std::string device = in.lastDevice() == Device::Pad ? "PAD" : in.lastDevice() == Device::Keyboard ? "KEYBOARD"
                         : platform::touch() ? "TOUCH" : "MOUSE";
    if (in.lastDevice() == Device::Pad) {
        device = std::string(familyLabel(in.family())) + " " + tr("PAD");
    }
    else device = tr(device);
    const std::string ops = m_job.busy() ? (m_job.progress().preparing ? "PREPARING" : m_job.kind() == Job::Kind::Install ? "INSTALLING" : m_job.kind() == Job::Kind::Vita ? "PREPARING" : m_job.kind() == Job::Kind::Pack ? "PACKING" : m_job.kind() == Job::Kind::Upgrade ? "UPGRADING" : "VERIFYING")
                                         : m_playing ? "IN GAME" : "STANDBY";
    const std::string opsText = tr(ops.c_str());
    const std::string line = std::string(tr("OPS")) + ": " + opsText + "   //   " + tr("INPUT") + ": " + device + "   //   " + clock;
    const float w = m->CalcTextSizeA(ms, FLT_MAX, 0, line.c_str()).x;
    dl->AddText(m, ms, { b.x - px(24) - w, cy - ms * 0.5f }, u32(color::text2), line.c_str());
    dl->AddCircleFilled({ b.x - px(24) - w - px(12), cy }, px(4), u32(m_job.busy() ? color::warning : color::success));
}

void App::drawRail(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({ 0, a.y }, b, u32(color::rail, 0.88f));
    dl->AddLine({ b.x, a.y }, { b.x, b.y }, u32(color::border));
    if (!m_compact) {
        ImGui::SetCursorScreenPos({ a.x + px(20), a.y + px(18) });
        ImGui::PushFont(fonts().monoSmall);
        ImGui::PushStyleColor(ImGuiCol_Text, vec(color::muted));
        ImGui::TextUnformatted(tr("// THEATER OF OPERATIONS"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    const float tileW = (b.x - a.x) - px(40), tileH = std::round(tileW * 0.5f);
    auto tile = [&](const char* id, const Texture& logo, bool selected, const char* tag, uint32_t tagColor) {
        ImGui::SetCursorScreenPos({ a.x + px(20), ImGui::GetCursorScreenPos().y + px(6) });
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton(id, { tileW, tileH });
        const bool hot = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && Input::instance().lastDevice() != Device::Mouse);
        const ImVec2 q{ p.x + tileW, p.y + tileH };
        dl->AddRectFilled(p, q, u32(selected ? color::raised : color::surface));
        drawGrid(dl, p, q, px(16), 0.03f);
        drawLogo(dl, logo, { p.x + px(14), p.y + px(12) }, { q.x - px(14), q.y - px(30) }, selected || hot ? 1.0f : 0.75f);
        dl->AddRect(p, q, u32(selected ? color::borderStrong : color::border));
        if (selected) dl->AddRectFilled({ p.x, p.y }, { p.x + px(3), q.y }, u32(color::accent));
        if (selected || hot) drawBrackets(dl, { p.x - px(4), p.y - px(4) }, { q.x + px(4), q.y + px(4) }, px(10), u32(hot ? color::focus : color::accent), px(2));
        drawTag(dl, { p.x + px(10), q.y - px(26) }, tag, tagColor);
        return pressed;
    };
    // What is with a game: its installation, or what is being done with it
    const auto state = [&](bool th, install::VerifyReport::Kind kind) -> std::pair<std::string, uint32_t> {
        if (m_job.busy() && m_job.th() == th && (m_job.kind() == Job::Kind::Install || m_job.kind() == Job::Kind::Pack)) {
            const install::Progress p = m_job.progress();
            char t[48];
            std::snprintf(t, sizeof t, "%s %.0f%%", tr(p.preparing ? "PREPARING" : p.packing || m_job.kind() == Job::Kind::Pack ? "PACKING" : "INSTALLING"),
                          p.bytesTotal ? 100.0 * double(p.bytesDone) / double(p.bytesTotal) : 0.0);
            return { t, color::warning };
        }
        if (kind == install::VerifyReport::Kind::Ok) return { tr("READY"), color::success };
        if (kind == install::VerifyReport::Kind::Damaged) return { tr("NEEDS REPAIR"), color::danger };
        if (kind == install::VerifyReport::Kind::Incomplete) return { tr("INCOMPLETE"), color::danger };
        return { tr("NOT INSTALLED"), color::warning };
    };
    const auto [fswTag, fswColor] = state(false, m_state.kind);
    const auto [thTag, thColor] = state(true, m_thState.kind);
    ImGui::SetCursorScreenPos({ a.x, a.y + px(m_compact ? 8 : 40) });
    if (tile("##tile_fsw", m_logoFsw, m_page == Page::Fsw || m_page == Page::Install || (m_page == Page::Upgrade && !m_upgradeTh), fswTag.c_str(), fswColor)) goTo(Page::Fsw);
    ImGui::SetCursorScreenPos({ a.x, ImGui::GetCursorScreenPos().y + px(8) });
    if (tile("##tile_th", m_logoTh, m_page == Page::TenHammers || (m_page == Page::Upgrade && m_upgradeTh), thTag.c_str(), thColor)) goTo(Page::TenHammers);

    // nav entries
    ImGui::SetCursorScreenPos({ a.x, ImGui::GetCursorScreenPos().y + px(18) });
    dl->AddLine({ a.x + px(20), ImGui::GetCursorScreenPos().y }, { b.x - px(20), ImGui::GetCursorScreenPos().y }, u32(color::border));
    ImGui::SetCursorScreenPos({ a.x, ImGui::GetCursorScreenPos().y + px(10) });
    auto navItem = [&](const char* label, const char* code, Page page) {
        const ImVec2 p{ a.x + px(12), ImGui::GetCursorScreenPos().y };
        ImGui::SetCursorScreenPos(p);
        const float w = (b.x - a.x) - px(24), h = std::max(px(42), theme().touch);
        const bool pressed = ImGui::InvisibleButton(label, { w, h });
        const bool hot = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && Input::instance().lastDevice() != Device::Mouse);
        const bool selected = m_page == page;
        if (selected || hot) dl->AddRectFilled(p, { p.x + w, p.y + h }, u32(selected ? color::raised : color::surface));
        if (selected) dl->AddRectFilled(p, { p.x + px(3), p.y + h }, u32(color::accent));
        if (hot) drawBrackets(dl, p, { p.x + w, p.y + h }, px(7), u32(color::focus), px(2));
        ImFont* m = fonts().monoSmall;
        const float ms = m->FontSize * m->Scale;
        dl->AddText(m, ms, { p.x + px(14), p.y + (h - ms) * 0.5f }, u32(color::accent), code);
        ImFont* f = fonts().button;
        const float fs = f->FontSize * f->Scale;
        dl->AddText(f, fs, { p.x + px(46), p.y + (h - fs) * 0.5f }, u32(selected ? color::text : color::text2), tr(label));
        if (pressed) goTo(page);
        ImGui::SetCursorScreenPos({ a.x, p.y + h + px(4) });
    };
    if (platform::vita) navItem("PLAYSTATION VITA", "03", Page::Vita);
    navItem("SETTINGS", platform::vita ? "04" : "02", Page::Settings);
    navItem("ABOUT", platform::vita ? "05" : "03", Page::About);

    ImFont* m = fonts().monoSmall;
    const float ms = m->FontSize * m->Scale;
    std::string v = std::string(tr("BUILD")) + " " + VersionLabel();
    while (m->CalcTextSizeA(ms, 1e9f, 0.0f, v.c_str()).x > b.x - a.x - px(28) && v.size() > 8) v.pop_back();  // the commit's first letters do
    if (!platform::phone || ImGui::GetCursorScreenPos().y < b.y - px(20) - ms) dl->AddText(m, ms, { a.x + px(20), b.y - px(16) - ms }, u32(color::muted), v.c_str());
}

void App::drawPromptBar(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    dl->AddRectFilled({ 0, a.y }, display, u32(color::rail, 0.95f));
    dl->AddLine({ 0, a.y }, { display.x, a.y }, u32(color::border));
    const float cy = (a.y + b.y) * 0.5f;
    const float used = drawHints(dl, b.x - px(24), cy, hints());
    if (!m_status.empty()) {
        ImFont* m = fonts().monoSmall;
        const float ms = m->FontSize * m->Scale;
        const std::string line = std::string("> ") + tr(m_status.c_str());
        dl->PushClipRect(a, { b.x - used - px(40), b.y }, true);
        dl->AddText(m, ms, { a.x + px(24), cy - ms * 0.5f }, u32(m_statusColor), line.c_str());
        dl->PopClipRect();
    }
}

// ---------------------------------------------------------------- pages
void App::jobPanel(bool large) {
    const install::Progress p = m_job.progress();
    const float fraction = p.bytesTotal ? float(double(p.bytesDone) / double(p.bytesTotal)) : 0.0f;
    const double rate = m_job.rate();
    const double eta = rate > 0 ? double(p.bytesTotal - p.bytesDone) / rate : -1;
    const bool installing = m_job.kind() == Job::Kind::Install;
    static const char* phases[] = { "CHECKING EXISTING FILES", "EXTRACTING", "VERIFYING", "FINISHING" };
    static const char* packPhases[] = { "PACKING", "PACKING", "CHECKING THE PACKAGES", "FINISHING" };
    const bool packing = p.packing || m_job.kind() == Job::Kind::Pack;
    const bool steps = m_job.packAfter();  // an install / import with the pack step: "step 1 / 2 of 2"
    std::string heading = m_job.cancelling() ? "CANCELLING"
                          : p.preparing      ? tr("PREPARING")
                          : packing          ? packPhases[int(p.phase)]
                          : installing       ? phases[int(p.phase)]
                          : m_job.kind() == Job::Kind::Upgrade   ? std::string("UPGRADING: ") + phases[int(p.phase)]
                                                                 : "VERIFYING FILES";
    if (steps && !p.preparing && !m_job.cancelling()) heading = (packing ? "STEP 2 OF 2: " : "STEP 1 OF 2: ") + heading;
    const char* detail = p.preparing ? tr("Original models and textures per level")
                         : packing ? "Shared library + one package per level; the plain files go only after every file reads back right"
                         : installing ? "Reading the source, checking each file's SHA-256 against the manifest"
                         : m_job.kind() == Job::Kind::Upgrade   ? "Copying the other version's files and the levels this install keeps, checking each file's SHA-256"
                                                                : "Checking each file's SHA-256 against the manifest";
    if (large && !m_compact) {
        char percent[16];
        std::snprintf(percent, sizeof percent, "%5.1f%%", double(fraction) * 100.0);
        ImGui::PushFont(fonts().monoLarge);
        ImGui::PushStyleColor(ImGuiCol_Text, vec(color::accent));
        ImGui::TextUnformatted(percent);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::Dummy({ 1, px(6) });
        ImGui::PushFont(fonts().heading);
        ImGui::TextUnformatted(heading.c_str());
        ImGui::PopFont();
        ImGui::PushFont(fonts().monoSmall);
        ImGui::PushStyleColor(ImGuiCol_Text, vec(color::muted));
        ImGui::TextUnformatted(detail);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::EndGroup();
        ImGui::Dummy({ 1, px(8) });
    } else {
        ImGui::PushFont(fonts().bodyBold);
        ImGui::TextUnformatted(heading.c_str());
        ImGui::PopFont();
    }
    progressBar(fraction, { ImGui::GetContentRegionAvail().x - px(8), large ? px(30) : px(18) });
    char files[64];
    std::snprintf(files, sizeof files, "%zu / %zu", std::min(p.fileIndex + 1, std::max<size_t>(p.fileCount, 1)), p.fileCount);
    const float lw = px(130);
    readout("FILE", p.file.empty() ? std::string("-") : p.file, color::text, lw);
    readout("FILES", files, color::text, lw);
    if (p.preparing) {
        readout("ELAPSED", formatDuration(m_job.elapsed()), color::text, lw);
    } else if (m_job.kind() == Job::Kind::Vita) {
        readout("PHASE", p.phase == install::Progress::Phase::Finishing ? "Converting and indexing" : "Copying and verifying", color::text, lw);
        readout("ELAPSED", formatDuration(m_job.elapsed()), color::text, lw);
    } else {
        readout("DATA", formatBytes(p.bytesDone) + " / " + formatBytes(p.bytesTotal), color::text, lw);
        readout("RATE", rate > 0 ? formatBytes(uint64_t(rate)) + "/s" : std::string("measuring"), color::text, lw);
        readout("ELAPSED / ETA", formatDuration(m_job.elapsed()) + " / " + formatDuration(eta), color::text, lw);
    }
    ImGui::Dummy({ 1, px(10) });
    const bool cancelling = m_job.cancelling();
    if (hudButton(cancelling ? "CANCELLING..." : "CANCEL", { px(180), 0 }, Style::Danger, !cancelling)) m_job.cancel();
    if (m_focusPrimary) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;
}

static std::string levelSummary(const install::InstallState& state) {
    int levels = 0;
    std::string imported;
    for (int i = 0; i < install::kLevelCount; ++i) {
        const auto* from = state.levelSource[size_t(i)];
        levels += from != nullptr;
        if (from && from != state.primary) imported += (imported.empty() ? "" : ", ") + std::string(install::kLevels[i].title);
    }
    return std::to_string(levels) + " " + tr("of") + " " + std::to_string(install::kLevelCount) +
                          (imported.empty() ? std::string() : "  (" + imported + " " + tr("from") + " " + state.imported->name + ")");
}

void App::pageFsw() {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // hero: the logo in a bracketed frame
    // (a small window has none: the rail shows the logo)
    if (!m_compact) {
        const float heroH = std::clamp(ImGui::GetContentRegionAvail().y - px(480), px(130), px(250));
        const ImVec2 ha = origin, hb{ origin.x + width, origin.y + heroH };
        dl->AddRectFilled(ha, hb, u32(color::surface, 0.55f));
        drawGrid(dl, ha, hb, px(24), 0.04f);
        drawBrackets(dl, ha, hb, px(18), u32(color::accent), px(2));
        // crosshair ticks at the frame's middle
        dl->AddLine({ (ha.x + hb.x) * 0.5f, ha.y }, { (ha.x + hb.x) * 0.5f, ha.y + px(10) }, u32(color::accent));
        dl->AddLine({ (ha.x + hb.x) * 0.5f, hb.y }, { (ha.x + hb.x) * 0.5f, hb.y - px(10) }, u32(color::accent));
        drawLogo(dl, m_logoFsw, { ha.x + px(30), ha.y + px(22) }, { hb.x - px(30), hb.y - px(40) });
        std::string release = m_install.primary ? std::string(m_install.primary->name) : std::string(tr("NOT INSTALLED"));
        for (char& c : release) c = char(std::toupper(static_cast<unsigned char>(c)));
        if (!m_install.upgradedWith.empty()) release += std::string("  //  ") + tr("UPGRADED");
        drawTag(dl, { ha.x + px(14), hb.y - px(30) }, (release + "  //  " + tr("NATIVE PORT")).c_str(), color::text2);
        ImGui::Dummy({ width, heroH + px(18) });
    }

    const bool busy = m_job.busy();
    const bool installed = m_state.kind == install::VerifyReport::Kind::Ok;
    const bool repairable = m_state.kind == install::VerifyReport::Kind::Damaged || m_state.kind == install::VerifyReport::Kind::Incomplete;
    const fs::path dir = launcher::dataDir(m_settings);

    const auto statusColumn = [&](const char* index) {
        sectionHeading(index, "STATUS");
        const auto& manifest = install::installedManifest(dir);
        std::string state = "NOT INSTALLED";
        uint32_t stateColor = color::warning;
        if (installed) state = "INSTALLED", stateColor = color::success;
        else if (m_state.kind == install::VerifyReport::Kind::Damaged) state = tr("DAMAGED (") + std::to_string(m_state.bad.size()) + " " + tr("FILES") + ")", stateColor = color::danger;
        else if (m_state.kind == install::VerifyReport::Kind::Incomplete) state = "INCOMPLETE (INTERRUPTED)", stateColor = color::danger;
        readout("STATUS", state, stateColor);
        if (platform::folders) readout("LOCATION", pathToUtf8(dir), color::text);
        // the size on disk (a packed install's packages are smaller than the sum of its files' plain sizes)
        if (m_diskBytes) readout("DATA", formatBytes(m_diskBytes) + " " + tr("ON DISK") + "  /  " + std::to_string(manifest.files.size()) + " " + tr("FILES"), color::text);
        // the one install (upgrade.h): its release, what it was upgraded with, where the levels it lacks come from
        if (m_install.primary) {
            std::string version = m_install.primary->name;
            if (m_install.base && m_install.base != m_install.primary) version += std::string("  (") + tr("installed from") + " " + m_install.base->name + ")";
            readout("VERSION", version, color::text);
            std::string with;
            for (const auto* r : m_install.upgradedWith) with += (with.empty() ? "" : ", ") + std::string(r->name);
            if (!with.empty()) readout("UPGRADED WITH", with, color::text);
            readout("LEVELS", levelSummary(m_install));
        }
        if (m_playing) readout("RUNTIME", "RUNNING", color::success);
        else if (platform::tools) readout("RUNTIME", m_runtime.empty() ? std::string("NOT BUILT YET") : pathToUtf8(m_runtime), m_runtime.empty() ? color::warning : color::text);
        if (!m_lastVerify.empty()) readout("LAST VERIFY", m_lastVerify, m_lastVerifyOk ? color::success : color::danger);
    };

    const auto ordersColumn = [&](const char* index) {
        sectionHeading(index, "ORDERS");
        const float bw = std::min(ImGui::GetContentRegionAvail().x - px(8), px(420));
        if (busy) {
            jobPanel(false);
        } else {
            bool primaryPlaced = false;
            auto focusPrimary = [&] {
                if (m_focusPrimary && !primaryPlaced) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;
                primaryPlaced = true;
            };
            // An install in an older format (plain files, or packages of an older version) upgrades before it plays
            // (owner, 2026-12-15): plain files are packed (pack(): the plain files go only after the packages read back
            // right), older packages are rebuilt by a repair from the original source. "Keep plain files" opts out.
            // A phone's installs up to 0.1.3 are plain and its storage is small: there PLAY stays, and UPGRADE is offered.
            const bool plain = installed && !m_playing && m_format == install::InstallFormat::Plain && !m_settings.keepPlainFiles;
            const bool upgrade = (installed && !m_playing && m_format == install::InstallFormat::Old) || (plain && !platform::phone);
            const auto upgradeButton = [&](Style style) {
                if (hudButton("UPGRADE", { bw, px(56) }, style)) startUpgrade();
                focusPrimary();
                wrappedText(fonts().caption, color::muted,
                            m_format == install::InstallFormat::Plain
                                ? "This install has plain files. Upgrade converts it to the native packages (shared library + one package "
                                  "per level: less disk, faster loads); the plain files are removed only after every file reads back right."
                                : "This install's packages are an older format. Upgrade repairs it from your original source into the current format.");
            };
            if (upgrade) {
                upgradeButton(Style::Cta);
            } else if (installed) {
                const bool canPlay = !m_runtime.empty() && !m_playing;
                if (hudButton(m_playing ? "IN GAME" : "PLAY", { bw, px(56) }, Style::Cta, canPlay)) {
                    std::string error;
                    if (m_child.start(m_runtime, launcher::runtimeArguments(dir, launcher::gameIniPath(), &m_settings), &error)) {
                        m_playing = true;
                        m_status = "Game started.";
                        m_statusColor = color::success;
                    } else {
                        m_status = error;
                        m_statusColor = color::danger;
                    }
                }
                if (canPlay) focusPrimary();
                if (m_runtime.empty()) wrappedText(fonts().caption, color::muted, "The game runtime (fsw) is not built yet: Play starts it once it is next to the launcher.");
                if (plain) upgradeButton(Style::Normal);
            } else {
                if (hudButton(repairable ? "REPAIR" : "INSTALL", { bw, px(56) }, Style::Cta)) repairable ? startRepair() : goTo(Page::Install);
                focusPrimary();
                if (!repairable) wrappedText(fonts().caption, color::muted, platform::folders ? "Choose an Xbox or PS2 ISO, a GOG offline installer or a PC game folder."
                                                                                              : "Choose an Xbox or PS2 disc image (ISO) or the GOG offline installer.");
                else wrappedText(fonts().caption, color::muted, "Re-extracts only the missing or damaged files from your original source.");
            }
            ImGui::Dummy({ 1, px(2) });
            const bool anyFiles = m_state.kind != install::VerifyReport::Kind::NotInstalled;
            const float half = std::floor((bw - px(12)) * 0.5f);
            if (hudButton("VERIFY", { half, 0 }, Style::Normal, anyFiles)) {
                m_jobResult.clear();
                m_focusPrimary = true;
                m_job.startVerify(dir, install::installedManifest(dir));
            }
            if (!primaryPlaced && anyFiles) focusPrimary();
            ImGui::SameLine(0, px(12));
            if (platform::folders && hudButton("OPEN FOLDER", { half, 0 }, Style::Normal, fs::exists(dir))) {
                if (!launcher::openFolder(dir)) m_status = "Cannot open the folder.", m_statusColor = color::danger;
            }
            if (hudButton("REPAIR", { half, 0 }, Style::Normal, installed)) startRepair();
            if (platform::folders) ImGui::SameLine(0, px(12));
            if (hudButton("UNINSTALL", { platform::folders ? half : bw, 0 }, Style::Danger, anyFiles)) m_confirmUninstall = true;
            // another release the player owns: better levels, textures, models, sound, and what this install lacks
            if (hudButton("UPGRADE WITH...", { bw, 0 }, Style::Normal, installed && !m_playing)) openUpgrade(false);
            if (!m_legacy.empty()) {
                uint64_t bytes = 0;
                for (const auto& l : m_legacy) bytes += install::folderBytes(l);
                wrappedText(fonts().caption, color::muted,
                            tr("Separate installs from an older launcher:") + std::string(" ") + std::to_string(m_legacy.size()) + " (" +
                                formatBytes(bytes) + "). " + tr("UPGRADE WITH... can use them; then they can go."));
                if (hudButton("REMOVE OLD INSTALLS", { bw, 0 }, Style::Danger, installed)) {
                    std::string error;
                    for (const auto& l : m_legacy)
                        if (!install::uninstall(l, &error, install::installedManifest(l))) m_status = error, m_statusColor = color::danger;
                    refreshInstallState();
                }
            }
            if (!m_jobResult.empty()) {
                ImGui::Dummy({ 1, px(4) });
                wrappedText(fonts().mono, m_jobResultOk ? color::success : color::danger, "> " + m_jobResult);
            }
        }
    };

    if (m_compact && width < px(620)) {  // one column: what the player does first
        ordersColumn("01");
        ImGui::Dummy({ 1, px(8) });
        statusColumn("02");
    } else {  // two columns: status readouts | actions
        const float colW = std::max(px(m_compact ? 300 : 360), width * 0.56f);
        ImGui::BeginGroup();
        ImGui::PushID("status");
        ImGui::BeginChild("##status", { colW, 0 }, false, ImGuiWindowFlags_NavFlattened);
        statusColumn("01");
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::EndGroup();
        ImGui::SameLine(0, px(32));
        ImGui::BeginChild("##actions", { 0, 0 }, false, ImGuiWindowFlags_NavFlattened);
        ordersColumn("02");
        ImGui::EndChild();
    }
    uninstallPopup();
}

// UPGRADE WITH... (upgrade.h, owner 2026-12-15): the one install upgraded with another release the player owns. The
// player picks the source; the preview lists what it adds before anything is copied (release tables and the install's
// markers: fast), the upgrade copies, swaps and packs, and the same list is the result.
std::vector<fs::path> upgradeCandidates(const fs::path& installDir, bool th) {
    std::vector<fs::path> out;
    std::error_code ec;
    std::vector<fs::path> roots;
#ifdef _WIN32
    for (const char* env : { "ProgramFiles(x86)", "ProgramFiles" })
        if (const char* v = std::getenv(env)) roots.push_back(fs::path(v) / "Steam" / "steamapps" / "common");
#else
    if (const char* home = std::getenv("HOME"))
        for (const char* sub : { ".local/share/Steam/steamapps/common", ".steam/steam/steamapps/common",
                                 ".var/app/com.valvesoftware.Steam/data/Steam/steamapps/common" })
            roots.push_back(fs::path(home) / sub);
#endif
    for (const auto& root : roots) {
        const fs::path game = root / (th ? "Full Spectrum Warrior Ten Hammers" : "Full Spectrum Warrior");
        if (fs::is_directory(game / (th ? "chapters" : "Chapters"), ec)) out.push_back(game);
    }
    if (th) return out;
    for (const auto& legacy : install::legacyInstalls(installDir)) out.push_back(legacy);
    return out;
}

void App::pageUpgrade() {
    const std::string lang = gameLanguage();
    ImGui::PushFont(fonts().title);
    ImGui::TextUnformatted(tr("UPGRADE WITH ANOTHER VERSION"));
    ImGui::PopFont();
    wrappedText(fonts().caption, color::text2,
                m_upgradeTh ? "One install, upgraded with another release you own: textures, models, sound, movies and languages from the "
                              "best of them, and what only the other one has. No second copy of the game is kept."
                            : "One install, upgraded with another release you own: every level, texture, model and sound that is better there, "
                "and every level this install lacks (the epilogues). Gameplay data comes whole from one release per level. "
                "No second copy of the game is kept.");
    ImGui::Dummy({ 1, px(8) });
    const Page back = m_upgradeTh ? Page::TenHammers : Page::Fsw;
    const install::InstallState& now = upgradeInstall();
    const bool running = m_job.busy() && m_job.kind() == Job::Kind::Upgrade;

    sectionHeading("01", "THIS INSTALL");
    if (!now.primary) {
        readout("STATUS", "Install the game first (or repair it).", color::warning, px(150));
        if (hudButton("BACK", { px(160), px(48) }, Style::Normal)) goTo(back);
        return;
    }
    {
        std::string with;
        for (const auto* r : now.upgradedWith) with += (with.empty() ? "" : ", ") + std::string(r->name);
        std::string version = now.primary->name;
        if (now.base && now.base != now.primary) version += std::string("  (") + tr("installed from") + " " + now.base->name + ")";
        readout("VERSION", version, color::text, px(150));
        if (!with.empty()) readout("UPGRADED WITH", with, color::text, px(150));
        std::string levels;
        int n = 0;
        for (int i = 0; i < install::kLevelCount; ++i) n += now.levelSource[size_t(i)] != nullptr;
        for (int i = 0; i < install::kLevelCount; ++i)
            if (!now.levelSource[size_t(i)]) levels += (levels.empty() ? "" : ", ") + std::string(install::kLevels[i].title);
        if (!m_upgradeTh) readout("LEVELS", std::to_string(n) + " " + tr("of") + " " + std::to_string(install::kLevelCount) +
                              (levels.empty() ? std::string() : std::string("  (") + tr("missing:") + " " + levels + ")"),
                color::text, px(150));
        readout("SIZE", formatBytes(m_upgradeTh ? m_thBytes : m_diskBytes), color::text, px(150));
    }
    ImGui::Dummy({ 1, px(8) });

    if (running) {
        sectionHeading("02", "UPGRADING");
        jobPanel(true);
        return;
    }
    if (!m_resultLines.empty()) {
        sectionHeading("02", install::resultHeading(lang).c_str());
        for (const auto& line : m_resultLines) wrappedText(fonts().body, color::success, "+  " + line);
        readout("SIZE", m_resultSizes, color::text, px(150));
        if (!m_jobResult.empty()) wrappedText(fonts().monoSmall, color::muted, "> " + m_jobResult);
        ImGui::Dummy({ 1, px(8) });
        if (hudButton("DONE", { px(200), px(52) }, Style::Cta)) m_resultLines.clear(), goTo(back);
        if (m_focusPrimary) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;
        return;
    }

    sectionHeading("02", "SOURCE");
    if (m_scanFuture.valid() && m_scanFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) m_candidates = m_scanFuture.get();
    if (!platform::folders) {
        pickedFile(m_upgradePath);
    } else {
        const float browseW = px(150);
        ImGui::PushFont(fonts().mono);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browseW - px(12));
        ImGui::InputTextWithHint("##upgrade", tr("Disc image, GOG .exe, PC game folder or another install folder"), m_upgradePath, sizeof m_upgradePath);
        ImGui::PopFont();
        ImGui::SameLine(0, px(12));
        if (hudButton("BROWSE##upgrade", { browseW, ImGui::GetFrameHeight() }, Style::Normal)) {
            m_browser.open = true;
            m_browser.folders = false;
            m_browser.target = 5;
            const fs::path current = pathFromUtf8(m_upgradePath);
            std::error_code ec;
            m_browser.dir = fs::is_directory(current.parent_path(), ec) ? current.parent_path() : fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".");
            m_browser.entries.clear();
        }
    }
    // the preview, on a worker whenever the path changes
    if (m_previewFuture.valid() && m_previewFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto [src, plan] = m_previewFuture.get();
        if (m_previewPath == m_upgradePath) m_previewSource = src, m_preview = plan;
    }
    if (m_previewPath != m_upgradePath && !m_previewFuture.valid()) {
        m_previewPath = m_upgradePath;
        m_previewSource = {};
        m_preview = {};
        if (m_upgradePath[0]) {
            const fs::path source = pathFromUtf8(m_upgradePath);
            const install::InstallState state = now;
            m_previewFuture = std::async(std::launch::async, [source, state, th = m_upgradeTh] {
                auto src = install::identifyUpgradeSource(source, th);
                install::UpgradePlan plan;
                if (src.release) plan = install::planUpgrade(state, *src.release);
                return std::pair{ src, plan };
            });
        }
    }
    const bool checking = m_previewFuture.valid() || m_previewPath != m_upgradePath;
    if (!m_upgradePath[0]) readout("CHECK", "Choose the other version.", color::muted, px(150));
    else if (checking) readout("CHECK", "Checking...", color::text2, px(150));
    else if (!m_previewSource.release) readout("CHECK", m_previewSource.error, color::danger, px(150));
    else readout("CHECK", std::string(m_previewSource.release->name) + (m_previewSource.installFolder ? std::string(" (") + tr("install folder") + ")" : "") + " " + tr("recognised."),
                 color::success, px(150));
    std::vector<fs::path> found;
    for (const Candidate& c : m_candidates)
        if (c.check.kind == install::DiscCheck::Kind::Supported) found.push_back(c.path);
    for (const auto& c : upgradeCandidates(launcher::installDir(m_settings), m_upgradeTh)) found.push_back(c);
    if (!found.empty()) {
        ImGui::PushFont(fonts().monoSmall);
        ImGui::PushStyleColor(ImGuiCol_Text, vec(color::muted));
        ImGui::TextUnformatted(tr("FOUND ON THIS COMPUTER:"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::PushFont(fonts().mono);
        for (const auto& f : found)
            if (ImGui::Selectable(pathToUtf8(f).c_str(), pathToUtf8(f) == m_upgradePath))
                std::snprintf(m_upgradePath, sizeof m_upgradePath, "%s", pathToUtf8(f).c_str());
        ImGui::PopFont();
    }
    ImGui::Dummy({ 1, px(8) });

    sectionHeading("03", install::gainHeading(lang).c_str());
    const bool ready = !checking && m_previewSource.release;
    if (ready && m_preview.worthwhile()) {
        for (const auto& line : install::describeGains(m_preview, lang)) wrappedText(fonts().body, color::text, "+  " + line);
    } else if (ready) {
        const bool nothing = m_preview.blocked.starts_with("Nothing");
        wrappedText(fonts().body, color::muted, nothing ? install::nothingToGainText(lang) : m_preview.blocked);
    } else {
        wrappedText(fonts().body, color::muted, "-");
    }
    ImGui::Dummy({ 1, px(10) });
    if (hudButton("UPGRADE", { px(260), px(56) }, Style::Cta, ready && m_preview.worthwhile() && !m_job.busy() && !m_playing))
        startUpgradeWith();
    if (m_focusPrimary) ImGui::SetKeyboardFocusHere(ready && m_preview.worthwhile() ? -1 : 0), m_focusPrimary = false;
    ImGui::SameLine(0, px(16));
    if (hudButton("BACK", { px(160), px(56) }, Style::Normal)) goTo(back);
    if (!m_jobResult.empty() && !m_jobResultOk) wrappedText(fonts().mono, color::danger, "> " + m_jobResult);
    browserPopup();
}

void App::pageTenHammers() {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!m_compact) {  // (as on the first game's page)
        const float heroH = std::min(px(250), ImGui::GetContentRegionAvail().y * 0.36f);
        const ImVec2 ha = origin, hb{ origin.x + width, origin.y + heroH };
        dl->AddRectFilled(ha, hb, u32(color::surface, 0.55f));
        drawGrid(dl, ha, hb, px(24), 0.04f);
        drawBrackets(dl, ha, hb, px(18), u32(color::accent), px(2));
        drawLogo(dl, m_logoTh, { ha.x + px(30), ha.y + px(22) }, { hb.x - px(30), hb.y - px(40) });
        const std::string release = m_thState.kind == install::VerifyReport::Kind::NotInstalled ? tr("NOT INSTALLED") : m_thRelease->manifest.disc.title;
        drawTag(dl, { ha.x + px(14), hb.y - px(30) }, (release + "  //  " + tr("NATIVE PORT")).c_str(), color::text2);
        ImGui::Dummy({ width, heroH + px(18) });
    }

    const fs::path dir = launcher::thInstallDir(m_settings);
    const bool installed = m_thState.kind == install::VerifyReport::Kind::Ok;
    const bool anyFiles = m_thState.kind != install::VerifyReport::Kind::NotInstalled;
    const auto statusColumn = [&](const char* index) {
        sectionHeading(index, "STATUS");
        if (installed) readout("STATUS", "INSTALLED", color::success);
        else if (m_thState.kind == install::VerifyReport::Kind::Damaged)
            readout("STATUS", tr("DAMAGED (") + std::to_string(m_thState.bad.size()) + " " + tr("FILES") + ")", color::danger);
        else readout("STATUS", anyFiles ? "INCOMPLETE (INTERRUPTED)" : "NOT INSTALLED", anyFiles ? color::danger : color::warning);
        if (platform::folders) readout("LOCATION", pathToUtf8(dir), color::text);
        if (anyFiles) {
            const auto& manifest = m_thRelease->manifest;
            readout("INSTALL", manifest.disc.title, color::text);
            readout("DATA", formatBytes(install::totalBytes(manifest)) + "  /  " + std::to_string(manifest.files.size()) + " " + tr("FILES"), color::text);
            std::string with;
            for (const auto* r : m_thInstall.upgradedWith) with += (with.empty() ? "" : ", ") + std::string(r->name);
            if (!with.empty()) readout("UPGRADED WITH", with, color::text);
        }
        if (m_playing) readout("RUNTIME", "RUNNING", color::success);
        else if (platform::tools) readout("RUNTIME", m_thRuntime.empty() ? std::string("NOT BUILT YET") : pathToUtf8(m_thRuntime), m_thRuntime.empty() ? color::warning : color::text);
        if (installed && !m_job.busy()) {
            const auto rateText = [](int i) {
                const auto& rate = display::rates[i];
                return rate.fps ? std::to_string(rate.fps) : std::string(tr(rate.vsync ? "Display's rate" : "Unlocked"));
            };
            if (m_thRate < 0) m_thRate = launcher::loadThFrameRate();
            ImGui::AlignTextToFramePadding();
            ImGui::PushFont(fonts().bodyBold);
            ImGui::TextUnformatted(tr("Frame rate cap"));
            ImGui::PopFont();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tr("Frames shown per second. The game itself always runs at 30 steps per second: a higher rate only looks smoother."));
            ImGui::SameLine(px(230));
            ImGui::SetNextItemWidth(std::min(px(260), ImGui::GetContentRegionAvail().x));
            if (ImGui::BeginCombo("##thfps", rateText(m_thRate).c_str())) {
                for (int i = 0; i < int(std::size(display::rates)); ++i)
                    if (ImGui::Selectable(rateText(i).c_str(), i == m_thRate)) saved(launcher::saveThFrameRate(m_thRate = i));
                ImGui::EndCombo();
            }
        }
    };
    const auto ordersColumn = [&](const char* index) {
        sectionHeading(index, "ORDERS");
        const float bw = std::min(ImGui::GetContentRegionAvail().x - px(8), px(420));
        if (m_job.busy()) {
            jobPanel(false);
            return;
        }
        const float half = std::floor((bw - px(12)) * 0.5f);
        if (installed) {
            const bool canPlay = !m_thRuntime.empty() && !m_playing;
            if (hudButton(m_playing ? "IN GAME" : "PLAY", { bw, px(56) }, Style::Cta, canPlay)) {
                std::string error;
                m_playing = m_child.start(m_thRuntime, launcher::runtimeArguments(dir, launcher::thIniPath()), &error);
                m_status = m_playing ? "Game started." : error;
                m_statusColor = m_playing ? color::success : color::danger;
            }
            if (m_focusPrimary && canPlay) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;
        }
        if (!installed || m_thReinstall) {
            if (!platform::folders) {
                wrappedText(fonts().caption, color::muted, "Choose your copy of Ten Hammers: an Xbox or PS2 disc image (ISO).");
                pickedFile(m_thPath);
            } else {
                wrappedText(fonts().caption, color::muted, "Choose your copy of Ten Hammers: an Xbox or PS2 disc image, the folder of the Steam version, or the GOG installer with its .bin files.");
                ImGui::PushFont(fonts().mono);
                ImGui::SetNextItemWidth(bw);
                ImGui::InputTextWithHint("##thsource", tr("Path to the Ten Hammers image, folder or installer"), m_thPath, sizeof m_thPath);
                ImGui::PopFont();
            }
            if (platform::folders && !m_thLooked && !screenshotMode()) {  // Steam's copy, if it is there
                m_thLooked = true;
                if (const auto found = upgradeCandidates({}, true); !m_thPath[0] && !found.empty())
                    std::snprintf(m_thPath, sizeof m_thPath, "%s", pathToUtf8(found.front()).c_str());
            }
            if (m_thChecked != m_thPath) {  // (names and sizes, one file's sum for a PC folder: quick enough for the frame)
                m_thChecked = m_thPath;
                m_thCheck = m_thPath[0] ? install::checkDisc(pathFromUtf8(m_thPath), install::thManifest()) : install::DiscCheck{};
            }
            const bool supported = m_thCheck.kind == install::DiscCheck::Kind::Supported;
            if (m_thPath[0]) wrappedText(fonts().mono, supported ? color::success : color::danger, "> " + install::describe(m_thCheck));
            if (platform::folders && hudButton("BROWSE", { half, 0 }, Style::Normal)) {
                m_browser.open = true;
                m_browser.folders = false;
                m_browser.target = 6;
                std::error_code ec;
                const fs::path current = pathFromUtf8(m_thPath);
                m_browser.dir = fs::is_directory(current, ec) ? current : fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".");
                m_browser.entries.clear();
            }
            if (platform::folders) ImGui::SameLine(0, px(12));
            if (hudButton(anyFiles ? "REPAIR##th" : "INSTALL", { platform::folders ? half : bw, 0 }, Style::Cta, supported)) {
                m_jobResult.clear();
                m_thReinstall = false;
                m_focusPrimary = true;  // onto Cancel
                m_job.startInstallTh(pathFromUtf8(m_thPath), dir, m_game.prepared);
            }
            if (m_focusPrimary) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;
        } else {
            if (hudButton("UPGRADE WITH...", { bw, 0 }, Style::Normal, !m_playing)) openUpgrade(true);
            if (hudButton("REPAIR", { half, 0 }, Style::Normal)) {
                // from every release it was made from, when they are still where they were; else the page asks
                const auto sources = install::repairSources(dir);
                if (sources.size() > 1 && std::ranges::all_of(sources, [](const auto& from) { return !from.path.empty() && install::sourceExists(from.path); })) {
                    m_jobResult.clear();
                    m_focusPrimary = true;  // onto Cancel
                    m_job.startInstallTh({}, dir, m_game.prepared);
                } else {
                    std::snprintf(m_thPath, sizeof m_thPath, "%s", pathToUtf8(install::installSource(dir)).c_str());
                    m_thReinstall = true;
                }
            }
            ImGui::SameLine(0, px(12));
        }
        if (anyFiles) {
            if (hudButton("VERIFY", { half, 0 }, Style::Normal)) {
                m_jobResult.clear();
                m_focusPrimary = true;
                m_job.startVerify(dir, m_thRelease->manifest);
            }
            if (!installed || m_thReinstall) ImGui::SameLine(0, px(12));  // (two in a row; REPAIR stands before VERIFY)
            if (platform::folders) {
                if (hudButton("OPEN FOLDER", { half, 0 }, Style::Normal) && !launcher::openFolder(dir))
                    m_status = "Cannot open the folder.", m_statusColor = color::danger;
                if (installed && !m_thReinstall) ImGui::SameLine(0, px(12));
            }
            if (hudButton("UNINSTALL", { half, 0 }, Style::Danger, !m_playing)) m_confirmUninstall = true;
        }
        if (!m_jobResult.empty()) wrappedText(fonts().mono, m_jobResultOk ? color::success : color::danger, "> " + m_jobResult);
    };
    if (m_compact && width < px(620)) {  // one column: what the player does first
        ordersColumn("01");
        ImGui::Dummy({ 1, px(8) });
        statusColumn("02");
    } else {
        ImGui::BeginChild("##thstatus", { std::max(px(m_compact ? 300 : 360), width * 0.56f), 0 }, false, ImGuiWindowFlags_NavFlattened);
        statusColumn("01");
        ImGui::EndChild();
        ImGui::SameLine(0, px(32));
        ImGui::BeginChild("##thactions", { 0, 0 }, false, ImGuiWindowFlags_NavFlattened);
        ordersColumn("02");
        ImGui::EndChild();
    }
    browserPopup();
    uninstallPopup();
}

void App::pageVita() {
    ImGui::PushFont(fonts().title);
    ImGui::TextUnformatted(tr("PLAYSTATION VITA"));
    ImGui::PopFont();
    if (m_job.busy() && m_job.kind() == Job::Kind::Vita) {
        sectionHeading("01", "PREPARING VITA FILES");
        jobPanel(false);
        return;
    }
    // The texts name the first game's files: the same ones with the other names for Ten Hammers
    const auto own = [&](const char* text) {
        std::string out = tr(text);
        if (!m_vitaTh) return out;
        for (const auto& [from, to] : {std::pair<std::string, std::string>{"data/FSW", "data/FSWTH"}, {"FSW.vpk", "FSWTH.vpk"},
                                       {"Full Spectrum Warrior", "Full Spectrum Warrior: Ten Hammers"}})
            for (size_t at = 0; (at = out.find(from, at)) != out.npos; at += to.size()) out.replace(at, from.size(), to);
        return out;
    };
    const float half = (ImGui::GetContentRegionAvail().x - px(12)) * 0.5f;
    if (hudButton("FULL SPECTRUM WARRIOR##vita", {half, 0}, m_vitaTh ? Style::Normal : Style::Cta) && m_vitaTh) m_vitaTh = false, m_vitaResult.clear();
    ImGui::SameLine(0, px(12));
    if (hudButton("TEN HAMMERS##vita", {half, 0}, m_vitaTh ? Style::Cta : Style::Normal) && !m_vitaTh) m_vitaTh = true, m_vitaResult.clear();
    wrappedText(fonts().caption, color::text2, "Each game is an application of its own with its own folder on the Vita. Both can use the same output folder.");
    sectionHeading("01", "GAME INSTALLATION");
    const bool selected = m_vitaTh ? m_thState.kind == install::VerifyReport::Kind::Ok : m_state.kind == install::VerifyReport::Kind::Ok && m_install.primary;
    if (selected && m_vitaTh) {
        const bool ps2 = m_thRelease->platform == install::ThRelease::Platform::Ps2;
        readout("INSTALL", m_thRelease->manifest.disc.title);
        readout("MOVIES", std::string(ps2 ? "PSS / IPU" : "Bink") + " > AVC");
    } else if (selected) {
        const auto family = m_install.primary->family;
        const bool ps2 = family == install::Family::Ps2;
        std::string video = ps2 ? "PSS / IPU" : family == install::Family::Pc ? "Bink" : "XMV";
        if (!ps2 && std::any_of(m_languages.begin(), m_languages.end(), [](const auto& language) {
                return std::any_of(language.movies.begin(), language.movies.end(), [](const auto& movie) {
                    return assets::NormalizePath(movie.second).ends_with(".PSS");
                });
            })) video += " + PSS";
        readout("INSTALL", m_install.primary->name);
        readout("LEVELS", levelSummary(m_install));
        readout("GRAPHICS", ps2 ? "Original models and textures per level" : "PS2 look by default. Set pc_look=pc in [vita] for full detail.");
        readout("AUDIO", std::string(ps2 ? "VAG" : m_install.importedLevels ? "XWB + PS2 VAG" : "XWB") +
                         "  /  " + tr("Original rates and channels"));
        readout("MOVIES", video + " > AVC  /  " + (ps2 ? "24 / 48 kHz " : "48 kHz ") + tr("stereo"));
        readout("LANGUAGES", std::to_string(m_languages.size()));
    } else {
        wrappedText(fonts().caption, color::warning, "The game's install (install, repair or upgrade it on the game page).");
    }
    sectionHeading("02", "OUTPUT FOLDER");
    wrappedText(fonts().caption, color::text2, "Choose a folder on this computer or the root of a card mounted over USB with VitaShell.");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - px(164));
    ImGui::InputTextWithHint("##output", own("Folder for data/FSW").c_str(), m_vitaOutput, sizeof m_vitaOutput);
    ImGui::SameLine(0, px(12));
    if (hudButton("BROWSE", {px(150), ImGui::GetFrameHeight()}, Style::Normal)) {
        m_browser.open = m_browser.folders = true;
        m_browser.target = 3;
        m_browser.dir = launcher::installDir(m_settings).parent_path();
        m_browser.entries.clear();
    }
    ImGui::Dummy({1, px(8)});
    if (hudButton("PREPARE", {px(200), px(48)}, Style::Cta, selected && *m_vitaOutput && !m_job.busy())) {
        m_vitaResult.clear();
        m_job.startVita(m_vitaTh ? launcher::thInstallDir(m_settings) : launcher::dataDir(m_settings), pathFromUtf8(m_vitaOutput));
    }
    sectionHeading("03", "APPLICATION PACKAGE");
    wrappedText(fonts().caption, color::text2, own("Save FSW.vpk in the output folder. Use a local build until a release is published."));
    const bool enabled = *m_vitaOutput && !m_job.busy();
    if (hudButton("DOWNLOAD", {px(200), 0}, Style::Normal, enabled)) {
        m_vitaResult.clear();
        m_job.startVpk(m_vitaTh, pathFromUtf8(m_vitaOutput), {}, m_settings);
    }
    ImGui::SameLine(0, px(12));
    if (hudButton("USE LOCAL VPK FILE", {px(260), 0}, Style::Normal, enabled)) {
        m_browser.open = true;
        m_browser.folders = false;
        m_browser.target = 4;
        m_browser.dir = pathFromUtf8(m_vitaOutput);
        m_browser.entries.clear();
    }
    if (!m_vitaResult.empty()) wrappedText(fonts().caption, color::text, m_vitaResult.c_str());
    sectionHeading("04", "ON THE VITA");
    wrappedText(fonts().caption, color::text2, own("Install the VPK with VitaShell. Copy data/FSW to ux0:data/FSW if you prepared it on the computer. Start Full Spectrum Warrior from the home screen."));
    browserPopup();
}

bool App::takePicked(char (&path)[2048]) {
    const auto file = platform::picked();
    if (!file) return false;
    m_pickError = file->error;
    std::snprintf(path, sizeof path, "%s", file->path.c_str());
    return true;
}

void App::pickedFile(char (&path)[2048]) {
    takePicked(path);
    if (const auto copy = platform::copying()) {
        wrappedText(fonts().caption, color::text2, "The file comes from an online service or app: it is copied to this device first.");
        progressBar(copy->total ? float(double(copy->done) / double(copy->total)) : 0.0f, { ImGui::GetContentRegionAvail().x - px(8), px(18) });
        readout("COPYING", formatBytes(copy->done) + (copy->total ? " / " + formatBytes(copy->total) : ""), color::text, px(110));
        if (hudButton("CANCEL##copy", { px(180), 0 }, Style::Danger)) platform::cancelCopy();
        return;
    }
    readout("FILE", path[0] ? platform::displayName(path) : "-", color::text, px(110));
    if (!m_pickError.empty()) wrappedText(fonts().caption, color::danger, m_pickError);
    if (hudButton("CHOOSE FILE", { px(260), 0 }, path[0] ? Style::Normal : Style::Cta)) {
        m_pickError.clear();
        platform::pickFile();
    }
}

void App::pageInstall() {
    ImGui::PushFont(fonts().title);
    ImGui::TextUnformatted(tr("INSTALL OR REPAIR"));
    ImGui::PopFont();
    if (!platform::folders) {
        wrappedText(fonts().caption, color::text2,
                    "Choose an Xbox ISO (Europe, USA or Asia), a PS2 ISO (Europe, USA, Japan or Korea) or the GOG 2.1.0.7 offline installer. "
                    "The launcher reads the file where it is, copies what the game needs and checks every file. Keep the launcher open until it is done.");
    } else {
        wrappedText(fonts().caption, color::text2,
                    "Choose an Xbox ISO (Europe, USA or Asia), a PS2 ISO (Europe, USA, Japan or Korea), the GOG 2.1.0.7 offline installer or a PC game folder. "
                    "The launcher copies the files the port uses and checks each one by SHA-256. Files that are already right are kept. The install then packs them into "
                    "the native packages (shared library + one package per level).");
    }
    ImGui::Dummy({ 1, px(10) });

    if (m_job.busy() && m_job.kind() == Job::Kind::Install) {
        sectionHeading("03", m_job.progress().preparing ? "PREPARING" : m_job.progress().packing ? "PACKING" : "EXTRACTION");
        jobPanel(true);
        return;
    }

    // disc image
    sectionHeading("01", "GAME SOURCE");
    if (m_scanFuture.valid() && m_scanFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_candidates = m_scanFuture.get();
        if (!m_imagePath[0])
            for (const Candidate& c : m_candidates)
                if (c.check.kind == install::DiscCheck::Kind::Supported) {
                    std::snprintf(m_imagePath, sizeof m_imagePath, "%s", pathToUtf8(c.path).c_str());
                    break;
                }
    }
    if (!platform::folders) {
        pickedFile(m_imagePath);
    } else {
        const float browseW = px(150);
        ImGui::PushFont(fonts().mono);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browseW - px(12));
        ImGui::InputTextWithHint("##image", tr("Path to ISO, GOG .exe or PC folder"), m_imagePath, sizeof m_imagePath);
        ImGui::PopFont();
        ImGui::SameLine(0, px(12));
        if (hudButton("BROWSE", { browseW, ImGui::GetFrameHeight() }, Style::Normal)) {
            m_browser.open = true;
            m_browser.folders = false;
            m_browser.target = 0;
            const fs::path current = m_imagePath;
            std::error_code ec;
            m_browser.dir = fs::is_directory(current.parent_path(), ec) ? current.parent_path() : fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".");
            m_browser.entries.clear();
        }
    }
    // check the image whenever the path changes (on a worker: hashing the executable takes a moment on slow drives)
    if (m_checkFuture.valid() && m_checkFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto result = m_checkFuture.get();
        if (m_checkedPath == m_imagePath) m_check = result;
    }
    if (m_checkedPath != m_imagePath) {
        m_checkedPath = m_imagePath;
        m_check = {};
        if (m_imagePath[0]) {
            const fs::path p = m_imagePath;
            m_checkFuture = std::async(std::launch::async, [p] { return install::checkDisc(p); });
        }
    }

    const bool supported = m_check.kind == install::DiscCheck::Kind::Supported;
    if (!m_imagePath[0]) readout("CHECK", "Choose a game source.", color::muted, px(110));
    else if (m_checkFuture.valid()) readout("CHECK", "Checking...", color::text2, px(110));
    else readout("CHECK", install::describe(m_check), supported ? color::success : color::danger, px(110));
    if (!m_candidates.empty()) {
        ImGui::Dummy({ 1, px(2) });
        ImGui::PushFont(fonts().monoSmall);
        ImGui::PushStyleColor(ImGuiCol_Text, vec(color::muted));
        ImGui::TextUnformatted(tr("FOUND ON THIS COMPUTER:"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::PushFont(fonts().mono);
        for (const Candidate& c : m_candidates) {
            const std::string label = (c.check.kind == install::DiscCheck::Kind::Supported ? "[OK] " : "[--] ") + pathToUtf8(c.path);
            if (ImGui::Selectable(label.c_str(), pathToUtf8(c.path) == m_imagePath))
                std::snprintf(m_imagePath, sizeof m_imagePath, "%s", pathToUtf8(c.path).c_str());
        }
        ImGui::PopFont();
    }
    ImGui::Dummy({ 1, px(10) });

    // destination
    sectionHeading("02", "DESTINATION");
    install::InstallOptions installOptions;
    installOptions.keepPlain = m_settings.keepPlainFiles;
    const auto bytes = install::installPeakBytes(supported ? m_check.dataManifest() : install::defaultManifest(), installOptions);
    const fs::path dest = launcher::dataDir(m_settings);
    // One install (upgrade.h): another release than the installed one upgrades it instead of replacing it.
    // ... unless it is one of the sources this upgraded install was made from: then it repairs (upgrade.h repair).
    bool sourceOfInstall = false;
    for (const auto& s : m_repairSources) sourceOfInstall = sourceOfInstall || (supported && s.release == install::releaseOf(m_check.dataManifest()));
    const bool otherRelease = supported && m_install.primary && &m_install.primary->manifest() != &m_check.dataManifest() && !sourceOfInstall;
    std::error_code ec;
    fs::path probe = dest;
    while (!probe.empty() && !fs::exists(probe, ec) && probe.has_parent_path() && probe != probe.parent_path()) probe = probe.parent_path();
    const fs::space_info space = fs::space(probe.empty() ? fs::path(".") : probe, ec);
    if (platform::folders) readout("FOLDER", pathToUtf8(dest), color::text, px(110));
    readout("NEEDED", formatBytes(bytes) + (installOptions.keepPlain ? std::string() : std::string(" ") + tr("at most, while packing")) + "  (" +
                          (ec ? std::string(tr("free space unknown")) : formatBytes(space.available) + " " + tr("free")) + ")",
            !ec && space.available < bytes ? color::danger : color::text, px(110));
    if (platform::folders) {
        ImGui::PushFont(fonts().caption);
        ImGui::PushStyleColor(ImGuiCol_Text, vec(color::muted));
        ImGui::TextUnformatted(tr("Change the folder in Settings."));
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    ImGui::Dummy({ 1, px(6) });
    // The install ends packed (notes/ASSETS.md): the shared library + one package per level. Advanced: plain files.
    // (a small window has no room for both rows: INSTALL stays in sight)
    if (!m_compact) {
        readout("FORMAT", m_settings.keepPlainFiles ? "Plain files (as on the source)" : "Native packages (shared library + one package per level)",
                color::text, px(110));
    }
    if (supported && m_game.prepared && !m_compact) {
        // The cache is optional. Show its approximate installed size separately
        // from the space needed to complete a verified source install.
        const int mib = m_check.pc() ? 1590 : m_check.source == install::DiscCheck::Source::Xbox ? 915 : 390;
        readout("Prepared levels", "~" + formatBytes(uint64_t(mib) << 20), color::text, px(180));
    }
    if (platform::tools) {
        if (ImGui::Checkbox(tr("Keep plain files (advanced)"), &m_settings.keepPlainFiles)) saved(launcher::saveLauncherSettings(m_settings));
        help("Off: the install ends with the pack step (less disk, faster loads; mods and Vita work either way).\n"
             "On: the files stay as they are on the source.");
    }
    ImGui::Dummy({ 1, px(10) });

    if (otherRelease) {
        if (hudButton("UPGRADE WITH THIS", { px(300), px(56) }, Style::Cta)) {
            std::snprintf(m_upgradePath, sizeof m_upgradePath, "%s", m_imagePath);
            goTo(Page::Upgrade);
        }
    } else if (hudButton("INSTALL / REPAIR", { px(300), px(56) }, Style::Cta, supported)) {
        startInstall();
    }
    if (m_focusPrimary) ImGui::SetKeyboardFocusHere(supported ? -1 : 0), m_focusPrimary = false;
    ImGui::SameLine(0, px(16));
    if (hudButton("BACK", { px(160), px(56) }, Style::Normal)) goTo(Page::Fsw);
    if (otherRelease)
        wrappedText(fonts().caption, color::text2,
                    std::string("This folder holds ") + m_install.primary->name + ". " + install::releaseOf(m_check.dataManifest())->name +
                        " upgrades it: the better levels, textures, models and sound, and what the install lacks, in the same one install.");
    if (!m_jobResult.empty()) wrappedText(fonts().mono, m_jobResultOk ? color::success : color::danger, "> " + m_jobResult);
    if (platform::tools) gameFilesSection(launcher::dataDir(m_settings));
    browserPopup();
}

// notes/ASSETS.md: pack into the native packages; extract the assets as editable files and rebuild the edits / mods
// (the runtime does that work: fsw --extract-assets / --rebuild-assets).
void App::gameFilesSection(const fs::path& dest) {
    if (m_state.kind != install::VerifyReport::Kind::Ok) return;
    if (m_assetToolRunning && !m_assetTool.running()) {
        m_assetToolRunning = false;
        m_jobResultOk = m_assetTool.exitCode() == 0;
        m_jobResult = tr(m_assetToolWhat) + " " + (m_jobResultOk ? std::string(tr("finished.")) : tr("failed") + std::string(" (exit code ") + std::to_string(m_assetTool.exitCode()) + ").");
        if (m_jobResultOk && m_assetToolWhat == "Extracting the assets")
            m_jobResult += " Edit the files in " + pathToUtf8(install::editFolder(dest)) + ", then press REBUILD MODS.";
        m_status = m_jobResult;
        m_statusColor = m_jobResultOk ? color::success : color::warning;
    }
    ImGui::Dummy({ 1, px(14) });
    sectionHeading("03", "GAME FILES AND MODS");
    if (m_job.busy() && m_job.kind() == Job::Kind::Pack) {
        jobPanel(true);
        return;
    }
    const bool packed = install::packed(dest);
    readout("FORMAT", packed ? "Native packages (shared library + one package per level)" : "Plain files", color::text, px(110));
    const auto mods = install::modFolders(dest);
    readout("MODS", mods.empty() ? std::string(tr("none")) : std::to_string(mods.size()) + " " + tr("folder(s) in") + " " + pathToUtf8(install::modsDir(dest)),
            color::text, px(110));
    const bool idle = !m_job.busy() && !m_assetToolRunning && !m_playing;
    if (hudButton("PACK FILES", { px(220), px(44) }, Style::Normal, idle && !packed)) {
        m_jobResult.clear();
        m_job.startPack(dest, m_game.prepared);
    }
    ImGui::SameLine(0, px(12));
    auto runTool = [&](const char* what, std::vector<std::string> args) {
        std::string error;
        if (m_runtime.empty() || !m_assetTool.start(m_runtime, args, &error)) {
            m_jobResultOk = false;
            m_jobResult = m_runtime.empty() ? "The game runtime was not found (Settings)." : error;
            return;
        }
        m_assetToolRunning = true;
        m_assetToolWhat = what;
        m_jobResult = std::string(what) + "...";
        m_jobResultOk = true;
    };
    if (hudButton("EXTRACT ASSETS", { px(220), px(44) }, Style::Normal, idle))
        runTool("Extracting the assets", install::extractArguments(dest, install::editFolder(dest)));
    ImGui::SameLine(0, px(12));
    if (hudButton("REBUILD MODS", { px(220), px(44) }, Style::Normal, idle && !mods.empty()))
        runTool("Rebuilding the mods", install::rebuildArguments(dest, mods));
    ImGui::SameLine(0, px(12));
    std::error_code ec;
    if (hudButton("OPEN MODS FOLDER", { px(240), px(44) }, Style::Normal, fs::is_directory(install::modsDir(dest), ec)))
        launcher::openFolder(install::modsDir(dest));
}

// A setting's name, its control beside it, or below it where the page is narrow.
void App::settingLabel(const char* text, const char* about) {
    const bool beside = !m_compact || ImGui::GetContentRegionAvail().x > px(560);
    if (beside) ImGui::AlignTextToFramePadding();
    ImGui::PushFont(fonts().bodyBold);
    ImGui::TextUnformatted(tr(text));
    ImGui::PopFont();
    if (about) help(about);
    if (beside) ImGui::SameLine(px(230));
}

void App::pageSettings() {
    ImGui::PushFont(fonts().title);
    ImGui::TextUnformatted(tr("SETTINGS"));
    ImGui::PopFont();
    ImGui::Dummy({ 1, px(4) });
    bool saveLauncher = false, saveGame = false, kept = true;
    const auto label = [this](const char* text, const char* about = nullptr) { settingLabel(text, about); };
    auto combo = [&](const char* id, int* value, const std::vector<std::string>& items) {
        bool changed = false;
        ImGui::SetNextItemWidth(std::min(px(420), ImGui::GetContentRegionAvail().x));
        if (ImGui::BeginCombo(id, tr(items[size_t(*value)].c_str()))) {
            for (size_t i = 0; i < items.size(); ++i) {
                if (listRow((tr(items[i]) + "##" + std::to_string(i)).c_str(), int(i) == *value)) *value = int(i), changed = true;
                if (int(i) == *value) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (m_focusPrimary && !platform::folders) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;
        return changed;
    };
    int section = 0;
    auto heading = [&](const char* title) {
        char index[4];
        std::snprintf(index, sizeof index, "%02d", ++section % 100);
        sectionHeading(index, title);
    };
    if (platform::phone) wrappedText(fonts().caption, color::muted, "Hold a finger on a name to read what it does.");

    if (platform::folders) {
        heading("INSTALLATION");
        label("Install location");
        if (!ImGui::IsAnyItemActive() || !m_installDirEdit[0])
            std::snprintf(m_installDirEdit, sizeof m_installDirEdit, "%s", pathToUtf8(launcher::installDir(m_settings)).c_str());
        ImGui::PushFont(fonts().mono);
        const float room = ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x;
        const float buttonWidth = std::min(px(150), room / 3);
        ImGui::SetNextItemWidth(room - 2 * buttonWidth);
        if (ImGui::InputText("##installdir", m_installDirEdit, sizeof m_installDirEdit, ImGuiInputTextFlags_EnterReturnsTrue)) {
            m_settings.installDir = pathFromUtf8(m_installDirEdit);
            if (m_settings.installDir == launcher::defaultInstallDir()) m_settings.installDir.clear();
            saveLauncher = true;
        }
        ImGui::PopFont();
        ImGui::SameLine();
        const bool browse = hudButton("BROWSE##dir", { buttonWidth, ImGui::GetFrameHeight() }, Style::Normal);
        if (m_focusPrimary) ImGui::SetKeyboardFocusHere(-1), m_focusPrimary = false;  // (a text field would start editing)
        if (browse) {
            m_browser.open = true;
            m_browser.folders = true;
            m_browser.target = 1;
            fs::path p = launcher::installDir(m_settings);
            std::error_code ec;
            while (!p.empty() && !fs::is_directory(p, ec) && p.has_parent_path() && p != p.parent_path()) p = p.parent_path();
            m_browser.dir = p;
            m_browser.entries.clear();
        }
        ImGui::SameLine();
        if (hudButton("DEFAULT##dir", { buttonWidth, ImGui::GetFrameHeight() }, Style::Normal, !m_settings.installDir.empty())) {
            m_settings.installDir.clear();
            m_installDirEdit[0] = 0;
            saveLauncher = true;
        }
    }
    ImGui::Dummy({ 1, px(8) });

    heading("GAME");
    {
        label("Language", "The game's language. \"System language\" follows the system's language (English when the game does not have it). The game's Audio menu changes it too.");
        // the install's language packages (mod languages too) and the languages every install has the menus of; all
        // of the game's before an install
        std::vector<std::pair<std::string, std::string>> languages;  // code, name
        for (const auto& l : m_languages) languages.emplace_back(l.code, l.name);
        const bool installed = !languages.empty();
        for (const auto& l : launcher::kGameLanguages) {
            const std::string_view code = l.code;
            if (installed && code != "ENG" && code != "JPN" && code != "KOR") continue;
            if (std::ranges::none_of(languages, [&](const auto& have) { return have.first == code; })) languages.emplace_back(l.code, l.name);
        }
        std::string system = "English";
        for (const auto& [code, name] : languages)
            if (launcher::systemGameLanguage() == code) system = name;
        std::vector<std::string> items{ tr("System language (") + system + ")" };
        int value = 0;
        for (size_t i = 0; i < languages.size(); ++i) {
            items.push_back(languages[i].second);
            if (m_game.language == languages[i].first) value = int(i) + 1;
        }
        if (value == 0 && m_game.language != "system") items.push_back(m_game.language), value = int(items.size()) - 1;
        if (combo("##language", &value, items)) {
            m_game.language = value == 0 ? "system" : size_t(value) <= languages.size() ? languages[size_t(value) - 1].first : m_game.language;
            saveGame = true;
        }
        label("Start-up film", "What both games show before the title. New: our own film, with short flashes and picture noise. Original logos: the films of the installed copy. Any key or button skips it.");
        int film = int(m_game.graphics.startFilm);
        if (combo("##startfilm", &film, { "New", "Original logos", "Off" })) {
            m_game.graphics.startFilm = StartFilm(film);
            kept = launcher::saveThStartFilm(m_game.graphics.startFilm);
            saveGame = true;
        }
    }
    ImGui::Dummy({ 1, px(8) });

    heading("DISPLAY");
    wrappedText(fonts().caption, color::muted, "Stored for the game runtime, which reads them when it starts (fsw.ini). Wider screens show more of the scene, never a stretched picture.");
    {
        display::Screen screen;
        if (auto* monitor = glfwGetPrimaryMonitor()) {
            if (auto* mode = glfwGetVideoMode(monitor)) screen.native = {mode->width, mode->height};
            int n = 0;
            const auto* modes = glfwGetVideoModes(monitor, &n);
            for (int i = 0; i < n; ++i) screen.modes.emplace_back(modes[i].width, modes[i].height);
        }
        label("Aspect ratio");
        if (combo("##aspect", &m_game.aspect, display::aspects)) {
            const auto size = screen.nearest(m_game.aspect, m_game.height, true);
            m_game.width = size.first;
            m_game.height = size.second;
            m_game.internalHeight = screen.nearest(m_game.aspect, m_game.internalHeight, false).second;
            saveGame = true;
        }
        auto resolution = [&](bool window) {
            auto sizes = screen.choices(m_game.aspect, window);
            const auto current = window ? display::Size{m_game.width, m_game.height}
                                        : screen.nearest(m_game.aspect, m_game.internalHeight, false);
            if (std::find(sizes.begin(), sizes.end(), current) == sizes.end()) sizes.push_back(current);
            std::vector<std::string> items{window ? "Default" : "Native"};
            int value = 0;
            for (size_t i = 1; i < sizes.size(); ++i) {
                items.push_back(display::dimensions(sizes[i]));
                if (sizes[i] == current) value = int(i);
            }
            label(window ? "Window size" : "Internal resolution");
            if (combo(window ? "##windowSize" : "##internal", &value, items)) {
                if (window) {
                    m_game.width = sizes[value].first;
                    m_game.height = sizes[value].second;
                } else m_game.internalHeight = sizes[value].second;
                saveGame = true;
            }
        };
        if (platform::windows) resolution(true);
        auto scaling = [&](const char* name, const char* id, bool& enabled) {
            label(name);
            int on = enabled;
            if (combo(id, &on, {"Off", "On"})) enabled = on != 0, saveGame = true;
        };
        scaling("FSR 1 upscaling", "##fsr", m_game.fsr);
        scaling("Dynamic resolution", "##dynamic", m_game.dynamic);
        if (!m_game.fsr && !m_game.dynamic) resolution(false);
        if (platform::windows) {
            label("Window mode");
            int mode = int(m_game.windowMode);
            if (combo("##windowmode", &mode, { "Windowed", "Borderless fullscreen", "Exclusive fullscreen" }))
                m_game.windowMode = launcher::WindowMode(mode), saveGame = true;
        }
        if (platform::openXr) {
            label("OpenXR");
            if (combo("##vrview", &m_settings.vrView, { "Off", "First person", "Close third person" }))
                saveLauncher = true;
        }
        if (m_settings.vrView) {
            label("VR input");
            if (combo("##vrinput", &m_settings.vrInput, { "Automatic", "Prefer hands", "Controllers" }))
                saveLauncher = true;
            label("VR posture");
            int seated = m_settings.vrSeated;
            if (combo("##vrposture", &seated, { "Standing", "Seated" })) m_settings.vrSeated = seated, saveLauncher = true;
            label("VR turn");
            int smooth = m_settings.vrSmooth;
            if (combo("##vrturn", &smooth, { "Snap", "Smooth" })) m_settings.vrSmooth = smooth, saveLauncher = true;
        }
        label("V-Sync");
        int vs = m_game.vsync ? 1 : 0;
        if (combo("##vsync", &vs, { "Off", "On" })) m_game.vsync = vs == 1, saveGame = true;
        std::vector<std::string> caps;
        int lim = -1;
        for (int cap : display::frameCaps) {
            if (cap == m_game.fpsLimit) lim = int(caps.size());
            caps.push_back(cap ? std::to_string(cap) : "Unlocked");
        }
        if (lim < 0) {
            lim = int(caps.size());
            caps.push_back(std::to_string(m_game.fpsLimit));
        }
        label("Frame rate cap", "Frames shown per second. The game itself always runs at its own rate (Game rate below): "
                                "a higher cap or Unlocked never makes it faster.");
        if (combo("##fps", &lim, caps) && size_t(lim) < std::size(display::frameCaps))
            m_game.fpsLimit = display::frameCaps[lim], saveGame = true;
        label("Smooth motion", "Above 60 frames per second (a cap above 60 or Unlocked on a faster display), the frames "
                               "between two game ticks show the moment in between. Off: each tick is shown once.");
        int smooth = m_game.smoothMotion ? 1 : 0;
        if (combo("##smooth", &smooth, { "Off", "On" })) m_game.smoothMotion = smooth == 1, saveGame = true;
        label("Colours", "PC: the PC release's contrast. PS2: the PS2's brighter look. Port: the colours as drawn.");
        int tone = m_game.colours == 1 ? 1 : m_game.colours == 0 ? 2 : 0;
        if (combo("##colours", &tone, { "PC", "PS2", "Port" })) m_game.colours = tone == 1 ? 1 : tone == 2 ? 0 : 2, saveGame = true;
        label("Prepared levels", "Original models and textures per level");
        int prepared = m_game.prepared ? 1 : 0;
        if (combo("##prepared", &prepared, { "Off", "On" })) {
            m_game.prepared = prepared != 0;
            saveGame = true;
            prepareIfNeeded();
        }
        label("Game rate", "The game's frame rate. 60 Hz runs like the USA (NTSC) release; 50 Hz like the European (PAL) "
                           "one. The game's speed is the same.");
        int rate = m_game.simHz == 50 ? 1 : 0;
        if (combo("##simhz", &rate, { "60 Hz (NTSC)", "50 Hz (PAL)" })) m_game.simHz = rate ? 50 : 60, saveGame = true;
        // The game's PC options (fsw/game/pc_options.h; also in the game's Options > Video): the PS2 picture by default,
        // the PC version's detail settings to choose.
        game::PcOptions& g = m_game.graphics;
        label("HUD aspect ratio", "Set the width of the fixed HUD panels. Markers above soldiers follow the scene.");
        int aspect = int(g.hudAspect);
        if (combo("##hudaspect", &aspect, { "4:3", "16:9", "16:10", "Match screen" }))
            g.hudAspect = game::HudAspect(aspect), saveGame = true;
        label("Field of view", "The camera's side-to-side view angle at 4:3, in degrees (wider screens show more at the sides on top). "
                               "75: the PS2 version. 80: the PC version's wider view.");
        {
            int fov = g.fieldOfView;
            if (platform::phone) {  // (a finger that starts to scroll on a slider would move it)
                std::vector<std::string> angles;
                for (int a = game::PcOptions::kMinFieldOfView; a <= game::PcOptions::kMaxFieldOfView; ++a)
                    angles.push_back(std::to_string(a) + (a == game::PcOptions::kPs2FieldOfView ? " (PS2)" : a == game::PcOptions::kPcFieldOfView ? " (PC)" : ""));
                int at = fov - game::PcOptions::kMinFieldOfView;
                if (combo("##fieldofview", &at, angles)) g.fieldOfView = at + game::PcOptions::kMinFieldOfView, saveGame = true;
            } else {
                ImGui::SetNextItemWidth(std::min(px(420), ImGui::GetContentRegionAvail().x));
                if (ImGui::SliderInt("##fieldofview", &fov, game::PcOptions::kMinFieldOfView, game::PcOptions::kMaxFieldOfView,
                                     fov == game::PcOptions::kPs2FieldOfView ? "%d (PS2)" :
                                     fov == game::PcOptions::kPcFieldOfView ? "%d (PC)" : "%d"))
                    g.fieldOfView = fov, saveGame = true;
            }
        }
        label("Level fog", "The level's distance fog. Off: no level fog (the fog of war and the screen effects stay).");
        int fog = g.levelFog ? 0 : 1;
        if (combo("##levelfog", &fog, { "On (PS2)", "Off" })) g.levelFog = fog == 0, saveGame = true;
        label("Draw distance", "PS2: the PS2 version's far plane per level (160 m in training). PC: the PC version's, the level's visibility range.");
        int dd = int(g.drawDistance);
        if (combo("##drawdistance", &dd, { "PS2", "PC" })) g.drawDistance = game::DrawDistance(dd), saveGame = true;
        label("Shadows", "Soldier stencil shadows. PC Low: the simpler shadow models at every distance.");
        int sh = int(g.shadows);
        if (combo("##shadows", &sh, { "High (PS2, PC High)", "Low (PC)", "Off (PC)" })) g.shadows = game::ShadowDetail(sh), saveGame = true;
        label("Character detail", "Soldier models by distance. PC Low: the far models always. Highest: the nearest models always.");
        int cd = int(g.characterDetail);
        if (combo("##chardetail", &cd, { "High (PS2, PC High)", "Low (PC)", "Highest" }))
            g.characterDetail = game::CharacterDetail(cd), saveGame = true;
        label("Bloom", "The full-screen glow.");
        int bl = g.bloom ? 0 : 1;
        if (combo("##bloom", &bl, { "On (PS2, PC High)", "Off (PC Low)" })) g.bloom = bl == 0, saveGame = true;
        // PC extras (fsw.ini [extras]; also on the game's Video > PC extras page)
        label("Stressed voices", "The PC version's under-fire, panic and training voice lines. Off: the PS2 version, which only plays the calm lines.");
        int sv = g.stressedVoices ? 0 : 1;
        if (combo("##stressedvoices", &sv, { "On (PC)", "Off (PS2)" })) g.stressedVoices = sv == 0, saveGame = true;
        label("Lasting bullet holes", "Bullet holes stay until newer ones replace them (200 at most). Off: they fade out after 5 seconds, as on PS2 and PC.");
        int bh = g.lastingBulletHoles ? 0 : 1;
        if (combo("##bulletholes", &bh, { "On", "Off (PS2, PC)" })) g.lastingBulletHoles = bh == 0, saveGame = true;
        label("Visible flies", "The PC version draws the fly swarms over bodies and rubbish as small dark dots. Off: the PS2 version, where they are only heard.");
        int vf = g.visibleFlies ? 0 : 1;
        if (combo("##visibleflies", &vf, { "On (PC)", "Off (PS2)" })) g.visibleFlies = vf == 0, saveGame = true;
        label("PC art", "The PC version's window reflections and extra scenery (trees, bushes, decals) when the PC data is "
                        "installed (Upgrade with the PC version). Props that change cover or collision stay out.");
        int pa = int(g.pcArt);
        if (combo("##pcart", &pa, { "Automatic", "On", "Off" })) g.pcArt = game::PcArt(pa), saveGame = true;
        label("Burning buildings", "Chapter 2's burning buildings after the opening air strike. The mission sets them up, but no "
                                   "version ever shows them. Off: as on PS2 and PC.");
        int bb = g.burningBuildings ? 0 : 1;
        if (combo("##burningbuildings", &bb, { "On", "Off (PS2, PC)" })) g.burningBuildings = bb == 0, saveGame = true;
        label("Faster AI awareness", "Every soldier, on both sides, looks for new enemies on every frame instead of taking turns "
                                     "(about a second each in a big fight): faster reactions, more CPU. Changes the gameplay; "
                                     "co-op players need the same setting. From the next mission.");
        int fa = g.fasterAiAwareness ? 0 : 1;
        if (combo("##fasterai", &fa, { "On", "Off (PS2, PC)" })) g.fasterAiAwareness = fa == 0, saveGame = true;
        label("Body limit", "For slow devices: with more than 15 bodies the oldest dead body stops moving (the PS2 rule). "
                            "Off: every body stays physical. Co-op players need the same setting. From the next mission.");
        int bl2 = g.bodyLimit ? 0 : 1;
        if (combo("##bodylimit", &bl2, { "On (15)", "Off" })) g.bodyLimit = bl2 == 0, saveGame = true;
        label("Menu textures", "The menus' frames, buttons and arrows. Remade: drawn again, sharp at any resolution. "
                               "Original: the installed game's own.");
        int menuArt = g.originalMenuArt ? 1 : 0;
        if (combo("##menuart", &menuArt, { "Remade (sharp)", "Original" })) g.originalMenuArt = menuArt == 1, saveGame = true;
    }
    ImGui::Dummy({ 1, px(8) });

    heading("INPUT");
    {
        label("Button prompts", "Which controller's icons the launcher and the game show. Automatic follows the device used last.");
        int value = int(m_settings.prompts);
        if (combo("##prompts", &value, { "Automatic", "Xbox", "PlayStation", "Nintendo", "Steam Deck" })) {
            m_settings.prompts = launcher::PromptStyle(value);
            m_game.prompts = m_settings.prompts;
            saveLauncher = saveGame = true;
        }
    }
    ImGui::Dummy({ 1, px(8) });

    heading("LAUNCHER");
    {
        label("Launcher language",
              "The launcher's language. \"System language\" follows the system's language (English when the launcher does not have it).");
        {
            const std::string systemCode = launcher::systemGameLanguage();
            std::string system = "English";
            for (const auto& l : launcher::kLauncherLanguages)
                if (systemCode == l.code) system = l.name;
            std::vector<std::string> items{ tr("System language (") + system + ")" };
            int value = 0;
            for (size_t i = 0; i < std::size(launcher::kLauncherLanguages); ++i) {
                items.push_back(launcher::kLauncherLanguages[i].name);
                if (m_settings.language == launcher::kLauncherLanguages[i].code) value = int(i) + 1;
            }
            if (combo("##launcherlanguage", &value, items)) {
                m_settings.language = value == 0 ? "system" : launcher::kLauncherLanguages[value - 1].code;
                launcher::l10n::setLanguage(launcher::launcherLanguage(m_settings));
                saveLauncher = true;
            }
        }
        label("Interface scale");
        static const int scales[] = { 0, 100, 125, 150, 175, 200 };
        int value = 0;
        for (size_t i = 0; i < std::size(scales); ++i)
            if (scales[i] == m_settings.uiScalePercent) value = int(i);
        if (combo("##uiscale", &value, { "Automatic", "100%", "125%", "150%", "175%", "200%" })) m_settings.uiScalePercent = scales[value], saveLauncher = true;
        if (platform::tools) {
            label("Game runtime", "The fsw executable Play starts. Empty: the one next to the launcher.");
            if (!ImGui::IsAnyItemActive() || !m_runtimeEdit[0]) std::snprintf(m_runtimeEdit, sizeof m_runtimeEdit, "%s", pathToUtf8(m_settings.runtimePath).c_str());
            ImGui::PushFont(fonts().mono);
            ImGui::SetNextItemWidth(std::max(px(200), ImGui::GetContentRegionAvail().x - px(170)));
            if (ImGui::InputTextWithHint("##runtime", tr("next to the launcher"), m_runtimeEdit, sizeof m_runtimeEdit, ImGuiInputTextFlags_EnterReturnsTrue)) {
                m_settings.runtimePath = pathFromUtf8(m_runtimeEdit);
                saveLauncher = true;
            }
            ImGui::PopFont();
            ImGui::SameLine();
            if (hudButton("BROWSE##rt", { px(150), ImGui::GetFrameHeight() }, Style::Normal)) {
                m_browser.open = true;
                m_browser.folders = false;
                m_browser.target = 2;
                m_browser.dir = executableDir();
                m_browser.entries.clear();
            }
            readout("CONFIG", pathToUtf8(launcher::configDir()), color::text2, px(230));
        }
    }
    if (platform::vita) {
        heading("PLAYSTATION VITA");
        auto field = [&](const char* title, const char* id, auto& buffer, std::string& value) {
            label(title);
            if (!ImGui::IsAnyItemActive()) std::snprintf(buffer, sizeof buffer, "%s", value.c_str());
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputText(id, buffer, sizeof buffer)) value = buffer;
            if (ImGui::IsItemDeactivatedAfterEdit()) saveLauncher = true;
        };
        field("GitHub asset URL", "##asset", m_assetUrl, m_settings.vitaUrl);
        field("VPK SHA-256", "##hash", m_expected, m_settings.vitaSha256);
        const std::string url = std::string("Ten Hammers: ") + tr("GitHub asset URL"), sum = std::string("Ten Hammers: ") + tr("VPK SHA-256");
        field(url.c_str(), "##thasset", m_thAssetUrl, m_settings.vitaThUrl);
        field(sum.c_str(), "##thhash", m_thExpected, m_settings.vitaThSha256);
        wrappedText(fonts().caption, color::text2, "Enter a lowercase SHA-256 to pin a build. Leave blank to fetch the release .sha256 on download. Only use local files you trust.");
    }
    heading("ONLINE");
    if (m_logoSpy.id) {  // the WarriorSpy logo (tools/brand), left-aligned under the heading
        const float h = px(48);
        const float w = h * (m_logoSpy.u1 - m_logoSpy.u0) * float(m_logoSpy.width) /
                        ((m_logoSpy.v1 - m_logoSpy.v0) * float(m_logoSpy.height));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        drawLogo(ImGui::GetWindowDrawList(), m_logoSpy, at, { at.x + w, at.y + h });
        ImGui::Dummy({ w, h + px(4) });
    }
    // The server is compiled in (fsw/network/warriorspy.h): everyone plays on the same one, shown here only.
    label("WarriorSpy server", "Online co-op directory and relay. Every copy of the game uses this server.");
    ImGui::PushFont(fonts().mono);
    ImGui::TextUnformatted(std::string(fsw::warriorspy::defaultHost).c_str());
    ImGui::PopFont();
    label("Router port mapping", "UPnP: the host asks its router to open the game's port. Without it, players behind strict NATs use the server's relay.");
    {
        int on = m_game.upnp ? 1 : 0;
        if (combo("##upnp", &on, { "Off", "On" })) m_game.upnp = on != 0, saveGame = true;
    }
    heading("UPDATES");
    updatesSection();
    if (saveLauncher) {
        kept = launcher::saveLauncherSettings(m_settings) && kept;
        refreshInstallState();
        prepareIfNeeded();
    }
    if (saveGame) kept = launcher::saveGameSettings(m_game) && kept;
    if (saveLauncher || saveGame) saved(kept, saveGame ? "Game settings saved." : "Settings saved.");
    browserPopup();
}

void App::pageAbout() {
    ImGui::PushFont(fonts().title);
    ImGui::TextUnformatted(tr("ABOUT"));
    ImGui::PopFont();
    sectionHeading("01", "FSW LAUNCHER");
    readout("VERSION", VersionLabel(), color::text);
    readout("PORT", "Full Spectrum Warrior, native port of the PS2 version (PAL and NTSC-U), Xbox and PC data supported", color::text);
    wrappedText(fonts().body, color::text2,
                "This launcher contains no game data. It installs the game from your own disc or PC copy into a private folder "
                "and starts the native port. Full Spectrum Warrior is a trademark of its owners; this project is not "
                "affiliated with them.");
    ImGui::Dummy({ 1, px(8) });
    sectionHeading("02", "THIRD-PARTY NOTICES");
    const Blob notices = asset(Asset::Notices);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { px(16), px(12) });
    ImGui::BeginChild("##notices", { 0, 0 }, true, ImGuiWindowFlags_AlwaysUseWindowPadding);
    if (m_focusPrimary) ImGui::SetKeyboardFocusHere(), m_focusPrimary = false;
    for (const NoticeBlock& block : noticeBlocks(std::string(reinterpret_cast<const char*>(notices.data), notices.size))) {
        if (block.heading) {
            ImGui::Dummy({ 1, px(4) });
            ImGui::PushFont(fonts().button);
            ImGui::PushStyleColor(ImGuiCol_Text, vec(color::accent));
            ImGui::TextUnformatted(block.text.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
            continue;
        }
        if (block.bullet) {
            ImGui::PushFont(fonts().mono);
            ImGui::PushStyleColor(ImGuiCol_Text, vec(color::accent));
            ImGui::TextUnformatted(tr(">"));
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::SameLine(0, px(10));
        }
        wrappedText(fonts().caption, color::text2, block.text);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- self-update (core/update.h)
// A message from core/update.h or core/http.h for the player: its sentence translated, a "[detail]" kept as it is.
std::string updateMessage(const std::string& message) {
    const size_t bracket = message.find(" [");
    if (bracket == std::string::npos) return tr(message);
    return tr(message.substr(0, bracket)) + message.substr(bracket);
}

void App::startUpdateCheck(bool manual) {
    if (m_update.phase == Updates::Phase::Checking || m_update.phase == Updates::Phase::Downloading ||
        m_update.phase == Updates::Phase::Ready)
        return;
    m_update.manual = manual;
    m_update.error.clear();
    m_update.phase = Updates::Phase::Checking;
    m_update.check = std::async(std::launch::async, [] { return update::fetchLatest(); });
}

std::string App::updateBlocker() const {
    if (m_playing) return "Close the game first.";
    if (m_job.busy()) return "Wait for the current task to finish.";
    return {};
}

void App::startUpdateDownload() {
    if (m_update.phase != Updates::Phase::Available || !updateBlocker().empty()) return;
    m_update.downloadError.clear();
    m_update.installing = false;
    std::error_code ec;
    if (m_update.plan && fs::exists(m_update.plan->source, ec)) {  // (Android's installer again)
        m_update.phase = Updates::Phase::Ready;
        return;
    }
    m_update.phase = Updates::Phase::Downloading;
    m_update.done->store(0);
    m_update.total->store(0);
    m_update.cancel->store(false);
    auto done = m_update.done, total = m_update.total;
    auto cancel = m_update.cancel;
    m_update.download = std::async(std::launch::async, [release = m_update.release, install = m_update.install, done, total, cancel] {
        return update::stage(release, install, [done, total](uint64_t d, uint64_t t) { done->store(d), total->store(t); }, cancel.get(),
                             [](const std::string& line) { std::fprintf(stderr, "update: %s\n", line.c_str()); });
    });
}

void App::pollUpdate() {
    using Phase = Updates::Phase;
    auto ready = [](auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (m_update.phase == Phase::Checking && ready(m_update.check)) {
        try {
            m_update.release = m_update.check.get();
            const bool newer = update::compareVersions(m_update.release.version, update::currentVersion()) > 0;
            m_update.phase = newer ? Phase::Available : Phase::UpToDate;
            if (newer) m_update.openDialog = true;
            else if (m_update.manual) m_status = "You have the latest version.", m_statusColor = color::success;
        } catch (const std::exception& e) {
            // (the check at start says nothing when it fails: offline, GitHub unreachable)
            m_update.error = e.what();
            m_update.phase = m_update.manual ? Phase::Failed : Phase::Idle;
            if (m_update.manual) m_status = "Could not check for updates.", m_statusColor = color::danger;
            else std::fprintf(stderr, "update check: %s\n", e.what());
        }
    }
    if (m_update.phase == Phase::Downloading && ready(m_update.download)) {
        try {
            m_update.plan = m_update.download.get();
            m_update.phase = Phase::Ready;
        } catch (const std::exception& e) {
            m_update.phase = Phase::Available;
            if (!m_update.cancel->load()) m_update.downloadError = e.what();
            m_status = m_update.cancel->load() ? "Download cancelled." : "The update failed. The previous version was kept.";
            m_statusColor = m_update.cancel->load() ? color::text2 : color::danger;
        }
    }
    if (m_update.phase == Phase::Ready && m_update.plan && m_update.plan->kind == update::Kind::AndroidPackage) {
        if (!updateBlocker().empty() && !m_update.installing) return;
        m_update.installState = m_update.installing ? platform::installState() : "allowed";
        const std::string& state = m_update.installState;
        if (state == "allowed") {
            update::writeResult(*m_update.plan, true, {});
            platform::installUpdate(pathToUtf8(m_update.plan->source));
            m_update.installing = true;
            m_update.installState = platform::installState();
        } else if (state != "working" && state != "permission" && state != "confirm") {
            m_update.phase = Phase::Available;
            m_update.downloadError = state;
            (void)update::takeResult();  // (said here, not at the next start)
            m_status = "The update failed. The previous version was kept.";
            m_statusColor = color::danger;
        }
        return;
    }
    // downloaded and checked: the launcher closes and comes back as the new version once no game or task runs
    if (m_update.phase == Phase::Ready && updateBlocker().empty() && !screenshotMode() && !m_restartForUpdate) {
        m_restartForUpdate = true;
        m_status = "Restarting to finish the update...";
        m_statusColor = color::text2;
        glfwSetWindowShouldClose(m_window, GLFW_TRUE);
    }
}

void App::updatePopup() {
    using Phase = Updates::Phase;
    if (m_update.openDialog) ImGui::OpenPopup("##update"), m_update.openDialog = false;
    ImGui::SetNextWindowSize({ std::min(px(760), ImGui::GetIO().DisplaySize.x - px(40)), 0 });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { px(24), px(20) });
    if (ImGui::BeginPopupModal("##update", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        const ImVec2 wa = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        const bool failed = m_update.phase == Phase::Available && !m_update.downloadError.empty();
        const float screenH = ImGui::GetIO().DisplaySize.y;
        // (on a small screen the notes give way, so the buttons are in sight)
        const float notesH = std::max(px(80), std::min({ px(300), screenH * 0.4f, screenH - px(16) - m_update.dialogRest }));
        drawBrackets(ImGui::GetWindowDrawList(), wa, { wa.x + ws.x, wa.y + ws.y }, px(14), u32(failed ? color::danger : color::accent), px(2));
        ImGui::PushFont(fonts().heading);
        ImGui::TextUnformatted(tr(failed ? "UPDATE FAILED" : "UPDATE AVAILABLE"));
        ImGui::PopFont();
        ImGui::Dummy({ 1, px(4) });
        const float labelW = px(190);
        readout("NEW VERSION", m_update.release.version + (m_update.release.date.size() >= 10 ? "  (" + m_update.release.date.substr(0, 10) + ")" : ""),
                color::success, labelW);
        readout("YOUR VERSION", VersionLabel(), color::text, labelW);
        ImGui::Dummy({ 1, px(6) });
        if (failed) {
            wrappedText(fonts().body, color::danger, updateMessage(m_update.downloadError));
            wrappedText(fonts().body, color::text2, "The current version was kept.");
        } else {
            ImGui::PushFont(fonts().button);
            ImGui::PushStyleColor(ImGuiCol_Text, vec(color::accent));
            ImGui::TextUnformatted(tr("WHAT'S NEW"));
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { px(14), px(10) });
            ImGui::BeginChild("##notes", { 0, notesH }, true, ImGuiWindowFlags_AlwaysUseWindowPadding);
            for (const NoticeBlock& block : noticeBlocks(m_update.release.notes)) {
                if (block.heading) {
                    ImGui::PushFont(fonts().bodyBold);
                    ImGui::TextUnformatted(block.text.c_str());
                    ImGui::PopFont();
                    continue;
                }
                if (block.bullet) {
                    ImGui::PushFont(fonts().mono);
                    ImGui::PushStyleColor(ImGuiCol_Text, vec(color::accent));
                    ImGui::TextUnformatted(">");
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                    ImGui::SameLine(0, px(10));
                }
                ImGui::PushFont(fonts().caption);
                ImGui::PushStyleColor(ImGuiCol_Text, vec(color::text2));
                ImGui::PushTextWrapPos(0);
                ImGui::TextUnformatted(block.text.c_str());  // (the release's own text: not run through tr)
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        ImGui::Dummy({ 1, px(6) });
        const bool selfUpdate = m_update.install.kind != update::Kind::Unsupported;
        const auto later = [&] {  // Android's installer gives up on this package, or the player on the question
            m_update.phase = Phase::Available;
            (void)update::takeResult();
            ImGui::CloseCurrentPopup();
        };
        if (m_update.phase == Phase::Ready && m_update.installing && m_update.installState != "working") {
            const bool permission = m_update.installState == "permission";
            wrappedText(fonts().body, color::warning,
                        permission ? "Android has to allow this launcher to install its updates. Switch it on for FSW Launcher in the settings that open, then come back."
                                   : "Confirm the update in Android's window.");
            ImGui::Dummy({ 1, px(6) });
            if (hudButton(permission ? "OPEN SETTINGS" : "TRY AGAIN", { px(260), 0 }, Style::Cta)) {
                if (permission) platform::openInstallSetting();
                else m_update.installing = false;
            }
            ImGui::SameLine(0, px(12));
            if (hudButton("LATER", { px(200), 0 }, Style::Normal) || m_back) later();
        } else if (m_update.phase == Phase::Downloading || m_update.phase == Phase::Ready) {
            const uint64_t done = m_update.done->load(), total = m_update.total->load();
            ImGui::PushFont(fonts().mono);
            const std::string line = std::string(tr(m_update.phase != Phase::Ready ? "DOWNLOADING" : platform::phone ? "INSTALLING" : "RESTARTING")) + "  " + formatBytes(done) +
                                     (total ? std::string(" / ") + formatBytes(total) : std::string());
            ImGui::TextUnformatted(line.c_str());
            ImGui::PopFont();
            progressBar(total ? float(double(done) / double(total)) : 0.0f, { ImGui::GetContentRegionAvail().x, px(18) });
            if (m_update.phase == Phase::Ready && !updateBlocker().empty()) wrappedText(fonts().caption, color::warning, updateBlocker());
            if (m_update.phase == Phase::Downloading && hudButton("CANCEL", { px(200), 0 }, Style::Normal)) m_update.cancel->store(true);
        } else if (failed) {
            if (hudButton("TRY AGAIN", { px(220), 0 }, Style::Cta, selfUpdate && updateBlocker().empty())) startUpdateDownload();
            ImGui::SameLine(0, px(12));
            if (hudButton("CLOSE", { px(200), 0 }, Style::Normal)) m_update.downloadError.clear(), ImGui::CloseCurrentPopup();
        } else {
            if (!selfUpdate) {
                wrappedText(fonts().caption, color::warning, updateMessage(m_update.install.reason));
                readout("RELEASE PAGE", update::kReleasesPage, color::text, labelW);
                ImGui::Dummy({ 1, px(6) });
            } else {
                wrappedText(fonts().caption, color::text2, platform::phone
                            ? "The launcher downloads the new version and checks it, then Android installs it and closes the launcher. "
                              "Open it again afterwards. Your game, saves and settings stay as they are."
                            : "The launcher downloads the new version, checks it and restarts. Your game, saves and settings stay as they are.");
                const std::string blocker = updateBlocker();
                if (!blocker.empty()) wrappedText(fonts().caption, color::warning, blocker);
                ImGui::Dummy({ 1, px(6) });
                if (hudButton("UPDATE NOW", { px(240), 0 }, Style::Cta, blocker.empty())) startUpdateDownload();
                ImGui::SameLine(0, px(12));
            }
            if (hudButton("LATER", { px(200), 0 }, Style::Normal)) ImGui::CloseCurrentPopup();
        }
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
        if (!failed) m_update.dialogRest = ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + px(20) - notesH;
        if (m_back && m_update.phase != Phase::Downloading && m_update.phase != Phase::Ready) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

// Settings > UPDATES: the check at start (on / off), this version, CHECK FOR UPDATES and what it found.
void App::updatesSection() {
    using Phase = Updates::Phase;
    settingLabel("Check for updates at start",
                 "The launcher looks for a newer release on GitHub when it starts.");
    {
        int on = m_settings.checkUpdates ? 1 : 0;
        ImGui::SetNextItemWidth(std::min(px(420), ImGui::GetContentRegionAvail().x));
        const char* items[] = { "Off", "On" };
        if (ImGui::BeginCombo("##checkupdates", tr(items[on]))) {
            for (int i = 0; i < 2; ++i)
                if (listRow((std::string(tr(items[i])) + "##u" + std::to_string(i)).c_str(), i == on) && i != on) {
                    m_settings.checkUpdates = i == 1;
                    saved(launcher::saveLauncherSettings(m_settings), "Settings saved.");
                }
            ImGui::EndCombo();
        }
    }
    readout("VERSION", VersionLabel(), color::text, px(230));
    if (m_update.install.kind == update::Kind::Unsupported) wrappedText(fonts().caption, color::text2, updateMessage(m_update.install.reason));
    ImGui::Dummy({ 1, px(4) });
    const bool busy = m_update.phase == Phase::Checking || m_update.phase == Phase::Downloading || m_update.phase == Phase::Ready;
    if (hudButton(m_update.phase == Phase::Checking ? "CHECKING..." : "CHECK FOR UPDATES", { px(300), 0 }, Style::Normal, !busy))
        startUpdateCheck(true);
    if (m_update.phase == Phase::Available || m_update.phase == Phase::Downloading || m_update.phase == Phase::Ready) {
        ImGui::SameLine(0, px(12));
        if (hudButton("SHOW UPDATE", { px(260), 0 }, Style::Cta)) m_update.openDialog = true;
    }
    switch (m_update.phase) {
    case Phase::UpToDate: wrappedText(fonts().caption, color::success, "You have the latest version."); break;
    case Phase::Available: wrappedText(fonts().caption, color::success, std::string(tr("A new version is available:")) + " " + m_update.release.version); break;
    case Phase::Failed:
        wrappedText(fonts().caption, color::danger, std::string(tr("Could not check for updates.")) + " " + updateMessage(m_update.error));
        break;
    default: break;
    }
    ImGui::Dummy({ 1, px(8) });
    if (m_scrollToUpdates > 0) --m_scrollToUpdates, ImGui::SetScrollHereY(1.0f);
}

void App::uninstallPopup() {
    const bool th = m_page == Page::TenHammers;
    const fs::path dir = th ? launcher::thInstallDir(m_settings) : launcher::dataDir(m_settings);
    const auto& manifest = install::installedManifest(dir);
    if (m_confirmUninstall) ImGui::OpenPopup("##uninstall"), m_confirmUninstall = false;
    ImGui::SetNextWindowSize({ std::min(px(560), ImGui::GetIO().DisplaySize.x - px(40)), 0 });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { px(24), px(20) });
    if (ImGui::BeginPopupModal("##uninstall", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        const ImVec2 wa = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        drawBrackets(ImGui::GetWindowDrawList(), wa, { wa.x + ws.x, wa.y + ws.y }, px(14), u32(color::danger), px(2));
        ImGui::PushFont(fonts().heading);
        ImGui::TextUnformatted(tr("UNINSTALL?"));
        ImGui::PopFont();
        if (!platform::folders) {
            wrappedText(fonts().body, color::text2, "Removes the installed game files. Your settings and saves stay.");
        } else {
            wrappedText(fonts().body, color::text2,
                        "Removes the installed game files (" + formatBytes(th ? install::totalBytes(manifest) : m_diskBytes) + ") from " +
                            pathToUtf8(dir) + ". Your settings and other files in the folder stay.");
        }
        ImGui::Dummy({ 1, px(8) });
        if (hudButton("REMOVE", { px(200), 0 }, Style::Danger)) {
            std::string error;
            if (install::uninstall(dir, &error, manifest)) m_status = "Game files removed.", m_statusColor = color::text2;
            else m_status = error, m_statusColor = color::danger;
            if (!th) m_lastVerify.clear();
            m_jobResult.clear();
            refreshInstallState();
            m_focusPrimary = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0, px(12));
        if (hudButton("KEEP", { px(200), 0 }, Style::Normal) || m_back) ImGui::CloseCurrentPopup();
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void App::browserPopup() {
    if (m_browser.open) ImGui::OpenPopup("##browser"), m_browser.open = m_browser.hidden = false;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize({ std::min(px(900), display.x - px(80)), std::min(px(560), display.y - px(80)) });
    ImGui::SetNextWindowPos({ display.x * 0.5f, display.y * 0.5f }, ImGuiCond_Always, { 0.5f, 0.5f });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { px(20), px(18) });
    if (!ImGui::BeginPopupModal("##browser", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PopStyleVar();
        return;
    }
    const ImVec2 wa = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    drawBrackets(ImGui::GetWindowDrawList(), wa, { wa.x + ws.x, wa.y + ws.y }, px(14), u32(color::accent), px(2));
    ImGui::PushFont(fonts().heading);
    ImGui::TextUnformatted(m_browser.folders ? "SELECT FOLDER" : m_browser.target == 4 ? "SELECT VPK" : m_browser.target == 2 ? "SELECT GAME RUNTIME" : m_browser.target == 5 ? "SELECT THE OTHER VERSION" : "SELECT GAME SOURCE");
    ImGui::PopFont();
    std::error_code ec;
    if (m_browser.entries.empty()) {
        // inside a hidden folder (Steam's is ~/.local/share/Steam) the hidden ones are shown too, and so on the way up from it
        for (const fs::path& part : m_browser.dir) m_browser.hidden |= pathToUtf8(part).starts_with('.') && part != ".";
        const bool hidden = m_browser.hidden;
        for (fs::directory_iterator it(m_browser.dir, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            if (name.empty() || (name[0] == '.' && !hidden)) continue;
            const bool dir = it->is_directory(ec);
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (dir || (!m_browser.folders && (m_browser.target == 4 ? ext == ".vpk" : m_browser.target == 2 || ext == ".iso" || ext == ".exe"))) m_browser.entries.push_back(*it);
        }
        std::sort(m_browser.entries.begin(), m_browser.entries.end(), [](const fs::directory_entry& a, const fs::directory_entry& b) {
            std::error_code e;
            const bool da = a.is_directory(e), db = b.is_directory(e);
            return da != db ? da : a.path().filename() < b.path().filename();
        });
    }
    readout("IN", pathToUtf8(m_browser.dir), color::text2, px(50));
    bool close = false;
    fs::path chosen;
    const float footer = ImGui::GetFrameHeightWithSpacing() + px(30);
    ImGui::BeginChild("##list", { 0, -footer }, true);
    ImGui::PushFont(fonts().mono);
    if (m_browser.dir.has_parent_path() && m_browser.dir != m_browser.dir.parent_path()) {
        if (ImGui::Selectable("[..] up one folder")) {
            m_browser.dir = m_browser.dir.parent_path();
            m_browser.entries.clear();
        }
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
    }
    const auto entries = m_browser.entries;
    for (const fs::directory_entry& e : entries) {
        const bool dir = e.is_directory(ec);
        const std::string label = (dir ? "[DIR] " : "      ") + pathToUtf8(e.path().filename());
        if (ImGui::Selectable(label.c_str())) {
            if (dir) {
                m_browser.dir = e.path();
                m_browser.entries.clear();
            } else {
                chosen = e.path();
            }
        }
    }
    ImGui::PopFont();
    ImGui::EndChild();
    if (m_browser.folders || m_browser.target == 0 || m_browser.target == 5 || m_browser.target == 6) {
        if (hudButton("USE THIS FOLDER", { px(260), 0 }, Style::Cta)) chosen = m_browser.target == 1 ? m_browser.dir / "fsw" : m_browser.dir;
        ImGui::SameLine(0, px(12));
    }
    if (hudButton("CANCEL##browser", { px(180), 0 }, Style::Normal)) close = true;
    if (!chosen.empty()) {
        if (m_browser.target == 0) std::snprintf(m_imagePath, sizeof m_imagePath, "%s", pathToUtf8(chosen).c_str());
        else if (m_browser.target == 6) std::snprintf(m_thPath, sizeof m_thPath, "%s", pathToUtf8(chosen).c_str());
        else if (m_browser.target == 5) std::snprintf(m_upgradePath, sizeof m_upgradePath, "%s", pathToUtf8(chosen).c_str());
        else if (m_browser.target == 4) {
            m_vitaResult.clear();
            m_job.startVpk(m_vitaTh, pathFromUtf8(m_vitaOutput), chosen, m_settings);
        }
        else if (m_browser.target == 3) std::snprintf(m_vitaOutput, sizeof m_vitaOutput, "%s", pathToUtf8(chosen).c_str());
        else if (m_browser.target == 1) {
            m_settings.installDir = chosen;
            if (m_settings.installDir == launcher::defaultInstallDir()) m_settings.installDir.clear();
            m_installDirEdit[0] = 0;
            saved(launcher::saveLauncherSettings(m_settings));
            refreshInstallState();
        } else {
            m_settings.runtimePath = chosen;
            m_runtimeEdit[0] = 0;
            saved(launcher::saveLauncherSettings(m_settings));
            refreshInstallState();
        }
        close = true;
    }
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- frame
void App::frame(float width, float height) {
    const ImVec2 a{ 0, 0 }, b{ width, height };
    drawBackground(a, b);
    ImGui::SetNextWindowPos(a);
    ImGui::SetNextWindowSize({ width, height });
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus);
    // (inside what a phone's camera cutout leaves free; the bars' backgrounds go to the edges)
    const float left = m_metrics.left, right = width - m_metrics.right;
    const float topH = m_metrics.top + px(m_compact ? 44 : 60), barTop = height - m_metrics.bottom - px(m_compact ? 32 : 50);
    const float railR = left + std::min(px(m_compact ? 210 : 300), (right - left) * 0.3f);
    // rail
    ImGui::SetCursorScreenPos({ 0, topH });
    ImGui::BeginChild("##rail", { railR, barTop - topH }, false, ImGuiWindowFlags_NavFlattened | ImGuiWindowFlags_NoScrollbar);
    drawRail({ left, topH }, { railR, barTop });
    ImGui::EndChild();
    // page: centred, at most 1500 units wide (32:9 shows the background around it, never a stretched page)
    const float areaW = right - railR;
    const float pageW = std::min(areaW - px(m_compact ? 40 : 80), px(1500));
    const float pageX = railR + (areaW - pageW) * 0.5f;
    ImGui::SetCursorScreenPos({ pageX, topH + px(m_compact ? 16 : 28) });
    ImGui::BeginChild("##page", { pageW, barTop - topH - px(m_compact ? 22 : 44) }, false, ImGuiWindowFlags_NavFlattened);
    switch (m_page) {
    case Page::Fsw: pageFsw(); break;
    case Page::TenHammers: pageTenHammers(); break;
    case Page::Install: pageInstall(); break;
    case Page::Upgrade: pageUpgrade(); break;
    case Page::Vita: pageVita(); break;
    case Page::Settings: pageSettings(); break;
    case Page::About: pageAbout(); break;
    }
    ImGui::EndChild();
    updatePopup();
    // top bar and prompt bar on top of everything in the root window
    ImGui::SetCursorScreenPos({ 0, 0 });
    drawTopBar({ left, m_metrics.top }, { right, topH });
    drawPromptBar({ left, barTop }, { right, height - m_metrics.bottom });
    ImGui::End();
}

void App::updateScale(float logicalW, float logicalH, float rasterScale) {
    float scale, touch = 0;
    m_metrics = platform::metrics();
    if (const float density = m_metrics.density; density > 0) {
        // A phone: sizes in dp, a little smaller than on a computer, times the system's text size, as long as the
        // page keeps enough room.
        const float w = logicalW - m_metrics.left - m_metrics.right, h = logicalH - m_metrics.top - m_metrics.bottom;
        scale = m_settings.uiScalePercent > 0 ? float(m_settings.uiScalePercent) / 100.0f
                                              : std::clamp(std::min(w / 1280.0f, h / 720.0f) / density, 0.82f, 2.0f);
        scale = std::min({ scale * m_metrics.fontScale * density, w / 620.0f, h / 330.0f });
        touch = std::ceil(48 * density);
        m_compact = w / scale < 1100 || h / scale < 620;
    } else if (m_settings.uiScalePercent > 0) scale = float(m_settings.uiScalePercent) / 100.0f;
    else scale = std::clamp(std::floor(std::min(logicalW / 1280.0f, logicalH / 720.0f) * 4.0f) / 4.0f, 1.0f, 3.0f);
    // a Japanese / Korean launcher language adds its glyphs to the atlas (theme.cpp), so a language change rebuilds it
    const std::string language = launcher::l10n::language();
    if (scale == m_scale && touch == theme().touch && rasterScale == m_rasterScale && language == m_fontLanguage) return;
    m_scale = scale;
    m_rasterScale = rasterScale;
    m_fontLanguage = language;
    theme().touch = touch;
    loadFonts(scale, rasterScale, language);
    applyStyle(scale);
    ImGui_ImplOpenGL3_DestroyFontsTexture();
    ImGui_ImplOpenGL3_CreateFontsTexture();
}

static bool initWindowSystem() {
#if defined(__linux__) && !defined(__ANDROID__)
    using namespace fsw::window;
    const auto driver = envValue(std::getenv("FSW_VIDEO_DRIVER"));
    if (driver == "x11" || driver == "wayland") {
        glfwInitHint(GLFW_PLATFORM, driver == "x11" ? GLFW_PLATFORM_X11 : GLFW_PLATFORM_WAYLAND);
        return glfwInit() == GLFW_TRUE;
    }
    if (!driver.empty() && driver != "auto") {
        std::fprintf(stderr, "Unknown FSW_VIDEO_DRIVER for GLFW: %s\n", driver.data());
        return false;
    }
    if (preferX11(envValue(std::getenv("DISPLAY")), driver) && glfwPlatformSupported(GLFW_PLATFORM_X11)) {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
        if (glfwInit()) return true;
    }
    glfwInitHint(GLFW_PLATFORM, GLFW_ANY_PLATFORM);
#endif
    return glfwInit() == GLFW_TRUE;
}

void App::loadImages() {
    m_logoFsw = loadTexture(Asset::LogoFsw);
    m_logoTh = loadTexture(Asset::LogoTenHammers);
    m_logoSpy = loadTexture(Asset::LogoWarriorSpy);
    loadPromptAtlases();
}

int App::run() {
    glfwSetErrorCallback([](int code, const char* text) { std::fprintf(stderr, "GLFW error %d: %s\n", code, text); });
    if (!initWindowSystem()) {
        std::fprintf(stderr, "Cannot open a window (no display?). The headless commands work without one: fsw-launcher --help\n");
        return 4;
    }
#if defined(__linux__) && !defined(__ANDROID__)
    std::fprintf(stderr, "launcher: window system %s\n", glfwGetPlatform() == GLFW_PLATFORM_X11 ? "X11" : "Wayland");
#endif
#ifdef __APPLE__
    // NSOpenGL offers 3.2 and 4.1 core. The launcher's shaders require GLSL 330.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#else
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
#endif
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (screenshotMode()) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "fsw-launcher");
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "fsw-launcher");
    m_window = glfwCreateWindow(screenshotMode() ? 320 : 1280, screenshotMode() ? 200 : 760, "FSW Launcher", nullptr, nullptr);
    if (!m_window) {
        glfwTerminate();
        return 4;
    }
    glfwSetWindowSizeLimits(m_window, 960, 600, GLFW_DONT_CARE, GLFW_DONT_CARE);
    // the app icon (X11 / Windows; Wayland takes it from fsw-launcher.desktop and the hicolor theme)
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND && glfwGetPlatform() != GLFW_PLATFORM_COCOA) {
        const std::vector<Pixels> icons = windowIcons();
        std::vector<GLFWimage> images;
        for (const Pixels& p : icons)
            images.push_back({ p.width, p.height, const_cast<unsigned char*>(p.rgba.data()) });
        if (!images.empty()) glfwSetWindowIcon(m_window, int(images.size()), images.data());
    }
    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(1);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
        std::fprintf(stderr, "OpenGL 3.3 is not available.\n");
        return 4;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    Input::instance().attach(m_window);
    ImGui_ImplGlfw_InitForOpenGL(m_window, true);
    ImGui_ImplOpenGL3_Init(platform::phone ? "#version 300 es" : "#version 330");

    loadImages();

    m_settings = launcher::loadLauncherSettings();
    launcher::l10n::setLanguage(launcher::launcherLanguage(m_settings));
    launcher::migrateInstall(m_settings);  // an older launcher's per-release folder becomes the one install
    m_game = loadGame();
    std::error_code ec;
    if (fs::status(launcher::gameIniPath(), ec).type() == fs::file_type::not_found) launcher::saveGameSettings(m_game);  // the runtime finds every key
    refreshInstallState();
    prepareIfNeeded();
    if (!m_settings.lastImage.empty()) std::snprintf(m_imagePath, sizeof m_imagePath, "%s", pathToUtf8(m_settings.lastImage).c_str());
    // the self-update: what the last one did, its leftovers, then (release packages, unless turned off) the check
    m_update.install = update::detectInstall();
    // (screenshots: only with a test update server, tools/release/test_update.py; the shot waits for the check)
    const char* testServer = std::getenv(update::kApiUrlEnv);
    if (!screenshotMode() || (testServer && *testServer)) {
        if (const auto result = update::takeResult()) {
            m_status = result->ok ? std::string(tr("Launcher updated to")) + " " + result->version
                                  : std::string(tr("The update failed. The previous version was kept.")) + " " + updateMessage(result->message);
            m_statusColor = result->ok ? color::success : color::danger;
        }
        update::cleanup(m_update.install);
        if (m_settings.checkUpdates && update::checksAllowed()) startUpdateCheck(false);
    }

    // screenshot hook
    GLuint fbo = 0, colorTex = 0;
    int frames = 0, shotFrames = 0;
    if (screenshotMode()) {
        if (!m_options.iso.empty()) std::snprintf(m_imagePath, sizeof m_imagePath, "%s", m_options.iso.c_str());
        if (m_options.page.starts_with("tenhammers-")) m_options.page.erase(0, 11), m_upgradeTh = true;
        const std::string& page = m_options.page;
        if (page == "tenhammers") m_page = Page::TenHammers;
        else if (page == "install" || page == "install-progress" || page == "install-packing" || page == "install-preparing" || page == "install-live") m_page = Page::Install;
        else if (page == "upgrade" || page == "upgrade-run" || page == "upgrade-result") {
            m_page = Page::Upgrade;
            std::snprintf(m_upgradePath, sizeof m_upgradePath, "%s", m_options.iso.c_str());
        } else if (page == "vita" || page == "vita-th") m_page = Page::Vita, m_vitaTh = page == "vita-th";
        else if (page == "settings") m_page = Page::Settings;
        else if (page == "settings-updates") {
            // fixture: Settings scrolled to UPDATES after a check that found a new release (nothing is downloaded)
            m_page = Page::Settings;
            m_scrollToUpdates = 4;
            const char* testServer = std::getenv(update::kApiUrlEnv);
            if (!testServer || !*testServer) {
                m_update.release.version = "0.2.0";
                m_update.phase = Updates::Phase::Available;
            }
        } else if (page == "about") m_page = Page::About;
        else if (page.starts_with("update")) {
            // fixture: the update dialog over the Settings page (update: a new release; update-progress: its download
            // part way; update-failed: a download that did not match its SHA-256). Nothing is downloaded.
            m_page = Page::Settings;
            m_update.release.version = "0.2.0";
            m_update.release.date = "2026-12-20T12:00:00Z";
            m_update.release.notes = "## 0.2.0\n\n### New\n\n- The launcher updates itself (Linux AppImage, Windows portable)\n"
                                     "- Settings > Updates: check at start on or off, CHECK FOR UPDATES\n\n### Fixed\n\n"
                                     "- Squad orders in chapter 3 on the PS2 USA data\n";
            m_update.install.kind = update::Kind::AppImage;
            m_update.phase = Updates::Phase::Available;
            m_update.openDialog = true;
            if (page == "update-progress") {
                m_update.phase = Updates::Phase::Downloading;
                m_update.total->store(48u << 20);
                m_update.done->store(19u << 20);
            } else if (page == "update-failed") {
                m_update.downloadError = "The download is damaged (its SHA-256 does not match the release). Nothing was changed.";
            }
        }
        if (page == "install-progress") {
            // fixture: the extraction panel part way (nothing runs; the numbers are typical of a local SSD)
            install::Progress p;
            p.phase = install::Progress::Phase::Copying;
            p.bytesTotal = install::totalBytes();
            p.bytesDone = uint64_t(double(p.bytesTotal) * 0.62);
            p.fileCount = install::defaultManifest().files.size();
            p.fileIndex = 4;
            p.file = "BOLT/MMIVIDEF.BLT";
            m_job.showFixture(Job::Kind::Install, p, 7.4);
        } else if (page == "install-preparing") {
            install::Progress p;
            p.preparing = true;
            p.phase = install::Progress::Phase::Copying;
            p.bytesTotal = p.fileCount = 15;
            p.bytesDone = p.fileIndex = 7;
            p.file = "Chapters/Chapter4_2.PAK";
            m_job.showFixture(Job::Kind::Install, p, 4.0);
        } else if (page == "install-packing") {
            // fixture: the pack step that ends an install, part way
            install::Progress p;
            p.packing = true;
            p.phase = install::Progress::Phase::Copying;
            p.bytesTotal = install::totalBytes();
            p.bytesDone = uint64_t(double(p.bytesTotal) * 0.41);
            p.fileCount = install::defaultManifest().files.size();
            p.file = "FSW.BLT";
            m_job.showFixture(Job::Kind::Install, p, 21.0);
            m_job.setPackAfter(true);
        }
        const Device device = m_options.device == "keyboard" ? Device::Keyboard : m_options.device == "mouse" ? Device::Mouse : Device::Pad;
        Input::instance().forceDevice(device, m_options.device == "steam-controller" ? Family::SteamController : Family::Xbox);
        glGenTextures(1, &colorTex);
        glBindTexture(GL_TEXTURE_2D, colorTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_options.width, m_options.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::fprintf(stderr, "Cannot render %dx%d offscreen.\n", m_options.width, m_options.height);
            return 4;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        shotFrames = 8;
    }

    int exitCode = 0;
    bool windowAway = false, wasVisible = false;
    GLFWmonitor* fullscreenMonitor = nullptr;  // (full screen before it stepped aside for the game)
    GLFWvidmode fullscreenMode{};
    while (!glfwWindowShouldClose(m_window)) {
        // Pads are polled, not events: with one connected, run at the display rate (vsync paces the swap) so the
        // focus follows the D-pad / stick without lag; otherwise wait for keyboard / mouse events.
        if (screenshotMode()) glfwPollEvents();
        else if (windowAway) glfwWaitEventsTimeout(0.1);
        else if (m_job.busy() || Input::instance().padPresent() || m_touchScroll.moving()) glfwWaitEventsTimeout(1.0 / 120.0);
        else if (GImGui->InputEventsQueue.Size) glfwPollEvents();  // (a frame takes only one press or letter of a key)
        else glfwWaitEventsTimeout(0.25);
        pollJob();
        pollPlay();
        pollUpdate();
        // (the system may close the launcher behind its file picker: the choice then reaches a new launcher)
        if (m_page != Page::Install && m_page != Page::Upgrade && m_page != Page::TenHammers && takePicked(m_imagePath)) {
            const bool th = install::checkDisc(pathFromUtf8(m_imagePath), install::thManifest()).kind == install::DiscCheck::Kind::Supported;
            if (th) std::snprintf(m_thPath, sizeof m_thPath, "%s", m_imagePath), *m_imagePath = 0;
            goTo(th ? Page::TenHammers : Page::Install);
        }
        if (const bool awake = m_job.busy() || m_update.phase == Updates::Phase::Downloading; awake != m_awake)
            platform::keepAwake(m_awake = awake);

        // While the game runs the launcher steps aside (hidden, no input read: the pad belongs to the game) and comes
        // back when it quits, like SafeHouse's launcher. GLFW doesn't hide a full screen window, so it leaves full
        // screen first and goes back to it on return.
        if (!screenshotMode() && m_playing && !windowAway) {
            wasVisible = glfwGetWindowAttrib(m_window, GLFW_VISIBLE) || glfwGetWindowAttrib(m_window, GLFW_ICONIFIED);
            if (wasVisible) {
                fullscreenMonitor = glfwGetWindowMonitor(m_window);
                const GLFWvidmode* mode = fullscreenMonitor ? glfwGetVideoMode(fullscreenMonitor) : nullptr;
                if (mode) {
                    fullscreenMode = *mode;
                    int x = 0, y = 0;
                    glfwGetMonitorPos(fullscreenMonitor, &x, &y);
                    glfwSetWindowMonitor(m_window, nullptr, x, y, mode->width, mode->height, GLFW_DONT_CARE);
                } else {
                    fullscreenMonitor = nullptr;
                }
                glfwHideWindow(m_window);
            }
            windowAway = true;
        }
        if (windowAway) {
            if (m_playing) continue;
            if (wasVisible) {
                if (glfwGetWindowAttrib(m_window, GLFW_ICONIFIED)) glfwRestoreWindow(m_window);
                glfwShowWindow(m_window);
                if (fullscreenMonitor)
                    glfwSetWindowMonitor(m_window, fullscreenMonitor, 0, 0, fullscreenMode.width, fullscreenMode.height,
                                         fullscreenMode.refreshRate);
                fullscreenMonitor = nullptr;
                glfwFocusWindow(m_window);
            }
            windowAway = false;
            Input::instance().resync();
        }

        int fbW = 0, fbH = 0, winW = 0, winH = 0;
        glfwGetFramebufferSize(m_window, &fbW, &fbH);
        glfwGetWindowSize(m_window, &winW, &winH);
        if (screenshotMode()) fbW = winW = m_options.width, fbH = winH = m_options.height;
        if (fbW <= 0 || fbH <= 0) continue;
        if (platform::takeContextLost()) {
            ImGui_ImplOpenGL3_DestroyDeviceObjects();
            loadImages();
            m_scale = 0;  // (the fonts too)
        }
        updateScale(float(winW), float(winH), winW > 0 ? float(fbW) / float(winW) : 1.0f);

        ImGui_ImplOpenGL3_NewFrame();
        // (ImGui's GLFW backend would also feed GLFW joystick 1; Input feeds the pad used last instead)
        io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
        ImGui_ImplGlfw_NewFrame();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        if (screenshotMode()) {
            io.DisplaySize = { float(m_options.width), float(m_options.height) };
            io.DisplayFramebufferScale = { 1, 1 };
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        }
        const PadEdges pad = Input::instance().update(int(m_settings.prompts));
        if (Input::instance().lastDevice() != Device::Mouse) GImGui->NavDisableHighlight = false;  // the button in brackets takes the first A or Enter, not only after an arrow
        const bool popupBefore = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        ImGui::NewFrame();
        if (screenshotMode() && Input::instance().lastDevice() != Device::Mouse) {
            // show the focus as after pad / keyboard use
            ImGuiContext& g = *GImGui;
            g.NavDisableHighlight = false;
            g.NavDisableMouseHover = true;
        }

        // page switching and back
        // (Back closes an open list in NewFrame: it is not Back for the page too)
        const bool popup = popupBefore || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        m_back = platform::phone && (pad.back || escape);
        if (!popup && !io.WantTextInput) {
            Page order[5] = { Page::Fsw };
            int count = 1, index = 0;
            order[count++] = Page::TenHammers;
            if (platform::vita) order[count++] = Page::Vita;
            for (Page p : { Page::Settings, Page::About }) order[count++] = p;
            for (int i = 0; i < count; ++i)
                if (order[i] == (m_page == Page::Install || m_page == Page::Upgrade ? Page::Fsw : m_page)) index = i;
            const bool prev = pad.lb || ImGui::IsKeyPressed(ImGuiKey_PageUp, false);
            const bool next = pad.rb || ImGui::IsKeyPressed(ImGuiKey_PageDown, false);
            const bool installRunning = m_job.busy() && m_job.kind() == Job::Kind::Install && m_page == Page::Install;
            if (prev && !installRunning) goTo(order[(index + count - 1) % count]);
            if (next && !installRunning) goTo(order[(index + 1) % count]);
            if ((pad.back || escape) && m_page != Page::Fsw && !installRunning) goTo(Page::Fsw);
            else if (escape && m_page == Page::Fsw) platform::background();
        }

        frame(io.DisplaySize.x, io.DisplaySize.y);
        m_touchScroll.update();
        ImGui::Render();
        if (screenshotMode()) glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, fbW, fbH);
        glClearColor(0.047f, 0.059f, 0.035f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (screenshotMode()) {
            bool pending = m_page == Page::Install && (m_checkFuture.valid() || m_checkedPath != m_imagePath) && frames < 2000;
            if (m_update.phase == Updates::Phase::Checking && frames < 20000) pending = true, glfwWaitEventsTimeout(0.01);
            if (m_options.page == "upgrade-live" || m_options.page == "upgrade-done") {
                // UPGRADE from the window's own code path: shot part way through the pack (live; closing the window
                // then cancels it and the plain files stay) or once it finished (done: PLAY again)
                if (!m_job.busy() && !m_job.finished() && m_jobResult.empty() && m_state.kind == install::VerifyReport::Kind::Ok &&
                    m_format == install::InstallFormat::Plain)
                    startUpgrade();
                const install::Progress p = m_job.progress();
                const bool halfway = m_job.busy() && p.bytesTotal && p.bytesDone * 5 >= p.bytesTotal * 2;
                pending = (m_options.page == "upgrade-live" ? !halfway && m_job.busy() : m_job.busy() || m_job.finished()) &&
                          frames < 200000;
                if (pending) glfwWaitEventsTimeout(0.01);
            }
            if (m_options.page == "repair-done") {
                // REPAIR on the game page from its own code path (startRepair), shot once it finished
                if (!m_job.busy() && !m_job.finished() && m_jobResult.empty() && m_page == Page::Fsw &&
                    m_state.kind != install::VerifyReport::Kind::NotInstalled)
                    startRepair();
                pending = (m_job.busy() || m_job.finished() || (m_page == Page::Fsw && m_jobResult.empty())) && frames < 400000;
                if (pending) glfwWaitEventsTimeout(0.01);
            }
            if (m_options.page.starts_with("upgrade") && m_page == Page::Upgrade) {
                // the upgrade page from its own code path: the preview (upgrade), part way through a real upgrade
                // (upgrade-run; closing the window cancels it), or its result summary (upgrade-result)
                const bool started = m_job.busy() || m_job.finished() || !m_resultLines.empty() || !m_jobResult.empty();
                const bool previewing = !started && (m_previewFuture.valid() || m_previewPath != m_upgradePath);
                if (m_options.page != "upgrade" && !previewing && !m_job.busy() && !m_job.finished() && m_resultLines.empty() &&
                    m_jobResult.empty() && m_preview.worthwhile())
                    startUpgradeWith();
                const install::Progress p = m_job.progress();
                const bool halfway = m_job.busy() && p.bytesTotal && p.bytesDone * 5 >= p.bytesTotal * 2;
                pending = previewing ||
                          (m_options.page == "upgrade-run" ? m_job.busy() && !halfway
                           : m_options.page == "upgrade-result" ? (m_job.busy() || m_job.finished() || (m_resultLines.empty() && m_jobResult.empty()))
                                                                : false);
                pending = pending && frames < 400000;
                if (pending) glfwWaitEventsTimeout(0.01);
            }
            if (m_options.page == "install-live") {
                // a real install from the window's own code path, shot part way; closing the window then cancels it
                if (!pending && !m_job.busy() && !m_job.finished() && m_jobResult.empty() &&
                    m_check.kind == install::DiscCheck::Kind::Supported)
                    startInstall();
                const install::Progress p = m_job.progress();
                const bool halfway = m_job.busy() && p.bytesTotal && p.bytesDone * 5 >= p.bytesTotal * 2;
                pending = !halfway && !m_job.finished() && frames < 20000;
                if (pending) glfwWaitEventsTimeout(0.01);
            }
            if (++frames >= shotFrames && !pending) {
                std::vector<unsigned char> pixels(size_t(fbW) * fbH * 4);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, fbW, fbH, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                for (int y = 0; y < fbH; ++y)  // opaque
                    for (int x = 0; x < fbW; ++x) pixels[(size_t(y) * fbW + x) * 4 + 3] = 255;
                stbi_flip_vertically_on_write(1);
                if (!stbi_write_png(m_options.screenshot.c_str(), fbW, fbH, 4, pixels.data(), fbW * 4)) {
                    std::fprintf(stderr, "Cannot write %s\n", m_options.screenshot.c_str());
                    exitCode = 4;
                } else {
                    std::printf("wrote %s (%dx%d)\n", m_options.screenshot.c_str(), fbW, fbH);
                }
                break;
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        } else {
            glfwSwapBuffers(m_window);
        }
    }
    if (m_job.busy()) m_job.cancel();  // closing the window cancels an install (no marker is written)
    install::Result r;
    m_job.collect(&r, nullptr);
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (colorTex) glDeleteTextures(1, &colorTex);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(m_window);
    glfwTerminate();
    // a checked download: the swap (Linux) or the helper (Windows), then the launcher starts again
    if (m_update.plan && m_restartForUpdate) update::finish(*m_update.plan, true);
    else if (m_update.phase == Updates::Phase::Downloading) {
        m_update.cancel->store(true);  // (closing the window cancels a download; the staging folder is removed)
        try {
            (void)m_update.download.get();
        } catch (...) {
        }
    }
    return exitCode;
}
}  // namespace

int runApp(const std::vector<std::string>& args) {
    Options options;
    for (size_t i = 0; i < args.size(); ++i) {
        auto next = [&]() -> std::string { return i + 1 < args.size() ? args[++i] : std::string(); };
        const std::string& a = args[i];
        if (a == "--screenshot") options.screenshot = next();
        else if (a == "--page") options.page = next();
        else if (a == "--device") options.device = next();
        else if (a == "--iso") options.iso = next();
        else if (a == "--size") {
            const std::string s = next();
            if (std::sscanf(s.c_str(), "%dx%d", &options.width, &options.height) != 2 || options.width < 320 || options.height < 200 ||
                options.width > 16384 || options.height > 16384) {
                std::fprintf(stderr, "bad --size %s (WxH)\n", s.c_str());
                return 2;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s (fsw-launcher --help)\n", a.c_str());
            return 2;
        }
    }
    App app(options);
    return app.run();
}
}  // namespace fsw::ui
