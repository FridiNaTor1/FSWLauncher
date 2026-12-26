#include "fswth/effects/PTree.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fswth/effects/StdParse.h"
#include "fswth/effects/TBuf.h"
#include "fswth/libraries/zero/ZeroFile.h"

namespace fswth {

static const char PTREE_PUNCTUATION[14] = "#(,');{}=-+&\"";
static const char PTREE_COMMENTS[2] = "/";
static const unsigned int PTREE_ID = 0x414c414c;
static const unsigned int PTREE_VERSION = 1;

PTree::PTree() : lastError(), tBuf(nullptr), binaryData(nullptr), binaryPos(nullptr), binaryRemaining(0), workBuf() {
    Clear();
}

PTree::~PTree() {
    Clear();
}

bool PTree::AddFileToScope(const char *fName, FScope *fScope) {
    ZeroFile file(fName, "rb");
    if (!file) {
        std::snprintf(lastError, sizeof(lastError), "Unable to open file '%s'", fName);
        return false;
    }
    const unsigned int size = static_cast<unsigned int>(file.Size());
    if (size == 0)
        return true;
    std::vector<char> data(size);
    file.Read(data.data(), static_cast<int>(size), 1);

    Header header;
    if (size >= sizeof(header)) {
        std::memcpy(&header, data.data(), sizeof(header));
        if (header.pTreeId == PTREE_ID) {
            if (header.version != PTREE_VERSION) {
                std::snprintf(lastError, sizeof(lastError), "Unsupported binary PTree type '%s'", fName);
                return false;
            }
            binaryRemaining = size - static_cast<unsigned int>(sizeof(header));
            binaryData = data.data() + sizeof(header);
            binaryPos = binaryData;
            BinReadFunctionContents(fScope);
            binaryData = nullptr;
            return true;
        }
    }

    // files that include each other are a stack of buffers
    TBuf *buffer = new TBuf;
    buffer->listNext = tBuf;
    tBuf = buffer;
    tBuf->Setup(data.data(), size, nullptr, nullptr);
    tBuf->SetCharType(PTREE_PUNCTUATION, TBuf::PUNCTUATION);
    tBuf->SetCharType(PTREE_COMMENTS, TBuf::COMMENT);
    while (ParseFunctionContents(fScope) != TR_EOF) {}
    tBuf->Done();
    tBuf = tBuf->listNext;
    delete buffer;
    return true;
}

bool PTree::AddFile(const char *fName) {
    return AddFileToScope(fName, &gScope);
}

FScope *PTree::GetGlobalScope() {
    gScope.InitIterators();
    return &gScope;
}

void PTree::Clear() {
    lastError[0] = '\0';
    gScope.Close();
    while (tBuf) {
        TBuf *next = tBuf->listNext;
        delete tBuf;
        tBuf = next;
    }
    gScope.Setup(nullptr, "GlobalScope", CRC(0));
}

void PTree::PeekPunctuation() {
    const TBufResult result = tBuf->PeekToken();
    if (result == TR_OK)
        tBuf->ExpectError("punctuation", tBuf->peekToken);
    else if (result == TR_EOF)
        tBuf->EofError("punctuation");
}

void PTree::CheckLegalIdent(const char *ident) {
    if (!FScope::IsLegalIdent(ident))
        tBuf->TokenError("Illegal identifier name '%s'", ident);
}

TBufResult PTree::ParseFunctionContents(FScope *fScope) {
    for (;;) {
        const TBufResult result = tBuf->PeekToken();
        if (result == TR_OK) {
            ParseFunctionConstruct(fScope);
        } else if (result == TR_PUN) {
            if (tBuf->peekToken[0] != '#') {
                tBuf->Accept("}");
                return TR_OK;
            }
            ParseDirective(fScope);
        } else {
            return TR_EOF;
        }
    }
}

// A function name(...); or name(...) {...}, a variable name = value; or an enum {...};
void PTree::ParseFunctionConstruct(FScope *fScope) {
    tBuf->AcceptIdent();
    PeekPunctuation();
    switch (tBuf->peekToken[0]) {
    case '(': {
        CheckLegalIdent(tBuf->lastToken);
        FScope *function = ParseFunctionArguments(fScope);
        const TBufResult result = tBuf->NextToken();
        if (result == TR_PUN && tBuf->lastToken[0] == ';')
            return;
        if (result == TR_PUN && tBuf->lastToken[0] == '{') {
            if (ParseFunctionContents(function) == TR_EOF)
                tBuf->EofError("'}'");
            return;
        }
        tBuf->ExpectError("'{' or ';'", tBuf->lastToken);
        break;
    }
    case '=':
        ParseVariable(fScope);
        break;
    case '{':
        if (std::strcmp(tBuf->lastToken, "enum") != 0)
            tBuf->ExpectError("enum", tBuf->lastToken);
        ParseEnumeration(fScope);
        break;
    default:
        tBuf->ExpectError("function scope construct", tBuf->peekToken);
        break;
    }
}

// The names after # are known by their CRCs only: one with a file name that nothing is done with, one that includes
// a file, one with a variable in brackets.
void PTree::ParseDirective(FScope *fScope) {
    tBuf->Accept("#");
    tBuf->AcceptIdent();
    switch (CalcLowerCRC(tBuf->lastToken)) {
    case 0x6282142b:
        tBuf->Accept("\"");
        tBuf->ReadConstant('"');
        tBuf->AcceptIdent();
        tBuf->Accept("\"");
        break;
    case 0x8cbce90a:
        tBuf->Accept("\"");
        tBuf->ReadConstant('"');
        tBuf->AcceptIdent();
        tBuf->Accept("\"");
        if (!AddFileToScope(tBuf->prevToken, fScope))
            tBuf->TokenError("#include error : %s", lastError);
        break;
    case 0x8d39ddcb:
        tBuf->Accept("(");
        tBuf->AcceptIdent();
        fScope->FindVariableInScope(CRC(tBuf->lastToken));
        tBuf->Accept(")");
        break;
    default:
        tBuf->TokenError("Unknown pre-processor directive '%s'", tBuf->lastToken);
        break;
    }
}

FScope *PTree::ParseFunctionArguments(FScope *fScope) {
    FScope *function = new FScope;
    function->Setup(fScope, tBuf->lastToken, CRC(0));
    bool more = false;
    do {
        tBuf->AcceptPunct();
        VNode *node = ParseVNodeData(function);
        if (node)
            function->argList.Append(node);
        else if (more)
            tBuf->ExpectError("function argument", tBuf->peekToken);
        more = true;
    } while (tBuf->peekToken[0] == ',');
    tBuf->Accept(")");
    return function;
}

void PTree::ParseVariable(FScope *fScope) {
    char varName[sizeof(tBuf->lastToken)];
    std::strcpy(varName, tBuf->lastToken);
    CheckLegalIdent(varName);
    tBuf->Accept("=");
    VNode *node = ParseVNodeData(fScope);
    if (!node) {
        tBuf->ExpectError("data value", tBuf->peekToken);
        node = new VNode;  // the original went on with none
    }
    if (VNode *variable = fScope->FindVariableInScope(CRC(varName))) {
        if (node->aType != variable->aType)
            tBuf->TokenError("Atomic type of '%s' is different to previous definition", varName);
        variable->SetupVariable(varName, node);
    } else {
        variable = new VNode;
        variable->SetupVariable(varName, node);
        fScope->bodyList.Append(variable);
    }
    tBuf->Accept(";");
}

VNode *PTree::ParseVNodeData(FScope *fScope) {
    if (VNode *node = StdParse::ParseAtomicVNode(tBuf)) {
        PeekPunctuation();
        return node;
    }
    const TBufResult result = tBuf->PeekToken();
    if (result == TR_OK)
        return ParseVariableReference(fScope);
    if (result == TR_PUN && tBuf->peekToken[0] == '&')
        return ParsePointerVNode(fScope);
    if (result == TR_EOF)
        tBuf->EofError("variable value");
    return nullptr;
}

void PTree::ParseEnumeration(FScope *fScope) {
    tBuf->Accept("{");
    int value = 0;
    do {
        tBuf->AcceptIdent();
        if (tBuf->PeekToken() == TR_EOF)
            break;  // the original never came back from the end of the data
        char ident[sizeof(tBuf->lastToken)];
        std::strcpy(ident, tBuf->lastToken);
        CheckLegalIdent(ident);
        tBuf->AcceptPunct();
        if (tBuf->lastToken[0] == '=') {
            VNode *node = ParseVNodeData(fScope);
            if (node && node->aType == VNode::AT_INTEGER)
                value = node->GetInteger();
            else
                tBuf->ExpectError("integer value", tBuf->peekToken);
            delete node;
            tBuf->AcceptPunct();
        }
        VNode *variable = new VNode;
        VNode *number = new VNode;
        number->SetupInteger(value++);
        variable->SetupVariable(ident, number);
        fScope->bodyList.Append(variable);
    } while (tBuf->lastToken[0] == ',');
    tBuf->Expect("}");
    tBuf->Accept(";");
}

VNode *PTree::ParseVariableReference(FScope *fScope) {
    tBuf->AcceptIdent();
    VNode *variable = fScope->FindVariableVisible(CRC(tBuf->lastToken));
    VNode *node = variable ? variable->NewAtomicNode() : nullptr;
    if (!variable)
        tBuf->TokenError("'%s' : undeclared identifier", tBuf->lastToken);
    else if (!node)
        tBuf->TokenError("unable to use variable '%s' in this manner", tBuf->lastToken);
    PeekPunctuation();
    return node;
}

VNode *PTree::ParsePointerVNode(FScope *fScope) {
    tBuf->Accept("&");
    tBuf->AcceptIdent();
    VNode *variable = fScope->FindVariableVisible(CRC(tBuf->lastToken));
    VNode *node = nullptr;
    if (variable) {
        node = new VNode;
        node->SetupPointer(variable);
    } else {
        tBuf->TokenError("'%s' : undeclared identifier", tBuf->lastToken);
    }
    PeekPunctuation();
    return node;
}

void PTree::NextLine(ZeroFile &file) {
    file.Write("\r\n", 2, 1);
}

void PTree::WriteString(ZeroFile &file, const char *str) {
    file.Write(str, static_cast<int>(std::strlen(str)), 1);
}

void PTree::Indent(ZeroFile &file, unsigned int i) {
    for (; i != 0; i--)
        file.Write(" ", 1, 1);
}

void PTree::WriteFunctionContents(ZeroFile &file, FScope *fScope, unsigned int indent) {
    std::size_t width = 0;
    fScope->InitIterators();
    while (VNode *node = fScope->NextBodyVNode())
        if (node->nType == VNode::NT_VARIABLE)
            width = std::max(width, std::strlen(node->GetVariableStr()));

    bool gap = false, first = true;
    VNode::VNodeType before = VNode::NT_NONE;
    fScope->InitIterators();
    while (VNode *node = fScope->NextBodyVNode()) {
        if (node->nType == VNode::NT_VARIABLE) {
            if (gap)
                NextLine(file);
            Indent(file, indent);
            std::string line = node->GetVariableStr();
            line.resize(width, ' ');
            WriteString(file, (line + " = " + node->StringForm() + ";").c_str());
            NextLine(file);
            gap = false;
        } else if (node->nType == VNode::NT_SCOPE) {
            FScope *function = node->GetScope();
            if (gap || (!first && function->HasBody()) || before == VNode::NT_VARIABLE)
                NextLine(file);
            Indent(file, indent);
            std::string line = std::string(function->NameStr()) + "(";
            const char *separator = "";
            while (VNode *arg = function->NextArgument()) {
                line += separator;
                line += arg->StringForm();
                separator = ", ";
            }
            WriteString(file, (line + ")").c_str());
            gap = function->HasBody();
            if (gap) {
                NextLine(file);
                Indent(file, indent);
                WriteString(file, "{");
                NextLine(file);
                WriteFunctionContents(file, function, indent + 2);
                Indent(file, indent);
                WriteString(file, "}");
            } else {
                WriteString(file, ";");
            }
            NextLine(file);
            first = false;
        }
        before = node->nType;
    }
}

bool PTree::WriteTreeText(const char *fName) {
    static const char line[] = "//////////////////////////////////////////////////////////////////////////";
    ZeroFile file(fName, "wb");
    if (!file)
        return false;
    for (const char *text : {line, "//", "// Configuration File", "//", "// Copyright 1998-99 Pandemic Studios", "//",
                 ""}) {
        WriteString(file, text);
        NextLine(file);
    }
    gScope.InitIterators();
    WriteFunctionContents(file, &gScope, 0);
    return true;
}

// The kinds of argument in the binary form.
static const std::uint8_t BIN_STRING = 0, BIN_INTEGER = 1, BIN_FLOAT = 2;

void PTree::BinWriteFunctionContents(ZeroFile &file, FScope *fScope) {
    fScope->InitIterators();
    const int items = fScope->bodyList.GetCount();
    file.Write(&items, 4, 1);
    while (VNode *item = fScope->NextBodyVNode()) {
        FScope *function = item->GetScope();
        if (!function)
            return;  // the binary form has functions only
        file.Write(&function->nameCrc.crc, 4, 1);
        const unsigned int argCount = function->GetArgCount();
        if (argCount > 255)
            return;
        const std::uint8_t args = static_cast<std::uint8_t>(argCount);
        file.Write(&args, 1, 1);
        while (VNode *arg = function->NextArgument()) {
            if (arg->aType == VNode::AT_INTEGER) {
                const int value = arg->GetInteger();
                file.Write(&BIN_INTEGER, 1, 1);
                file.Write(&value, 4, 1);
            } else if (arg->aType == VNode::AT_FPOINT) {
                const float value = arg->GetFloat();
                file.Write(&BIN_FLOAT, 1, 1);
                file.Write(&value, 4, 1);
            } else if (arg->aType == VNode::AT_STRING) {
                const char *value = arg->GetString();
                const std::size_t length = std::strlen(value);
                if (length > 0xffff)
                    return;
                const std::uint16_t size = static_cast<std::uint16_t>(length);
                file.Write(&BIN_STRING, 1, 1);
                file.Write(&size, 2, 1);
                file.Write(value, size, 1);
            }
        }
        BinWriteFunctionContents(file, function);
    }
}

bool PTree::WriteTreeBinary(const char *fName) {
    ZeroFile file(fName, "wb");
    if (!file)
        return false;
    const Header header = {PTREE_ID, PTREE_VERSION, {}};
    file.Write(&header, sizeof(header), 1);
    BinWriteFunctionContents(file, &gScope);
    return true;
}

// Reads nothing when there is less than that left.
void PTree::ReadBinaryData(void *dest, unsigned int size) {
    if (size > binaryRemaining)
        return;
    std::memcpy(dest, binaryPos, size);
    binaryPos += size;
    binaryRemaining -= size;
}

void PTree::BinReadFunctionContents(FScope *fScope) {
    int items = 0;
    ReadBinaryData(&items, 4);
    for (; items > 0 && binaryRemaining; items--) {
        unsigned int name = 0;
        ReadBinaryData(&name, 4);
        CRC crc;
        crc.crc = name;
        FScope *function = new FScope;
        function->Setup(fScope, nullptr, crc);
        std::uint8_t args = 0;
        ReadBinaryData(&args, 1);
        for (; args; args--) {
            std::uint8_t kind = 0;
            ReadBinaryData(&kind, 1);
            VNode *arg = new VNode;
            if (kind == BIN_STRING) {
                std::uint16_t size = 0;
                ReadBinaryData(&size, 2);
                std::string text(std::min<unsigned int>(size, binaryRemaining), '\0');
                ReadBinaryData(text.data(), static_cast<unsigned int>(text.size()));
                arg->SetupString(text.c_str());
            } else if (kind == BIN_INTEGER) {
                int value = 0;
                ReadBinaryData(&value, 4);
                arg->SetupInteger(value);
            } else if (kind == BIN_FLOAT) {
                float value = 0.0f;
                ReadBinaryData(&value, 4);
                arg->SetupFloat(value);
            }
            function->argList.Append(arg);
        }
        BinReadFunctionContents(function);
    }
}

// inlined
VNode *PTree::ParseNumericVNode(FScope *) {
    return StdParse::ParseNumericVNode(tBuf);
}

// inlined
VNode *PTree::ParseStringVNode(FScope *) {
    return StdParse::ParseStringVNode(tBuf);
}

// inlined
char *PTree::LastError() {
    return lastError;
}

}  // namespace fswth
