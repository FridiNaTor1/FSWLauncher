#include "fswth/ui/menusystem/CloudMenu.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "engine/platform/file_time.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/network/cloud_save.h"
#include "fswth/ui/menusystem/PageDrawing.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth::cloud_menu {
namespace {

using cloud_save::Answer;
using cloud_save::Request;
using fsw::warriorspy::AccountStatus;
using page_drawing::Get;

enum class Phase { Asking, Question, Transfer, Told };
enum Entry { NO, YES };

struct {
    bool bShown = false, bUpload = false;
    std::u16string name;  // the profile's; of a download as WarriorSpy shows it
    Phase phase = Phase::Told;
    std::u16string text;
    std::unique_ptr<Request> request;
    std::u16string installed;
} g;

std::u16string Widen(const std::string &text) {
    std::u16string wide;
    for (const char c : text)
        wide += static_cast<unsigned char>(c);
    return wide;
}

void Tell(const char *key) {
    g.phase = Phase::Told;
    g.text = Get(key, g.name);
}

std::u16string Replace(std::u16string text, std::u16string_view what, const std::u16string &with) {
    if (const size_t at = text.find(what); at != std::u16string::npos)
        text.replace(at, what.size(), with);
    return text;
}

// The profile of this device that WarriorSpy would show with that name
const wchar *FindLocal(const std::string &label) {
    CProfileManager &profiles = CProfileManager::Get();
    for (unsigned int i = 0; i < profiles.GetProfileCount(); i++)
        if (!str::CompareNoCase(cloud_save::GetLabel(profiles.GetProfileName(i)).c_str(), label.c_str()))
            return profiles.GetProfileName(i);
    return nullptr;
}

std::u16string DescribeLocal(const wchar *name) {
    if (!name)
        return Get("ui.port.cloud.localnone");
    return Get("ui.port.cloud.local", name, Widen(fsw::formatTime(profile_bundle::GetSaved(name))));
}

std::u16string DescribeSlot(const Answer &answer) {
    if (!answer.bPresent)
        return Get("ui.port.cloud.slotnone");
    return Replace(Get("ui.port.cloud.slot", Widen(answer.info.profile), Widen(fsw::formatTime(answer.info.saved))), u"%3",
            Widen(answer.info.platform));
}

void Ask(const char *key, const std::u16string &second, const std::u16string &third) {
    g.phase = Phase::Question;
    g.text = Replace(Get(key, g.name, second), u"%3", third);
    if (CUIMenu *const pMenu = FindMenu(CRC("CloudSaveUI")))
        pMenu->GetMenuItemList()->SetSelectedItem(YES);
}

const char *Refusal(const Answer &answer) {
    if (!answer.bReached)
        return "ui.port.cloud.failed";
    if (answer.bUnavailable)
        return "ui.port.cloud.unavailable";
    if (answer.bUnreadable)
        return "ui.port.cloud.unreadable";
    switch (answer.status) {
    case AccountStatus::Denied: return "ui.port.cloud.denied";
    case AccountStatus::Limited: return "ui.port.cloud.limited";
    case AccountStatus::Full: return "ui.port.cloud.full";
    case AccountStatus::TooLarge: return "ui.port.cloud.toolarge";
    case AccountStatus::Empty: return "ui.port.cloud.empty";
    case AccountStatus::Disabled: return "ui.port.cloud.unavailable";
    case AccountStatus::Suspended: return "ui.port.cloud.suspended";
    case AccountStatus::UpdateRequired: return "ui.nwerrors.xonline_e_logon_update_required";
    default: return "ui.port.cloud.failed";
    }
}

void TakeSlot(const Answer &answer) {
    if (answer.bPresent && cloud_save::IsForeign(answer.info)) {
        Tell("ui.port.cloud.foreign");
    } else if (g.bUpload) {
        Ask(answer.bPresent ? "ui.port.cloud.confirmreplace" : "ui.port.cloud.confirmupload", DescribeLocal(g.name.c_str()),
                DescribeSlot(answer));
    } else if (!answer.bPresent) {
        Tell("ui.port.cloud.empty");
    } else {
        g.name = Widen(answer.info.profile);
        const wchar *const pLocal = FindLocal(answer.info.profile);
        Ask(pLocal ? "ui.port.cloud.confirmbackup" : "ui.port.cloud.confirmdownload", DescribeSlot(answer), DescribeLocal(pLocal));
    }
}

void TakeProfile(Answer &answer) {
    using profile_bundle::Result;
    Result result = answer.unpacked;
    if (result == Result::Done)
        result = profile_bundle::Install(answer.folder, answer.profile);
    switch (result) {
    case Result::Done:
        g.installed = answer.profile._name._buf;
        g.name = g.installed;
        Tell("ui.port.cloud.downloaded");
        break;
    case Result::Damaged: Tell("ui.port.cloud.damaged"); break;
    case Result::Newer: Tell("ui.port.cloud.newer"); break;
    case Result::Older: Tell("ui.port.cloud.older"); break;
    case Result::NoRoom: Tell("ui.port.cloud.noroom"); break;
    case Result::Failed: Tell("ui.port.cloud.notwritten"); break;
    case Result::Unreadable: break;  // an upload's
    }
}

void StartTransfer() {
    g.phase = Phase::Transfer;
    if (!g.bUpload) {
        g.request = Request::Download();
        return;
    }
    profile_bundle::Source source;
    if (profile_bundle::Find(g.name.c_str(), source))
        g.request = Request::Upload(std::move(source));
    else
        Tell("ui.port.cloud.unreadable");
}

const wchar *PageText(CRC) {
    static std::u16string text;
    text = g.text;
    if (g.phase == Phase::Asking)
        text = Get("ui.port.cloud.connecting");
    if (g.phase == Phase::Transfer && g.request)
        text = Get(g.bUpload ? "ui.port.cloud.uploading" : "ui.port.cloud.downloading", g.name) + u"\n" +
               Widen(std::to_string(g.request->GetPercent()) + "%");
    return text.c_str();
}

const wchar *YesText(CRC) {
    return LocationGetString(g.bUpload ? "ui.port.cloud.upload" : "ui.port.cloud.download");
}

bool IsQuestion(unsigned int, CUIControl *) {
    return g.phase == Phase::Question;
}

}  // namespace

