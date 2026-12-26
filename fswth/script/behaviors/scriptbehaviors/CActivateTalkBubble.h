#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

struct Interaction {
    bool operator==(const Interaction) const;

    char *name;
    CRC character;
};

class CActivateTalkBubble : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateTalkBubble();
    virtual bool OnActivate();
    virtual void OnActivate(bool Activated) override;
    void OnCinematic(CRC, CRC);
    void AddInteraction(const char *name, CRC);
    void DelInteraction(const char *name);
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bUseTriggerList;
    CRC _crcTriggerToSet;
    CRC _crcName;
    ZeroList<Interaction> _interactionList;
    bool _bCinematic;
    CRC _crcCinematic;
    bool _bBravoCinematic;
    CRC _crcBravoCinematic;
    bool _bCinematicMode;
    CTrigger _tActivationTrigger;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
};

}  // namespace fswth
