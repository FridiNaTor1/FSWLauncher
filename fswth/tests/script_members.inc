// The members of the scripts that their parsers set. Written by tools/th/scripts.py --members.
#ifndef CLASS
#include "fswth/script/CBehavior.h"
#include "fswth/script/CBehaviorVehicle.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CGroupOrderScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CMedicScript.h"
#include "fswth/script/CNPCBehavior.h"
#include "fswth/script/CNPCScript.h"
#include "fswth/script/CSetupScript.h"
#include "fswth/script/CSoldierScript.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/QuinnTest2.h"
#include "fswth/script/behaviors/CActivateBehaviors.h"
#include "fswth/script/behaviors/CActivateParticleEffect.h"
#include "fswth/script/behaviors/CActivateSpawnEncounter.h"
#include "fswth/script/behaviors/CActivateSpawnNode.h"
#include "fswth/script/behaviors/CAddGroupToSlot.h"
#include "fswth/script/behaviors/CAddModule_Capture.h"
#include "fswth/script/behaviors/CAddModule_Explosives.h"
#include "fswth/script/behaviors/CAddModule_KOH.h"
#include "fswth/script/behaviors/CAddModule_Reserves.h"
#include "fswth/script/behaviors/CAddModule_Timer.h"
#include "fswth/script/behaviors/CAddSpawnNode.h"
#include "fswth/script/behaviors/CAlterSpawnPoolSize.h"
#include "fswth/script/behaviors/CChangeBehavior.h"
#include "fswth/script/behaviors/CChangeCounter.h"
#include "fswth/script/behaviors/CChangeMaxSpawn.h"
#include "fswth/script/behaviors/CChangeReserves.h"
#include "fswth/script/behaviors/CChangeSlotTicketCount.h"
#include "fswth/script/behaviors/CCivBehavior.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/script/behaviors/CCreateCapturableSpawnNode.h"
#include "fswth/script/behaviors/CCreateCounterTrigger.h"
#include "fswth/script/behaviors/CCreateExplosiveTarget.h"
#include "fswth/script/behaviors/CCreateHill.h"
#include "fswth/script/behaviors/CCreateMoveCursorTrigger.h"
#include "fswth/script/behaviors/CCreateMultiTrigger.h"
#include "fswth/script/behaviors/CCreateNoAmmoTrigger.h"
#include "fswth/script/behaviors/CCreateObjectStand.h"
#include "fswth/script/behaviors/CCreateRibbon.h"
#include "fswth/script/behaviors/CCreateScoreTrigger.h"
#include "fswth/script/behaviors/CCreateSpawnEncounter.h"
#include "fswth/script/behaviors/CCreateTicketTrigger.h"
#include "fswth/script/behaviors/CCreateVSTrigger.h"
#include "fswth/script/behaviors/CDamageProp.h"
#include "fswth/script/behaviors/CDeactivateSpawnEncounter.h"
#include "fswth/script/behaviors/CDeactivateSpawnNode.h"
#include "fswth/script/behaviors/CDeadBehavior.h"
#include "fswth/script/behaviors/CDespawnCharacters.h"
#include "fswth/script/behaviors/CDisableUI.h"
#include "fswth/script/behaviors/CDisplayMPMessage.h"
#include "fswth/script/behaviors/CEndgameAutoHeal.h"
#include "fswth/script/behaviors/CInactiveBehavior.h"
#include "fswth/script/behaviors/CMiscBeh.h"
#include "fswth/script/behaviors/CMoveToPoint.h"
#include "fswth/script/behaviors/CMultiAddSpawnNode.h"
#include "fswth/script/behaviors/CMultiRemoveSpawnNode.h"
#include "fswth/script/behaviors/COpforBehavior.h"
#include "fswth/script/behaviors/CRemoveSpawnNode.h"
#include "fswth/script/behaviors/CReplacements.h"
#include "fswth/script/behaviors/CRequestSpawn.h"
#include "fswth/script/behaviors/CSetAmmoLevel.h"
#include "fswth/script/behaviors/CSetDeathDelay.h"
#include "fswth/script/behaviors/CSetDestructableSpawnNodes.h"
#include "fswth/script/behaviors/CSetHUD.h"
#include "fswth/script/behaviors/CSetLevelGlobals.h"
#include "fswth/script/behaviors/CSetPar.h"
#include "fswth/script/behaviors/CSideChange.h"
#include "fswth/script/behaviors/CSlotTaken.h"
#include "fswth/script/behaviors/CSpawnCharacters.h"
#include "fswth/script/behaviors/CTeleport.h"
#include "fswth/script/behaviors/CTriggerDuration.h"
#include "fswth/script/behaviors/CVehicleChange.h"
#include "fswth/script/behaviors/ai_behaviors/CActivateGroupAI.h"
#include "fswth/script/behaviors/ai_behaviors/CActivateGroupAIVehicle.h"
#include "fswth/script/behaviors/ai_behaviors/CCustomOrder.h"
#include "fswth/script/behaviors/ai_behaviors/CGroupOrderScriptEx.h"
#include "fswth/script/behaviors/ai_behaviors/COrderDespawn.h"
#include "fswth/script/behaviors/ai_behaviors/COrderHoldStrict.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivConversation.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivEmotion.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivIdle.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivMourn.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivMoveToPoint.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivOpforSpy.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivRockThrowers.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivStatic.h"
#include "fswth/script/behaviors/npcbehaviors/CNPCPickup.h"
#include "fswth/script/behaviors/objectcreators/CCreateFaction.h"
#include "fswth/script/behaviors/objectcreators/CCreateSlot.h"
#include "fswth/script/behaviors/opfor_behaviors/CRecruitment.h"
#include "fswth/script/behaviors/opfor_behaviors/moving/CMoveAndFire.h"
#include "fswth/script/behaviors/opfor_behaviors/moving/CVehicleGunner.h"
#include "fswth/script/behaviors/opfor_behaviors/pathing/CMoveAlongPath.h"
#include "fswth/script/behaviors/opfor_behaviors/static/CStatic.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateAnimProp.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateCasevac.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateCellEdge.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateCinematic.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateCursor.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateExplosion.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateObjective.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePhysics.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateReport.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateSave.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateStrikeCursor.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateTalkBubble.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateVOReport.h"
#include "fswth/script/behaviors/scriptbehaviors/CAddAirstrikes.h"
#include "fswth/script/behaviors/scriptbehaviors/CAddObjectivePoints.h"
#include "fswth/script/behaviors/scriptbehaviors/CAllUSAlive.h"
#include "fswth/script/behaviors/scriptbehaviors/CAmbientSoundBehavior.h"
#include "fswth/script/behaviors/scriptbehaviors/CAutoSave.h"
#include "fswth/script/behaviors/scriptbehaviors/CCASEVACHere.h"
#include "fswth/script/behaviors/scriptbehaviors/CCASEVACed.h"
#include "fswth/script/behaviors/scriptbehaviors/CCallAirstrikes.h"
#include "fswth/script/behaviors/scriptbehaviors/CChangeGroupSlot.h"
#include "fswth/script/behaviors/scriptbehaviors/CCinematicSpace.h"
#include "fswth/script/behaviors/scriptbehaviors/CCreateStatusTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CEndGame.h"
#include "fswth/script/behaviors/scriptbehaviors/CEnterExitBehavior.h"
#include "fswth/script/behaviors/scriptbehaviors/CForceReportMenu.h"
#include "fswth/script/behaviors/scriptbehaviors/CGateBehavior.h"
#include "fswth/script/behaviors/scriptbehaviors/CHideProp.h"
#include "fswth/script/behaviors/scriptbehaviors/CLoseToAttacker.h"
#include "fswth/script/behaviors/scriptbehaviors/COngoingDialogBehavior.h"
#include "fswth/script/behaviors/scriptbehaviors/CPermanentTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CReactivate.h"
#include "fswth/script/behaviors/scriptbehaviors/CResetTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CResumeCinematic.h"
#include "fswth/script/behaviors/scriptbehaviors/CSetCamera.h"
#include "fswth/script/behaviors/scriptbehaviors/CSetDefaultMove.h"
#include "fswth/script/behaviors/scriptbehaviors/CSetMusicState.h"
#include "fswth/script/behaviors/scriptbehaviors/CSpawnPointBehavior.h"
#include "fswth/script/behaviors/scriptbehaviors/CToggleFOW.h"
#include "fswth/script/behaviors/scriptbehaviors/CWinBehavior.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehBMP.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehPlaybackStream.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehStatic.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehicleDisableAutofire.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehicleDisabled.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehicleMoveToPoint.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehicleSetTurret.h"
#include "fswth/script/behaviors/vehicle_behaviors/CVehicleStop.h"
#include "fswth/script/common/QuinnTest.h"
#include "fswth/script/groupmembers/CMemberElite.h"
#include "fswth/script/groupmembers/CMemberFodder.h"
#include "fswth/script/groupmembers/CMemberMP.h"
#include "fswth/script/groupmembers/CMemberOfficer.h"
#include "fswth/script/groupmembers/CMemberPlayer.h"
#include "fswth/script/groupmembers/CMemberRegular.h"
#include "fswth/script/groupmembers/CMemberRookie.h"
#include "fswth/script/groupmembers/CMemberSoldier.h"
#include "fswth/spawning/CSpawnManager.h"
#else
CLASS(CSetupScript,)
CLASS(CActivateAnimProp, B(CSetupScript) M(_lTriggerList) M(_lBooleanList) M(_crcDoneTrigger) M(_crcProp) M(_bLoop)
        M(_bSpecifyAnim) M(_cAnim) M(_bHiddenFromStart))
