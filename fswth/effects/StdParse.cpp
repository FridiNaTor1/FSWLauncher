#include "fswth/effects/StdParse.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

#include "fswth/effects/PTree.h"
#include "fswth/effects/TBuf.h"
#include "fswth/effects/VNode.h"

namespace fswth {

// The factor of a unit letter after a number; 0 for any other character.
static float UnitFactor(char c) {
    switch (c) {
    case '%':
    case 'c':
        return 0.01f;
    case 'd':
        return 0.1f;
    case 'm':
        return 0.001f;
    case 'u':
        return 1e-06f;
    case 'n':
        return 1e-09f;
    case 'p':
        return 1e-12f;
    case 'k':
        return 1000.0f;
    case 'M':
        return 1e+06f;
    case 'G':
        return 1e+09f;
    case 'T':
        return 1e+12f;
    default:
        return 0.0f;
    }
}

static unsigned int BinaryNumber(TBuf *tBuf, const char *digits) {
    unsigned int value = 0;
    for (; *digits; digits++) {
        if (*digits != '0' && *digits != '1')
            tBuf->TokenError("Invalid character in binary number");
        value = value << 1 | (*digits == '1');
    }
    return value;
}

static unsigned int HexadecimalNumber(TBuf *tBuf, const char *digits) {
    unsigned int value = 0;
    for (; *digits; digits++) {
        const unsigned char c = static_cast<unsigned char>(*digits);
        unsigned int digit = 0;
        if (!std::isxdigit(c))
            tBuf->TokenError("Invalid character in hexadecimal number");
        else
            digit = std::isdigit(c) ? c - '0' : static_cast<unsigned int>(std::toupper(c)) - 'A' + 10;
        value = value << 4 | digit;
    }
    return value;
}

VNode *StdParse::ParseNumericVNode(TBuf *tBuf) {
    tBuf->NextToken();
    const char *token = tBuf->lastToken;
    int sign = 1;
    if (token[0] == '-' || token[0] == '+') {
        sign = token[0] == '-' ? -1 : 1;
        if (tBuf->NextToken() != TR_OK)
            tBuf->TokenError("Numeric value required");
    }
    VNode *node = new VNode;
    const std::size_t length = std::strlen(token);
    if (length > 1) {
        const float factor = UnitFactor(token[length - 1]);
        if (factor != 0.0f) {
            node->SetupFloat(static_cast<float>(std::atof(token) * sign * static_cast<double>(factor)));
            return node;
        }
    }
    if (std::strchr(token, '.')) {
        node->SetupFloat(static_cast<float>(std::atof(token) * sign));
        return node;
    }
    int value;
    const int radix = length > 2 ? std::toupper(static_cast<unsigned char>(token[1])) : 0;
    if (radix == 'B') {
        value = static_cast<int>(BinaryNumber(tBuf, token + 2));
    } else if (radix == 'X') {
        value = static_cast<int>(HexadecimalNumber(tBuf, token + 2));
    } else {
        if (!std::isdigit(static_cast<unsigned char>(token[0])))
            tBuf->TokenError("Invalid numeric value");
        value = std::atoi(token);
    }
    node->SetupInteger(sign * value);
    return node;
}

VNode *StdParse::ParseStringVNode(TBuf *tBuf) {
    tBuf->NextToken();
    const char delim[2] = {tBuf->lastToken[0], '\0'};
    tBuf->ReadConstant(static_cast<unsigned char>(delim[0]));
    bool empty = false;
    const TBufResult result = tBuf->NextToken();
    if (result == TR_OK) {
        tBuf->Accept(delim);
    } else if (result == TR_PUN) {
        tBuf->Expect(delim);
        empty = true;
    }
    VNode *node = new VNode;
    node->SetupString(empty ? "" : tBuf->prevToken);
    return node;
}

VNode *StdParse::ParseAtomicVNode(TBuf *tBuf) {
    const TBufResult result = tBuf->PeekToken();
    const char c = tBuf->peekToken[0];
    if (result == TR_OK) {
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
            return ParseNumericVNode(tBuf);
    } else if (result == TR_PUN) {
        if (c == '"' || c == '\'')
            return ParseStringVNode(tBuf);
        if (c == '+' || c == '-')
            return ParseNumericVNode(tBuf);
    }
    return nullptr;
}

}  // namespace fswth
