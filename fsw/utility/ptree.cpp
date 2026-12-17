#include "utility/ptree.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "interface/crc.h"
#include "utility/zero_file.h"

namespace fsw::config {

namespace {
std::string Format(const char* fmt, const char* a = "", const char* b = "", const char* c = "") {
    char buf[1024];
    std::snprintf(buf, sizeof buf, fmt, a, b, c);
    return buf;
}
const char* TypeName(ValueType t) {  // VNode::GetAtomicString
    switch (t) {
    case ValueType::Integer: return "Integer";
    case ValueType::Float: return "Float";
    case ValueType::String: return "String";
    case ValueType::Scope: return "Scope";
    default: return "None";
    }
}
}  // namespace

// ---- VNode

int32_t Value::GetInteger() const {
    const Value& v = Resolved();
    return v.type == ValueType::Integer ? v.i : 0;
}
float Value::GetFloat() const {
    const Value& v = Resolved();
    return v.type == ValueType::Float ? v.f : 0.0f;
}
const char* Value::GetString() const {
    const Value& v = Resolved();
    return v.type == ValueType::String ? v.s.c_str() : nullptr;
}

bool IsLegalIdent(const char* name) {
    if (!name || !std::isalpha(static_cast<unsigned char>(name[0]))) return false;
    const uint32_t c = CalcLowerCRC(name);
    return c != 0x50abc1d6u && c != 0x34229906u && c != 0x70dfc843u && c != 0x9f507dd0u;
}

// ---- FScope

FScope::FScope(FScope* parent, const std::string& name) : m_name(name), m_crc(CalcLowerCRC(name.c_str())), m_parent(parent) {
    if (parent) errors = parent->errors;
}

void FScope::ScopeError(const std::string& msg) {
    if (errors) errors->push_back("(" + m_name + ") Error! " + msg);
}

int FScope::ArgPosition() const { return int(m_argIt); }

void FScope::InitIterators() { m_argIt = 0, m_fnIt = 0; }

const Value* FScope::NextArgument() {
    if (m_argIt >= m_args.size()) return nullptr;
    return m_args[m_argIt++].get();
}

const Value* FScope::NextArgument(ValueType type, bool required) {
    const Value* v = NextArgument();
    char pos[16];
    std::snprintf(pos, sizeof pos, "%d", ArgPosition());
    if (!v) {
        if (required) ScopeError(Format("'%s' argument expected (pos %s)", TypeName(type), pos));
    } else if (v->type != type) {
        ScopeError(Format("'%s' argument expected (pos %s) but found type '%s'", TypeName(type), pos, TypeName(v->type)));
    }
    return v;
}

int32_t FScope::NextArgInteger() {
    const Value* v = NextArgument(ValueType::Integer, true);
    return v ? v->GetInteger() : 0;
}

float FScope::NextArgFloat() {
    const Value* v = NextArgument();
    if (v && v->type == ValueType::Integer) return float(v->GetInteger());
    if (v && v->type == ValueType::Float) return v->GetFloat();
    char pos[16];
    std::snprintf(pos, sizeof pos, "%d", ArgPosition());
    ScopeError(Format("Floating Point argument expected (pos %s) but found type '%s'", pos,
                      TypeName(v ? v->type : ValueType::None)));
    return 0.0f;
}

const char* FScope::NextArgString() {
    const Value* v = NextArgument(ValueType::String, true);
    const char* s = v ? v->GetString() : nullptr;
    return s ? s : "";
}

FScope* FScope::NextFunction() {
    while (m_fnIt < m_items.size()) {
        Item& it = m_items[m_fnIt++];
        if (it.function) {
            it.function->InitIterators();
            return it.function.get();
        }
    }
    return nullptr;
}

FScope* FScope::GetFunction(const char* name, bool required) {
    const uint32_t c = CalcLowerCRC(name);
    for (Item& it : m_items)
        if (it.function && it.function->m_crc == c) {
            it.function->InitIterators();
            return it.function.get();
        }
    if (required) ScopeError(Format("expected function '%s'", name));
    return nullptr;
}

std::shared_ptr<const Value> FScope::FindVariableInScope(uint32_t crc) const {
    for (const Item& it : m_items)
        if (!it.function && it.varCrc == crc) return it.value;
    return nullptr;
}

std::shared_ptr<const Value> FScope::FindVariableVisible(uint32_t crc) const {
    for (const FScope* s = this; s; s = s->m_parent)
        if (auto v = s->FindVariableInScope(crc)) return v;
    return nullptr;
}

// ---- TBuf

struct PTree::TBuf {
    enum : int { kIdent = 0, kPunct = 1, kEof = 2 };
    const char* data = nullptr;
    size_t size = 0, pos = 0;
    std::string name;
    int col = 0, line = 1, prevCol = 0;
    int peekState = 0;   // +4: 1 peeking, 2 a token peeked
    int peekResult = 0;  // +0x1c
    bool inComment = false, inString = false;  // +0x14, +0x15
    char stringEnd = 0;                        // +0x16
    char token[256] = {}, last[256] = {}, peek[256] = {};  // +0x430, +0x530, +0x630
    uint8_t type[256] = {};
    std::vector<std::string>* errors = nullptr;