CLASS(CBehavior, M(_bActivated) M(_bUseTrigger) M(_fActivateDelay) M(_lTriggerList) M(_lBooleanList) M(_bEasy)
        M(_bHard) M(_bCheat) M(_bReactivate) M(_fReactivateTime) M(_bDeactivate))
CLASS(CActivateBehaviors, B(CBehavior) M(_BehaviorList))
CLASS(CActivateCasevac, B(CBehavior) M(_crcUnregisterTrigger) M(_crcLocation) M(_crcMedic) M(_crcCasualtyDest)
        M(_crcSpawnLoc) M(_crcAmmoSource) M(_bHeals) M(_bGivesAmmo) M(_bAmmoHidden))
CLASS(CActivateCellEdge, B(CBehavior) M(_crcCell) M(_Edge) M(_crcGroup) M(_bGhost) M(_bHumans))
CLASS(CActivateCinematic, M(_crcRootSoldier) M(_crcRootTeam) M(_crcCinematic) M(_crcBravoCinematic)
        M(_crcKillTrigger) M(_crcPauseTrigger) M(_crcTriggerGuy) M(_crcEndTrigger) M(_crcInterruptTrigger)
        M(_uniqueID) M(_bUseTriggerList) M(_lTriggerList) M(_lBooleanList) M(_bCursorBox) M(_crcCursorBox)
        M(_bCursorBoxActive) M(_fTimeDelay) M(_bBravoCinematic) M(_bResetPos) M(_bCinematicMode) M(_bCommonCinematic)
        M(_bWaitForPlayerOnTeam) M(_bWaitForPlayerOnRoot) M(_bForceCameraToRoot) M(_bUseTriggerGuy) M(_bReactivate)
        M(_bTimedReactivate) M(_bLoadSaveAfter) M(_fTimeToReactivate) M(_bIdleCinematic) M(_fMinIdleDelay)
        M(_fMaxIdleDelay) M(_idleChooser) M(_bRestrictOrders) M(_bInterruptOnOrder) M(_bInterruptVO) M(_bPriority)
        M(_bLowPriority) M(_bNoThreatTrigger) M(_bKillOnThreat) M(_bAllowBoredom) M(_bLateKill) M(_bLoadInstant)
        M(_bWaitForIdle) M(_IdleWaitTimer) M(_cNetworkManualTrigger) M(_CID))
