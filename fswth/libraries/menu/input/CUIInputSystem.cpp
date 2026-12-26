#include "fswth/libraries/menu/input/CUIInputSystem.h"

namespace fswth {

local_players::PerShell<CUIInputSystem *> CUIInputSystem::s_pInputSystem;

void CUIInputSystem::Init() {
    if (!*s_pInputSystem)
        *s_pInputSystem = new CUIInputSystem;
}

CUIInputSystem &CUIInputSystem::Get() {
    return **s_pInputSystem;
}

bool CUIInputSystem::QueryAndClearEvent(CUIInputSystem::TEvents type) {
    return QueryEvent(type, true);
}

bool CUIInputSystem::QueryEvent(CUIInputSystem::TEvents type, bool clearflag) {
    if (_bUsed[type])
        return false;
    const bool event = _bEvents[type];
    if (clearflag)
        _bUsed[type] = true;
    if (event)
        _bEventProcessed[type] = true;
    return event;
}

bool CUIInputSystem::QueryAnyEvent() {
    for (int i = 0; i < eCount; i++) {
        if (!_bUsed[i] && _bEvents[i]) {
            _bEventProcessed[i] = true;
            return true;
        }
    }
    return false;
}

void CUIInputSystem::SetEvent(CUIInputSystem::TEvents type) {
    if (!_lockForKeys || type == eCharDown || type == eUp || type == eDown || type == eLeft || type == eRight || type == eErase)
        _bEvents[type] = true;
}

void CUIInputSystem::SetEvent(CUIInputSystem::TEvents type, const CUIPoint &pos) {
    if (type == eMouseMove) {
        _bEvents[type] = true;
        _mousepos = pos;
    }
}

void CUIInputSystem::SetEvent(CUIInputSystem::TEvents type, unsigned char key) {
    if (type == eKeyBoard) {
        _bEvents[type] = true;
        _keypressed = key;
    }
}

const CUIPoint &CUIInputSystem::GetMousePos() {
    return _mousepos;
}

unsigned char CUIInputSystem::GetLastKeyPressed() {
    return _keypressed;
}

void CUIInputSystem::SetEventUsed(CUIInputSystem::TEvents type) {
    _bUsed[type] = true;
}

void CUIInputSystem::Update(unsigned int dt) {
    ClearEvents();
}

void CUIInputSystem::ClearEvents() {
    for (int i = 0; i < eCount; i++)
        _bUsed[i] = _bEvents[i] = _bEventProcessed[i] = false;
    _szChar = '0';
}

void CUIInputSystem::ClearEventsProcessed() {
    for (bool &processed : _bEventProcessed)
        processed = false;
}

void CUIInputSystem::LockForKeys(bool flag) {
    _lockForKeys = flag;
}

unsigned char CUIInputSystem::GetPasscodeByte() {
    static const struct {
        TEvents event;
        unsigned char code;
    } keys[] = {{eUp, 1}, {eDown, 2}, {eLeft, 3}, {eRight, 4}, {eDelete, 5}, {eYButton, 6}, {eLeftTrigger, 9},
            {eRightTrigger, 10}};
    for (const auto &key : keys)
        if (QueryAndClearEvent(key.event))
            return key.code;
    return 0;
}

bool CUIInputSystem::WasEventProcessed(CUIInputSystem::TEvents type) {
    return _bEventProcessed[type];
}

wchar CUIInputSystem::GetChar() {
    return _szChar;
}

void CUIInputSystem::SetChar(char text) {
    _szChar = static_cast<unsigned char>(text);
}

CUIInputSystem::CUIInputSystem() : _lockForKeys(false), _keypressed(0) {
    ClearEvents();
}

CUIInputSystem::~CUIInputSystem() {}

CUIPoint::CUIPoint(int px, int py) : x(px), y(py) {}

CUIPoint::CUIPoint() : x(0), y(0) {}

bool CUIPoint::operator==(const CUIPoint &o) const {
    return x == o.x && y == o.y;
}

bool CUIPoint::operator!=(const CUIPoint &o) const {
    return !(*this == o);
}

}  // namespace fswth
