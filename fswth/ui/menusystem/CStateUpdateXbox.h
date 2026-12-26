#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/ui/menusystem/CStateUpdate.h"

namespace fswth {

struct CNetData {
    _XONLINE_USER _User;
};

class CStateUpdateXbox : public CStateUpdate {
public:
    CStateUpdateXbox(const CStateUpdateXbox &) = default;
    CStateUpdateXbox();
    ~CStateUpdateXbox();
    virtual bool XBControllerLost() override;
    virtual bool XBNetworkCableLost() override;
    virtual bool XBDuplicateSignIn() override;
    void VideoUpdate();
    void XBCachingUpdate();
    void XBStartMenuUpdate();
    void XBControllerLostUpdate();
    void XBNetworkCableLostUpdate();
    void XBDuplicateSignInUpdate();
    void XBCrossGameInviteCheckUpdate();
    void XBCrossGameInviteMsgUpdate();
    void XBDiskSpaceCheckUpdate();
    void XBDiskSpaceWarningUpdate();
    void StartUpWarningUpdate();
    void ProfileCreateUpdate();
    void ReplayNameSelectionUpdate();
    void CheatsUpdate();
    void CreateAccountUpdate();
    void ChooseAccountUpdate();
    void AccountUpdate();
    void AccountTextUpdate();
    void DiscordUpdate();
    void CloudSaveUpdate();
    void LiveMenuUpdate();
    void FriendsListUpdate();
    void FriendsActionUpdate();
    void FriendsBlockRequestConfirmationUpdate();
    void FriendsRemoveConfirmationUpdate();
    void CrossInviteDiscWarningUpdate();
    void MessageFeedbackUpdate();
    void MessageFeedbackConfirmUpdate();
    void MessageAttachUpdate();
    void MessageRecorderUpdate();
    void MessageRecordingUpdate();
    void MessagePostRecordingUpdate();
    void MessageReplayUpdate();
    void MessageReplayerUpdate();
    void MessagePlayerUpdate();
    void RecentPlayerFeedbackUpdate();
    void RecentPlayerFeedbackConfirmationUpdate();
    void PlayerListUpdate();
    void ControllerLostUpdate();
    void NetworkCableLostUpdate();
    void XboxPasscodeEntryUpdate();
    void PasscodeInvalidUpdate();
    void XboxDuplicateSignInUpdate();
    void MsgSummaryWriteUpdate();
    void XBOptionsUpdate();
    void MPGameNameCreateUpdate();
    void VideoOptionsUpdate();
    void DisplayOptionsUpdate();
    void PictureOptionsUpdate();
    void RenderingOptionsUpdate();
    void DetailOptionsUpdate();
    void AudioOptionsUpdate();
    void DownloadableContentUpdate();
    void ControllerOptionsUpdate();
    CStateUpdateXbox &operator=(const CStateUpdateXbox &) = default;
};

extern bool g_bCacheOnce;
extern emessagetype g_msgType;
extern CNetData g_EventData;
extern float g_XBCachingProgress;

}  // namespace fswth