bool Choose(const wchar *profile) {
    g.bUpload = profile != nullptr;
    g.name = profile ? profile : u"";
    return cloud_save::HasAccount();
}

void SetShown(bool bShown) {
    if (bShown == g.bShown)
        return;
    g.bShown = bShown;
    g.request.reset();  // breaks off what is still under way
    if (bShown) {
        g.phase = Phase::Asking;
        g.request = Request::Ask();
    }
}

Next Update(bool bAccept, bool bBack, int entry) {
    if (bBack)
        return Next::Leave;
    switch (g.phase) {
    case Phase::Asking:
    case Phase::Transfer: {
        if (!g.request || !g.request->IsDone())
            break;
        const std::unique_ptr<Request> request = std::move(g.request);
        Answer &answer = request->GetAnswer();
        if (answer.bReached && answer.status == AccountStatus::Denied && cloud_save::ForgetAccount())
            return Next::SignIn;
        if (!answer.bReached || answer.bUnavailable || answer.bUnreadable || answer.status != AccountStatus::Ok)
            Tell(Refusal(answer));
        else if (g.phase == Phase::Asking)
            TakeSlot(answer);
        else if (g.bUpload)
            Tell("ui.port.cloud.uploaded");
        else if (cloud_save::IsForeign(answer.info))
            Tell("ui.port.cloud.foreign");
        else
            TakeProfile(answer);
        break;
    }
    case Phase::Question:
        if (bAccept && entry == NO)
            return Next::Leave;
        if (bAccept && entry == YES)
            StartTransfer();
        break;
    case Phase::Told:
        if (bAccept)
            return Next::Leave;
        break;
    }
    return Next::Stay;
}

TLegendType GetLegend() {
    return g.phase == Phase::Question ? eAcceptAndBack : g.phase == Phase::Told ? eProceed : eBack;
}

int TakeInstalled() {
    const std::u16string name = std::exchange(g.installed, {});
    CProfileManager &profiles = CProfileManager::Get();
    for (unsigned int i = 0; !name.empty() && i < profiles.GetProfileCount(); i++)
        if (!str::CompareNoCase(profiles.GetProfileName(i), name.c_str()))
            return static_cast<int>(i);
    return -1;
}

void ShowExample(const char *key, bool bUpload) {
    g.bUpload = bUpload;
    g.name = u"WWWWWWWWWWWWWWW";
    Answer answer;
    answer.bPresent = true;
    answer.info.profile = "WWWWWWWWWWWWWWW";
    answer.info.platform = "PS Vita";
    answer.info.saved = 1766707200;
    const std::u16string slot = DescribeSlot(answer);
    if (std::string_view(key).find("confirm") != std::string_view::npos)
        Ask(key, slot, slot);
    else
        Tell(key);
}

void AddMenu() {
    using namespace port_menus;
    CUIMenu *const pMenu = MakePage(CRC("CloudSaveUI"), CRC("ui.port.cloud.heading"));
    if (!pMenu)
        return;
    CUIStaticTextControl *const pText = MakeText(CRC("text"));
    pText->SetTextCallback(PageText);
    pText->SetTextWrapFlag(true);
    pText->SetMaxPixelsOnALine(400);
    pText->SetHorizJustification(0);
    Place(pText, 320.0f, 100.0f);
    pMenu->AddChild(pText);
    CUIMenuItemList *const pList = pMenu->GetMenuItemList();
    Place(pList, 320.0f, 252.0f);
    pList->SetVisibleCallback(IsQuestion);  // without it a list whose entries all go shows them on
    pList->SetVisibleFlag(1);
    CUIControl *const pNo = MakeEntry(CRC("Cancel"), CRC("ui.globals.commands.cancel")), *const pYes = MakeEntry(CRC("Go"), CRC("text"));
    AsText(pYes->GetChild(0))->SetTextCallback(YesText);
    for (CUIControl *const pEntry : {pNo, pYes}) {
        pEntry->SetVisibleCallback(IsQuestion);
        pEntry->SetVisibleFlag(1);
        AsText(pEntry->GetChild(0))->SetHorizJustification(0);
        Place(pEntry->GetChild(0), 0.0f, 0.0f);
        pList->AddChild(pEntry);
    }
    CUIMenuManager::Get().AddMenu(pMenu);
}

}  // namespace fswth::cloud_menu
