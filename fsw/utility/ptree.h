#pragma once
// The game's text configuration files ("level.sky" and the other scripts read through ProcessConfig), ported from
// SLES_531.14 ([th] fsw/effects ptree.cpp / tbuf.cpp / stdparse.cpp, C:/FSW/LIBRARIES/SOURCE/INTERFACE/IFace.cpp):
//
//   TBuf 0x413ae0..0x4142d8      the tokenizer: identifiers (runs of characters up to a space, a newline or a
//                                punctuation character), punctuation "#(,');{}=-+&\"" (one character each, TBuf char
//                                type 1), '/' starts a comment to the end of the line (char type 2), tabs read as
//                                spaces, '\r' skipped; one token of look-ahead (PeekToken). ReadConstant(q) reads a
//                                string constant up to the next q (spaces kept, no comments, no newline allowed).
//   StdParse::ParseAtomicVNode   a number (a token starting with a digit or '.', or a sign '+' / '-' followed by
//                                one): with a '.' a float (atof), a last character %, c, d, m, u, n, p, k, M, G, T
//                                scales it (0.01, 0.01, 0.1, 1e-3, 1e-6, 1e-9, 1e-12, 1e3, 1e6, 1e9, 1e12), else an
//                                integer (0b... binary, 0x... hexadecimal, decimal); a string in '"' or '\''
//   PTree::ParseFunctionContents the constructs of a scope until '}' or the end: `name(args);`, `name(args) { ... }`
//                                (a function: a child FScope, in file order), `name = value;` (a variable),
//                                `enum { a, b = 5, c };` (integer variables), directives `#include "file"` (the file's
//                                constructs into this scope), `#log "text"` (ignored) and #<0x8d39ddcb>(name)
//   PTree::ParseVNodeData        an argument / value: atomic, `&name` (a pointer to a variable), or `name` (a copy
//                                of a visible variable's value: this scope's or a parent's)
//   FScope 0x4112f0..0x4121c0    a function: name (+4) and CalcLowerCRC of it (+8), its arguments with an iterator
//                                (NextArgument, NextArgInteger / Float / String: the next argument of that type, an
//                                error when missing or of another type; NextArgFloat also takes an integer), its
//                                functions and variables with an iterator (NextFunction: the next child function,
//                                its iterators reset as VNode::GetScope does)
//   ProcessConfig 0x4110e0       parses a file (ZeroFile: the level's memory files) into a global scope and calls a
//                                handler for each top-level function (ProcessScope 0x411090)
// The original reports errors (TBuf::DefaultError, FScope::ScopeError) with printf and goes on; the port collects
// them in PTree::errors / FScope::errors in the same words. The binary form (files starting "ALAL") is not used by
// the ported callers and is reported as an error.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fsw::config {

// VNode's atomic types (+4): 1 integer, 2 float, 3 string, 4 scope
enum class ValueType : uint8_t { None = 0, Integer = 1, Float = 2, String = 3, Scope = 4 };

class FScope;

// A value node: an argument, a variable's value, or a pointer to a variable (`&name`)
struct Value {
    ValueType type = ValueType::None;
    int32_t i = 0;
    float f = 0;
    std::string s;
    uint32_t sCrc = 0;                        // VNode::GetStringCrc (+0xc): CalcLowerCRC of the string
    std::shared_ptr<const Value> target;      // a pointer's variable value (VNode type 5)
    const Value& Resolved() const { return target ? *target : *this; }
    int32_t GetInteger() const;   // VNode::GetInteger (0 for other types, as the original's error path)
    float GetFloat() const;
    const char* GetString() const;  // null for other types
};

class FScope {
public:
    FScope(FScope* parent, const std::string& name);
    const std::string& Name() const { return m_name; }
    uint32_t NameCrc() const { return m_crc; }
    FScope* Parent() const { return m_parent; }
    size_t ArgCount() const { return m_args.size(); }  // (+0x10)

