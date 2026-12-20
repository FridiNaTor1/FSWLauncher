#include "ui/multiplayer.h"
#include "network/compat.h"
#include "assets/vfs.h"
#include "game/players.h"
#include "ui/online_menu.h"
#include "ui/profile.h"

#include "import/pc/files.h"
#include "interface/crc.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "ui/ui_menu.h"
#include "network/warriorspy.h"
#include "network/adhoc.h"
#include "mmi/system.h"

#include <charconv>

namespace ui {

namespace {
// The new submenu inherits its button art, type and sounds from the install's
// Multiplayer entry. Keep the native labels separate from the disc's text IDs.
struct ModeButton final : CUIFunctionalButton {
    explicit ModeButton(const CUIFunctionalButton& style) : CUIFunctionalButton(style) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<ModeButton>(*this); }
    void Render() override { RenderLabel(label); }
    const char16_t* label = nullptr;
};
}

// ConfirmedLoadLiveMenus 0x1c5670 goes straight to account selection.
// GSEndCreate and CLiveLogon::Login probe availability on submission.
void OpenWarriorSpy() {
    auto* menu = MenuManager()->GetCurrMenu();
    if (!menu) return;
    if (auto* online = dynamic_cast<CUIFunctionalButton*>(menu->FindControl(CalcStrCRC("Online"))))
        OpenOnlineAccount(*online, fsw::warriorspy::titleKey);
}

// Two nearby handhelds without a server: the same lobby, host and join
// menus as WarriorSpy without the account screens (network/adhoc.h).
void OpenAdhoc() {
    auto* menu = MenuManager()->GetCurrMenu();
    if (!menu) return;
    if (auto* entry = dynamic_cast<CUIFunctionalButton*>(menu->FindControl(CalcStrCRC("AdHoc"))))
        OpenOnlineAccount(*entry, {}, true);
}

// LAN: the original's system link (LoadLink 0x1c5798's LinkMenu, hidden on PAL), on every platform, with the
// online menus' lobby, host, join and staging screens and no server (network/lan.h).
void OpenLan() {
    auto* menu = MenuManager()->GetCurrMenu();
    if (!menu) return;
    if (auto* entry = dynamic_cast<CUIFunctionalButton*>(menu->FindControl(CalcStrCRC("Lan"))))
        OpenOnlineAccount(*entry, {}, false, true);
}

bool OnlineMissionAvailable(uint32_t missionCRC) {
    const auto* missions = CUIMissionDataManager::Get();
    if (missions->GetMissionIndex(missionCRC) >= missions->Count()) return false;
    const char* name = InvertCRC(missionCRC);
    if (!name) return false;
    const auto path = GetPakFilePath(name);
    if (fsw::pc::installed()) {
        const auto file = fsw::pc::filePath(path);
        const auto size = file.empty() ? std::nullopt : fsw::assets::FileSize(file);
        return size && *size > 0;
    }
    // LoadLevel opens both members on archive installs. Do not assume that
    // every optional mission in the metadata was installed.
    auto present = [](const std::string& logical) {
        FSWFILE file;
        return file.Open(DirectStreamPath(logical.c_str()).c_str(), "r") && file.GetFileSize() > 0;
    };
    return present(path) && present(PtrPathForPak(path.c_str()));
}

std::vector<uint32_t> HostMissions() {
    std::vector<uint32_t> choices;
    const auto* missions = CUIMissionDataManager::Get();
    for (unsigned i = 0; i < missions->Count(); ++i) {
        const auto crc = missions->At(i).crc;
        if (OnlineMissionAvailable(crc)) choices.push_back(crc);
    }
    return choices;
}

uint32_t AdvertisedMission(std::string_view map) {
    // WarriorSpy's map field starts with a signed decimal level CRC.
    const auto comma = map.find(',');
    if (!comma || comma == map.npos) return 0;
    int32_t crc = 0;
    const auto end = map.data() + comma;
    const auto parsed = std::from_chars(map.data(), end, crc);
    return parsed.ec == std::errc{} && parsed.ptr == end ? uint32_t(crc) : 0;
}

int AdvertisedDifficulty(std::string_view map) {
    // Skip signed mission CRC and headset. The description may contain commas.
    for (int field = 0; field < 2; ++field) {
        const auto comma = map.find(',');
        if (!comma || comma == map.npos) return -1;
        map.remove_prefix(comma + 1);
    }
    if (map.size() < 2 || map[1] != ',' || map.front() < '0' || map.front() > '2') return -1;
    return map.front() - '0';
}

bool CanJoinMission(std::string_view map) {
    return AdvertisedDifficulty(map) >= 0 && OnlineMissionAvailable(AdvertisedMission(map));
}