CLASS(CActivateCursor, B(CBehavior) M(_crcType) M(_crcAreaBoxTrigger) M(_crcHideTrigger) M(_crcCinematic)
        M(_bCommonCinematic) M(_bCursorActive) M(_cManualTrigger) M(_cTextCRC))
CLASS(CActivateExplosion, B(CBehavior) M(_crcPosition) M(_crcStartPosition) M(_crcType) M(_type) M(_crcKillTrigger)
        M(_bRandomize) M(_nNumExplosions) M(_nCurrentExplosion) M(_fTimeBetween))
CLASS(CNPCBehavior, B(CBehavior) M(_crcReactivateTrigger) M(_bReactivate) M(_bInvincible) M(_bInited) M(_cUnitName))
CLASS(COpforBehavior, B(CNPCBehavior) M(_cTargetName))
CLASS(CActivateGroupAI, B(COpforBehavior))
CLASS(CBehaviorVehicle, B(CBehavior) M(_bInited) M(_cUnitName))
CLASS(CActivateGroupAIVehicle, B(CBehaviorVehicle) M(_bActivated) M(_lTriggerList) M(_lBooleanList))
CLASS(CActivateObjective, M(_bUseTriggerList) M(_lActivateTriggerList) M(_lActivateBooleanList) M(_crcObjective)
        M(_crcDescription) M(_crcShortDescription) M(_crcStateTrigger) M(_bDisableAllPrevious) M(_crcGroupOwner)
        M(_DisableObjectiveList) M(_bObjectiveAdded) M(_bObjectiveActivated) M(_bSecondary) M(_bUpdate))
CLASS(CActivateParticleEffect, B(CBehavior) M(_crcParticleType) M(_crcProp) M(_crcLocator))
CLASS(CActivatePhysics, M(_lTriggerList) M(_lBooleanList) M(_crcPropName) M(_fForce))
CLASS(CActivatePopup, B(CBehavior) M(_cText) M(_cImage) M(_cImage2) M(_cImage3) M(_cEndTrigger) M(_bUseEndTimer)
        M(_fEndTime) M(_fDelay) M(_bAlwaysDisplay))