    void TokenError(const std::string& msg) {
        char buf[1200];
        std::snprintf(buf, sizeof buf, "%s(%d): Error! (col %d) %s", name.c_str(), line, col, msg.c_str());
        if (errors) errors->push_back(buf);
    }
    void ExpectError(const char* what, const char* found) { TokenError(Format("Expected %s but found '%s'", what, found)); }
    void EofError(const char* what) { TokenError(Format("Expected %s but reached end of data", what)); }

    // TBuf::NextChar 0x414028
    bool NextChar(char* out) {
        for (;;) {
            if (pos == size) {
                if (inString) TokenError("reached end of data in string constant");
                return false;
            }
            char c = data[pos++];
            if (c == '\n') {
                if (inString) TokenError("newline in string constant");
                prevCol = col, col = 0, ++line;
            } else if (c != '\r') {
                ++col;
            }
            if (!inString) {
                if (!inComment && type[static_cast<uint8_t>(c)] == 2) inComment = true;
                if (inComment) {
                    if (c == '\n') inComment = false;
                    if (inComment) continue;
                }
            }
            if (c == '\r') continue;
            if (c == '\t') c = ' ';
            *out = c;
            return true;
        }
    }
    // TBuf::StepBack 0x414168
    void StepBack() {
        if (pos == 0) return;
        --pos;
        if (data[pos] == '\n') --line, col = prevCol;
        else --col;
    }
    // TBuf::NextToken 0x413c18
    int NextToken() {
        if (peekState == 2) {
            peekState = 0;
            std::strcpy(last, token);
            std::strcpy(token, peek);
            return peekResult;
        }
        char* dst = token;
        if (peekState == 1) peekState = 2, dst = peek;
        else std::strcpy(last, token);
        dst[0] = 0;
        unsigned n = 0;
        auto append = [&](char c) {
            if (n < 0xff) dst[n++] = c, dst[n] = 0;
            else TokenError("maximum token length [255 bytes] exceeded");
        };
        for (;;) {
            char c;
            if (!NextChar(&c)) return n == 0 ? kEof : kIdent;
            if (inString) {
                if (c == stringEnd) inString = false;
                if (inString) {
                    append(c);
                    continue;
                }
            }
            if (c != ' ' && c != '\n') {
                if (type[static_cast<uint8_t>(c)] == 1) {
                    if (n == 0) {
                        dst[0] = c, dst[1] = 0;
                        return kPunct;
                    }
                    StepBack();
                    return kIdent;
                }
                append(c);
                continue;
            }
            if (n != 0) return kIdent;
        }
    }
    int PeekToken() {
        if (peekState != 2) {
            peekState = 1;
            peekResult = NextToken();
        }
        return peekResult;
    }
    void AcceptIdent() {
        const int r = NextToken();
        if (r == kPunct) ExpectError("identifier", token);
        else if (r == kEof) EofError("identifier");
    }
    void AcceptPunct() {
        const int r = NextToken();
        if (r == kIdent) ExpectError("punctuation", token);
        else if (r == kEof) EofError("punctuation");
    }
    void Accept(const char* s) {
        const int r = NextToken();
        if (r < 2) {
            if (std::strcmp(s, token) != 0) TokenError(Format("Expecting '%s' but found '%s'", s, token));
        } else {
            EofError(s);
        }
    }
    void Expect(const char* s) {
        if (std::strcmp(s, token) != 0) TokenError(Format("Expecting '%s' but found '%s'", s, token));
    }
    void ReadConstant(char q) { stringEnd = q, inString = true; }
};

// ---- PTree

PTree::PTree() : m_global(nullptr, "GlobalScope") { m_global.errors = &errors; }
PTree::~PTree() = default;

FScope* PTree::GetGlobalScope() {
    m_global.InitIterators();
    return &m_global;
}

bool PTree::AddFile(const char* name) { return AddFileToScope(name, &m_global); }

void PTree::AddText(const char* name, const char* data, size_t size, FScope* scope) {
    TBuf b;
    b.data = data, b.size = size, b.name = name;
    b.errors = &errors;
    for (const char* p = "#(,');{}=-+&\""; *p; ++p) b.type[static_cast<uint8_t>(*p)] = 1;  // 0x706348
    b.type['/'] = 2;                                                                     // 0x70fef0
    TBuf* outer = m_buf;
    m_buf = &b;
    while (ParseFunctionContents(scope ? scope : &m_global) != TBuf::kEof) {
    }
    m_buf = outer;
}

// PTree::AddFileToScope 0x412250
bool PTree::AddFileToScope(const char* name, FScope* scope) {
    ZeroFile f(name, "rb");
    if (!f.IsOpen()) {
        lastError = Format("Unable to open file '%s'", name);
        return false;
    }
    if (f.Size() == 0) return true;
    if (f.Size() >= 0x28 && std::memcmp(f.Data(), "ALAL", 4) == 0) {
        errors.push_back(Format("%s: binary PTree form not ported", name));
        return true;
    }
    AddText(name, reinterpret_cast<const char*>(f.Data()), f.Size(), scope);
    return true;
}

int PTree::PeekPunctuation() {
    const int r = m_buf->PeekToken();
    if (r == TBuf::kPunct) return 1;
    if (r == TBuf::kIdent) m_buf->ExpectError("punctuation", m_buf->peek);
    m_buf->EofError("punctuation");
    return 0;
}

void PTree::CheckLegalIdent(const char* name) {
    if (!IsLegalIdent(name)) m_buf->TokenError(Format("Illegal identifier name '%s'", name));
}

void PTree::AddVariable(FScope* scope, const std::string& name, std::shared_ptr<const Value> v) {
    FScope::Item it;
    it.varName = name;
    it.varCrc = CalcLowerCRC(name.c_str());
    it.value = std::move(v);
    scope->m_items.push_back(std::move(it));
}

// PTree::ParseFunctionContents 0x4125f8: 0 at '}', 2 at the end of the data
int PTree::ParseFunctionContents(FScope* scope) {
    for (;;) {
        const int r = m_buf->PeekToken();
        if (r == TBuf::kPunct) {
            if (m_buf->peek[0] != '#') {
                m_buf->Accept("}");
                return 0;
            }
            ParseDirective(scope);
        } else if (r == TBuf::kIdent) {
            ParseFunctionConstruct(scope);
        } else {
            return TBuf::kEof;
        }
    }
}

// PTree::ParseFunctionConstruct 0x4126c0
void PTree::ParseFunctionConstruct(FScope* scope) {
    TBuf& b = *m_buf;
    b.AcceptIdent();
    PeekPunctuation();
    const char c = b.peek[0];
    if (c == '=') {
        ParseVariable(scope);
    } else if (c == '(') {
        CheckLegalIdent(b.token);
        FScope* fn = ParseFunctionArguments(scope);
        if (b.NextToken() != TBuf::kPunct) {
            b.ExpectError("'{' or ';'", b.token);
            return;
        }
        if (b.token[0] == ';') return;
        if (b.token[0] != '{') {
            b.ExpectError("'{' or ';'", b.token);
            return;
        }
        if (ParseFunctionContents(fn) == TBuf::kEof) b.EofError("'}'");
    } else if (c == '{') {
        if (std::strcmp(b.token, "enum") != 0) b.ExpectError("enum", b.token);
        ParseEnumeration(scope);
    } else {
        b.ExpectError("function scope construct", b.peek);
    }
}

// PTree::ParseDirective 0x412840
void PTree::ParseDirective(FScope* scope) {
    TBuf& b = *m_buf;
    b.Accept("#");
    b.AcceptIdent();
    const uint32_t c = CalcLowerCRC(b.token);
    if (c == 0x8cbce90au || c == 0x6282142bu) {  // "include" / "log"
        b.Accept("\"");
        b.ReadConstant('"');
        b.AcceptIdent();
        b.Accept("\"");
        if (c == 0x8cbce90au && !AddFileToScope(b.last, scope))
            b.TokenError(Format("#include error : %s", lastError.c_str()));
    } else if (c == 0x8d39ddcbu) {
        b.Accept("(");
        b.AcceptIdent();
        scope->FindVariableInScope(CalcLowerCRC(b.token));
        b.Accept(")");
    } else {
        b.TokenError(Format("Unknown pre-processor directive '%s'", b.token));
    }
}

// PTree::ParseFunctionArguments 0x4129e0: a new function scope named by the current token, appended to `scope`
FScope* PTree::ParseFunctionArguments(FScope* scope) {
    TBuf& b = *m_buf;
    FScope::Item item;
    item.function = std::make_unique<FScope>(scope, b.token);
    FScope* fn = item.function.get();
    scope->m_items.push_back(std::move(item));
    bool later = false;
    do {
        b.AcceptPunct();
        std::shared_ptr<Value> v = ParseVNodeData(fn);
        if (!v) {
            if (later) b.ExpectError("function argument", b.token);
        } else {
            fn->m_args.push_back(std::move(v));
        }
        later = true;
    } while (b.peek[0] == ',');
    b.Accept(")");
    return fn;
}

// PTree::ParseVariable 0x412b30
void PTree::ParseVariable(FScope* scope) {
    TBuf& b = *m_buf;
    const std::string name = b.token;
    CheckLegalIdent(name.c_str());
    b.Accept("=");
    std::shared_ptr<Value> v = ParseVNodeData(scope);
    if (!v) {
        b.ExpectError("variable value", b.token);
    } else {
        const uint32_t crc = CalcLowerCRC(name.c_str());
        bool found = false;
        for (FScope::Item& it : scope->m_items)
            if (!it.function && it.varCrc == crc) {
                if (it.value && it.value->type != v->type)
                    b.TokenError(Format("Atomic type of '%s' is different to previous definition", name.c_str()));
                it.value = v;
                found = true;
                break;
            }
        if (!found) AddVariable(scope, name, v);
    }
    b.Accept(";");
}

// PTree::ParseVNodeData 0x412ce0
std::shared_ptr<Value> PTree::ParseVNodeData(FScope* scope) {
    std::shared_ptr<Value> v = ParseAtomicVNode();
    if (v) {
        PeekPunctuation();
        return v;
    }
    const int r = m_buf->PeekToken();
    if (r == TBuf::kPunct) {
        if (m_buf->peek[0] == '&') v = ParsePointerVNode(scope);
    } else if (r == TBuf::kIdent) {
        return ParseVariableReference(scope);
    } else {
        m_buf->EofError("data value");
        return nullptr;
    }
    return v;
}

// PTree::ParseEnumeration 0x412dd8
void PTree::ParseEnumeration(FScope* scope) {
    TBuf& b = *m_buf;
    b.Accept("{");
    int32_t value = 0;
    do {
        b.AcceptIdent();
        const std::string name = b.token;
        CheckLegalIdent(name.c_str());
        b.AcceptPunct();
        if (b.token[0] == '=') {
            std::shared_ptr<Value> v = ParseVNodeData(scope);
            if (!v) {
                b.ExpectError("integer value", b.token);
            } else if (v->type == ValueType::Integer) {
                value = v->GetInteger();
                b.AcceptPunct();
            } else {
                b.ExpectError("integer value", b.last);
            }
        }
        auto iv = std::make_shared<Value>();
        iv->type = ValueType::Integer;
        iv->i = value;
        AddVariable(scope, name, iv);
        ++value;
    } while (b.token[0] == ',');
    b.Expect("}");
    b.Accept(";");
}

// PTree::ParseVariableReference 0x412fe8: a copy of the variable's value (VNode::NewAtomicNode)
std::shared_ptr<Value> PTree::ParseVariableReference(FScope* scope) {
    TBuf& b = *m_buf;
    b.AcceptIdent();
    std::shared_ptr<const Value> var = scope->FindVariableVisible(CalcLowerCRC(b.token));
    if (!var) b.TokenError(Format("'%s' : undeclared identifier", b.token));
    std::shared_ptr<Value> v;
    if (var && var->Resolved().type != ValueType::Scope && var->Resolved().type != ValueType::None) {
        v = std::make_shared<Value>(var->Resolved());
        v->target.reset();
    }
    if (!v) b.TokenError(Format("unable to use variable '%s' in this manner", b.token));
    PeekPunctuation();
    return v;
}

// PTree::ParsePointerVNode 0x413088
std::shared_ptr<Value> PTree::ParsePointerVNode(FScope* scope) {
    TBuf& b = *m_buf;
    b.Accept("&");
    b.AcceptIdent();
    std::shared_ptr<const Value> var = scope->FindVariableVisible(CalcLowerCRC(b.token));
    if (!var) b.TokenError(Format("'%s' : undeclared identifier", b.token));
    auto v = std::make_shared<Value>();
    v->target = var;
    v->type = var ? var->type : ValueType::None;
    PeekPunctuation();
    return v;
}

// StdParse::ParseAtomicVNode 0x4139d8
std::shared_ptr<Value> PTree::ParseAtomicVNode() {
    TBuf& b = *m_buf;
    const int r = b.PeekToken();
    if (r == TBuf::kPunct) {
        const char c = b.peek[0];
        if (c == '\'' || c == '"') return ParseStringVNode();
        if (c == '+' || c == '-') return ParseNumericVNode();
        return nullptr;
    }
    if (r == TBuf::kIdent) {
        if (std::isdigit(static_cast<unsigned char>(b.peek[0])) || b.peek[0] == '.') return ParseNumericVNode();
    }
    return nullptr;
}

// StdParse::ParseNumericVNode 0x413440
std::shared_ptr<Value> PTree::ParseNumericVNode() {
    TBuf& b = *m_buf;
    b.NextToken();
    char sign = '+';
    if (b.token[0] == '-' || b.token[0] == '+') {
        sign = b.token[0];
        const int r = b.NextToken();
        if (r != TBuf::kIdent) b.TokenError("Numeric value required");
    }
    const bool neg = sign == '-';
    const char* t = b.token;
    const size_t n = std::strlen(t);
    auto v = std::make_shared<Value>();
    auto setFloat = [&](float scale) {
        float f = float(std::atof(t));
        if (neg) f = -f;
        v->type = ValueType::Float;
        v->f = f * scale;
        return v;
    };
    if (n >= 2) {
        switch (t[n - 1]) {
        case '%': return setFloat(0.01f);
        case 'G': return setFloat(1e9f);
        case 'M': return setFloat(1e6f);
        case 'T': return setFloat(1e12f);
        case 'c': return setFloat(0.01f);
        case 'd': return setFloat(0.1f);
        case 'k': return setFloat(1000.0f);
        case 'm': return setFloat(0.001f);
        case 'n': return setFloat(1e-9f);
        case 'p': return setFloat(1e-12f);
        case 'u': return setFloat(1e-6f);
        default: break;
        }
    }
    if (std::strchr(t, '.')) return setFloat(1.0f);
    int32_t value = 0;
    const char kind = n >= 3 ? char(std::toupper(static_cast<unsigned char>(t[1]))) : 0;
    if (kind == 'B') {
        for (size_t i = 0; i + 2 < n; ++i) {
            const char c = t[n - 1 - i];
            if (c == '1') value += int32_t(1u << (i & 31));
            else if (c != '0') b.TokenError("Invalid character in binary number");
        }
    } else if (kind == 'X') {
        for (size_t i = 0; i + 2 < n; ++i) {
            const char c = t[n - 1 - i];
            int d;
            if (std::isdigit(static_cast<unsigned char>(c))) d = c - '0';
            else if (std::isxdigit(static_cast<unsigned char>(c))) d = std::toupper(static_cast<unsigned char>(c)) - 0x37;
            else {
                b.TokenError("Invalid character in hexadecimal number");
                continue;
            }
            value += int32_t(uint32_t(d) << ((i & 7) * 4));
        }
    } else {
        if (!std::isdigit(static_cast<unsigned char>(t[0]))) b.TokenError("Invalid numeric value");
        value = int32_t(std::atoi(t));
    }
    v->type = ValueType::Integer;
    v->i = neg ? -value : value;
    return v;
}

// StdParse::ParseStringVNode 0x4138d0
std::shared_ptr<Value> PTree::ParseStringVNode() {
    TBuf& b = *m_buf;
    b.NextToken();
    const char q[2] = {b.token[0], 0};
    b.ReadConstant(q[0]);
    const int r = b.NextToken();
    bool empty = false;
    if (r == TBuf::kPunct) {
        b.Expect(q);
        empty = true;
    } else if (r == TBuf::kIdent) {
        b.Accept(q);
    }
    auto v = std::make_shared<Value>();
    v->type = ValueType::String;
    v->s = empty ? std::string() : std::string(b.last);
    v->sCrc = CalcLowerCRC(v->s.c_str());
    return v;
}

// ---- ProcessConfig

void ProcessScope(FScope* scope, const std::function<void(FScope*)>& handler) {
    while (FScope* f = scope->NextFunction()) handler(f);
}

bool ProcessConfig(const char* name, const std::function<void(FScope*)>& handler, bool required,
                   std::vector<std::string>* errors) {
    PTree t;
    if (!t.AddFile(name)) {
        if (required && errors) errors->push_back(Format("Unable to execute a required file '%s'", name));
        return false;
    }
    ProcessScope(t.GetGlobalScope(), handler);
    if (errors) errors->insert(errors->end(), t.errors.begin(), t.errors.end());
    return true;
}

}  // namespace fsw::config
