#pragma once
#include "fswth/fwd.h"

namespace fswth {

class VNode {
public:
    enum VNodeType : int {
        NT_NONE, NT_INTEGER, NT_FPOINT, NT_STRING, NT_VARIABLE, NT_POINTER, NT_SCOPE, NT_MAX,
    };
    enum VNodeAtomicType : int {
        AT_NONE, AT_INTEGER, AT_FPOINT, AT_STRING, AT_SCOPE, AT_MAX,
    };

    VNode();
    ~VNode();
    void Clear();
    VNode *NewAtomicNode();
    void SetupInteger(int intVal);
    void SetupFloat(float dVal);
    void SetupString(const char *strVal);
    void SetupVariable(const char *identVal, VNode *node);
    void SetupPointer(VNode *node);
    void SetupScope(FScope *fScope);
    int GetInteger();
    float GetFloat();
    const char *GetString();
    FScope *GetScope();
    unsigned int GetStringCrc();
    const char *StringForm();
    const char *GetVariableStr();
    CRC GetVariableCrc();
    static const char *GetAtomicString(VNode::VNodeAtomicType aType);

    VNode::VNodeType nType;
    VNode::VNodeAtomicType aType;
    union {
        struct {
            int i;
        } integer;
        struct {
            float f;
        } fpoint;
        struct {
            char *s;
            unsigned int crc;
        } string;
        struct {
            char *ident;
            unsigned int crc;
            VNode *vNode;
        } variable;
        struct {
            VNode *vNode;
        } pointer;
        struct {
            FScope *fScope;
        } scope;
    };
    static char *aTypeStrings[5];
};

}  // namespace fswth
