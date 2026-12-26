#include "fswth/network/CNetCommandSet.h"

#include "fswth/network/CNetLag.h"
#include "fswth/network/CNetSyncHash.h"
#include "fswth/network/CNetTimeStamp.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CNetCommandSet CNetCommandSet::GetHeartbeat(const CNetLag &lag) {
    static CNetCommandHeartbeat heartbeat;
    CNetCommandSet set;
    set.AddCommand(&heartbeat._type, sizeof(heartbeat));
    set.SetCmdTime(lag.GetCmdTime());
    set.SetSyncHash(CNetSyncHash::GetGameHash());
    set.SetGotTime(lag.GetGotTime());
    return set;
}

CNetCommandSet::CNetCommandSet(const CNetCommandSet &set) {
    *this = set;
}

CNetCommandSet &CNetCommandSet::operator=(const CNetCommandSet &set) {
    _Header = set._Header;
    memmove(_CommandBuffer, set._CommandBuffer, set._Header.Size);
    _pCommand = _CommandBuffer;
    _UniqueID = set._UniqueID;
    return *this;
}

CNetCommandSet::CNetCommandSet() {
    Clear();
}

void CNetCommandSet::Clear() {
    _pCommand = _CommandBuffer;
    _Header.Size = 0;
    _Header.NumCommands = 0;
    _Header.syncHash = CNetSyncHash();
    _UniqueID = 0xffffffff;
    memset(_CommandBuffer, 0, sizeof(_CommandBuffer));
    _Header.gotTimeStamp = CNetTimeStamp();
    _Header.cmdTimeStamp = CNetTimeStamp();
    _Header.onTimeStamp = CNetTimeStamp::GetTickCount();
}

bool CNetCommandSet::IsEmpty() const {
    return _Header.NumCommands == 0;
}

bool CNetCommandSet::IsHeartbeat() const {
    return _Header.NumCommands != 0 && _CommandBuffer[0] == 0;
}

unsigned char CNetCommandSet::GetNumCommands() const {
    return _Header.NumCommands;
}

void CNetCommandSet::SetNumCommands(unsigned char NumCommands) {
    _Header.NumCommands = NumCommands;
}

CNetTimeStamp CNetCommandSet::GetOnTime() const {
    return _Header.onTimeStamp;
}

void CNetCommandSet::SetOnTime(const CNetTimeStamp &timestamp) {
    _Header.onTimeStamp._netTime = timestamp._netTime;
}

CNetTimeStamp CNetCommandSet::GetGotTime() const {
    return _Header.gotTimeStamp;
}

void CNetCommandSet::SetGotTime(const CNetTimeStamp &timestamp) {
    _Header.gotTimeStamp._netTime = timestamp._netTime;
}

CNetTimeStamp CNetCommandSet::GetCmdTime() const {
    return _Header.cmdTimeStamp;
}

void CNetCommandSet::SetCmdTime(const CNetTimeStamp &timestamp) {
    _Header.cmdTimeStamp._netTime = timestamp._netTime;
}

CNetSyncHash CNetCommandSet::GetSyncHash() const {
    return _Header.syncHash;
}

void CNetCommandSet::SetSyncHash(const CNetSyncHash &syncHash) {
    _Header.syncHash._hash = syncHash._hash;
}

const uint32_t CNetCommandSet::GetFrom() const {
    return _UniqueID;
}

void CNetCommandSet::SetFrom(const uint32_t UniqueID) {
    _UniqueID = UniqueID;
}

unsigned char CNetCommandSet::GetNextCommandType() const {
    return *_pCommand;
}

void CNetCommandSet::Merge(const CNetCommandSet &set) {
    if (_Header.Size + set._Header.Size > (int)sizeof(_CommandBuffer))
        return;
    memcpy(_CommandBuffer + _Header.Size, set._CommandBuffer, set._Header.Size);
    _Header.Size += set._Header.Size;
    _Header.NumCommands += set._Header.NumCommands;
}

bool CNetCommandSet::operator==(const CNetCommandSet &rhs) const {
    return _UniqueID == rhs._UniqueID && GetOnTime() == rhs.GetOnTime();
}

