#include "fswth/effects/FScope.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "fswth/effects/VNode.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

static char *noName = const_cast<char *>("[Unavailable]");
static std::string strBuf;  // the functions around the one with an error, innermost first

// The words of the language itself.
bool FScope::IsLegalIdent(const char *ident) {
    if (!std::isalpha(static_cast<unsigned char>(*ident)))
        return false;
    switch (CalcLowerCRC(ident)) {
    case 0x70dfc843:
    case 0x34229906:
    case 0x50abc1d6:
    case 0x9f507dd0:
        return false;
    default:
        return true;
    }
}

FScope::FScope() : active(false), nameStr(nullptr), prevScope(nullptr), argItr(argList), bodyItr(bodyList),
      scopeItr(bodyList) {}

FScope::~FScope() {
    if (active)
        PrivateClose();
}

// The released game only composed the text.
void FScope::ScopeError(const char *fmt, ...) {
    strBuf.clear();
    StackRecurse(this);
    char text[256];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    std::fprintf(stderr, "script %s: %s\n", strBuf.c_str(), text);
}

const char *FScope::NameStr() {
    return nameStr ? nameStr : noName;
}

void FScope::InitIterators() {
    argItr.Begin();
    bodyItr.Begin();
    scopeItr.Begin();
}

FScope *FScope::Dup(FScope *parent) {
    FScope *copy = new FScope;
    copy->Setup(parent, nameStr, nameCrc);
    for (ZeroList<VNode *>::Iterator i(argList); i; ++i)
        copy->argList.Append((*i)->NewAtomicNode());
    for (ZeroList<VNode *>::Iterator i(bodyList); i; ++i) {
        if ((*i)->aType == VNode::AT_SCOPE)
            (*i)->GetScope()->Dup(copy);
        else
            copy->bodyList.Append((*i)->NewAtomicNode());
    }
    return copy;
}

VNode *FScope::NextArgument() {
    if (!argItr)
        return nullptr;
    return *argItr++;
}

// The place of an argument in the text of an error.
static int ArgPosition(const FScope &scope) {
    int position = 0;
    for (ZeroList<VNode *>::Iterator i(scope.argList); i && i != scope.argItr; ++i)
        position++;
    return position;
}

VNode *FScope::NextArgument(VNode::VNodeAtomicType aType, bool required) {
    VNode *node = NextArgument();
    if (!node) {
        if (required)
            ScopeError("'%s' argument expected (pos %d)", VNode::GetAtomicString(aType), ArgPosition(*this));
    } else if (node->aType != aType) {
        ScopeError("'%s' argument expected (pos %d) but found type '%s'", VNode::GetAtomicString(aType),
                ArgPosition(*this), VNode::GetAtomicString(node->aType));
    }
    return node;
}

const char *FScope::NextArgString() {
    VNode *node = NextArgument(VNode::AT_STRING, true);
    const char *value = node ? node->GetString() : nullptr;
    return value ? value : "";
}

int FScope::NextArgInteger() {
    VNode *node = NextArgument(VNode::AT_INTEGER, true);
    return node ? node->GetInteger() : 0;
}

float FScope::NextArgFloat() {
    VNode *node = NextArgument();
    if (node && node->aType == VNode::AT_INTEGER)
        return static_cast<float>(node->GetInteger());
    if (node && node->aType == VNode::AT_FPOINT)
        return node->GetFloat();
    ScopeError("Floating Point argument expected (pos %d) but found type '%s'", ArgPosition(*this),
            VNode::GetAtomicString(node ? node->aType : VNode::AT_NONE));
    return 0.0f;
}

VNode *FScope::NextBodyVNode() {
    if (!bodyItr)
        return nullptr;
    return *bodyItr++;
}

int FScope::GetVarInteger(const char *ident) {
    int value = 0;
    if (!GetVarIntegerRef(ident, value))
        ScopeError("expected to find variable '%s' of type '%s'", ident, VNode::GetAtomicString(VNode::AT_INTEGER));
    return value;
}

float FScope::GetVarFloat(const char *ident) {
    float value = 0.0f;
    if (!GetVarFloatRef(ident, value))
        ScopeError("expected to find variable '%s' of type '%s'", ident, VNode::GetAtomicString(VNode::AT_FPOINT));
    return value;
}

const char *FScope::GetVarString(const char *ident) {
    const char *value = nullptr;
    if (!GetVarStringRef(ident, value))
        ScopeError("expected to find variable '%s' of type '%s'", ident, VNode::GetAtomicString(VNode::AT_STRING));
    return value;
}

int FScope::GetVarInteger(const char *ident, int dVal) {
    GetVarIntegerRef(ident, dVal);
    return dVal;
}

float FScope::GetVarFloat(const char *ident, float dVal) {
    GetVarFloatRef(ident, dVal);
    return dVal;
}

const char *FScope::GetVarString(const char *ident, const char *dVal) {
    GetVarStringRef(ident, dVal);
    return dVal;
}

static void CheckVarType(FScope &scope, const char *ident, const VNode &node, VNode::VNodeAtomicType aType) {
    if (node.aType != aType)
        scope.ScopeError("expecting '%s' to be of type '%s' but found '%s'", ident, VNode::GetAtomicString(aType),
                VNode::GetAtomicString(node.aType));
}

bool FScope::GetVarIntegerRef(const char *ident, int &dest) {
    VNode *node = FindVariableVisible(CRC(ident));
    if (!node)
        return false;
    CheckVarType(*this, ident, *node, VNode::AT_INTEGER);
    dest = node->GetInteger();
    return true;
}

