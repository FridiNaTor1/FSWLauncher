#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/FScope.h"

namespace fswth {

enum TBufResult : int {
    TR_OK, TR_PUN, TR_EOF,
};

class PTree {
public:
    enum : int {
        BK_ARGSTRING, BK_ARGINTEGER, BK_ARGFLOAT,
    };
    struct Header {
        unsigned int pTreeId;
        unsigned int version;
        unsigned char notUsed[32];
    };

    bool AddFileToScope(const char *fName, FScope *fScope);
    TBufResult ParseFunctionContents(FScope *fScope);
    void ParseFunctionConstruct(FScope *fScope);
    void ParseDirective(FScope *fScope);
    FScope *ParseFunctionArguments(FScope *fScope);
    void ParseVariable(FScope *fScope);
    VNode *ParseVNodeData(FScope *fScope);
    VNode *ParseNumericVNode(FScope *);
    VNode *ParseStringVNode(FScope *);
    void ParseEnumeration(FScope *fScope);
    VNode *ParseVariableReference(FScope *fScope);
    VNode *ParsePointerVNode(FScope *fScope);
    void PeekPunctuation();
    void CheckLegalIdent(const char *ident);
    void Indent(ZeroFile &file, unsigned int i);
    void NextLine(ZeroFile &file);
    void WriteString(ZeroFile &file, const char *str);
    void WriteFunctionContents(ZeroFile &file, FScope *fScope, unsigned int indent);
    void ReadBinaryData(void *dest, unsigned int size);
    void BinWriteFunctionContents(ZeroFile &file, FScope *fScope);
    void BinReadFunctionContents(FScope *fScope);
    PTree(const PTree &) = default;
    PTree();
    ~PTree();
    char *LastError();
    void Clear();
    bool AddFile(const char *fName);
    FScope *GetGlobalScope();
    bool WriteTreeText(const char *fName);
    bool WriteTreeBinary(const char *fName);
    PTree &operator=(const PTree &) = default;

    char lastError[256];
    FScope gScope;
    TBuf *tBuf;
    char *binaryData;
    char *binaryPos;
    unsigned int binaryRemaining;
    char workBuf[256];
};

}  // namespace fswth
