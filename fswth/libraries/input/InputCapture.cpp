#include "fswth/libraries/input/InputCapture.h"

#include "fswth/input/InputSysMapDescription.h"

namespace fswth {

InputCapture::InputCapture() :
    _pDigitalEventCallback(nullptr), _pAnalogEventCallback(nullptr), _pTickCallback(nullptr),
    _pInputFocusCallback(nullptr), _bHasFocus(false), _pInputMap(nullptr) {
    _ListNode._pCapture = this;
}

void InputCapture::SetFocus(bool bFocus) {
    if (bFocus == _bHasFocus)
        return;
    _bHasFocus = bFocus;
    if (_pInputFocusCallback)
        (*_pInputFocusCallback)(bFocus, this);
    else
        SetFocusDefault(bFocus);
}

void InputCapture::ClearLogicalStates() {
    for (unsigned int i = 0; i < _LogicalDigital.GetSize(); i++)
        _LogicalDigital[i] = {};
    for (unsigned int i = 0; i < _LogicalAnalog.GetSize(); i++)
        _LogicalAnalog[i] = {};
    for (InputMap *map = _pInputMap; map; map = map->_pNextMap) {
        for (unsigned int i = 0; i < map->_DigitalMap.GetSize(); i++) {
            InputMapDigitalItem &item = map->_DigitalMap[i];
            item._bPhysical = false;
            item._bLogical = false;
            item._bPrevLogical = false;
            item._bWaitForClear = false;
        }
    }
}

void InputCapture::SetWaitForClearFlags(bool bFlag) {
    for (unsigned int i = 0; i < _LogicalDigital.GetSize(); i++)
        _LogicalDigital[i]._bWaitForClear = bFlag;
    for (InputMap *map = _pInputMap; map; map = map->_pNextMap)
        for (unsigned int i = 0; i < map->_DigitalMap.GetSize(); i++)
            map->_DigitalMap[i]._bWaitForClear = bFlag;
}

void InputCapture::SetFocusDefault(bool bFocus) {
    if (bFocus) {
        ClearLogicalStates();
        SetWaitForClearFlags(true);
    }
}

bool InputCapture::HasFocus() const {
    return _bHasFocus;  // inlined
}

void InputCapture::SetInputMap(InputMap *value) {
    _pInputMap = value;  // inlined
}

InputMap *InputCapture::GetInputMap() const {
    return _pInputMap;  // inlined
}

InputCapture::~InputCapture() {
    _ListNode.Unlink();
}

}  // namespace fswth
