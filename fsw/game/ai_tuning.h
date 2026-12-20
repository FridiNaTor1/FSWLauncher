#pragma once
// CAITuning (C:/FSW/FSW/AI/AITuning.cpp, SLES_531.14): the AI's tuning values from the level's "ai.ini" ([AI]).
//   CAITuning::Get 0x2a4628           the singleton (0x114 bytes, DAT_00710e40)
//   CAITuning::Setup                  +0 = 0.0333 (0x3d086595), LoadSettings, PostProcess (PerMissionInit, before
//                                     LoadWLD)
//   CAITuning::LoadSettings 0x2a3788  ZeroFile("ai.ini"); per token ReadSectionToken("[AI]", token, " = %f" or
//                                     " = %d"); a token not read keeps the original's default. The three " = %d"
//                                     tokens write an int over a short field (+0x58, +0xdc, +0xde), in the token
//                                     order, so each short keeps the low half of its value. The code's last token is
//                                     DEADNOTICERADIUSSQ (the shipped ai.ini names it DEADNOTICERADIUS, so the
//                                     default 3 is used and squared)
//   CAITuning::PostProcess 0x2a44f0   the rates x timeScale, the angles to radians, the cone angles to their cosines,
//                                     the dead-notice radius squared
// The layout keeps the original's offsets (the decompiled AI code reads them by offset; the static_asserts hold them).
#include <cstddef>
#include <cstdint>