CLASS(CActivateReport, B(CBehavior) M(_cReportName) M(_cSetTrigger) M(_cEndTrigger) M(_bRemoveWhenSet)
        M(_cBoxTrigger) M(_bUseBoxTrigger) M(_bMustStayInBox) M(_bGiveToAll) M(_cAddedCinematic) M(_cWaypoint)
        M(_bGiveOrder) M(_cGroupName) M(_iMoveType) M(_iOrderType) M(_bUseOrderArea) M(_cPathName) M(_bSetTurret)
        M(_cVehicleName) M(_fRotation))
CLASS(CActivateSave, B(CBehavior) M(_crcSaveTrigger) M(_crcUnregisterTrigger) M(_crcName))
CLASS(CActivateSpawnEncounter, B(CBehavior) M(_crcEncounterName))
CLASS(CActivateSpawnNode, B(CBehavior) M(_cNodeName))
CLASS(CActivateStrikeCursor, M(_crcManualTrigger) M(_crcTargetZone) M(_bUseTriggerList) M(_lTriggerList)
        M(_lBooleanList))
CLASS(CActivateTalkBubble, M(_bUseTriggerList) M(_crcTriggerToSet) M(_crcName) M(_bCinematic) M(_crcCinematic)
        M(_bBravoCinematic) M(_crcBravoCinematic) M(_bCinematicMode) M(_lTriggerList) M(_lBooleanList))
CLASS(CActivateVOReport, M(_bUseTriggerList) M(_reportCRC) M(_reminderCRC) M(_lTriggerList) M(_lBooleanList))
CLASS(CAddAirstrikes, B(CBehavior) M(_nAirstrikes) M(_bSetTotal) M(_cFaction))
CLASS(CAddGroupToSlot, B(CBehavior) M(_cGroupDefName) M(_cSlotName))
CLASS(CAddModule_Capture, B(CBehavior) M(_iStartObjects) M(_iWinObjects) M(_flagStandsList) M(_cScorePath)
        M(_cPickupCin) M(_cTrigPickup) M(_cTrigDrop) M(_cTrigCap) M(_cCarriedMsg) M(_cCollectedMsg) M(_cCapturedMsg)
        M(_cDroppedMsg) M(_cCaptureCountMsg) M(_cScoreObjectiveMsg) M(_cDroppedObjectiveMsg) M(_bCaptureOnCollection)
        M(_bDespawnOnCapture) M(_bNoDrop) M(_bShowScoreObjective) M(_bShowDroppedObjective))
CLASS(CAddModule_Explosives, B(CBehavior) M(_targetList))
CLASS(CAddModule_KOH, B(CBehavior))
CLASS(CAddModule_Reserves, B(CBehavior) M(_cFaction) M(_cReservesUseOrder) M(_cFodderGroup) M(_recruitmentNodes)
        M(_bGainReserveOnKill) M(_iInitialReserves))
CLASS(CAddModule_Timer, B(CBehavior))
CLASS(CAddObjectivePoints, B(CBehavior) M(_cName) M(_cFaction) M(_points) M(_bUseTriggerList) M(_bObjectiveAdded)
        M(_bObjectiveSet))
CLASS(CAddSpawnNode, B(CBehavior) M(_cNodeName) M(_cEncounterName))
CLASS(CAllUSAlive, M(_bUseTriggerList) M(_lTriggerList) M(_lBooleanList) M(_crcTriggerName) M(_bEasy) M(_bHard)
        M(_bCheat) M(_bHasReplacements))
CLASS(CAlterSpawnPoolSize, B(CBehavior) M(_crcEncounterName) M(_bSet) M(_iValue))
CLASS(CAmbientSoundBehavior, B(CBehavior) M(_crcSound))
CLASS(CAutoSave, B(CBehavior))
CLASS(CCASEVACHere, B(CBehavior) M(_crcFaction) M(_crcMedic) M(_bActive))
CLASS(CCASEVACed, B(CBehavior) M(_cCore) M(_cSetTrigger) M(_cCarriedTrigger))
CLASS(CCallAirstrike, B(CBehavior) M(_cCaller) M(_cLocator))
CLASS(CChangeBehavior, B(CNPCBehavior) M(_lBehaviorList) M(_fChangeDelay))
CLASS(CChangeCounter, B(CBehavior) M(_cManualTrigger) M(_cTargetCounter) M(_bSet) M(_iValue))
CLASS(CChangeGroupSlot, B(CBehavior) M(_bAdd) M(_cSlot) M(_cGroup) M(_cFireTeam))
CLASS(CChangeMaxSpawn, B(CBehavior) M(_crcEncounterName) M(_iNewMax))
CLASS(CChangeReserves, B(CBehavior) M(_cFaction) M(_bSet) M(_iValue) M(_iAttritionAmount) M(_fAttritionDelay))
CLASS(CChangeSlotTicketCount, B(CBehavior) M(_crcSlotName) M(_bSet) M(_iValue))
CLASS(CCinematicSpace, B(CBehavior) M(_cCinematicBox) M(_cKillTrigger) M(_cEndTrigger))
CLASS(CCivBehavior, B(CBehavior) M(_crcName) M(_EntityCount) M(_bEmotions) M(_bReactions) M(_bDisrupt))
CLASS(CCivConversation, B(CCivBehavior) M(_State) M(_Talker) M(_cPointName))
CLASS(CCivEmotion, B(CCivBehavior) M(_cEmotion))
CLASS(CCivIdle, B(CCivBehavior) M(_cIdleArea) M(_fThreatDistance) M(_cIdlePath) M(_cHidePath) M(_FriendlyTo)
        M(_bHaveConversations) M(_bUseCellphones) M(_bNoIdleSpeech) M(_bIdleCinematic) M(_bRespawn)
        M(_cDeactivateTrigger) M(_cDespawnTrigger) M(_fRunWalkRatio))
