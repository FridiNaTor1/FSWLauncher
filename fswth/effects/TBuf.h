#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class TBuf {
public:
    enum TBufCharType : int {
        NORMAL, PUNCTUATION, COMMENT,
    };

    bool NextChar(unsigned char *c);
    void StepBack();
    TBuf::TBufCharType CharType(unsigned char c);
    static void DefaultError(const char *bufName, unsigned int x, unsigned int y, const char *errStr);
    TBuf(const TBuf &) = default;
    TBuf();
    ~TBuf();
    void Setup(const char *buffer, unsigned int size, const char *name, void (*err)(const char *, unsigned int,
            unsigned int, const char *));
    void Done();
    TBufResult NextToken();
    TBufResult PeekToken();
    void AcceptIdent();
    void AcceptPunct();
    void Accept(const char *accept);
    void Expect(const char *expect);
    void ReadConstant(unsigned char c);
    void SetCharType(const char *pStr, TBuf::TBufCharType type);
    void ResetCharTypes();
    void ExpectError(const char *expected, const char *found);
    void EofError(const char *expected);
    void TokenError(const char *fmt, ...);
    unsigned int CurrentLine();
    const char *BufferName();
    TBuf &operator=(const TBuf &) = default;

    bool setup;
    enum : int {
        PS_OFF, PS_PRE, PS_ON,
    } peekState;
    const char *bufData;
    unsigned int bufSize;
    unsigned int bufPos;
    bool commentOn;
    bool constantOn;
    unsigned char constantChar;
    CRC bufName;
    TBufResult peekVal;
    unsigned int xPos;
    unsigned int yPos;
    unsigned int lastXPos;
    TBuf::TBufCharType pArray[256];
    void (*errHandler)(const char *, unsigned int, unsigned int, const char *);
    char lastToken[256];
    char prevToken[256];
    char peekToken[256];
    TBuf *listNext;
};

}  // namespace fswth