namespace fsw::game {

struct CAITuning {
    float timeScale = 0.0333f;  // +0x0 (Setup: 0x3d086595; the per-second rates PostProcess scales)
    float clearroomDoorcleardist = 0;  // +0x4 CLEARROOM_DOORCLEARDIST
    float clearroomDoorentrydist = 0;  // +0x8 CLEARROOM_DOORENTRYDIST
    float clearroomCleartime = 0;  // +0xc CLEARROOM_CLEARTIME
    float breachwallChargedistance = 0;  // +0x10 BREACHWALL_CHARGEDISTANCE
    float moveformationMindistforhandsignal = 0;  // +0x14 MOVEFORMATION_MINDISTFORHANDSIGNAL
    float pathfinderCelledgenodetesselation = 0;  // +0x18 PATHFINDER_CELLEDGENODETESSELATION
    float cellmapWallorderthreshold = 0;  // +0x1c CELLMAP_WALLORDERTHRESHOLD
    float cellmapCornerorderthreshold = 0;  // +0x20 CELLMAP_CORNERORDERTHRESHOLD
    float cellmapCollinearwallthreshold = 0;  // +0x24 CELLMAP_COLLINEARWALLTHRESHOLD (PostProcess: deg -> rad)
    float cellmapWalllengthcornerthreshold = 0;  // +0x28 CELLMAP_WALLLENGTHCORNERTHRESHOLD
    float cellmapSamewalldeltathreshhold = 0;  // +0x2c CELLMAP_SAMEWALLDELTATHRESHHOLD (PostProcess: deg -> rad)
    float cellmapNoorderlength = 0;  // +0x30 CELLMAP_NOORDERLENGTH
    float formationMinroomcornerangle = 0;  // +0x34 FORMATION_MINROOMCORNERANGLE (PostProcess: deg -> rad)
    float formationPossearchresolution = 0;  // +0x38 FORMATION_POSSEARCHRESOLUTION
    float formationEdgeselectionsnapdistance = 0;  // +0x3c FORMATION_EDGESELECTIONSNAPDISTANCE
    float formationLineformationspacing = 0;  // +0x40 FORMATION_LINEFORMATIONSPACING
    float scanningScantime = 0;  // +0x44 SCANNING_SCANTIME (PostProcess: x timeScale)
    float scanningIdletime = 0;  // +0x48 SCANNING_IDLETIME (PostProcess: x timeScale)
    float scanningScantimeVariation = 0;  // +0x4c SCANNING_SCANTIME_VARIATION (PostProcess: x timeScale)
    float scanningIdletimeVariation = 0;  // +0x50 SCANNING_IDLETIME_VARIATION (PostProcess: x timeScale)
    float scanningYscanangle = 0;  // +0x54 SCANNING_YSCANANGLE (PostProcess: deg -> rad)
    int16_t scanningGunscanfrequency = 0;  // +0x58 SCANNING_GUNSCANFREQUENCY
    int16_t pad5a = 0;  // +0x5a (the high half of the int " = %d" writes at +0x58)
    float scanningMaxscanangle = 0;  // +0x5c SCANNING_MAXSCANANGLE (PostProcess: deg -> rad)
    float maxScanAngleCos = 0;  // +0x60 (PostProcess: cos(+0x5c))
    float scanningMindistancetoscanaway = 0;  // +0x64 SCANNING_MINDISTANCETOSCANAWAY
    float scanningLeftsoldiertanwidth = 0;  // +0x68 SCANNING_LEFTSOLDIERTANWIDTH
    float scanningRightsoldiertanwidth = 0;  // +0x6c SCANNING_RIGHTSOLDIERTANWIDTH
    float scanningFrontgazeconedot = 0;  // +0x70 SCANNING_FRONTGAZECONEDOT (PostProcess: cos(deg))
    float scanningFovdot = 0;  // +0x74 SCANNING_FOVDOT (PostProcess: cos(deg / 2))
    float scanningFovdistance = 0;  // +0x78 SCANNING_FOVDISTANCE
    float stackFollowdistance = 0;  // +0x7c STACK_FOLLOWDISTANCE
    float stackMaxdistance = 0;  // +0x80 STACK_MAXDISTANCE
    float movementShortdistance = 0;  // +0x84 MOVEMENT_SHORTDISTANCE
    float movementMediumdistance = 0;  // +0x88 MOVEMENT_MEDIUMDISTANCE
    float movementLongdistance = 0;  // +0x8c MOVEMENT_LONGDISTANCE
    float threatTimetotracklosttarget = 0;  // +0x90 THREAT_TIMETOTRACKLOSTTARGET (PostProcess: x timeScale)
    float threatBulletdetectionradius = 0;  // +0x94 THREAT_BULLETDETECTIONRADIUS
    float threatBulletdetectionradiusCiv = 0;  // +0x98 THREAT_BULLETDETECTIONRADIUS_CIV
    float supfireShotspread = 0;  // +0x9c SUPFIRE_SHOTSPREAD
    float pointfirePotshottime = 0;  // +0xa0 POINTFIRE_POTSHOTTIME
    float pointfireBurstdelaytime = 0;  // +0xa4 POINTFIRE_BURSTDELAYTIME
    float cornerfireBulletwait = 0;  // +0xa8 CORNERFIRE_BULLETWAIT
    float pronefireFrontarcdot = 0;  // +0xac PRONEFIRE_FRONTARCDOT (PostProcess: cos(deg / 2))
    float pointfireSectorarcdot = 0;  // +0xb0 POINTFIRE_SECTORARCDOT (PostProcess: cos(deg / 2))
    float pointfireSectorarcdotSoldier = 0;  // +0xb4 POINTFIRE_SECTORARCDOT_SOLDIER (PostProcess: cos(deg / 2))
    float pointfireShotdecaytime = 0;  // +0xb8 POINTFIRE_SHOTDECAYTIME
    float pointfireFirezonelen = 0;  // +0xbc POINTFIRE_FIREZONELEN
    float cornerfireThreshdot = 0;  // +0xc0 CORNERFIRE_THRESHDOT
    float takecoverSearchdistance = 0;  // +0xc4 TAKECOVER_SEARCHDISTANCE
    float nudgeMovedistance = 0;  // +0xc8 NUDGE_MOVEDISTANCE
    float xpLazytime = 0;  // +0xcc XP_LAZYTIME
    float boundBurstfiredelay = 0;  // +0xd0 BOUND_BURSTFIREDELAY
    float boundMaxcrabdistance = 0;  // +0xd4 BOUND_MAXCRABDISTANCE
    float fallbackDist = 0;  // +0xd8 FALLBACK_DIST
    int16_t voSecondguyteamspeakchance = 0;  // +0xdc VO_SECONDGUYTEAMSPEAKCHANCE
    int16_t voThirdguyteamspeakchance = 0;  // +0xde VO_THIRDGUYTEAMSPEAKCHANCE
    float stressDecay = 0;  // +0xe0 STRESS_DECAY
    float stressPaniclevel = 0;  // +0xe4 STRESS_PANICLEVEL
    float stressUnderfirelevel = 0;  // +0xe8 STRESS_UNDERFIRELEVEL
    float stressPanicactionchance = 0;  // +0xec STRESS_PANICACTIONCHANCE
    float stressBulletdetected = 0;  // +0xf0 STRESS_BULLETDETECTED
    float stressTeaminjury = 0;  // +0xf4 STRESS_TEAMINJURY
    float stressTeamdeath = 0;  // +0xf8 STRESS_TEAMDEATH
    float stressLowammo = 0;  // +0xfc STRESS_LOWAMMO
    float stressOutofammo = 0;  // +0x100 STRESS_OUTOFAMMO
    float stressEnemydown = 0;  // +0x104 STRESS_ENEMYDOWN
    float stressExplosion = 0;  // +0x108 STRESS_EXPLOSION
    float boredTime = 0;  // +0x10c BORED_TIME
    float deadnoticeradiussq = 0;  // +0x110 DEADNOTICERADIUSSQ (PostProcess: squared)

    static CAITuning* Get();
    void Setup();         // the values from the current level's ai.ini (or the defaults)
    bool LoadSettings();  // false when there is no ai.ini (the fields keep what they had)
    void PostProcess();
};

static_assert(offsetof(CAITuning, scanningGunscanfrequency) == 0x58, "CAITuning layout");
static_assert(offsetof(CAITuning, movementShortdistance) == 0x84, "CAITuning layout");
static_assert(offsetof(CAITuning, voSecondguyteamspeakchance) == 0xdc, "CAITuning layout");
static_assert(offsetof(CAITuning, deadnoticeradiussq) == 0x110 && sizeof(CAITuning) == 0x114, "CAITuning layout");

}  // namespace fsw::game