CLASS(CCivMourn, B(CCivBehavior) M(_crcLocation) M(_crcTarget) M(_fEndTime) M(_bChangeEmotion) M(_cEmotion))
CLASS(CCivMoveToPoint, B(CCivBehavior) M(_State) M(_cPointName) M(_MovePosture) M(_cNewScript) M(_cSetTrigger)
        M(_sAnimation) M(_bStayActiveOnDestination) M(_sPrefixAnimation))
CLASS(CCivOpforSpy, M(_bUseTriggerList) M(_lTriggerList) M(_lBooleanList) M(_crcUnit) M(_crcLocation))
CLASS(CCivRockThrowers, B(CCivBehavior) M(_cTargetsGroup) M(_EventAnimSetRef))
CLASS(CCivStatic, B(CCivBehavior) M(_Posture))
CLASS(CEntityScript, M(_eController))
CLASS(CHumanScript, B(CEntityScript) M(_bBlocked) M(_bDead) M(_iSpawnValue) M(_iSpawnNode) M(_fSpawnDelay)
        M(_iSpawnPriority))
CLASS(CNPCScript, B(CHumanScript))
CLASS(CGroupMemberScript, B(CNPCScript) M(_vDestination) M(_crcParentEncounter) M(_crcParentFaction)
        M(_bIsPreDespawning) M(_bIsDespawning) M(_bIsSpawning) M(_bIsOfficer) M(_bPlaySpawnedVO))
CLASS(CCivilianScript, B(CGroupMemberScript) M(_bPaused) M(_bUseAnimSet) M(_PrevState) M(_EState) M(_bEmotive)
        M(_bEmotiveTriggers) M(_bSelfPreservation) M(_bSelfPreservationTriggers))
CLASS(CCreateAITrigger, B(CBehavior) M(_cManualTriggerName) M(_cAIAction) M(_cCharacter) M(_framesWaitingForNetwork))
CLASS(CCreateCapturableSpawnNode, B(CBehavior) M(_cGroupName) M(_cInitialOwner) M(_cCaptureArea) M(_cSpawnNode)
        M(_cScoreZoneObjectiveMsg) M(_cProp) M(_cNodeCapturedTrig) M(_cNodeDestroyedTrig) M(_iAttritionAmount)
        M(_fAttritionDelay) M(_iChangeOnCap) M(_iChangeOnLoss) M(_iInitialReserves) M(_bRecruitCenter)
        M(_bCapturable) M(_bCASEVAC) M(_bDespawn) M(_bDestructible) M(_bScoreZone) M(_bShowScoreZoneObjective)
        M(_bDespawnOnScore) M(_bAlwaysOnMap))
CLASS(CCreateCounterTrigger, B(CBehavior) M(_cManualTrigger) M(_cCounterType) M(_cTicketOwner)
        M(_iCounterInitialValue) M(_cTimerTriggerName) M(_cCompareType) M(_iTargetValue) M(_iCurrentValue))
CLASS(CCreateExplosiveTarget, B(CBehavior) M(_cPosLocator) M(_cViewArea) M(_cCursorArea) M(_cPlantCinematic)
        M(_cOwner) M(_cTargetActiveTrig) M(_cTargetDestroyedTrig) M(_cDetonateMsg) M(_cPlantedMsg)
        M(_iDetonationsReq) M(_fTimer) M(_bUseReportMenu) M(_bUseTimer) M(_bCanDisarm) M(_bRunToPos)
        M(_bDepleteInventory))
CLASS(CCreateFaction, B(CBehavior) M(_slotList) M(_bUseSquadInterface) M(_crcAlpha) M(_crcBravo) M(_crcCharlie)
        M(_crcDelta))
CLASS(CCreateHill, B(CBehavior))
CLASS(CCreateMoveCursorTrigger, B(CBehavior) M(_cManualTriggerName) M(_cBoxTrigger) M(_state))
CLASS(CCreateMultiTrigger, B(CBehavior) M(_cManualTriggerName) M(_cHUDState) M(_bNextState) M(_fTrueStart)
        M(_fFalseStart) M(_fTrueMin) M(_fFalseMin))
