#include "game/ai_tuning.h"

#include "scene/det_math.h"

#include <cmath>
#include <cstring>

#include "utility/zero_file.h"

namespace fsw::game {

namespace {
struct Token {
    const char* name;
    size_t offset;
    bool isShort;  // " = %d" over a short field
    float def;     // the original's default (LoadSettings' store when the token is not read)
};
// LoadSettings' tokens in its order, with its defaults
const Token kTokens[] = {
    {"CLEARROOM_DOORCLEARDIST", offsetof(CAITuning, clearroomDoorcleardist), false, 2.0f},
    {"CLEARROOM_DOORENTRYDIST", offsetof(CAITuning, clearroomDoorentrydist), false, 0.5f},
    {"CLEARROOM_CLEARTIME", offsetof(CAITuning, clearroomCleartime), false, 3.0f},
    {"BREACHWALL_CHARGEDISTANCE", offsetof(CAITuning, breachwallChargedistance), false, 0.5f},
    {"MOVEFORMATION_MINDISTFORHANDSIGNAL", offsetof(CAITuning, moveformationMindistforhandsignal), false, 5.0f},
    {"PATHFINDER_CELLEDGENODETESSELATION", offsetof(CAITuning, pathfinderCelledgenodetesselation), false, 5.0f},
    {"CELLMAP_WALLORDERTHRESHOLD", offsetof(CAITuning, cellmapWallorderthreshold), false, 2.0f},
    {"CELLMAP_CORNERORDERTHRESHOLD", offsetof(CAITuning, cellmapCornerorderthreshold), false, 2.0f},
    {"CELLMAP_COLLINEARWALLTHRESHOLD", offsetof(CAITuning, cellmapCollinearwallthreshold), false, 225.0f},
    {"CELLMAP_WALLLENGTHCORNERTHRESHOLD", offsetof(CAITuning, cellmapWalllengthcornerthreshold), false, 0.5f},
    {"CELLMAP_SAMEWALLDELTATHRESHHOLD", offsetof(CAITuning, cellmapSamewalldeltathreshhold), false, 80.0f},
    {"CELLMAP_NOORDERLENGTH", offsetof(CAITuning, cellmapNoorderlength), false, 4.0f},
    {"FORMATION_MINROOMCORNERANGLE", offsetof(CAITuning, formationMinroomcornerangle), false, 140.0f},
    {"FORMATION_POSSEARCHRESOLUTION", offsetof(CAITuning, formationPossearchresolution), false, 0.100000001f},
    {"FORMATION_EDGESELECTIONSNAPDISTANCE", offsetof(CAITuning, formationEdgeselectionsnapdistance), false, 0.5f},
    {"FORMATION_LINEFORMATIONSPACING", offsetof(CAITuning, formationLineformationspacing), false, 0.800000012f},
    {"SCANNING_SCANTIME", offsetof(CAITuning, scanningScantime), false, 30.0f},
    {"SCANNING_IDLETIME", offsetof(CAITuning, scanningIdletime), false, 45.0f},
    {"SCANNING_SCANTIME_VARIATION", offsetof(CAITuning, scanningScantimeVariation), false, 0.0f},
    {"SCANNING_IDLETIME_VARIATION", offsetof(CAITuning, scanningIdletimeVariation), false, 15.0f},
    {"SCANNING_YSCANANGLE", offsetof(CAITuning, scanningYscanangle), false, 30.0f},
    {"SCANNING_GUNSCANFREQUENCY", offsetof(CAITuning, scanningGunscanfrequency), true, 30.0f},
    {"SCANNING_MAXSCANANGLE", offsetof(CAITuning, scanningMaxscanangle), false, 75.0f},
    {"SCANNING_MINDISTANCETOSCANAWAY", offsetof(CAITuning, scanningMindistancetoscanaway), false, 1.0f},
    {"SCANNING_LEFTSOLDIERTANWIDTH", offsetof(CAITuning, scanningLeftsoldiertanwidth), false, 0.300000012f},
    {"SCANNING_RIGHTSOLDIERTANWIDTH", offsetof(CAITuning, scanningRightsoldiertanwidth), false, 0.600000024f},
    {"SCANNING_FRONTGAZECONEDOT", offsetof(CAITuning, scanningFrontgazeconedot), false, 11.5f},
    {"SCANNING_FOVDOT", offsetof(CAITuning, scanningFovdot), false, 90.0f},
    {"SCANNING_FOVDISTANCE", offsetof(CAITuning, scanningFovdistance), false, 1000.0f},
    {"STACK_FOLLOWDISTANCE", offsetof(CAITuning, stackFollowdistance), false, 1.0f},
    {"STACK_MAXDISTANCE", offsetof(CAITuning, stackMaxdistance), false, 10.0f},
    {"MOVEMENT_SHORTDISTANCE", offsetof(CAITuning, movementShortdistance), false, 1.0f},
    {"MOVEMENT_MEDIUMDISTANCE", offsetof(CAITuning, movementMediumdistance), false, 5.0f},
    {"MOVEMENT_LONGDISTANCE", offsetof(CAITuning, movementLongdistance), false, 10.0f},
    {"THREAT_TIMETOTRACKLOSTTARGET", offsetof(CAITuning, threatTimetotracklosttarget), false, 300.0f},
    {"THREAT_BULLETDETECTIONRADIUS", offsetof(CAITuning, threatBulletdetectionradius), false, 3.0f},
    {"THREAT_BULLETDETECTIONRADIUS_CIV", offsetof(CAITuning, threatBulletdetectionradiusCiv), false, 5.0f},
    {"SUPFIRE_SHOTSPREAD", offsetof(CAITuning, supfireShotspread), false, 0.00999999978f},
    {"POINTFIRE_POTSHOTTIME", offsetof(CAITuning, pointfirePotshottime), false, 0.5f},
    {"POINTFIRE_BURSTDELAYTIME", offsetof(CAITuning, pointfireBurstdelaytime), false, 1.0f},
    {"CORNERFIRE_BULLETWAIT", offsetof(CAITuning, cornerfireBulletwait), false, 2.0f},
    {"PRONEFIRE_FRONTARCDOT", offsetof(CAITuning, pronefireFrontarcdot), false, 20.0f},
    {"POINTFIRE_SECTORARCDOT", offsetof(CAITuning, pointfireSectorarcdot), false, 90.0f},
    {"POINTFIRE_SECTORARCDOT_SOLDIER", offsetof(CAITuning, pointfireSectorarcdotSoldier), false, 30.0f},
    {"POINTFIRE_SHOTDECAYTIME", offsetof(CAITuning, pointfireShotdecaytime), false, 2.0f},
    {"POINTFIRE_FIREZONELEN", offsetof(CAITuning, pointfireFirezonelen), false, 10.0f},
    {"CORNERFIRE_THRESHDOT", offsetof(CAITuning, cornerfireThreshdot), false, -0.5f},
    {"TAKECOVER_SEARCHDISTANCE", offsetof(CAITuning, takecoverSearchdistance), false, 5.0f},
    {"NUDGE_MOVEDISTANCE", offsetof(CAITuning, nudgeMovedistance), false, 0.800000012f},
    {"XP_LAZYTIME", offsetof(CAITuning, xpLazytime), false, 5.0f},
    {"BOUND_BURSTFIREDELAY", offsetof(CAITuning, boundBurstfiredelay), false, 1.0f},
    {"BOUND_MAXCRABDISTANCE", offsetof(CAITuning, boundMaxcrabdistance), false, 15.0f},
    {"FALLBACK_DIST", offsetof(CAITuning, fallbackDist), false, 6.0f},
    {"VO_SECONDGUYTEAMSPEAKCHANCE", offsetof(CAITuning, voSecondguyteamspeakchance), true, 10.0f},
    {"VO_THIRDGUYTEAMSPEAKCHANCE", offsetof(CAITuning, voThirdguyteamspeakchance), true, 1.0f},
    {"STRESS_DECAY", offsetof(CAITuning, stressDecay), false, 0.100000001f},
    {"STRESS_PANICLEVEL", offsetof(CAITuning, stressPaniclevel), false, 10.0f},
    {"STRESS_UNDERFIRELEVEL", offsetof(CAITuning, stressUnderfirelevel), false, 20.0f},
    {"STRESS_PANICACTIONCHANCE", offsetof(CAITuning, stressPanicactionchance), false, 0.5f},
    {"STRESS_BULLETDETECTED", offsetof(CAITuning, stressBulletdetected), false, 1.0f},
    {"STRESS_TEAMINJURY", offsetof(CAITuning, stressTeaminjury), false, 10.0f},
    {"STRESS_TEAMDEATH", offsetof(CAITuning, stressTeamdeath), false, 40.0f},
    {"STRESS_LOWAMMO", offsetof(CAITuning, stressLowammo), false, 10.0f},
    {"STRESS_OUTOFAMMO", offsetof(CAITuning, stressOutofammo), false, 20.0f},
    {"STRESS_ENEMYDOWN", offsetof(CAITuning, stressEnemydown), false, -30.0f},
    {"STRESS_EXPLOSION", offsetof(CAITuning, stressExplosion), false, 30.0f},
    {"BORED_TIME", offsetof(CAITuning, boredTime), false, 3.0f},
    {"DEADNOTICERADIUSSQ", offsetof(CAITuning, deadnoticeradiussq), false, 3.0f},
};
}  // namespace

CAITuning* CAITuning::Get() {
    static CAITuning s_tuning;
    return &s_tuning;
}

void CAITuning::Setup() {
    timeScale = 0.0333f;  // 0x3d086595
    LoadSettings();
    PostProcess();
}

bool CAITuning::LoadSettings() {
    ZeroFile f("ai.ini", "rb");
    if (!f.IsOpen()) return false;
    auto* base = reinterpret_cast<unsigned char*>(this);
    for (const Token& t : kTokens) {
        if (t.isShort) {
            int v = 0;
            if (f.ReadSectionToken("[AI]", t.name, " = %d", &v) == 0) v = int(t.def);
            const int16_t s = int16_t(v);  // the low half of the int the original's %d writes
            std::memcpy(base + t.offset, &s, sizeof s);
        } else {
            float v = 0;
            if (f.ReadSectionToken("[AI]", t.name, " = %f", &v) == 0) v = t.def;
            std::memcpy(base + t.offset, &v, sizeof v);
        }
    }
    return true;
}

void CAITuning::PostProcess() {
    constexpr float kDegToRad = 0.017453292f;
    scanningScantime *= timeScale;
    scanningIdletime *= timeScale;
    scanningScantimeVariation *= timeScale;
    scanningIdletimeVariation *= timeScale;
    threatTimetotracklosttarget *= timeScale;
    cellmapCollinearwallthreshold *= kDegToRad;
    cellmapSamewalldeltathreshhold *= kDegToRad;
    formationMinroomcornerangle *= kDegToRad;
    scanningYscanangle *= kDegToRad;
    scanningMaxscanangle *= kDegToRad;
    // Zero_cos 0x426040 is a VU0 micro routine. Use the shared polynomial on both peers.
    maxScanAngleCos = scene::det::Cos(scanningMaxscanangle);
    scanningFrontgazeconedot = scene::det::Cos(scanningFrontgazeconedot * kDegToRad);
    scanningFovdot = scene::det::Cos(scanningFovdot * 0.5f * kDegToRad);
    pronefireFrontarcdot = scene::det::Cos(pronefireFrontarcdot * 0.5f * kDegToRad);
    pointfireSectorarcdot = scene::det::Cos(pointfireSectorarcdot * 0.5f * kDegToRad);
    pointfireSectorarcdotSoldier = scene::det::Cos(pointfireSectorarcdotSoldier * 0.5f * kDegToRad);
    deadnoticeradiussq *= deadnoticeradiussq;
}

}  // namespace fsw::game
