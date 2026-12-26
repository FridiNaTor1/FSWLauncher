#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CManualTrigger : public CMsgExpression {
public:
    virtual ~CManualTrigger();
    static CTrigger CreateTrigger(bool bFlagged, bool bEnabled, CRC);
    static CTrigger GetTrueTrigger();
    static void LoadSaveTrueTrigger(CBitStream *pStream, TLoadSavePass ePass);
    static void Setup();
    static void Cleanup();
    static bool SetManualTrigger(CRC, bool, CRC);
    static bool GetManualTrigger(CRC, bool &);
    static CManualTrigger *FindTrigger(CRC);
    CRC GetNameCRC() const;
    virtual CCore *GetCore() const override;
    CRC GetCoreName() const;
    void SetCoreName(CRC);
    virtual void AddActiveRef() override;
    virtual void RemActiveRef() override;
    CManualTrigger(const CManualTrigger &) = default;
    CManualTrigger(CRC);
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static void Attach(CManualTrigger *pManualTrigger);
    static void Detach(CManualTrigger *pManualTrigger);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void HandleMessage(MSetManualTrigger &msg) override;
    virtual void ClearMessage(MActionsKilled *pMessage) override;
    virtual void Clear() override;
    virtual bool HasUpdate() const override { return false; }
    CManualTrigger &operator=(const CManualTrigger &) = default;

    const CRC _crcName;
    CRC _crcCoreName;
    static const CRC _crcTrigger;
    static ZeroTree<CManualTrigger *,CRC> _kTriggers;
    static CExpression *_pTrueTrigger;
};

}  // namespace fswth