CLASS(CCreateNoAmmoTrigger, B(CBehavior) M(_cManualTrigger) M(_cTargetName) M(_ammoType))
CLASS(CCreateObjectStand, B(CBehavior) M(_cPosLocator) M(_cViewArea) M(_cPickupArea) M(_cOwnerFaction)
        M(_cPickupCinematic) M(_cStandActiveTrig) M(_cObjectAvailableTrig) M(_fRegenDelay) M(_bRegenOnDrop)
        M(_bRegenOnCap) M(_bRegenOnCollect))
CLASS(CCreateRibbon, B(CBehavior) M(_cRibbonDesc) M(_iRibbonIndex))
CLASS(CCreateScoreTrigger, B(CBehavior) M(_cManualTrigger) M(_cFaction) M(_cScoreEvent) M(_iValue))
CLASS(CCreateSlot, B(CBehavior) M(_spawnEncounterList) M(_bRequired))
CLASS(CCreateSpawnEncounter, B(CBehavior) M(_nodeList) M(_cGroupName) M(_iPriority) M(_iMaxValue) M(_iMinValue)
        M(_fDelay) M(_cOnOffTrigger) M(_cPoolAtZeroTrig) M(_iPoolSize) M(_bAutoSpawnOff) M(_bInfinite))
CLASS(CCreateStatusTrigger, M(_bCarrying) M(_bIncapacitated) M(_bWillReplace) M(_crcTriggerName) M(_crcSoldier)
        M(_crcWatch) M(_LastState))
CLASS(CCreateTicketTrigger, B(CBehavior) M(_cManualTrigger) M(_cSlot) M(_cCompareType) M(_iValue))
CLASS(CCreateVSTrigger, B(CBehavior) M(_fLastTimestamp) M(_cManualTrigger) M(_cKillers) M(_bKillersIsGroup)
        M(_cTargets) M(_bTargetsIsGroup) M(_iUpdateCounter) M(_iTargetValue) M(_iCurrentValue))
CLASS(CCustomOrder, B(CBehavior) M(_cGroupName) M(_cBoxTrigger))
CLASS(CDamageProp, B(CBehavior) M(_crcPropName) M(_lDamage))
CLASS(CDeactivateSpawnEncounter, B(CBehavior) M(_crcEncounterName))
CLASS(CDeactivateSpawnNode, B(CBehavior) M(_cNodeName))
CLASS(CDeadBehavior, B(CNPCBehavior) M(_fForce) M(_crcTargetPoint) M(_bThrowDude))
CLASS(CDefaultScript, M(_bUseCinematic) M(_cCinematic) M(_cText) M(_fDelay) M(_nNumMenDown) M(_bGameHasBeenSaved)
        M(_crcFailureSound) M(_bWon) M(_cNextLevel) M(_MaxDown) M(_MaxDead))
CLASS(CDespawnCharacters, B(CBehavior) M(_characterList) M(_bUseNodes))
CLASS(CDisableUI, B(CBehavior) M(_cUI) M(_bTap) M(_bHold) M(_bDisable) M(_bUpdate))
CLASS(CDisplayMPMessage, B(CBehavior) M(_cKey))
CLASS(CEndGame, M(_bUseCinematicNEW) M(_cCinematicNEW) M(_cTextNEW) M(_fDelayNEW) M(_bLoseImmediately)
        M(_lTriggerList) M(_lBooleanList) M(_bUseCinematicOLD) M(_cCinematicOLD) M(_cTextOLD) M(_fDelayOLD))
CLASS(CEndgameAutoHeal, B(CBehavior))
CLASS(CEnterExitBehavior, B(CBehavior) M(_lTriggerList) M(_lBooleanList) M(_cUnitName) M(_cRide) M(_sLocator)
        M(_bWalk) M(_bCursorBox) M(_cCursorBox) M(_bGunner) M(_bEnterInstant) M(_cFinishedTrigger) M(_CID))
CLASS(CForceReportMenu, B(CBehavior) M(_bOpen) M(_cGroup))
CLASS(CGateBehavior, B(CBehavior) M(_crcGate) M(_bOpen))
CLASS(CGroupOrderScript, B(CBehavior) M(_cBoxTrigger) M(_crcManualTrigger) M(_groupName))
CLASS(CGroupOrderScriptEx, B(CBehavior) M(_cBoxTrigger) M(_crcManualTrigger) M(_groupName))
CLASS(CHideProp, B(CBehavior) M(_bHide) M(_cProp))
CLASS(CInactiveBehavior, B(CNPCBehavior))
CLASS(CLoseToAttacker, M(_lTriggerList) M(_lBooleanList))
CLASS(CMedicScript, B(CCivilianScript) M(_CASEVACID) M(_vCASEVACPosition) M(_vCASEVACDirection))
CLASS(CMemberSoldier, B(CGroupMemberScript) M(_iUpdateGoalCount) M(_bUseGrenades) M(_fGrenadeReactionDistance)
        M(_fEnemyReactionDistance) M(_fGrenadeReactionDelay) M(_fFlankedReactionDelay)
        M(_fDeathImminentReactionDelay) M(_fLDRReactionDelay) M(_strategicPath) M(_vStrategicAttackDestination)
        M(_fActionTokens) M(_bNewOrder) M(_bInitialized) M(_prePosseGroup) M(_fMaxGroupRadius) M(_fCoverSearchRadius)
        M(_iCurrentPathPoint) M(_bFlankWithoutOfficer) M(_fDeathDetectionTime) M(_fGrenadeThrowRange)
        M(_fInitialGoalUpdateTime))