std::optional<fsw::game::SessionGameplay> AdvertisedGameplay(std::string_view map) {
    // the last ",go=" (the description before it may hold anything); its digits end at the next comma or the end
    const auto at = map.rfind(",go=");
    if (at == map.npos) return std::nullopt;
    auto digits = map.substr(at + 4);
    digits = digits.substr(0, digits.find(','));
    unsigned bits = 0;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), bits);
    if (digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size()) return std::nullopt;
    return fsw::game::DecodeGameplay(bits);
}

std::string GameplayField() {
    return ",pv=" + std::to_string(fsw::coop::protocolVersion) +
           ",go=" + std::to_string(fsw::game::EncodeGameplay(fsw::game::Gameplay(fsw::game::Options())));
}

namespace {
// The map without its last `key` field (",go=", ",pv="): the field runs to the next comma or the end.
std::string WithoutField(std::string_view map, std::string_view key) {
    const auto at = map.rfind(key);
    if (at == map.npos) return std::string(map);
    const auto end = map.find(',', at + 1);
    return std::string(map.substr(0, at)) + std::string(end == map.npos ? std::string_view{} : map.substr(end));
}
}

std::string WithoutGameplay(std::string_view map) {
    return WithoutField(WithoutField(map, ",go="), ",pv=");
}

uint32_t AdvertisedProtocol(std::string_view map) {
    // the last ",pv=" before ",go=" (the description before them may hold anything)
    const auto go = map.rfind(",go=");
    const auto at = map.substr(0, go).rfind(",pv=");
    if (at == map.npos) return 0;
    auto digits = map.substr(at + 4);
    digits = digits.substr(0, digits.find(','));
    uint32_t value = 0;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value);
    return digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() ? 0 : value;
}

std::u16string_view JoinRestriction(std::string_view map) {
    const auto protocol = AdvertisedProtocol(map);
    if (protocol < fsw::coop::protocolVersion) return u"Host has an older game version";
    if (protocol > fsw::coop::protocolVersion) return u"Host has a newer game version";
    return CanJoinMission(map) ? u"" : u"Mission unavailable";
}

void TakeRoomGameplay(std::string_view map) {
    if (const auto host = AdvertisedGameplay(map)) {
        fsw::game::TakeHostGameplay(*host);
        MMI::BootLog("Co-op: the host's gameplay options (go=%u)", fsw::game::EncodeGameplay(*host));
    }
}

#ifndef __vita__
namespace {

struct SplitChoice final : CUIFunctionalButton {
    explicit SplitChoice(const CUIFunctionalButton& source) : CUIFunctionalButton(source) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<SplitChoice>(*this); }
    std::vector<std::u16string> labels;
    size_t index = 0;
    bool ProcessMessage(const CUIMessage& m) override {
        if (labels.size() > 1 && (m.msg == kMsgA || m.msg == kMsgLeft || m.msg == kMsgRight)) {
            index = (index + (m.msg == kMsgLeft ? labels.size() - 1 : 1)) % labels.size();
            PlaySound(activatedSound);
            return true;
        }
        return CUIFunctionalButton::ProcessMessage(m);
    }
    void Render() override { RenderLabel(labels[index].c_str()); }
};
}

void OpenSplit(const CUIFunctionalButton& source) {
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC("SplitMenu"));
    menu->backMenu = CalcStrCRC("MultiplayerMenu");
    const auto choices = HostMissions();
    std::vector<std::u16string> missions;
    auto* data = CUIMissionDataManager::Get();
    for (auto crc : choices) {
        const auto& chapter = data->At(data->GetMissionIndex(crc));
        missions.emplace_back(chapter.name);
        if (missions.back().empty())
            for (auto c : chapter.shortName) if (c) missions.back().push_back(c);
    }
    if (missions.empty()) missions.emplace_back(u"No missions installed");
    auto* profiles = CProfileManager::Get();
    std::vector<std::u16string> controls{u"P2 controls   /   Same as P1"};
    for (int i = 0; i < profiles->GetProfileCount(); ++i) {
        if (i == profiles->GetCurrentProfileIdx()) continue;
        controls.emplace_back(u"P2 controls   /   ");
        for (unsigned char c : profiles->Profile(i).name) if (c) controls.back().push_back(c);
    }
    const char* names[] = {"SplitMission", "SplitPads", "SplitLayout", "SplitProfile", "SplitStart", "SplitBack"};
    std::vector<std::u16string> rows[] = {
        std::move(missions),
        {u"P1 Pad 1   /   P2 Pad 2", u"P1 Keyboard + Mouse   /   P2 Pad 1", u"P1 Pad 2   /   P2 Pad 1"},
        {u"Layout   /   Auto", u"Layout   /   Side by side", u"Layout   /   Top and bottom"},
        std::move(controls), {u"Deploy"}, {u"Back"}};
    // (QoL: the captions in the current language, main/menu_text.h; measured below as drawn)
    for (auto& row : rows)
        for (auto& label : row) label = fsw::menutext::Tr(label);
    const auto type = CalcStrCRC("OCRAEXT12");
    float width = source.width;
    if (const auto font = FontSysGetFont(type); font.font)
        for (const auto& row : rows)
            for (const auto& label : row)
                width = std::max(width, ConvertPixelWidth(TextWidth(*font.font, label.c_str())) + source.height);
    constexpr int count = int(std::size(names));
    for (int i = 0; i < count; ++i) {
        auto button = std::make_unique<SplitChoice>(source);
        button->menu = menu.get();
        button->crc = CalcStrCRC(names[i]);
        button->labels = std::move(rows[i]);
        button->image.Load("SHELL_Launch_Button.tga");
        button->highlightImage.Load("SHELL_Launch_Button_Selected.tga");
        button->font = type;
        button->enabled = i == 3 ? button->labels.size() > 1 : !choices.empty() || (i != 0 && i != 4);
        button->function = i == 4 ? CalcStrCRC("SPLIT_DEPLOY") : i == 5 ? CalcStrCRC("GO_BACK") : 0;
        button->focused = button->pressed = button->posAnimation = false;
        button->upControl = CalcStrCRC(names[(i + count - 1) % count]);
        button->downControl = CalcStrCRC(names[(i + 1) % count]);
        button->width = width;
        button->xPos = (1 - width / kScreenW) / 2;
        button->yPos = .5f + (float(i) - count * .5f) * button->height / kScreenH;
        button->SetPos(button->xPos, button->yPos);
        menu->controls.emplace_back(button->crc, std::move(button));
    }
    auto* first = menu->controls[choices.empty() ? 1 : 0].second.get();
    menu->defaultControl = first->crc;
    menu->SetFocusControl(first);
    MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
}