bool FScope::GetVarFloatRef(const char *ident, float &dest) {
    VNode *node = FindVariableVisible(CRC(ident));
    if (!node)
        return false;
    CheckVarType(*this, ident, *node, VNode::AT_FPOINT);
    dest = node->GetFloat();
    return true;
}

bool FScope::GetVarStringRef(const char *ident, const char *&dest) {
    VNode *node = FindVariableVisible(CRC(ident));
    if (!node)
        return false;
    CheckVarType(*this, ident, *node, VNode::AT_STRING);
    dest = node->GetString();
    return true;
}

FScope *FScope::NextFunction() {
    while (scopeItr) {
        VNode *node = *scopeItr++;
        if (node->aType == VNode::AT_SCOPE)
            return node->GetScope();
    }
    return nullptr;
}

FScope *FScope::GetFunction(const char *fName, bool required) {
    const CRC name(fName);
    for (ZeroList<VNode *>::Iterator i(bodyList); i; ++i) {
        if ((*i)->aType != VNode::AT_SCOPE)
            continue;
        FScope *function = (*i)->GetScope();
        if (function->nameCrc == name)
            return function;
    }
    if (required)
        ScopeError("expected function '%s'", fName);
    return nullptr;
}

// A scope with a parent is a node of the parent's body and belongs to it.
void FScope::Setup(FScope *pScope, const char *fName, CRC crc) {
    Close();
    prevScope = pScope;
    nameStr = nullptr;
    nameCrc = crc;
    if (fName) {
        const std::size_t size = std::strlen(fName) + 1;
        nameStr = static_cast<char *>(std::memcpy(new char[size], fName, size));
        nameCrc = CRC(nameStr);
    }
    if (prevScope) {
        VNode *node = new VNode;
        node->SetupScope(this);
        prevScope->bodyList.Append(node);
    }
    active = true;
}

VNode *FScope::FindVariableInScope(CRC crcVal) {
    for (ZeroList<VNode *>::Iterator i(bodyList); i; ++i)
        if ((*i)->nType == VNode::NT_VARIABLE && (*i)->variable.crc == crcVal.crc)
            return *i;
    return nullptr;
}

VNode *FScope::FindVariableVisible(CRC crcVal) {
    for (FScope *scope = this; scope; scope = scope->prevScope)
        if (VNode *node = scope->FindVariableInScope(crcVal))
            return node;
    return nullptr;
}

void FScope::PrivateClose() {
    argList.DeleteAll();
    bodyList.DeleteAll();
    delete[] nameStr;
    nameStr = nullptr;
    active = false;
}

void FScope::Close() {
    if (active && !prevScope)
        PrivateClose();
}

void FScope::StackRecurse(FScope *fScope) {
    for (; fScope; fScope = fScope->prevScope) {
        strBuf += fScope->NameStr();
        strBuf += '(';
        const ZeroList<VNode *>::Iterator arg = fScope->argItr, body = fScope->bodyItr, scope = fScope->scopeItr;
        fScope->InitIterators();
        const char *separator = "";
        while (VNode *node = fScope->NextArgument()) {
            strBuf += separator;
            strBuf += node->StringForm();
            separator = ", ";
        }
        strBuf += ')';
        fScope->argItr = arg;
        fScope->bodyItr = body;
        fScope->scopeItr = scope;
    }
}

FScope *FScope::AddFunction(const char *fName, CRC crc) {
    FScope *function = new FScope;
    function->Setup(this, fName, crc);
    return function;
}

VNode *FScope::AddVar(const char *vName, VNode *valNode) {
    if (!IsLegalIdent(vName))
        return nullptr;
    VNode *node = FindVariableInScope(CRC(vName));
    if (node) {
        if (valNode->aType != node->aType)
            return nullptr;
        node->SetupVariable(vName, valNode);
        return node;
    }
    node = new VNode;
    node->SetupVariable(vName, valNode);
    bodyList.Append(node);
    return node;
}

VNode *FScope::AddVarInteger(const char *vName, int data) {
    VNode *node = new VNode;
    node->SetupInteger(data);
    return AddVar(vName, node);
}

VNode *FScope::AddVarFloat(const char *vName, float data) {
    VNode *node = new VNode;
    node->SetupFloat(data);
    return AddVar(vName, node);
}

VNode *FScope::AddVarString(const char *vName, const char *data) {
    VNode *node = new VNode;
    node->SetupString(data);
    return AddVar(vName, node);
}

VNode *FScope::AddArgInteger(int data) {
    VNode *node = new VNode;
    node->SetupInteger(data);
    argList.Append(node);
    return nullptr;
}

VNode *FScope::AddArgFloat(float data) {
    VNode *node = new VNode;
    node->SetupFloat(data);
    argList.Append(node);
    return nullptr;
}

VNode *FScope::AddArgString(const char *data) {
    VNode *node = new VNode;
    node->SetupString(data);
    argList.Append(node);
    return nullptr;
}

// inlined
CRC FScope::NameCrc() {
    return nameCrc;
}

// inlined
bool FScope::HasBody() {
    return bodyList.GetCount() != 0;
}

// inlined
unsigned int FScope::GetArgCount() {
    return static_cast<unsigned int>(argList.GetCount());
}

// inlined
unsigned int FScope::GetBodyCount() {
    return static_cast<unsigned int>(bodyList.GetCount());
}

void FScope::ExpectArgCount(unsigned int count) {}

}  // namespace fswth
