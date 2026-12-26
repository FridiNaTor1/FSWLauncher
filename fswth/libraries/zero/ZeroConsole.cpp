#include "fswth/libraries/zero/ZeroConsole.h"

#include <cctype>
#include <cstdio>
#include <string>

#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

static const float ZEROCONSOLE_BLINKTIME = 0.5f;
static const int SCROLLBACK_LINES = 512;
static ZeroColor ZEROCONSOLE_INPUTCOLOUR = ZeroColor(0xffffff00);
static ZeroColor ZEROCONSOLE_HISTORYCOLOUR = ZeroColor(0xffdddddd);
static ZeroColor ZEROCONSOLE_SHADOWCOLOUR = ZeroColor(0xff000000);
static ZeroColor ZEROCONSOLE_CURSORCOLOUR = ZeroColor(0xffff0000);
static InputKeyCapture s_KeyCapture;

ZeroConsole &ZeroConsole::Get() {
    static ZeroConsole s_ZeroConsoleSingleton;
    return s_ZeroConsoleSingleton;
}

static void KeyEventCallback(InputKeyEvent &Event) {
    ZeroConsole::Get().HandleKeyEvent(Event);
}

bool ZeroConsole::Setup() {
    _InsertionPoint = 0;
    _bActive = 0;
    _bCursorVisible = 1;
    _BlinkTime = ZEROCONSOLE_BLINKTIME;
    s_KeyCapture._pKeyEventCallback = KeyEventCallback;
    return true;
}

void ZeroConsole::Cleanup() {
    _CommandLine.RemoveAll();
    _History.RemoveAll();
    _Scrollback.RemoveAll();
    _ScrollbackColours.RemoveAll();
    _NextParam.ptr = nullptr;
    _HistoryMarker.ptr = nullptr;
    _ScrollbackMarker.ptr = nullptr;
}

void ZeroConsole::Update(float dt) {
    _BlinkTime -= dt;
    if (_BlinkTime <= 0.0f) {
        _BlinkTime = ZEROCONSOLE_BLINKTIME;
        _bCursorVisible ^= 1;
    }
}

// The cursor is always drawn behind the text, wherever it is
void ZeroConsole::Render(ZeroCamera *) {
    if (!_bActive)
        return;
    CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"));
    if (!pFont)
        return;
    const int left = 50 + pFont->GetWidth(u"> ", true, -1), height = static_cast<int>(pFont->_header._nHeight * CUIFont::s_FontScale);
    int y = 420;
    pFont->Draw(u"> ", 50.0f, 420.0f, ZEROCONSOLE_INPUTCOLOUR, 4, ZEROCONSOLE_SHADOWCOLOUR, -1);
    pFont->Draw(_InputBuffer.GetString(), left, y, ZEROCONSOLE_INPUTCOLOUR, 4, ZEROCONSOLE_SHADOWCOLOUR, -1);
    if (_bCursorVisible) {
        const int end = left + pFont->GetWidth(_InputBuffer.GetString(), true, -1);
        pFont->Draw("|", end - 3, y, ZEROCONSOLE_CURSORCOLOUR, 0, ZeroColor(0u), -1);
        pFont->Draw("|", end - 2, y, ZEROCONSOLE_CURSORCOLOUR, 0, ZeroColor(0u), -1);
    }
    auto *pColour = _ScrollbackColours.first;
    for (auto *pNode = _Scrollback.first; pNode && pNode != _ScrollbackMarker.ptr; pNode = pNode->next)
        pColour = pColour->next;
    int lines = 20;
    // An empty line ends it
    for (auto *pLine = _ScrollbackMarker.ptr; pLine && pLine->info.GetLength() && lines > 0; pLine = pLine->next, lines--) {
        y -= height;
        pFont->Draw(pLine->info.GetString(), left, y, pColour->info, 4, ZEROCONSOLE_SHADOWCOLOUR, -1);
        pColour = pColour->next;
    }
}

void ZeroConsole::SetActive(bool bActive) {
    if (static_cast<bool>(_bActive) == bActive)
        return;
    _bActive = bActive;
    if (bActive)
        Input::SetKeyFocus(&s_KeyCapture);
    else
        s_KeyCapture.Unlink();
}

void ZeroConsole::CursorLeft() {
    if (--_InsertionPoint < 0)
        _InsertionPoint = 0;
}

void ZeroConsole::CursorRight() {
    if (++_InsertionPoint > _InputBuffer.GetLength())
        _InsertionPoint = _InputBuffer.GetLength();
}

void ZeroConsole::CursorEnd() {
    _InsertionPoint = _InputBuffer.GetLength();
}

void ZeroConsole::Clear() {
    _InsertionPoint = 0;
    _InputBuffer.Set("");
}