uint32_t SelectSplitMission() {
    auto* menu = MenuManager()->GetCurrMenu();
    if (!menu || menu->Crc() != CalcStrCRC("SplitMenu")) return 0;
    auto selected = [&](const char* row) {
        return static_cast<SplitChoice*>(menu->FindControl(CalcStrCRC(row)))->index;
    };
    const auto missions = HostMissions();
    const auto index = selected("SplitMission");
    if (index >= missions.size()) return 0;
    fsw::coop::controllers = fsw::coop::Controllers(selected("SplitPads"));
    fsw::coop::layout = fsw::render::SplitLayout(selected("SplitLayout"));
    int profile = int(selected("SplitProfile")) - 1;
    if (profile >= CProfileManager::Get()->GetCurrentProfileIdx()) ++profile;
    fsw::coop::splitProfile = profile;
    return missions[index];
}

#endif
void OpenMultiplayer(const CUIFunctionalButton& source) {
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC("MultiplayerMenu"));
    menu->backMenu = CalcStrCRC("MainMenu");
    struct Row {
        const char* name;
        const char* action;
        const char16_t* label;  // (translated by main/menu_text.h)
    };
    // Owner, 2026-12-15: Vita = Online, LAN, Ad Hoc (no split screen);
    // desktop / Android = Online, Split Screen, LAN. Ad hoc shows on desktop
    // only for development (FSW_DEV_ADHOC).
    std::vector<Row> rows = {{"Online", "OPEN_WARRIORSPY", u"Online"}};
#ifndef __vita__
    rows.push_back({"Splitscreen", "OPEN_SPLIT", u"Split Screen"});
#endif
    rows.push_back({"Lan", "OPEN_LAN", u"LAN"});
    if (fsw::adhoc::Available()) rows.push_back({"AdHoc", "OPEN_ADHOC", u"Ad Hoc"});
    rows.push_back({"Back", "GO_BACK", u"Back"});
    float width = source.width;
    if (const auto font = FontSysGetFont(source.font); font.font) {
        for (const auto& row : rows)
            width = std::max(width, ConvertPixelWidth(TextWidth(*font.font, fsw::menutext::Tr(row.label))) + source.height);
    }
    const int count = int(rows.size());
    for (int i = 0; i < count; ++i) {
        auto button = std::make_unique<ModeButton>(source);
        button->menu = menu.get();
        button->crc = CalcStrCRC(rows[i].name);
        button->label = fsw::menutext::Tr(rows[i].label);
        button->enabled = rows[i].action != nullptr;
        button->function = button->enabled ? CalcStrCRC(rows[i].action) : 0;
        button->focused = button->pressed = button->posAnimation = false;
        button->activatedFunction = button->updateFunction = button->dataRef = 0;
        button->legendBits = 3;
        button->leftControl = button->rightControl = 0;
        button->upControl = CalcStrCRC(rows[(i + count - 1) % count].name);
        button->downControl = CalcStrCRC(rows[(i + 1) % count].name);
        button->width = width;
        button->xPos = (1 - button->width / kScreenW) / 2;
        button->yPos = 0.5f + (float(i) - count * .5f) * button->height / kScreenH;
        button->SetPos(button->xPos, button->yPos);
        menu->controls.emplace_back(button->crc, std::move(button));
    }
    menu->defaultControl = menu->controls.front().first;
    menu->SetFocusControl(menu->controls.front().second.get());
    MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
}
}
