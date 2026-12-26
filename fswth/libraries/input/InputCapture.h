#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"
#include "fswth/libraries/input/InputCaptureQueue.h"
#include "fswth/libraries/input/InputLogical.h"

namespace fswth {

class InputCapture {
public:
    InputCapture(const InputCapture &) = default;
    InputCapture();
    ~InputCapture();
    void SetFocus(bool bFocus);
    bool HasFocus() const;
    void SetFocusDefault(bool bFocus);
    void ClearLogicalStates();
    void SetWaitForClearFlags(bool bFlag);
    void SetInputMap(InputMap *);
    InputMap *GetInputMap() const;
    InputCapture &operator=(const InputCapture &) = default;

    InputCaptureListNode _ListNode;
    InputArray<InputLogicalDigital> _LogicalDigital;
    InputArray<InputLogicalAnalog> _LogicalAnalog;
    void (*_pDigitalEventCallback)(InputEventDigital &);
    void (*_pAnalogEventCallback)(InputEventAnalog &);
    void (*_pTickCallback)(unsigned int);
    void (*_pInputFocusCallback)(bool, InputCapture *);
    bool _bHasFocus;
    InputMap *_pInputMap;
};

}  // namespace fswth
