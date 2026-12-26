#pragma once
#include <cstdint>
#include <string>
#include <string_view>

class CReplayManager;

namespace fsw::coop {
struct Launch;
class Handshake;
class Trade;
enum class Frame { Wait, Advance, PartnerWait, PartnerLeft, MovieTimeout, End };
void Start(Launch launch, Handshake handshake, std::u16string teammate);
const char16_t* Teammate();
void Loaded(uint64_t contentVersion);
bool WaitingForStart();
bool CanCancelLoad();
void Redeploy(uint32_t mission, std::string save = {}, bool failed = false);
const std::string& Snapshot();
void Restored();
Frame Advance(uint32_t gameMs, uint32_t hash, CReplayManager* recorder = nullptr);
void BeginReplay();
void EndReplay();
bool AdvanceReplay(uint32_t gameMs, CReplayManager& reader);
bool QueuedOrders();
void ContinueSolo();
void Finish();
bool Active();  // network session
bool Cooperative();  // network or local split
int Difficulty();
bool Hosting();
// The session tick rate the host announced (network/compat.h), 0 before the first final Start / without a session.
int SessionRate();
// The port text key of the last session's load-barrier refusal (another game version / other content), once.
const char* TakeRefusal();
void SendSkipCinematic();
bool TakeCinematicSkip();
bool SyncSavepoint(bool saved);
// CNetManager +0x470 (ContinueFromSavepointHandling 0x22d1c0: the host's MMI_SaveReplays, sent with
// NET_HANDSHAKE_SAVEPOINT): RebootForSaves 0x22d330 reboots both machines into the save when it is set and lets the
// mission go on otherwise. Read once after SyncSavepoint.
bool TakeRebootForSaves();
void Queue(std::string order);
// The CNetTrade of the network session (null without one). The calls
// below send through the session's socket. Advance processes the packets.
Trade* CurrentTrade();
bool InitiateTrade(std::string data, std::string_view name);
bool AcceptTrade();
void CancelTrade();  // CUILiveManager::CancelTrade: withdraws or declines
// CLiveMuteList 0x2242a8..: players by name, for this run of the game.
bool Muted(const std::u16string& player);
void SetMuted(const std::u16string& player, bool muted);
// CNetFacade::IsRemotePlayerTalking 0x21d2b8.
bool PeerTalking();
struct Presence;
bool PartnerVR();
bool PartnerArms();
bool PartnerFingers();
bool PartnerRifle();
void LocalPose(const Presence& pose);
Presence PartnerPose();
// GetRemotePlayerVoiceState: 0 no voice, 1 voice on, 2 muted.
int PartnerVoice();
}
