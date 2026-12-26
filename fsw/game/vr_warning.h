#pragma once
#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/rules_manager.h"
#include "platform/xr_warning.h"
#include "platform/xr_preferences.h"
#include <limits>

namespace fsw::game::warning {
struct Alert { const char16_t *cue, *danger; };
inline Alert message(int language) {
    static constexpr Alert text[]={
        {u"GET DOWN   You could be hit in seconds",u"PUT YOUR HEAD DOWN"},
        {u"危険！ すぐに撃たれるぞ",u"頭を下げろ"},
        {u"RUNTER   Gleich trifft es dich",u"KOPF RUNTER"},
        {u"À COUVERT   Tu vas te faire toucher",u"BAISSE LA TÊTE"},
        {u"AGÁCHATE   Te van a dar",u"BAJA LA CABEZA"},
        {u"GIÙ   Stanno per colpirti",u"ABBASSA LA TESTA"},
        {u"위험! 곧 총에 맞는다",u"고개를 숙여"},
        {u"危险！马上就要中弹了",u"快低头"},
        {u"ABAIXE-SE   Vão acertar você",u"ABAIXE A CABEÇA"},
        {u"ПРИГНИСЬ   Сейчас попадут",u"ПРИГНИ ГОЛОВУ"}
    };
    return text[language>=1 && language<=int(std::size(text)) ? language-1 : 0];
}
// The cover and LOS code uses level Y (1.05 kneeling, 1.5 standing).
// CAICellEdge::typeParm is the top of the wall, in the same coordinates.
inline float line(scene::Vec3 feet,const std::vector<CCoverZone*>& occupied) {
    float top=std::numeric_limits<float>::infinity(), nearest=top;
    feet.y=0;
    for (auto* zone:occupied) {
        auto* edge=zone->GetEdge(feet);
        if (!edge || !edge->IsLowWall() || edge->typeParm<=0) continue;
        float distance=edge->Distance(feet);
        if (distance<nearest) {
            nearest=distance;
            top=edge->typeParm;
        }
    }
    return top;
}
inline float cover(const CAISoldier& s) {
    // GetOccupiedCover is read-only. Avoid GetCoverage's simulation cache.
    if (s.threatTracker.FireStatus()<2) return std::numeric_limits<float>::infinity();
    std::vector<CCoverZone*> zones;
    CRulesManager::Get()->GetOccupiedCover(s,&zones);
    return line(s.GetFeetPos()+s.coverOffset,zones);
}
} // namespace fsw::game::warning