void ZeroConsole::ParseCommandLine(const ZeroStrT<256> &kCommand) {
    _CommandLine.RemoveAll();
    const std::string line = kCommand.GetString();
    for (size_t at = line.find_first_not_of(' '); at != std::string::npos;) {
        const size_t end = line.find(' ', at);
        _CommandLine.Append(ZeroStrT<256>(line.substr(at, end - at).c_str()));
        at = line.find_first_not_of(' ', end);
    }
}

// False: there is no such command, what begins like it is listed
bool ZeroConsole::ExecuteCommand(ZeroStrT<256> &kCommandLine) {
    if (!kCommandLine.GetLength())
        return true;
    ParseCommandLine(kCommandLine);
    if (!_CommandLine.count)
        return true;
    _NextParam = _CommandLine.first ? decltype(_NextParam)(_CommandLine) : decltype(_NextParam)();
    const ZeroStrT<256> kName = *_NextParam;
    ++_NextParam;
    auto *pNode = _Commands.Find(kName);
    if (!pNode) {
        PrintMatches(kName);
        return false;
    }
    ResetCompletion();
    _History.Prepend(kCommandLine);
    ZeroStrT<256> kEcho = kCommandLine;
    Scrollback(kEcho, ZEROCONSOLE_HISTORYCOLOUR);
    if (!_pAllow || _pAllow(pNode->info->_Name.GetString(), _CommandLine.count))
        pNode->info->Execute();
    _HistoryMarker.ptr = nullptr;
    return true;
}

bool ZeroConsole::ExecuteCommand(const char *pString) {
    ZeroStrT<256> kCommand(pString);
    return ExecuteCommand(kCommand);
}

// One step further through the commands that begin with ioPrefix; ioCurKey is the last one shown. A name goes up to its next
// dot at first ("cinematic."). False after the last one, then it begins again.
bool ZeroConsole::CompleteString(ZeroStrT<256> &outMatch, ZeroStrT<256> &ioCurKey, ZeroStrT<256> &ioPrefix,
        bool bBackwards) {
    const auto step = [bBackwards](auto *pNode) { return bBackwards ? pNode->Prev() : pNode->Next(); };
    for (auto *pNode = _Commands.Minimum(); pNode; pNode = pNode->Next()) {
        if (ioCurKey.GetLength()) {
            if (!(pNode->key == ioCurKey))
                continue;
            pNode = step(pNode);
            ioCurKey.Set("");
            if (!pNode)
                return false;
        }
        const ZeroStrT<256> &kCheck = pNode->info->_Name;
        if (!kCheck.BeginsWithCaseInsensitive(ioPrefix.GetString()))
            continue;
        ioCurKey = pNode->key;
        if (!ioPrefix.EndsWith(".")) {
            ZeroStrT<256> kLevel;
            if (kCheck.GetNextToken(kLevel, '.', ioPrefix)) {
                ioPrefix = kLevel;
                outMatch = kLevel;
            } else {
                outMatch = pNode->info->_Name;
            }
            return true;
        }
        const int level = ioPrefix.CountToken('.');
        outMatch = ioCurKey;
        for (int deeper = kCheck.CountToken('.') - level; deeper > 0; deeper--)
            outMatch.StripSuffix('.', true);
        // The next time goes on behind everything below this one
        ZeroStrT<256> kBelow = outMatch;
        kBelow.Append('.');
        for (pNode = step(pNode); pNode && pNode->key.BeginsWith(kBelow.GetString()); pNode = step(pNode))
            ioCurKey = pNode->key;
        return true;
    }
    ioCurKey.Set("");
    return false;
}

void ZeroConsole::ResetCompletion() {
    _LastMatchString = _InputBuffer;
    _LastCompletionKey.Set("");
}

const ZeroStrT<256> *ZeroConsole::GetHistory(bool bPrev) {
    if (!_HistoryMarker.ptr) {
        _HistoryMarker = decltype(_HistoryMarker)(_History);
    } else if (auto *pNode = bPrev ? _HistoryMarker.ptr->next : _HistoryMarker.ptr->prev) {
        _HistoryMarker.ptr = pNode;
    }
    return _HistoryMarker.ptr ? &_HistoryMarker.ptr->info : nullptr;
}

// -1: the next one
const char *ZeroConsole::GetArgStr(int kArgNum) {
    if (!_CommandLine.count)
        return nullptr;
    auto *pNode = kArgNum == -1 ? _NextParam.ptr : _CommandLine.first;
    if (kArgNum == -1 && pNode)
        _NextParam.ptr = pNode->next;
    for (; pNode && kArgNum > 0; kArgNum--)
        pNode = pNode->next;
    return pNode ? pNode->info.GetString() : nullptr;
}

