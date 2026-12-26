#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetSyncHash.h"
#include "fswth/network/CNetTimeStamp.h"

namespace fswth {

struct CNetCommandHeartbeat {
    CNetCommandHeartbeat();

    const unsigned char _type;
};

struct tpacketheader {
    unsigned short Size;
    CNetTimeStamp gotTimeStamp;
    CNetTimeStamp cmdTimeStamp;
    CNetTimeStamp onTimeStamp;
    CNetSyncHash syncHash;
    unsigned char NumCommands;
};

class CNetCommandSet {
public:
    static CNetCommandSet GetHeartbeat(const CNetLag &lag);
    // Size, three time stamps, the hash and the count, without gaps
    static constexpr int PACKET_HEADER_SIZE = 19;

    CNetCommandSet();
    CNetCommandSet(const CNetCommandSet &set);
    CNetCommandSet &operator=(const CNetCommandSet &set);
    ~CNetCommandSet();
    void Clear();
    bool IsEmpty() const;
    bool IsHeartbeat() const;
    unsigned char GetNumCommands() const;
    void SetNumCommands(unsigned char NumCommands);
    CNetTimeStamp GetGotTime() const;
    void SetGotTime(const CNetTimeStamp &timestamp);
    CNetTimeStamp GetCmdTime() const;
    void SetCmdTime(const CNetTimeStamp &timestamp);
    CNetTimeStamp GetOnTime() const;
    void SetOnTime(const CNetTimeStamp &timestamp);
    CNetSyncHash GetSyncHash() const;
    void SetSyncHash(const CNetSyncHash &syncHash);
    const uint32_t GetFrom() const;
    void SetFrom(const uint32_t UniqueID);
    unsigned char GetNextCommandType() const;
    void Merge(const CNetCommandSet &set);
    bool operator==(const CNetCommandSet &rhs) const;
    void AddCommand(const unsigned char *pData, uint32_t size);
    void GetNextCommand(unsigned char *pData, uint32_t size);
    void SetFirstCommand();
    unsigned short MakePacket(unsigned char *pData, uint32_t maxsize) const;
    void RestoreFromPacket(const unsigned char *pData, uint32_t size);
    void Write(CBitStream *pStream) const;
    void Read(CBitStream *pStream);

    tpacketheader _Header;
    unsigned char _CommandBuffer[1285];
    unsigned char *_pCommand;
    uint32_t _UniqueID;
};

}  // namespace fswth
