#include "fswth/effects/VNode.h"

#include <cstdio>
#include <cstring>

#include "fswth/effects/FScope.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

char *VNode::aTypeStrings[5] = {const_cast<char *>("none"), const_cast<char *>("integer"),
        const_cast<char *>("floating point"), const_cast<char *>("string"), const_cast<char *>("scope")};

static char *Strdup(const char *var) {
    const std::size_t size = std::strlen(var) + 1;
    return static_cast<char *>(std::memcpy(new char[size], var, size));
}

VNode::VNode() : nType(NT_NONE), aType(AT_NONE), variable() {}

VNode::~VNode() {
    Clear();
}

void VNode::Clear() {
    switch (nType) {
    case NT_STRING:
        delete[] string.s;
        break;
    case NT_VARIABLE:
        delete[] variable.ident;
        delete variable.vNode;
        break;
    case NT_SCOPE:
        scope.fScope->PrivateClose();
        delete scope.fScope;
        break;
    default:
        break;
    }
    nType = NT_NONE;
    aType = AT_NONE;
}

// A node with the value itself of a node that may be a variable or a pointer; null for a scope.
VNode *VNode::NewAtomicNode() {
    VNode *node;
    switch (aType) {
    case AT_INTEGER:
        node = new VNode;
        node->SetupInteger(GetInteger());
        return node;
    case AT_FPOINT:
        node = new VNode;
        node->SetupFloat(GetFloat());
        return node;
    case AT_STRING:
        node = new VNode;
        node->SetupString(GetString());
        return node;
    default:
        return nullptr;
    }
}

void VNode::SetupInteger(int intVal) {
    Clear();
    nType = NT_INTEGER;
    aType = AT_INTEGER;
    integer.i = intVal;
}

void VNode::SetupFloat(float dVal) {
    Clear();
    nType = NT_FPOINT;
    aType = AT_FPOINT;
    fpoint.f = dVal;
}

void VNode::SetupString(const char *strVal) {
    char *copy = Strdup(strVal ? strVal : "");
    Clear();
    nType = NT_STRING;
    aType = AT_STRING;
    string.s = copy;
    string.crc = CalcLowerCRC(string.s);
}

void VNode::SetupVariable(const char *identVal, VNode *node) {
    Clear();
    nType = NT_VARIABLE;
    aType = node->aType;
    variable.ident = Strdup(identVal);
    variable.crc = CalcLowerCRC(variable.ident);
    variable.vNode = node;
}

void VNode::SetupPointer(VNode *node) {
    Clear();
    nType = NT_POINTER;
    aType = node->aType;
    pointer.vNode = node;
}

void VNode::SetupScope(FScope *fScope) {
    Clear();
    nType = NT_SCOPE;
    aType = AT_SCOPE;
    scope.fScope = fScope;
}

int VNode::GetInteger() {
    switch (nType) {
    case NT_INTEGER:
        return integer.i;
    case NT_VARIABLE:
        return variable.vNode->GetInteger();
    case NT_POINTER:
        return pointer.vNode->GetInteger();
    default:
        return 0;
    }
}

float VNode::GetFloat() {
    switch (nType) {
    case NT_FPOINT:
        return fpoint.f;
    case NT_VARIABLE:
        return variable.vNode->GetFloat();
    case NT_POINTER:
        return pointer.vNode->GetFloat();
    default:
        return 0.0f;
    }
}

const char *VNode::GetString() {
    switch (nType) {
    case NT_STRING:
        return string.s;
    case NT_VARIABLE:
        return variable.vNode->GetString();
    case NT_POINTER:
        return pointer.vNode->GetString();
    default:
        return nullptr;
    }
}

FScope *VNode::GetScope() {
    if (nType != NT_SCOPE)
        return nullptr;
    scope.fScope->InitIterators();
    return scope.fScope;
}

const char *VNode::StringForm() {
    static char strBuf[256];
    switch (aType) {
    case AT_NONE:
        std::snprintf(strBuf, sizeof(strBuf), "no atomic type");
        break;
    case AT_INTEGER:
        std::snprintf(strBuf, sizeof(strBuf), "%d", GetInteger());
        break;
    case AT_FPOINT:
        std::snprintf(strBuf, sizeof(strBuf), "%f", static_cast<double>(GetFloat()));
        break;
    case AT_STRING:
        std::snprintf(strBuf, sizeof(strBuf), "\"%s\"", GetString());
        break;
    case AT_SCOPE:
        std::snprintf(strBuf, sizeof(strBuf), "%s", GetScope()->NameStr());
        break;
    default:
        std::snprintf(strBuf, sizeof(strBuf), "unknown atomic type (%d)", static_cast<int>(aType));
        break;
    }
    return strBuf;
}

unsigned int VNode::GetStringCrc() {
    return string.crc;
}

const char *VNode::GetVariableStr() {
    return variable.ident;
}

CRC VNode::GetVariableCrc() {
    return CRC(variable.crc);
}

const char *VNode::GetAtomicString(VNode::VNodeAtomicType aType) {
    return aTypeStrings[aType];
}

}  // namespace fswth