static int ToInt(const char *pStr) {
    int value = 0;
    if (pStr)
        std::sscanf(pStr, "%d", &value);
    return value;
}

static float ToFloat(const char *pStr) {
    float value = 0.0f;
    if (pStr)
        std::sscanf(pStr, "%f", &value);
    return value;
}

// GetValFromStr<bool>
static bool ToBool(const char *pStr) {
    for (const char *pYes : {"on", "1", "true", "yes"})
        if (pStr && !str::CompareNoCase(pStr, pYes))
            return true;
    return false;
}

int ZeroConsole::GetArgInt() {
    return ToInt(GetArgStr(-1));
}

float ZeroConsole::GetArgFloat() {
    return ToFloat(GetArgStr(-1));
}

bool ZeroConsole::GetArgBool() {
    return ToBool(GetArgStr(-1));
}

int ZeroConsole::GetArgCount() {
    return _CommandLine.count;
}

// The original asks twice in the next four, so that the next argument (-1) was the one after it
bool ZeroConsole::GetArgStr(int kArgNum, const char *&out) {
    const char *pStr = GetArgStr(kArgNum);
    if (pStr)
        out = pStr;
    return pStr;
}

bool ZeroConsole::GetArgInt(int kArgNum, int &out) {
    const char *pStr = GetArgStr(kArgNum);
    if (pStr)
        out = ToInt(pStr);
    return pStr;
}

bool ZeroConsole::GetArgFloat(int kArgNum, float &out) {
    const char *pStr = GetArgStr(kArgNum);
    if (pStr)
        out = ToFloat(pStr);
    return pStr;
}

bool ZeroConsole::GetArgBool(int kArgNum, bool &out) {
    const char *pStr = GetArgStr(kArgNum);
    if (pStr)
        out = ToBool(pStr);
    return pStr;
}

void ZeroConsole::VPrintf(const ZeroColor &kColour, const char *pString, va_list kArgs) {
    char text[256];
    std::vsnprintf(text, sizeof text, pString, kArgs);
    ZeroStrT<256> kBuffer(text);
    Scrollback(kBuffer, kColour);
}

void ZeroConsole::Printf(const ZeroColor &kColour, const char *pString, ...) {
    va_list args;
    va_start(args, pString);
    VPrintf(kColour, pString, args);
    va_end(args);
}

void ZeroConsole::Printf(uint32_t kColour, const char *pString, ...) {
    va_list args;
    va_start(args, pString);
    VPrintf(ZeroColor(kColour), pString, args);
    va_end(args);
}

void ZeroConsole::Printf(const char *pString, ...) {
    va_list args;
    va_start(args, pString);
    VPrintf(ZEROCONSOLE_HISTORYCOLOUR, pString, args);
    va_end(args);
}

void ZeroConsole::Error(const char *pString, ...) {
    va_list args;
    va_start(args, pString);
    VPrintf(ZeroColor(0xffff0000), pString, args);
    va_end(args);
}

// The last line is the first in the list
void ZeroConsole::Scrollback(ZeroStrT<256> &kText, const ZeroColor &kColour) {
    _Scrollback.Prepend(kText);
    _ScrollbackColours.Prepend(kColour);
    if (_Scrollback.count > SCROLLBACK_LINES) {
        _Scrollback.Remove(_Scrollback.last);
        _ScrollbackColours.Remove(_ScrollbackColours.last);
    }
    _ScrollbackMarker = decltype(_ScrollbackMarker)(_Scrollback);
}

void ZeroConsole::MoveScrollback(bool bPrev) {
    if (!_ScrollbackMarker.ptr)
        return;
    if (auto *pNode = bPrev ? _ScrollbackMarker.ptr->next : _ScrollbackMarker.ptr->prev)
        _ScrollbackMarker.ptr = pNode;
}

void ZeroConsole::PrintMatches(const ZeroStrT<256> &kPrefix) {
    Error(" ");
    for (auto *pNode = _Commands.Minimum(); pNode; pNode = pNode->Next()) {
        if (!pNode->key.BeginsWith(kPrefix.GetString()))
            continue;
        ZeroStrT<256> kLine = pNode->key;
        kLine.Append("           ");
        kLine.Append(pNode->info->_Description.GetString());
        Error("%s", kLine.GetString());
    }
}

