#include "fswth/hud/hud_misc/ScorePanel.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const ZeroColor s_Text(0xffffffff), s_Quiet(0xffa0a898), s_Shadow(0xff000000), s_Background(0xff14180f);

static void DrawRight(CUIFont &font, const wchar *pText, float x, float y, const ZeroColor &color) {
    font.Draw(pText, x - static_cast<float>(font.GetWidth(pText, true, -1)), y, color, CUIFont::FONT_SHADOW, s_Shadow, -1);
}

static int CountMen(CPlayer &player) {
    int men = 0;
    for (auto *pNode = player._controlledCoreList.GetFirst(); pNode; pNode = pNode->GetNext())
        men += pNode->info->GetAISoldier() && !pNode->info->_pActor->IsOut();
    return men;
}

void SubmitScorePanel() {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    video.BlitFill(s_Background);
    CUIFont *const pFont = CUIFont::GetFont(CRC("CONSOLE"));
    if (!pFont)
        return;
    const float width = static_cast<float>(video._Width), height = static_cast<float>(video._Height);
    const float left = width * 0.08f, columns[] = {width * 0.60f, width * 0.76f, width * 0.92f};
    const float line = static_cast<float>(pFont->GetHeight(true));

    const CSettings &settings = CSettings::Get();
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(settings._currentCampaign);
    float y = height * 0.14f;
    pFont->Draw(campaign.GetString(campaign.GetLevel(settings._currentLevel).displayName), left, y, s_Text, CUIFont::FONT_SHADOW, s_Shadow, -1);
    const int seconds = static_cast<int>(ZeroTime::GetSimTime()._fCurrentTime);
    ZeroWideStrT<32> text;
    text.Printf(u"%d:%02d", seconds / 60, seconds % 60);
    DrawRight(*pFont, text.GetString(), columns[2], y, s_Text);

    y += line * 2.0f;
    static const char *const heads[] = {"ui.port.split.men", "ui.port.split.enemies", "ui.port.split.losses"};
    for (int i = 0; i < 3; i++)
        DrawRight(*pFont, LocationGetString(heads[i]), columns[i], y, s_Quiet);

    CScoreManager &scores = CScoreManager::Get();
    y += line * 1.3f;
    for (auto it = CPlayerManager::Get()._PlayerList.GetHead(); it.GetNode(); ++it) {
        CPlayer &player = **it;
        pFont->Draw(player._playerName, left, y, s_Text, CUIFont::FONT_SHADOW, s_Shadow, -1);
        pFont->Draw(scores.GetFactionName(player._cFactionName), left, y + line, s_Quiet, CUIFont::FONT_SHADOW, s_Shadow, -1);
        const CScoreTarget *const pTarget = scores.FindPlayerScoreTarget(player._playerID);
        const int values[] = {CountMen(player), scores.GetKills(pTarget), scores.GetDeaths(pTarget)};
        for (int i = 0; i < 3; i++) {
            text.Printf(u"%d", values[i]);
            DrawRight(*pFont, text.GetString(), columns[i], y, s_Text);
        }
        y += line * 2.4f;
    }
}

}  // namespace fswth