    // FScope::NextArgument: the next argument, null at the end
    const Value* NextArgument();
    // the next argument, which must be of `type` (an error otherwise; `required` false: no error when missing)
    const Value* NextArgument(ValueType type, bool required);
    int32_t NextArgInteger();
    float NextArgFloat();
    const char* NextArgString();  // "" when missing or not a string (the original returns its error value)
    // FScope::NextFunction: the next child function (its iterators reset), null at the end
    FScope* NextFunction();
    // FScope::GetFunction: the first child function of this name (CalcLowerCRC), null (an error with `required`)
    FScope* GetFunction(const char* name, bool required);
    void InitIterators();
    // FindVariableInScope / FindVariableVisible (this scope, then the parents): the variable's value
    std::shared_ptr<const Value> FindVariableInScope(uint32_t crc) const;
    std::shared_ptr<const Value> FindVariableVisible(uint32_t crc) const;

    std::vector<std::string>* errors = nullptr;  // where ScopeError reports go (the tree's)

private:
    friend class PTree;
    struct Item {  // the scope's list (+0x24..): a child function or a variable
        std::unique_ptr<FScope> function;
        uint32_t varCrc = 0;
        std::string varName;
        std::shared_ptr<const Value> value;
    };
    void ScopeError(const std::string& msg);
    int ArgPosition() const;  // the 1-based position of the argument the iterator is at (the error messages)
    std::string m_name;
    uint32_t m_crc = 0;
    FScope* m_parent = nullptr;
    std::vector<std::shared_ptr<const Value>> m_args;
    std::vector<Item> m_items;
    size_t m_argIt = 0, m_fnIt = 0;
};

class PTree {
public:
    PTree();
    ~PTree();
    // PTree::AddFile: the file's constructs into the global scope; false when it cannot be opened ("Unable to open
    // file '%s'" in `lastError`)
    bool AddFile(const char* name);
    // Parses text as a file of this name would be (tests, and AddFile's text form)
    void AddText(const char* name, const char* data, size_t size, FScope* scope = nullptr);
    FScope* GetGlobalScope();  // with its iterators reset
    std::vector<std::string> errors;  // TBuf / FScope error reports, in order
    std::string lastError;            // PTree's own buffer (+0): "Unable to open file ..."

private:
    struct TBuf;
    bool AddFileToScope(const char* name, FScope* scope);
    int ParseFunctionContents(FScope* scope);
    void ParseFunctionConstruct(FScope* scope);
    void ParseDirective(FScope* scope);
    FScope* ParseFunctionArguments(FScope* scope);
    void ParseVariable(FScope* scope);
    std::shared_ptr<Value> ParseVNodeData(FScope* scope);
    void ParseEnumeration(FScope* scope);
    std::shared_ptr<Value> ParseVariableReference(FScope* scope);
    std::shared_ptr<Value> ParsePointerVNode(FScope* scope);
    std::shared_ptr<Value> ParseAtomicVNode();
    std::shared_ptr<Value> ParseNumericVNode();
    std::shared_ptr<Value> ParseStringVNode();
    int PeekPunctuation();
    void CheckLegalIdent(const char* name);
    static void AddVariable(FScope* scope, const std::string& name, std::shared_ptr<const Value> v);

    FScope m_global;
    TBuf* m_buf = nullptr;  // the file being parsed (a stack for #include: TBuf +0x730)
};

// FScope::IsLegalIdent 0x4112f0: a letter first, and not one of the reserved words ("enum", "if", "log" and one
// more, by CalcLowerCRC)
bool IsLegalIdent(const char* name);

// ProcessScope 0x411090 / ProcessConfig 0x4110e0. ProcessConfig returns false when the file cannot be opened
// (`required`: "Unable to execute a required file" is added to `errors`). `errors` (optional) receives the reports.
void ProcessScope(FScope* scope, const std::function<void(FScope*)>& handler);
bool ProcessConfig(const char* name, const std::function<void(FScope*)>& handler, bool required,
                   std::vector<std::string>* errors = nullptr);

}  // namespace fsw::config