// The keys as Windows numbers them. Ctrl+` opens and closes the console.
void ZeroConsole::HandleKeyEvent(InputKeyEvent &Event) {
    if (Event._Type != INPUT_KEY_EVENT_DOWN)
        return;
    if (Event._bCtrl && (Event._Char == '`' || Event._VirtualKey == 0xc0)) {
        SetActive(!_bActive);
        return;
    }
    if (!_bActive)
        return;
    const std::string line = _InputBuffer.GetString();
    const size_t at = static_cast<size_t>(_InsertionPoint);
    switch (Event._VirtualKey) {
    case 0x08:  // backspace
        if (!_InsertionPoint)
            return;
        CursorLeft();
        _InputBuffer.Set((line.substr(0, at - 1) + line.substr(at)).c_str());
        ResetCompletion();
        break;
    case 0x09: {  // tab
        ZeroStrT<256> kMatch;
        if (CompleteString(kMatch, _LastCompletionKey, _LastMatchString, Event._bShift)) {
            _InputBuffer = kMatch;
            CursorEnd();
        }
        break;
    }
    case 0x0d:  // enter
        if (!ExecuteCommand(_InputBuffer))
            return;
        [[fallthrough]];
    case 0x1b:  // escape
        Clear();
        break;
    case 0x21:  // page up
        MoveScrollback(true);
        break;
    case 0x22:  // page down
        MoveScrollback(false);
        break;
    case 0x25:  // left
        CursorLeft();
        break;
    case 0x27:  // right
        CursorRight();
        break;
    case 0x26:  // up
    case 0x28:  // down
        if (const ZeroStrT<256> *pLine = GetHistory(Event._VirtualKey == 0x26))
            _InputBuffer = *pLine;
        CursorEnd();
        break;
    case 0x2e:  // delete
        if (at < line.size())
            _InputBuffer.Set((line.substr(0, at) + line.substr(at + 1)).c_str());
        ResetCompletion();
        break;
    default:
        if (!std::isprint(Event._Char))
            break;
        _InputBuffer.Set((line.substr(0, at) + static_cast<char>(Event._Char) + line.substr(at)).c_str());
        CursorRight();
        ResetCompletion();
        break;
    }
}

void ZeroConsole::ExecuteCommand() {
    if (ExecuteCommand(_InputBuffer))  // inlined
        Clear();
}

bool ZeroConsole::IsActive() {
    return _bActive != 0;  // inlined
}

ZeroConsoleCommand::ZeroConsoleCommand() {}

void ZeroConsoleCommand::Execute() {}

const ZeroStrT<256> *ZeroConsoleCommand::GetName() {
    return &_Name;  // inlined
}

const ZeroStrT<256> *ZeroConsoleCommand::GetDesc() {
    return &_Description;  // inlined
}

ZeroConsoleFunction::ZeroConsoleFunction(ZeroStrT<256> &kName, void (*pFunc)(CRC), ZeroStrT<256> *pDesc)
    : ZeroConsoleCommand(kName, pDesc), _pFunc(pFunc) {}  // inlined

ZeroConsoleFunction::ZeroConsoleFunction() : _pFunc(nullptr) {}

ZeroConsoleCommand::ZeroConsoleCommand(ZeroStrT<256> &kName, ZeroStrT<256> *pDesc) : _Name(kName) {
    if (pDesc)
        _Description = *pDesc;
}

void ZeroConsoleFunction::Execute() {
    if (_pFunc)
        _pFunc(CRC(static_cast<int>(CalcLowerCRC(_Name.GetString()))));
}

template <>
void ZeroConsoleVariable<bool>::Execute() {
    ZeroConsole &console = ZeroConsole::Get();
    if (console.GetArgCount() != 2)
        console.Printf("%s", _pData && *_pData ? "true" : "false");
    else if (_pData)
        *_pData = console.GetArgBool();
}

ZeroConsole::~ZeroConsole() {
    for (auto *pNode = _Commands.Minimum(); pNode; pNode = pNode->Next())
        delete pNode->info;
}

ZeroConsole::ZeroConsole()
    : _InsertionPoint(0), _BlinkTime(0.0f), _bActive(0), _bHaveKeyFocus(0), _bCursorVisible(0) {}

void ZeroConsole::Add(ZeroConsoleCommand *pCommand) {
    if (!_Commands.Insert(pCommand, pCommand->_Name))
        delete pCommand;  // there is one already
}

void ZeroConsole::CreateCmd(const char *pName, void (*pFunc)(CRC), const char *pDesc) {
    ZeroStrT<256> kName(pName), kDesc(pDesc ? pDesc : "");
    Add(new ZeroConsoleFunction(kName, pFunc, pDesc ? &kDesc : nullptr));
}

template <>
void ZeroConsole::CreateVar<bool>(const char *pName, bool *pData, const char *pDesc) {
    ZeroConsoleVariable<bool> *pVariable = new ZeroConsoleVariable<bool>;
    pVariable->_Name.Set(pName);
    pVariable->_Description.Set(pDesc ? pDesc : "");
    pVariable->_pData = pData;
    Add(pVariable);
}

}  // namespace fswth
