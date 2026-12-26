#pragma once
// The fixed records of Ten Hammers' files as the exporter wrote them: 32-bit little-endian, names and order the original's.
// Only fswth/import and the factories that take a record know these layouts; the runtime's classes are its own.
// CRC members are CalcLowerCRC of a name; bools are one byte.
#include <cstdint>
#include <cstring>

#include "import/xbox/bytes.h"

namespace fswth::import {
struct Vec2 { float x, y; };
struct Vec3 { float x, y, z; };
struct Vec4 { float x, y, z, w; };  // also ZeroColorValue (r, g, b, a) and ZeroQuaternion (x, y, z, s)
struct alignas(16) Matrix { float m[4][4]; };  // row vectors: front, up, right, position
// A pointer in a pak's system block: the offset from the block's start, 0 for null.
template <class T> struct Ptr { uint32_t offset; };

// Copies a record out of a file; false when the bytes are too short. (Records in the world file end where their last
// member does, without the class's padding.)
template <class T> bool ReadRecord(fsw::import::xbox::Bytes data, T& out, size_t atLeast = sizeof(T)) {
    out = {};
    if (data.size() < atLeast) return false;
    std::memcpy(&out, data.data(), data.size() < sizeof(T) ? data.size() : sizeof(T));
    return true;
}

// ---- Level pak tables ----

struct ZeroHavokRBDescriptor {
    Matrix _worldMatrix;
    uint32_t _nPrims;
    Ptr<uint32_t> _pPrmitiveCRC;
    float _mass, _elasticity, _friction;
    uint32_t _flags;
    uint32_t _transFormCRC, _MSHNameCRC;  // CRC
};
static_assert(sizeof(ZeroHavokRBDescriptor) == 96);

struct ZeroHavokPRDescriptor {
    uint32_t _nameCRC;  // CRC
    uint32_t _flags;
    Vec3 _position;
    float _dirMat[3][3];
    uint32_t _etype;
    Vec3 _halfExtents;
    float _radius;
    int32_t _nVertices, _nPlanes;
    Ptr<Vec3> _pVertices;
    Ptr<Vec4> _pPlaneEquations;
    int32_t _nPolygons;
    Ptr<int16_t> _pIndices;
    int32_t _moppSize;
    Ptr<char> _pMOPP;
    uint32_t _MSHNameCRC;  // CRC; the shape's pointer once it is made
};
static_assert(sizeof(ZeroHavokPRDescriptor) == 112);

struct ZeroHavokCSDescriptor {
    uint32_t _RB1TransformCRC, _RB2TransformCRC;  // CRC
    float _strength, _tau;
    uint32_t _bIsBreakable;
    float _linBreakingStrength, _angBreakingStrength;
    uint32_t _etype;
    float _twistMin, _twistMax, _coneMin, _coneMax, _planeMin, _planeMax;
    uint8_t _bIsLimited;  // bool
    float _range, _maxLimitAngleA, _maxLimitAngleB, _limitFriction;
    Vec3 _PositionA, _PositionB, _DirectionA, _DirectionB, _planeAxisA, _planeAxisB;
    uint32_t _MSHNameCRC;  // CRC; the constraint's pointer once it is made
};
static_assert(sizeof(ZeroHavokCSDescriptor) == 152);

struct CAnimBone {
    uint32_t _Name;  // CRC
    Vec4 _DefRot;
    Vec3 _DefPos;
};
static_assert(sizeof(CAnimBone) == 32);

struct CAnimation {
    uint32_t _NameCRC;  // CRC
    float _Duration;
    Vec3 _RootTravel;
    float _RootTravelLen;
    uint8_t _CacheIdx;
    uint8_t _Flags;  // bits 0..3 _ShiftCount, 4 _bInterleaved, 5 _bCompressed, 6 _bPrimary
    int32_t _PackedSize;
    Ptr<void> _pPacked;
    int32_t _UnpackedSize;
    Ptr<void> _pUnpacked;
};
static_assert(sizeof(CAnimation) == 44);

struct AnimationSet {
    uint32_t _Name;  // CRC
    int32_t _BoneCount;
    Ptr<CAnimBone> _pBones;
    int32_t _AnimCount;
    Ptr<CAnimation> _pAnimations;
    Ptr<void> _Data;
};
static_assert(sizeof(AnimationSet) == 24);

struct ZeroPaletteMeshExtents {
    Vec4 _kSize;
    Vec3 _kOffset;
};
static_assert(sizeof(ZeroPaletteMeshExtents) == 28);

struct CParticleState {
    int32_t _eMTT;
    float _fLifetime, _fLifetimeDelta, _fOOLifetime;
    Vec4 _kColor, _kColorDelta;
    float _fSize, _fSizeDelta;
    Vec3 _kAcceleration, _kAccelerationDelta, _kTargetVelocity, _kTargetVelocityDelta;
    float _fVelocityScale, _fVelocityScaleDelta;
    Ptr<CParticleState> _pNextState;
};
static_assert(sizeof(CParticleState) == 116);

struct CParticleDesc {
    uint32_t _lName;  // CRC
    float _nParticles, _nParticlesDelta, _fBirthRate, _fBirthRateDelta, _fLifeTime, _fDelay, _fSize, _fSizeDelta, _fRotation;
    float _fRotationDelta, _fRotationSpeed, _fRotationSpeedDelta, _fVelocity, _fVelocityDelta;
    Vec3 _kPosition, _kPositionDelta, _kDirection, _kDirectionDelta;
    int32_t _eType, _lBlendMode, _lColorType;
    Vec4 _kColor, _kColorDelta;
    float _fNear, _fFar;
    uint32_t _crcGeometry;  // CRC
    uint32_t _pRenderer;
    Ptr<CParticleDesc> _pChainedDesc, _pNestedDesc;
    Ptr<CParticleState> _pFirstState;
};
static_assert(sizeof(CParticleDesc) == 180);

struct CAIDynamicCellPrototype {
    struct CEdge {
        Vec3 _akNodes[2];
        float _fHeight;
        uint32_t _eFlags;
        uint32_t _kName;  // CRC
    };
    uint32_t _crcName;  // CRC
    int32_t _nEdges;
    Ptr<CEdge> _pEdges;
};
static_assert(sizeof(CAIDynamicCellPrototype) == 12);

struct StaticPropDescriptor {
    uint32_t prop;  // a ZeroObject
    uint32_t name, mesh, subtype, parameter;  // CRC
    int32_t cell;
    float health, maxHealth, lodDistance;
    uint8_t degradable, ownGroup, pinned, killCover;  // bool
    uint8_t dmgFlags, gfxFlags;
};
static_assert(sizeof(StaticPropDescriptor) == 44);

// ---- World file (CGameWorld::LoadWLD 0x69f200) ----

struct WLDWorld {
    uint32_t behavior_version, mesh, singlePlayerFaction, introMovie, outroMovie;  // CRC
    int32_t padding[3];
    Matrix worldCamera;
};
static_assert(sizeof(WLDWorld) == 96);

struct WLDProp {
    Matrix matrix;
    uint32_t name, mesh;  // CRC
    int32_t color, cell;
    float health, maxHealth, lodDistance;
    uint8_t degradable, ownGroup, pinned, hasActor, killCover;  // bool
    uint8_t dmgFlags, gfxFlags;
};
static_assert(sizeof(WLDProp) == 112);

struct WLDAnimProp {
    Matrix matrix;
    uint32_t factory, name, mesh;  // CRC
    float lodDistance;
    int32_t color, cell;
    uint32_t anim;  // CRC
    uint8_t hasActor;  // bool
    uint8_t gfxFlags;
};
static_assert(sizeof(WLDAnimProp) == 96);

struct WLDStationaryWeapon : WLDProp {
    uint32_t weapon;  // CRC
};
static_assert(sizeof(WLDStationaryWeapon) == 128);

struct WLDPhysicalVehicle {
    struct WheelPair {
        float _fWheelFriction, _fWheelRadius, _fWheelWidth, _fWheelMass, _fSpringLength, _fExtraSpringLength, _fSpringStrength;
        float _fSpringDampingCompression, _fSpringDampingRelaxation;
        Vec3 _hardPointPos[2];
        int32_t _calibrating;
    };
    WheelPair _wheelPairArray[2];
    float _fEngineMaxTorque, _fEngineMaxRPM, _fTopSpeed, _fMass;
    Vec3 _halfExtents;
    float _fMaxSteeringAngleDegrees;
    Vec3 _localCenterOfMass;
    uint32_t _crcType;  // CRC
    uint8_t _bIsTank;  // bool
    uint32_t _crcSoundCueAccel, _crcSoundCueDrives;  // CRC
    char _strSoundTweakVariable[32];
    Vec2 _afExhaustPitchYaw[2];
    Vec3 _afExhaustPos[2];
    uint32_t _crcExhaustEffect, _crcSoundCueStart, _crcSoundCueStop;  // CRC
    int32_t extra[10];
};
static_assert(sizeof(WLDPhysicalVehicle) == 312);

struct WLDVehicle : WLDProp {
    uint32_t factory, prototype;  // CRC
    int32_t team;
    uint32_t weapon;  // CRC
    float turretSpeed;
    uint8_t controllable;  // bool
    WLDPhysicalVehicle physicalVehicle;
};
static_assert(sizeof(WLDVehicle) == 448);

struct WLDSoldier {
    Matrix matrix;
    uint32_t name, mesh, head, image;  // CRC
    int32_t fireteam, team, role;
    uint32_t script, priWeapon;  // CRC
    int32_t priAmmo;
    uint32_t secWeapon;  // CRC
    int32_t secAmmo, fragGrenades, smokeGrenades, maxGrenades, spawnValue;
    uint32_t spawnPath;  // CRC
    int32_t spawnNode, spawnPriority, spawnDelay;
    uint8_t active, spawnPathMandatory, noshadow;  // bool
};
static_assert(sizeof(WLDSoldier) == 160);

struct WLDCivilian {
    Matrix matrix;
    uint32_t name, mesh, head;  // CRC
    int32_t team;
    uint32_t script;  // CRC
    int32_t spawnValue;
    uint32_t spawnPath;  // CRC
    int32_t spawnNode, spawnPriority, spawnDelay;
    uint8_t active, spawnPathMandatory, female, noshadow;  // bool
};
static_assert(sizeof(WLDCivilian) == 112);

struct WLDCloth {
    Matrix matrix;
    uint32_t name, texture, instanceOf;  // CRC
    int32_t type;  // bits 0..7 the type, bit 8 collidable
};
static_assert(sizeof(WLDCloth) == 80);

struct WLDLight {
    Vec3 pos;
    uint32_t color;  // ZeroColor
    float radius;
    int32_t type;
    uint32_t altcolor;  // ZeroColor
    uint32_t prop;  // CRC
};
static_assert(sizeof(WLDLight) == 32);

struct WLDGeoOccluder {
    Matrix matrix;
    uint32_t name;  // CRC
    float scaleX, scaleZ;
    uint32_t type;  // CRC
};
static_assert(sizeof(WLDGeoOccluder) == 80);

struct WLDLocator {
    Matrix matrix;
    uint32_t name, type;  // CRC
};
static_assert(sizeof(WLDLocator) == 80);

struct WLDEmitter {
    Matrix matrix;
    uint32_t name, type;  // CRC
    Vec3 extents;
    float itemScale;
    char meshes[256];
    int32_t maxItems;
    float spawnDelay;
    Vec4 tweakColor;
    uint8_t hidden;  // bool
};
static_assert(sizeof(WLDEmitter) == 384);

struct WLDParticleEffect {
    Matrix matrix;
    uint32_t name, desc;  // CRC
    int32_t envCol;
    float prtCol, windFactor;
    int32_t windTypes;
    uint8_t physical;  // bool
};
static_assert(sizeof(WLDParticleEffect) == 96);

struct WLD2DSound {
    uint32_t cue;  // CRC
    float minDist, maxDist, frequency, frequencyModifier, distance;
    uint8_t volumeControl, timeTrigger, distanceTrigger, once;  // bool
};
static_assert(sizeof(WLD2DSound) == 28);

struct WLD3DSound {
    Matrix matrix;
    uint32_t cue;  // CRC
    float minDist, maxDist, frequency, frequencyModifier, distance;
    uint8_t volumeControl, timeTrigger, distanceTrigger, once, complex;  // bool
};
static_assert(sizeof(WLD3DSound) == 96);

struct WLDBoxTrigger {
    Matrix matrix;
    uint32_t name, observer;  // CRC
    float scaleX, scaleZ;
    uint32_t targetType, target;  // CRC
    uint8_t sticky;  // bool
};
static_assert(sizeof(WLDBoxTrigger) == 96);

struct WLDTrigger {
    uint32_t type, name, observer, target, objective;  // CRC
    float stresslevel, distance, time;
    int32_t repeat;
    float mincover;
    uint8_t istrue, sticky, easy, hard, cheat;  // bool
    float CEMax, CEMin;
};
static_assert(sizeof(WLDTrigger) == 56);

struct WLDMultiPath {
    uint32_t name;  // CRC
    int32_t points, links;
};
static_assert(sizeof(WLDMultiPath) == 12);

struct WLDGroup {
    uint32_t name;  // CRC
    uint8_t fireteam;  // bool
    int32_t count;
};
static_assert(sizeof(WLDGroup) == 12);

struct WLDFaction {
    uint32_t name, displayName, image;  // CRC
    int32_t color;
    uint32_t alpha, bravo, charlie, delta, nativeKey, briefingKey, briefingImage, eliminatedTrigger, victoryTrigger;  // CRC
    int32_t count;
    uint8_t squad;  // bool
};
static_assert(sizeof(WLDFaction) == 60);

struct WLDSlot {
    uint32_t name, displayName, image, noSpawnsTrigger, noTicketsTrigger;  // CRC
    int32_t tickets, count;
    uint8_t optional, hidden;  // bool
};
static_assert(sizeof(WLDSlot) == 32);

struct WLDWeapon {
    uint32_t Name;  // CRC
    uint8_t used;  // bool
    int32_t ClipSize;
    uint32_t Mesh, Icon;  // CRC
    uint8_t HasLaserAim, HasInfiniteAmmo;  // bool
    int32_t HorizLimit, VertLimit;
    uint8_t DrawStreaks;  // bool
    uint32_t ShotSound, LoopSound, TailSound, MuzzleEffect;  // CRC
    int32_t MinBurstCount, MaxBurstCount, MinBurstCountSuppress, MaxBurstCountSuppress;
    float MinBurstDelay, MaxBurstDelay, BulletRate, Firepower, PrecisionTimer;
    uint32_t PrecisionCursor;  // CRC
    float PrecisionCone;
    uint32_t ProjectileMesh;  // CRC
    float Velocity;
    uint32_t ProjectileSound;  // CRC
    uint8_t gfxFlags;
    int32_t extra[2];
};
static_assert(sizeof(WLDWeapon) == 120);

// ---- Cinematics/*.cin (CCinematicManager) ----

struct CinHeader {
    struct LNGTOC {
        uint32_t name;  // CRC
        int32_t offset, size;
    };
    int32_t csvLen, lngCount;
    LNGTOC languages[20];
};
static_assert(sizeof(CinHeader) == 248);

struct CinDescriptor {
    uint32_t name;  // CRC
    int32_t offset, size, ongoing;
};
static_assert(sizeof(CinDescriptor) == 16);

struct RuleTrigger {
    uint32_t name, inIdle, outIdle;  // CRC
};
static_assert(sizeof(RuleTrigger) == 12);

struct RuleIdle {
    uint32_t name, parent, inTransition, outTransition, headTweak;  // CRC
};
static_assert(sizeof(RuleIdle) == 20);

struct OngoingDescriptor {
    uint32_t state;  // CRC
    float time, delay;
    int16_t required, unrequired;
};
static_assert(sizeof(OngoingDescriptor) == 16);

// ---- Campaigns/*.cam (CamData) ----
// The pointers of a file are indices into the lists of the same name.

struct CamCampaign {
    int32_t version, size, crcHeader, crcData;
    uint32_t displayName;  // CRC
    char saveName[32], repName[32];
    int32_t strings, language, lngCount, crcLngTOC, uiKeyCount, voKeyCount, voTagSize, crcKeys, chapterCount, levelCount;
    int32_t paramCount, factionCount, slotCount, splevels, mpchapters, imageWidth, imageHeight, firstImages, crcImages;
};
static_assert(sizeof(CamCampaign) == 160);

struct CamLevel {
    uint32_t displayName, spFaction;  // CRC
    char file[64], intro[32], outro[32];
    int32_t vochapter, leaderboard;
    uint32_t objectives[8];  // CRC
    int32_t factions;  // index of the first CamFaction
    int32_t count, offset, size, crc, imageCount, flags, waveSize, soundSize;
};
static_assert(sizeof(CamLevel) == 212);

struct CamChapter {
    uint32_t displayName;  // CRC
    int32_t levels;  // index of the first CamLevel
    int32_t levelCount;
    int32_t params;  // index of the first CamParam
    int32_t paramCount;
    uint32_t replacements[8][10];  // CRC
};
static_assert(sizeof(CamChapter) == 340);

struct CamFaction {
    uint32_t name, displayName, image, nativeKey, briefingKey, briefingImage;  // CRC
    int32_t color;
    int32_t slots;  // index of the first CamSlot
    int32_t count;
};
static_assert(sizeof(CamFaction) == 36);

struct CamSlot {
    uint32_t name, displayName, image;  // CRC
    uint8_t optional;  // bool
};
static_assert(sizeof(CamSlot) == 16);

struct CamParam {
    uint32_t displayName;  // CRC
    int32_t count;
    uint32_t triggers[6], keys[6];  // CRC
};
static_assert(sizeof(CamParam) == 56);

// ---- Shell.mbk (CMenuAnimation) ----
// Times count thirtieths of a second.

struct MenuAnimHeader {
    int32_t _AnimDuration, _ItemCount, _TransitionCount, _SoundCount;
};
static_assert(sizeof(MenuAnimHeader) == 16);

struct CImageItem {
    uint32_t _Name;  // CRC
    uint8_t _bTileU, _bTileV, _bLevel;  // bool
    int32_t _Count;
    uint32_t _Keys;  // (set when loaded: the keys follow the items, in their order)
};
static_assert(sizeof(CImageItem) == 16);

struct CImageKey {
    int32_t _Time;
    float _U1, _V1, _U2, _V2, _Alpha;
};
static_assert(sizeof(CImageKey) == 24);

struct CTransitionKey {
    int32_t _Time, _Duration;
    int32_t _Effect;  // TEffect: 0 blend, 1 dissolve, 2 static
    int32_t _Image1, _Image2;
};
static_assert(sizeof(CTransitionKey) == 20);

struct CSoundKey {
    int32_t _Time;
    uint32_t _Sound, _BankSound;  // CRC
};
static_assert(sizeof(CSoundKey) == 12);
}  // namespace fswth::import
