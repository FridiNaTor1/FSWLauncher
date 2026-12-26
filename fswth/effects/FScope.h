#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/VNode.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class FScope {
public:
    VNode *FindVariableInScope(CRC);
    VNode *FindVariableVisible(CRC);
    void PrivateClose();
    void Setup(FScope *pScope, const char *fName, CRC);
    void Close();
    static void StackRecurse(FScope *fScope);
    FScope(const FScope &) = default;
    FScope();
    ~FScope();
    static bool IsLegalIdent(const char *ident);
    void ScopeError(const char *fmt, ...);
    const char *NameStr();
    CRC NameCrc();
    void InitIterators();
    FScope *Dup(FScope *parent);
    bool HasBody();
    unsigned int GetArgCount();
    unsigned int GetBodyCount();
    void ExpectArgCount(unsigned int count);
    VNode *NextArgument(VNode::VNodeAtomicType aType, bool required);
    VNode *NextArgument();
    const char *NextArgString();
    int NextArgInteger();
    float NextArgFloat();
    VNode *NextBodyVNode();
    int GetVarInteger(const char *ident, int dVal);
    int GetVarInteger(const char *ident);
    float GetVarFloat(const char *ident, float dVal);
    float GetVarFloat(const char *ident);
    const char *GetVarString(const char *ident, const char *dVal);
    const char *GetVarString(const char *ident);
    bool GetVarIntegerRef(const char *ident, int &dest);
    bool GetVarFloatRef(const char *ident, float &dest);
    bool GetVarStringRef(const char *ident, const char *&dest);
    FScope *NextFunction();
    FScope *GetFunction(const char *fName, bool required);
    FScope *AddFunction(const char *fName, CRC);
    VNode *AddVar(const char *vName, VNode *valNode);
    VNode *AddVarInteger(const char *vName, int data);
    VNode *AddVarFloat(const char *vName, float data);
    VNode *AddVarString(const char *vName, const char *data);
    VNode *AddArgInteger(int data);
    VNode *AddArgFloat(float data);
    VNode *AddArgString(const char *data);
    FScope &operator=(const FScope &) = default;

    bool active;
    char *nameStr;
    CRC nameCrc;
    FScope *prevScope;
    ZeroList<VNode *> argList;
    ZeroList<VNode *>::Iterator argItr;
    ZeroList<VNode *> bodyList;
    ZeroList<VNode *>::Iterator bodyItr;
    ZeroList<VNode *>::Iterator scopeItr;
};

}  // namespace fswth
