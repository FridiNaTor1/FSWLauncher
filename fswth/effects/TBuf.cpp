#include "fswth/effects/TBuf.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "fswth/effects/PTree.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

TBuf::TBuf()
    : setup(false), peekState(PS_OFF), bufData(nullptr), bufSize(0), bufPos(0), commentOn(false), constantOn(false),
      constantChar(0), peekVal(TR_EOF), xPos(0), yPos(1), lastXPos(0), errHandler(DefaultError), lastToken(),
      prevToken(), peekToken(), listNext(nullptr) {
    ResetCharTypes();
}

TBuf::~TBuf() {
    Done();
}

void TBuf::Setup(const char *buffer, unsigned int size, const char *name, void (*err)(const char *, unsigned int,
        unsigned int, const char *)) {
    Done();
    bufSize = size;
    bufData = buffer;
    bufName = CRC(name ? CalcLowerCRC(name) : 0u);
    bufPos = 0;
    xPos = 0;
    yPos = 1;
    commentOn = false;
    constantOn = false;
    peekState = PS_OFF;
    lastToken[0] = '\0';
    prevToken[0] = '\0';
    peekToken[0] = '\0';
    setup = true;
    errHandler = err ? err : DefaultError;
}

void TBuf::Done() {
    setup = false;
}

TBufResult TBuf::NextToken() {
    if (peekState == PS_ON) {
        peekState = PS_OFF;
        std::strcpy(prevToken, lastToken);
        std::strcpy(lastToken, peekToken);
        return peekVal;
    }
    char *token = lastToken;
    if (peekState == PS_PRE) {
        token = peekToken;
        peekState = PS_ON;
    } else {
        std::strcpy(prevToken, lastToken);
    }
    unsigned int length = 0;
    token[0] = '\0';
    unsigned char c;
    while (NextChar(&c)) {
        if (constantOn && c == constantChar)
            constantOn = false;
        if (!constantOn) {
            if (c == ' ' || c == '\n') {
                if (length)
                    return TR_OK;
                continue;
            }
            if (CharType(c) == PUNCTUATION) {
                if (length) {
                    StepBack();
                    return TR_OK;
                }
                token[0] = static_cast<char>(c);
                token[1] = '\0';
                return TR_PUN;
            }
        }
        if (length < sizeof(lastToken) - 1) {
            token[length++] = static_cast<char>(c);
            token[length] = '\0';
        } else {
            TokenError("maximum token length [%d bytes] exceeded", static_cast<int>(sizeof(lastToken) - 1));
        }
    }
    return length ? TR_OK : TR_EOF;
}

TBufResult TBuf::PeekToken() {
    if (peekState != PS_ON) {
        peekState = PS_PRE;
        peekVal = NextToken();
    }
    return peekVal;
}

void TBuf::AcceptIdent() {
    const TBufResult result = NextToken();
    if (result == TR_PUN)
        ExpectError("identifier", lastToken);
    else if (result == TR_EOF)
        EofError("identifier");
}

void TBuf::AcceptPunct() {
    const TBufResult result = NextToken();
    if (result == TR_OK)
        ExpectError("punctuation", lastToken);
    else if (result == TR_EOF)
        EofError("punctuation");
}

void TBuf::Accept(const char *accept) {
    if (NextToken() == TR_EOF)
        EofError(accept);
    else
        Expect(accept);
}

void TBuf::Expect(const char *expect) {
    if (std::strcmp(expect, lastToken) != 0)
        TokenError("Expecting '%s' but found '%s'", expect, lastToken);
}

// The next token is everything up to c.
void TBuf::ReadConstant(unsigned char c) {
    constantOn = true;
    constantChar = c;
}

void TBuf::SetCharType(const char *pStr, TBuf::TBufCharType type) {
    for (; *pStr; pStr++)
        pArray[static_cast<unsigned char>(*pStr)] = type;
}

void TBuf::ResetCharTypes() {
    for (TBufCharType &type : pArray)
        type = NORMAL;
}

// Comments run to the end of their line; \r is dropped, a tab is a space.
bool TBuf::NextChar(unsigned char *c) {
    for (;;) {
        if (bufPos == bufSize) {
            if (constantOn)
                TokenError("reached end of data in string constant");
            return false;
        }
        const unsigned char next = static_cast<unsigned char>(bufData[bufPos++]);
        if (next == '\n') {
            if (constantOn)
                TokenError("newline in string constant");
            lastXPos = xPos;
            xPos = 0;
            yPos++;
        } else if (next != '\r') {
            xPos++;
        }
        if (!constantOn) {
            if (CharType(next) == COMMENT)
                commentOn = true;
            if (commentOn && next == '\n')
                commentOn = false;
        }
        if (commentOn || next == '\r')
            continue;
        *c = next == '\t' ? ' ' : next;
        return true;
    }
}

void TBuf::StepBack() {
    if (bufPos == 0)
        return;
    if (bufData[--bufPos] == '\n') {
        xPos = lastXPos;
        yPos--;
    } else {
        xPos--;
    }
}

TBuf::TBufCharType TBuf::CharType(unsigned char c) {
    return pArray[c];
}

void TBuf::ExpectError(const char *expected, const char *found) {
    TokenError("Expected %s but found '%s'", expected, found);
}

void TBuf::EofError(const char *expected) {
    TokenError("Expected %s but reached end of data", expected);
}

void TBuf::TokenError(const char *fmt, ...) {
    static char fmtBuf[256];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(fmtBuf, sizeof(fmtBuf), fmt, args);
    va_end(args);
    errHandler(BufferName(), xPos, yPos, fmtBuf);
}

// Was empty in the released game.
void TBuf::DefaultError(const char *bufName, unsigned int x, unsigned int y, const char *errStr) {
    std::fprintf(stderr, "script %s, line %u, column %u: %s\n", bufName, y, x, errStr);
}

// inlined
unsigned int TBuf::CurrentLine() {
    return yPos;
}

// inlined
const char *TBuf::BufferName() {
    return "";
}

}  // namespace fswth