CLASS(CMemberElite, B(CMemberSoldier))
CLASS(CMemberFodder, B(CMemberSoldier))
CLASS(CMemberMP, B(CMemberSoldier))
CLASS(CMemberOfficer, B(CMemberSoldier))
CLASS(CMemberPlayer, B(CMemberSoldier))
CLASS(CMemberRegular, B(CMemberSoldier))
CLASS(CMemberRookie, B(CMemberSoldier))
CLASS(CMiscBeh, B(CBehavior) M(_iSpawnCountLimit))
CLASS(CMoveAlongPath, B(COpforBehavior) M(_index) M(_max) M(_pathName) M(_cReactionScript) M(_cFinishedScript)
        M(_cShootingType) M(_bWaitAndSee) M(_bLoop) M(_bReaction) M(_delay) M(_fireMode) M(_runType) M(_sAnimation)
        M(_bAnimated))
CLASS(CMoveAndFire, B(COpforBehavior) M(_LocatorName) M(_cReactionScript) M(_cFinishedScript) M(_bReaction)
        M(_runType) M(_sSideShootPosture) M(_bSideShoot) M(_fRunDist))
CLASS(CMoveToPoint, B(CNPCBehavior) M(_cPointName) M(_cNewScript) M(_sAnimation) M(_bStayActiveOnDestination)
        M(_sPrefixAnimation))
CLASS(CMultiAddSpawnNode, B(CBehavior) M(_cNodeName) M(_encounterList))
CLASS(CMultiRemoveSpawnNode, B(CBehavior) M(_cNodeName) M(_encounterList))
CLASS(CNPCPickup, B(CNPCBehavior) M(_bPickup) M(_cTargetName) M(_bDrop) M(_cLocation) M(_cNewScript))
CLASS(COngoingDialogBehavior, B(CBehavior) M(_DialogList) M(_cFireTeam) M(_cEndTrigger) M(_cKillTrigger)
        M(_fMinStateTime) M(_fMinDelay) M(_dialogID))
CLASS(COrderDespawn, B(CBehavior) M(_groupName))
CLASS(COrderHoldStrict, B(CBehavior) M(_groupName))
CLASS(CPermanentTrigger, M(_bUseTriggerList) M(_lTriggerList) M(_lBooleanList) M(_crcTriggerName) M(_bSet)
        M(_bUpdate) M(_bEasy) M(_bHard) M(_bCheat) M(_bToggle) M(_fTimeDelay))
CLASS(CReactivate, M(_lTriggerList) M(_lBooleanList) M(_lBehaviorList) M(_bOnce) M(_fReactivateDelay))
CLASS(CRecruitment, B(CBehavior) M(_crcPosse) M(_crcRecruiters) M(_MaxSize) M(_fRecruitRadius) M(_fMinRadius)
        M(_fMaxRadius) M(_bHumanShield) M(_crcShieldCinema) M(_crcRecruitCinema) M(_crcRecruiterCinema))
CLASS(CRemoveSpawnNode, B(CBehavior) M(_cNodeName) M(_cEncounterName))
CLASS(CReplacements, B(CBehavior) M(_cFaction) M(_cGroup))
CLASS(CRequestSpawn, B(CBehavior) M(_crcEncounterName))
CLASS(CResetTrigger, M(_lTriggerList) M(_lBooleanList) M(_lResetTriggerList) M(_bOnce) M(_fReactivateDelay))
CLASS(CResumeCinematic, M(_lTriggerList) M(_lBooleanList))
CLASS(CSetAmmoLevel, B(CBehavior) M(_cGroup) M(_fPrimaryValue) M(_fSecondaryValue) M(_fFragValue) M(_fSmokeValue)
        M(_bMultiply) M(_bChangePrimary) M(_bChangeSecondary) M(_bChangeFrag) M(_bChangeSmoke))
CLASS(CSetCamera, B(CBehavior) M(_cEndOnTrigger) M(_cLocation) M(_cDirection) M(_fBlendFactor) M(_cSlotList)
        M(_fPriority))
