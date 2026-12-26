#pragma once
// Types of the console's SDK and of the physics library that the game's classes hold by value. They only have to
// exist here; the packages that port their users replace them.
#include "fswth/fwd.h"
#include "fswth/libraries/physics/Math.h"
#include "fswth/runtime/fast_delegate.h"

namespace fswth {

// A player's name with its end; the names were 15 letters there, accounts of WarriorSpy have up to 30.
inline constexpr int kNameSize = 32;

struct in_addr {
    union {
        union {
            struct {
                unsigned char s_b1;
                unsigned char s_b2;
                unsigned char s_b3;
                unsigned char s_b4;
            } S_un_b;
            struct {
                unsigned char s_b1;
                unsigned char s_b2;
                unsigned char s_b3;
                unsigned char s_b4;
            } S_un_w;
            uint32_t S_addr;
        };
    } S_un;
};

struct sockaddr_in {
    short sin_family;
    unsigned short sin_port;
    in_addr sin_addr;
    char sin_zero[8];
};

struct XNADDR {
    in_addr ina;
    in_addr inaOnline;
    unsigned short wPortOnline;
    unsigned char abEnet[6];
    unsigned char abOnline[20];
};

struct XNKEY {
    unsigned char ab[16];
};

struct XNKID {
    unsigned char ab[8];
};

struct _D3DPixelShaderDef {
    uint32_t PSAlphaInputs[8];
    uint32_t PSFinalCombinerInputsABCD;
    uint32_t PSFinalCombinerInputsEFG;
    uint32_t PSConstant0[8];
    uint32_t PSConstant1[8];
    uint32_t PSAlphaOutputs[8];
    uint32_t PSRGBInputs[8];
    uint32_t PSCompareMode;
    uint32_t PSFinalCombinerConstant0;
    uint32_t PSFinalCombinerConstant1;
    uint32_t PSRGBOutputs[8];
    uint32_t PSCombinerCount;
    uint32_t PSTextureModes;
    uint32_t PSDotMapping;
    uint32_t PSInputTexture;
    uint32_t PSC0Mapping;
    uint32_t PSC1Mapping;
    uint32_t PSFinalCombinerConstants;
};

struct _SYSTEMTIME {
    unsigned short wYear;
    unsigned short wMonth;
    unsigned short wDayOfWeek;
    unsigned short wDay;
    unsigned short wHour;
    unsigned short wMinute;
    unsigned short wSecond;
    unsigned short wMilliseconds;
};

struct _OVERLAPPED {
    uint32_t Internal;
    uint32_t InternalHigh;
    uint32_t Offset;
    uint32_t OffsetHigh;
    void *hEvent;
};

// 12 bytes, as in the packets
#pragma pack(push, 4)
struct _XUID {
    union {
        uint64_t qwUserID;
        uint64_t qwTeamID;
    };
    uint32_t dwUserFlags;
};
#pragma pack(pop)

struct _FILETIME {
    uint32_t dwLowDateTime;
    uint32_t dwHighDateTime;
};

struct _XONLINE_FRIEND {
    _XUID xuid;
    char szGamertag[kNameSize];
    uint32_t dwFriendState;
    _FILETIME gameinviteTime;
    XNKID sessionID;
    uint32_t dwTitleID;
    unsigned char StateDataSize;
    unsigned char StateData[32];
    unsigned char bReserved;
};

struct _XONLINE_ACCEPTED_GAMEINVITE {
    _XONLINE_FRIEND InvitingFriend;
    _XUID xuidAcceptedFriend;
    _FILETIME InviteAcceptTime;
    _XUID xuidLogonUsers[4];
};

struct _D3DSTREAM_INPUT {
    D3DVertexBuffer *VertexBuffer;
    unsigned int Stride;
    unsigned int Offset;
};

struct _DSEFFECTIMAGELOC {
    uint32_t dwI3DL2ReverbIndex;
    uint32_t dwCrosstalkIndex;
};

struct _DSI3DL2LISTENER {
    int32_t lRoom;
    int32_t lRoomHF;
    float flRoomRolloffFactor;
    float flDecayTime;
    float flDecayHFRatio;
    int32_t lReflections;
    float flReflectionsDelay;
    int32_t lReverb;
    float flReverbDelay;
    float flDiffusion;
    float flDensity;
    float flHFReference;
};

struct _XONLINE_USER {
    _XUID xuid;
    char szGamertag[kNameSize];
    uint32_t dwUserOptions;
    unsigned char passcode[4];
    unsigned char reserved[72];
    HRESULT hr;
};

struct _D3DLOCKED_BOX {
    int RowPitch;
    int SlicePitch;
    void *pBits;
};

struct _D3DLOCKED_RECT {
    int Pitch;
    void *pBits;
};

struct _D3DPRESENT_PARAMETERS_ {
    unsigned int BackBufferWidth;
    unsigned int BackBufferHeight;
    _D3DFORMAT BackBufferFormat;
    unsigned int BackBufferCount;
    uint32_t MultiSampleType;
    _D3DSWAPEFFECT SwapEffect;
    HWND__ *hDeviceWindow;
    int Windowed;
    int EnableAutoDepthStencil;
    _D3DFORMAT AutoDepthStencilFormat;
    uint32_t Flags;
    unsigned int FullScreen_RefreshRateInHz;
    unsigned int FullScreen_PresentationInterval;
    D3DSurface *BufferSurfaces[3];
    D3DSurface *DepthStencilSurface;
};

struct tagRECT {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
};

struct _DSI3DL2OBSTRUCTION {
    int32_t lHFLevel;
    float flLFRatio;
};

struct _DSI3DL2OCCLUSION {
    int32_t lHFLevel;
    float flLFRatio;
};

struct _DSI3DL2BUFFER {
    int32_t lDirect;
    int32_t lDirectHF;
    int32_t lRoom;
    int32_t lRoomHF;
    float flRoomRolloffFactor;
    _DSI3DL2OBSTRUCTION Obstruction;
    _DSI3DL2OCCLUSION Occlusion;
};

struct _DSMIXBINVOLUMEPAIR {
    uint32_t dwMixBin;
    int32_t lVolume;
};

struct _DSVOICEPROPS {
    uint32_t dwMixBinCount;
    _DSMIXBINVOLUMEPAIR MixBinVolumePairs[8];
    int32_t lPitch;
    int32_t l3DDistanceVolume;
    int32_t l3DConeVolume;
    int32_t l3DDopplerPitch;
    int32_t lI3DL2DirectVolume;
    int32_t lI3DL2RoomVolume;
};

struct D3DResource {
    uint32_t Common;
    uint32_t Data;
    uint32_t Lock;
};

struct D3DVertexBuffer : public D3DResource {
};

struct _XONLINE_LATEST_ACCEPTED_GAMEINVITE {
    _XUID xuidAcceptedUser;
    _XUID xuidInvitingUser;
    char szInvitingUserGamertag[kNameSize];
    XNKID SessionID;
    _FILETIME InviteAcceptTime;
    _XUID xuidLogonUsers[4];
};

struct _XONLINE_STAT {
    unsigned short wID;
    _XONLINE_STAT_TYPE type;
    union {
        int32_t lValue;
        int64_t llValue;
        double dValue;
        const unsigned short *lpString;
    };
};

struct _XONLINE_STAT_SPEC {
    _XUID xuidUser;
    uint32_t dwLeaderBoardID;
    uint32_t dwNumStats;
    _XONLINE_STAT *pStats;
};

struct _XONLINE_STAT_USER {
    _XUID xuidUser;
    union {
        char szGamertag[kNameSize];
        unsigned short wszTeamName[kNameSize];
    };
};

struct _XONLINE_ATTRIBUTE {
    uint32_t dwAttributeID;
    int fChanged;
    union {
        union {
            struct {
                uint64_t qwValue;
            } integer;
            struct {
                uint64_t qwValue;
            } string;
            struct {
                uint64_t qwValue;
            } blob;
        };
    } info;
};

struct _XONLINE_MSG_SEND_RESULT {
    _XUID xuidRecipient;
    HRESULT hr;
    uint32_t dwMessageID;
};

struct _XONLINE_MSG_SUMMARY {
    _XUID xuidSender;
    unsigned char bMsgType;
    uint64_t qwMessageContext;
    _FILETIME ftSentTime;
    uint32_t dwMessageID;
    uint32_t dwMessageFlags;
    uint32_t dwSenderTitleID;
    unsigned short wExpireMinutes;
    unsigned short cbDetails;
    char szSenderName[16];
};

struct _XONLINE_MUTELISTUSER {
    _XUID xuid;
    uint32_t dwReserved;
};

struct _XHV_VOICE_MASK {
    float fSpecEnergyWeight;
    float fPitchScale;
    float fWhisperValue;
    float fRoboticValue;
};

struct _XINPUT_GAMEPAD {
    unsigned short wButtons;
    unsigned char bAnalogButtons[8];
    short sThumbLX;
    short sThumbLY;
    short sThumbRX;
    short sThumbRY;
};

struct _XINPUT_CAPABILITIES {
    unsigned char SubType;
    unsigned short Reserved;
    union {
        _XINPUT_GAMEPAD Gamepad;
    } In;
    union {
        _XINPUT_GAMEPAD Gamepad;
    } Out;
};

struct _XINPUT_FEEDBACK_HEADER {
    uint32_t dwStatus;
    void *hEvent;
    unsigned char Reserved[58];
};

struct _XINPUT_RUMBLE {
    unsigned short wLeftMotorSpeed;
    unsigned short wRightMotorSpeed;
};

struct _XINPUT_FEEDBACK {
    _XINPUT_FEEDBACK_HEADER Header;
    _XINPUT_RUMBLE Rumble;
};

struct _XACT_TRACK_EVENT_HEADER {
    uint32_t dwType : 8;
    uint32_t dwTimeStamp : 24;
    unsigned char bSize;
    unsigned char bFlags;
    union {
        unsigned short wLoopCount;
        unsigned short wStepCount;
        unsigned short wExtraFlags;
    };
};

struct _D3DVERTEXSHADERINPUT {
    uint32_t StreamIndex;
    uint32_t Offset;
    uint32_t Format;
    unsigned char TessType;
    unsigned char TessSource;
};

struct _D3DGAMMARAMP {
    unsigned char red[256];
    unsigned char green[256];
    unsigned char blue[256];
};

struct D3DPalette : public D3DResource {
};

struct _IO_STATUS_BLOCK {
    union {
        int32_t Status;
        void *Pointer;
    };
    uint32_t Information;
};

union _LARGE_INTEGER {
    union {
        struct {
            uint32_t LowPart;
            int32_t HighPart;
        };
        struct {
            uint32_t LowPart;
            int32_t HighPart;
        } u;
        int64_t QuadPart;
    };
};

struct _XONLINE_ATTRIBUTE_SPEC {
    uint32_t dwType;
    uint32_t dwLength;
};

struct _STRING {
    unsigned short Length;
    unsigned short MaximumLength;
    char *Buffer;
};

struct _CSTRING {
    unsigned short Length;
    unsigned short MaximumLength;
    const char *Buffer;
};

struct _DSMIXBINS {
    uint32_t dwMixBinCount;
    const _DSMIXBINVOLUMEPAIR *lpMixBinVolumePairs;
};

struct tWAVEFORMATEX {
    unsigned short wFormatTag;
    unsigned short nChannels;
    uint32_t nSamplesPerSec;
    uint32_t nAvgBytesPerSec;
    unsigned short nBlockAlign;
    unsigned short wBitsPerSample;
    unsigned short cbSize;
};

struct _D3DVECTOR {
    float x;
    float y;
    float z;
};

struct _CBRCModeInfo {
    int32_t m_iAvgMode;
    int32_t m_iAvgModeForcedHigh;
    int32_t m_rgiList[12];
};

struct _CBRCListForModeInfo {
    uint32_t m_nSamplingRate;
    uint32_t m_nAvgBitRate;
    _CBRCModeInfo m_rgtClassModeInfo[4];
};

struct _strflt {
    int sign;
    int decpt;
    int flag;
    char *mantissa;
};

struct _FloatOutStruct {
    short exp;
    char sign;
    char ManLen;
    char man[22];
};

struct _TIME_ZONE_INFORMATION {
    int32_t Bias;
    unsigned short StandardName[32];
    _SYSTEMTIME StandardDate;
    int32_t StandardBias;
    unsigned short DaylightName[32];
    _SYSTEMTIME DaylightDate;
    int32_t DaylightBias;
};

struct _Init_atexit {
};

struct _D3DVERTEXATTRIBUTEFORMAT {
    _D3DVERTEXSHADERINPUT Input[16];
};

struct _D3DVIEWPORT8 {
    uint32_t X;
    uint32_t Y;
    uint32_t Width;
    uint32_t Height;
    float MinZ;
    float MaxZ;
};

struct _D3DMATRIX {
    union {
        struct {
            float _11;
            float _12;
            float _13;
            float _14;
            float _21;
            float _22;
            float _23;
            float _24;
            float _31;
            float _32;
            float _33;
            float _34;
            float _41;
            float _42;
            float _43;
            float _44;
        };
        float m[4][4];
    };
};

struct _XACT_FILEIO_CALLBACKS {
    int (*ReadFileCallback)(void *, void *, uint32_t, uint32_t *, _OVERLAPPED *);
    int (*GetOverlappedResultCallback)(void *, _OVERLAPPED *, uint32_t *, int);
};

struct _LIST_ENTRY {
    _LIST_ENTRY *Flink;
    _LIST_ENTRY *Blink;
};

struct _DS3DCALCLISTENER_STAGE0 {
    _D3DVECTOR vPosition;
    _D3DVECTOR vVelocity;
    _D3DVECTOR vOrientFront;
    _D3DVECTOR vOrientTop;
    float flDistanceFactor;
    float flRolloffFactor;
    float flDopplerFactor;
};

struct _DS3DCALCLISTENER_STAGE1 {
    _D3DVECTOR vNormOrient;
};

struct _DS3DCALCLISTENER {
    uint32_t dwChangeMask;
    uint32_t dwValidMask;
    _DS3DCALCLISTENER_STAGE0 Stage0;
    _DS3DCALCLISTENER_STAGE1 Stage1;
};

struct _DS3DCALCI3DL2LISTENER {
    uint32_t dwChangeMask;
    int32_t lRoom;
    int32_t lRoomHF;
    float flRoomRolloffFactor;
    float flDecayTime;
    float flDecayHFRatio;
    int32_t lReflections;
    float flReflectionsDelay;
    int32_t lReverb;
    float flReverbDelay;
    float flDiffusion;
    float flDensity;
    float flHFReference;
};

struct _KFLOATING_SAVE {
    uint32_t ControlWord;
    uint32_t StatusWord;
    uint32_t ErrorOffset;
    uint32_t ErrorSelector;
    uint32_t DataOffset;
    uint32_t DataSelector;
    uint32_t Cr0NpxState;
    uint32_t Spare1;
};

struct _KINTERRUPT {
    unsigned char (*ServiceRoutine)(_KINTERRUPT *, void *);
    void *ServiceContext;
    uint32_t BusInterruptLevel;
    uint32_t Irql;
    unsigned char Connected;
    unsigned char ShareVector;
    unsigned char Mode;
    uint32_t ServiceCount;
    uint32_t DispatchCode[22];
};

struct XNetParams {
    unsigned char cfgSizeOfStruct;
    unsigned char cfgFlags;
    unsigned char cfgPrivatePoolSizeInPages;
    unsigned char cfgEnetReceiveQueueLength;
    unsigned char cfgIpFragMaxSimultaneous;
    unsigned char cfgIpFragMaxPacketDiv256;
    unsigned char cfgSockMaxSockets;
    unsigned char cfgSockDefaultRecvBufsizeInK;
    unsigned char cfgSockDefaultSendBufsizeInK;
    unsigned char cfgKeyRegMax;
    unsigned char cfgSecRegMax;
    unsigned char cfgQosDataLimitDiv4;
    unsigned char cfgEnetTransmitQueueLength;
    unsigned char cfgEnetArpReqRetries;
    unsigned char cfgEnetArpRexmitTimeoutInSeconds;
    unsigned char cfgEnetArpPosCacheTimeoutInMinutes;
    unsigned char cfgEnetArpNegCacheTimeoutInMinutes;
    unsigned char cfgIpFragTimeoutInSeconds;
    unsigned char cfgIpDefaultTos;
    unsigned char cfgIpDefaultTtl;
    unsigned char cfgDhcpDiscoverLoopLimit;
    unsigned char cfgDhcpDiscoverRetryCount;
    unsigned char cfgDhcpRebootRetryCount;
    unsigned char cfgDhcpRequestRetryCount;
    unsigned char cfgDhcpInformRetryCount;
    unsigned char cfgDhcpRexmitTimeoutInSeconds;
    unsigned char cfgDhcpRetryMaxTimeoutInSeconds;
    unsigned char cfgDhcpRenewMinTimeoutInSeconds;
    unsigned char cfgDhcpMinLeaseTimeInMinutes;
    unsigned char cfgDhcpMaxLeaseTimeInDays;
    unsigned char cfgDhcpMinSavedLeaseTimeInHours;
    unsigned char cfgDhcpMaxSavedLeaseTimeInDays;
    unsigned char cfgDhcpDeclineWaitInSeconds;
    unsigned char cfgPppoeDiscoverLoopLimit;
    unsigned char cfgPppoeDiscoverServerLimit;
    unsigned char cfgPppoeDiscoverRetryCount;
    unsigned char cfgPppoeRequestRetryCount;
    unsigned char cfgPppoeLcpRetryCount;
    unsigned char cfgPppoeRexmitTimeoutInSeconds;
    unsigned char cfgPppoePulseTimeoutInSeconds;
    unsigned char cfgPppoeTimeoutInSecondsDiv10;
    unsigned char cfgAutoIPDiscoverLoopLimit;
    unsigned char cfgAutoIPTestArpRetries;
    unsigned char cfgAutoIPTestArpRexmitTimeoutIn200ms;
    unsigned char cfgAutoIPRetryTimeoutIn200ms;
    unsigned char cfgSockMaxListenBacklog;
    unsigned char cfgSockMaxSendBufsizeInK;
    unsigned char cfgSockMaxRecvBufsizeInK;
    unsigned char cfgSockSegmentLifetimeInSeconds;
    unsigned char cfgSockConnectTimeoutInSeconds;
    unsigned char cfgSockLingerTimeoutInSeconds;
    unsigned char cfgSockRexmitRetries;
    unsigned char cfgSockRexmitTimeoutInSeconds;
    unsigned char cfgSockRexmitMinTimeoutInSeconds;
    unsigned char cfgSockRexmitMaxTimeoutInSeconds;
    unsigned char cfgSockPersistTimeoutInSeconds;
    unsigned char cfgKeyExXbToXbRexmitRetries;
    unsigned char cfgKeyExXbToXbRexmitTimeoutInSeconds;
    unsigned char cfgKeyExXbToSgRexmitRetries;
    unsigned char cfgKeyExXbToSgRexmitTimeoutInSeconds;
    unsigned char cfgDnsRetries;
    unsigned char cfgDnsTimeoutInSeconds;
    unsigned char cfgSecRegVisitInSeconds;
    unsigned char cfgSecRegPulseTimeoutInSeconds;
    unsigned char cfgSecRegTimeoutInSecondsDiv10;
    unsigned char cfgQosSrvInfoMaxSimultaneous;
    unsigned char cfgQosSrvInfoTimeoutInSeconds;
    unsigned char cfgQosSrvDefaultBitsPerSecInK;
    unsigned char cfgQosSrvWaitTimeInSeconds;
    unsigned char cfgQosCliDefaultBitsPerSecInK;
    unsigned char cfgQosCliNatOpenTimeoutInSeconds;
    unsigned char cfgQosCliNatOpenRetries;
    unsigned char cfgQosCliProbeTimeoutInSeconds;
    unsigned char cfgQosCliProbeRetries;
    unsigned char cfgQosCliGetDataTimeoutInSeconds;
    unsigned char cfgQosCliGetDataRetries;
};

struct _DISPATCHER_HEADER {
    unsigned char Type;
    unsigned char Absolute;
    unsigned char Size;
    unsigned char Inserted;
    int32_t SignalState;
    _LIST_ENTRY WaitListHead;
};

union _ULARGE_INTEGER {
    union {
        struct {
            uint32_t LowPart;
            uint32_t HighPart;
        };
        struct {
            uint32_t LowPart;
            uint32_t HighPart;
        } u;
        uint64_t QuadPart;
    };
};

struct _KTIMER {
    _DISPATCHER_HEADER Header;
    _ULARGE_INTEGER DueTime;
    _LIST_ENTRY TimerListEntry;
    _KDPC *Dpc;
    int32_t Period;
};

struct _KDPC {
    short Type;
    unsigned char Inserted;
    unsigned char Padding;
    _LIST_ENTRY DpcListEntry;
    void (*DeferredRoutine)(_KDPC *, void *, void *, void *);
    void *DeferredContext;
    void *SystemArgument1;
    void *SystemArgument2;
};

struct _HAWK_SAMPLE_RATE_INFORMATION {
    unsigned short nSamplePerSecond;
    unsigned char BytesPerUSBFrame;
    unsigned char ExtraSampleInterval;
};

struct _LAUNCH_DATA {
    unsigned char Data[3072];
};
// --- physics library
class hkError {
public:
    enum Message : int { MESSAGE_REPORT, MESSAGE_WARNING, MESSAGE_ASSERT, MESSAGE_ERROR };
};

// The online service's results the game tells apart, as unsigned numbers
inline constexpr uint32_t XONLINE_E_LOGON_NO_NETWORK_CONNECTION = 0x80151000, XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE = 0x80151001,
        XONLINE_E_LOGON_UPDATE_REQUIRED = 0x80151002, XONLINE_E_LOGON_SERVERS_TOO_BUSY = 0x80151003,
        XONLINE_E_LOGON_CONNECTION_LOST = 0x80151004, XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON = 0x80151005,
        XONLINE_E_LOGON_INVALID_USER = 0x80151006, XONLINE_E_SILENT_LOGON_DISABLED = 0x80151200,
        XONLINE_S_LOGON_USER_HAS_MESSAGE = 0x001512f0;
// The game's own: no network cable, noticed while logged out and while logged in
inline constexpr uint32_t NET_E_CABLE_LOST = 0xf0000001, NET_E_CABLE_LOST_ONLINE = 0xf0000002;

inline constexpr uint32_t XNET_CONNECT_STATUS_LOST = 3;
// STAND-IN: the console's secure connections; lost players are found by the game's own keep-alive.
inline uint32_t XNetGetConnectStatus(const in_addr &) { return 0; }
// STAND-IN: the console's setting to sign in at the start; WarriorSpy's sign-in replaces it.
inline uint32_t XGetAutoLogonFlag() { return 0; }

}  // namespace fswth
