#pragma once
#include <cstdarg>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

class ZeroConsoleCommand {
public:
    ZeroConsoleCommand(const ZeroConsoleCommand &) = default;
    ZeroConsoleCommand(ZeroStrT<256> &kName, ZeroStrT<256> *pDesc);
    ZeroConsoleCommand();
    virtual ~ZeroConsoleCommand() = default;
    virtual void Execute();
    const ZeroStrT<256> *GetName();
    const ZeroStrT<256> *GetDesc();
    ZeroConsoleCommand &operator=(const ZeroConsoleCommand &) = default;

    ZeroStrT<256> _Name;
    ZeroStrT<256> _Description;
};

class ZeroConsole {
public:
    ~ZeroConsole();
    ZeroConsole(const ZeroConsole &) = delete;
    ZeroConsole();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Render(ZeroCamera *pCamera);
    void HandleKeyEvent(InputKeyEvent &Event);
    void CreateCmd(const char *pName, void (*pFunc)(CRC), const char *pDesc);
    template <typename T>
    void CreateVar(const char *pName, T *pData, const char *pDesc);
    void Add(ZeroConsoleCommand *pCommand);  // the end of both; takes the command over
    bool GetArgStr(int kArgNum, const char *&out);
    const char *GetArgStr(int kArgNum);
    bool GetArgInt(int kArgNum, int &out);
    int GetArgInt();
    bool GetArgFloat(int kArgNum, float &out);
    float GetArgFloat();
    bool GetArgBool(int kArgNum, bool &out);
    bool GetArgBool();
    int GetArgCount();
    void ExecuteCommand();
    bool ExecuteCommand(const char *pString);
    bool ExecuteCommand(ZeroStrT<256> &kCommandLine);
    void SetActive(bool bActive);
    static ZeroConsole &Get();
    bool IsActive();
    void Printf(const char *pString, ...);
    void Printf(uint32_t kColour, const char *pString, ...);
    void Printf(const ZeroColor &kColour, const char *pString, ...);
    void Error(const char *pString, ...);
    void CursorLeft();
    void CursorRight();
    void CursorEnd();
    void ParseCommandLine(const ZeroStrT<256> &kCommand);
    void ResetCompletion();
    void Clear();
    void Scrollback(ZeroStrT<256> &kText, const ZeroColor &kColour);
    void MoveScrollback(bool bPrev);
    bool CompleteString(ZeroStrT<256> &outMatch, ZeroStrT<256> &ioCurKey, ZeroStrT<256> &ioPrefix, bool bBackwards);
    const ZeroStrT<256> *GetHistory(bool bPrev);
    void VPrintf(const ZeroColor &kColour, const char *pString, va_list kArgs);
    void PrintMatches(const ZeroStrT<256> &kPrefix);
    ZeroConsole &operator=(const ZeroConsole &) = delete;

    // Not in the original: says whether a command with that many words (its name is one) may run
    bool (*_pAllow)(const char *pName, int args) = nullptr;
    ZeroStrT<256> _InputBuffer;
    int _InsertionPoint;
    float _BlinkTime;
    ZeroTree<ZeroConsoleCommand *,ZeroStrT<256> > _Commands;
    ZeroList<ZeroStrT<256> > _CommandLine;
    ZeroList<ZeroStrT<256> >::Iterator _NextParam;
    ZeroList<ZeroStrT<256> > _History;
    ZeroList<ZeroStrT<256> >::Iterator _HistoryMarker;
    ZeroStrT<256> _LastCompletionKey;
    ZeroStrT<256> _LastMatchString;
    ZeroList<ZeroStrT<256> > _Scrollback;
    ZeroList<ZeroStrT<256> >::Iterator _ScrollbackMarker;
    ZeroList<ZeroColor> _ScrollbackColours;
    unsigned int _bActive : 1;
    unsigned int _bHaveKeyFocus : 1;
    unsigned int _bCursorVisible : 1;
};

class ZeroConsoleFunction : public ZeroConsoleCommand {
public:
    ZeroConsoleFunction(const ZeroConsoleFunction &) = default;
    ZeroConsoleFunction(ZeroStrT<256> &, void (*)(CRC), ZeroStrT<256> *);
    ZeroConsoleFunction();
    virtual void Execute() override;
    ZeroConsoleFunction &operator=(const ZeroConsoleFunction &) = default;

    void (*_pFunc)(CRC);
};

template <typename T>
class ZeroConsoleVariable : public ZeroConsoleCommand {
public:
    ZeroConsoleVariable() : _pData(nullptr) {}
    void Execute() override {}
    void Set(const T &value) { *_pData = value; }
    T Get() { return *_pData; }

    T *_pData;
};

template <>
void ZeroConsoleVariable<bool>::Execute();
template <>
void ZeroConsole::CreateVar<bool>(const char *pName, bool *pData, const char *pDesc);

}  // namespace fswth