CLASS(CSetDeathDelay, B(CBehavior) M(_fDeathDelay))
CLASS(CSetDefaultMove, B(CBehavior) M(_bMoveTight) M(_cFaction))
CLASS(CSetDestructableSpawnNodes, B(CBehavior) M(_nodeList))
CLASS(CSetHUD, B(CBehavior) M(_cAlpha) M(_cBravo) M(_cCharlie) M(_cDelta) M(_cFaction))
CLASS(CSetLevelGlobals, B(CBehavior) M(_crcAlphaGroup) M(_crcBravoGroup) M(_crcSinglePlayerGroup)
        M(_crcSinglePlayerFaction))
CLASS(CSetMusicState, B(CBehavior) M(_bSetMinMax) M(_lMaxIntensity) M(_lMinIntensity) M(_bSetMusic) M(_bImmediately)
        M(_crcMusic))
CLASS(CSetPar, B(CBehavior))
CLASS(CSideChange, B(CBehavior) M(_crcGroup) M(_Side))
CLASS(CSlotTaken, B(CBehavior) M(_bAll) M(_cTrigger) M(_cGroupList))
CLASS(CSoldierScript, B(CHumanScript))
CLASS(CSpawnCharacters, B(CBehavior) M(_characterList))
CLASS(CSpawnEncounter, M(_iPoolSize) M(_encounterName) M(_cGroupName) M(_cOnOffTrigger) M(_cPoolAtZeroTrig)
        M(_spawnNodeList) M(_iPriority) M(_iMaxValue) M(_iMinValue) M(_fDelay) M(_bInfinite) M(_bActive)
        M(_bAutoSpawnOff) M(_bUseOnSwitch) M(_bOnSwitchValue) M(_fSpawnCounter))
CLASS(CSpawnPointBehavior, M(_bSpawnPointEnabled) M(_bRemoveAllTeams) M(_bAddTeams) M(_TriggerList) M(_BooleanList)
        M(_teamList) M(_locatorCRC) M(_bUseTrigger))
CLASS(CStatic, B(COpforBehavior) M(_pathIndex) M(_maxPath) M(_target) M(_fireMode) M(_fFireDelay) M(_fActivateDelay)
        M(_bTargetLock) M(_bUseRPG) M(_RPGAmmo) M(_bRPGAlreadyLoaded) M(_bFiniteShots) M(_numShots) M(_shotsLeft)
        M(_bDontFire) M(_cDontFire) M(_cLocator) M(_szOutOfAmmo) M(_lFlags) M(_nCurrentNode) M(_bSequential))
CLASS(CTeleport, B(CNPCBehavior) M(_cPointName) M(_cNewScript))
CLASS(CToggleFOW, B(CBehavior) M(_bFOWOn))
CLASS(CTriggerDuration, B(CBehavior) M(_cWatchTrigger) M(_cSetTrigger) M(_bIsTrue) M(_fDuration) M(_fStartTime)
        M(_bCurr) M(_bUpdate))
CLASS(CVehBMP, B(CBehaviorVehicle) M(_fDownTime) M(_fFOVDot) M(_vTarget))
CLASS(CVehPlaybackStream, B(CBehaviorVehicle) M(_sStream) M(_bChange) M(_cNewScript) M(_cManualTrigger)
        M(_bEngineSound) M(_bInvincible) M(_casevacID))
CLASS(CVehStatic, B(CBehaviorVehicle) M(_cTarget) M(_nCurrentPoint) M(_bCeaseFire) M(_bUseCannon))
CLASS(CVehicleChange, B(CBehaviorVehicle) M(_cNewScript) M(_fChangeDelay))
CLASS(CVehicleDisableAutofire, B(CBehaviorVehicle) M(_bDisable))
CLASS(CVehicleDisabled, M(_crcVehicleName) M(_crcTriggerName))
CLASS(CVehicleGunner, B(COpforBehavior) M(_cVehicle) M(_cGottenOutTrigger) M(_cBailTrigger) M(_bEnterInstant))
CLASS(CVehicleMoveToPoint, B(CBehaviorVehicle) M(_cManualTrigger) M(_vDest))
CLASS(CVehicleScript, B(CEntityScript) M(_fIdleTime) M(_bAutoFireEnabled))
CLASS(CVehicleSetTurret, B(CBehaviorVehicle) M(_fTurretRotation))
CLASS(CVehicleStop, B(CBehaviorVehicle))
CLASS(CWinBehavior, B(CBehavior) M(_factionList) M(_MaxDown) M(_MaxDead) M(_Priority) M(_fDelay) M(_cWatch)
        M(_cWinCinematic) M(_cLoseCinematic) M(_cNextLevel) M(_bChangeLevel) M(_bUseSepia) M(_bUseCinematic)
        M(_bShouldWatch) M(_sBattleDrill))
CLASS(QuinnTest, B(CNPCScript) M(_IndexPatrol))
CLASS(QuinnTest2,)
#endif