void CNetCommandSet::Write(CBitStream *pStream) const {
    if (!pStream)
        return;
    unsigned char packet[PACKET_HEADER_SIZE + sizeof(_CommandBuffer)];
    const unsigned short size = MakePacket(packet, sizeof(packet));
    pStream->WriteBits(SC_COMMAND, CBitStream::_lCommandBitSize);
    pStream->WriteBits(size, 16);
    for (int i = 0; i < size; i++)
        pStream->WriteBits(packet[i], 8);
}

// The end of the stream can cut a record short: a length that does not fit leaves the set empty.
void CNetCommandSet::Read(CBitStream *pStream) {
    if (!pStream || pStream->ReadBits(CBitStream::_lCommandBitSize) != SC_COMMAND)
        return;
    unsigned char packet[PACKET_HEADER_SIZE + sizeof(_CommandBuffer)];
    const uint32_t size = pStream->ReadBits(16);
    if (size < PACKET_HEADER_SIZE || size > sizeof(packet))
        return;
    for (uint32_t i = 0; i < size; i++)
        packet[i] = (unsigned char)pStream->ReadBits(8);
    RestoreFromPacket(packet, size);
}

void CNetCommandSet::AddCommand(const unsigned char *pData, uint32_t size) {
    if (_Header.Size + size > sizeof(_CommandBuffer))
        return;
    memcpy(_CommandBuffer + _Header.Size, pData, size);
    _Header.Size += (unsigned short)size;
    _Header.NumCommands++;
}

void CNetCommandSet::GetNextCommand(unsigned char *pData, uint32_t size) {
    if (_pCommand + size > _CommandBuffer + sizeof(_CommandBuffer))
        return;
    memcpy(pData, _pCommand, size);
    _pCommand += size;
}

void CNetCommandSet::SetFirstCommand() {
    _pCommand = _CommandBuffer;
}

static void Put(unsigned char *&p, uint32_t value, int bytes) {
    for (int i = 0; i < bytes; i++)
        *p++ = (unsigned char)(value >> (i * 8));
}

static uint32_t Take(const unsigned char *&p, int bytes) {
    uint32_t value = 0;
    for (int i = 0; i < bytes; i++)
        value |= (uint32_t)*p++ << (i * 8);
    return value;
}

unsigned short CNetCommandSet::MakePacket(unsigned char *pData, uint32_t maxsize) const {
    if (maxsize < (uint32_t)PACKET_HEADER_SIZE + _Header.Size)
        return 0;
    unsigned char *p = pData;
    Put(p, _Header.Size, 2);
    Put(p, _Header.gotTimeStamp._netTime, 4);
    Put(p, _Header.cmdTimeStamp._netTime, 4);
    Put(p, _Header.onTimeStamp._netTime, 4);
    Put(p, _Header.syncHash._hash, 4);
    Put(p, _Header.NumCommands, 1);
    memcpy(p, _CommandBuffer, _Header.Size);
    return PACKET_HEADER_SIZE + _Header.Size;
}

void CNetCommandSet::RestoreFromPacket(const unsigned char *pData, uint32_t size) {
    Clear();
    if (size < PACKET_HEADER_SIZE)
        return;
    const unsigned char *p = pData;
    const uint32_t commandSize = Take(p, 2);
    if (commandSize > sizeof(_CommandBuffer) || PACKET_HEADER_SIZE + commandSize > size)
        return;
    _Header.Size = (unsigned short)commandSize;
    _Header.gotTimeStamp._netTime = Take(p, 4);
    _Header.cmdTimeStamp._netTime = Take(p, 4);
    _Header.onTimeStamp._netTime = Take(p, 4);
    _Header.syncHash._hash = Take(p, 4);
    _Header.NumCommands = (unsigned char)Take(p, 1);
    memcpy(_CommandBuffer, p, commandSize);
}

CNetCommandSet::~CNetCommandSet() {}

CNetCommandHeartbeat::CNetCommandHeartbeat()
    : _type(0) {}

}  // namespace fswth
