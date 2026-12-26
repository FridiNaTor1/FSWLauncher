#pragma once
#include "fswth/fwd.h"

namespace fswth {

class InputCaptureListNode {
public:
    InputCaptureListNode(const InputCaptureListNode &) = default;
    InputCaptureListNode();
    ~InputCaptureListNode() = default;
    void SetCapture(InputCapture *);
    InputCapture *GetCapture() const;
    InputCaptureListNode *GetPrev() const;
    InputCaptureListNode *GetNext() const;
    void LinkAfter(InputCaptureListNode *);
    void LinkBefore(InputCaptureListNode *);
    void Unlink();
    bool IsLinked() const;
    bool IsUnlinked() const;
    InputCaptureListNode &operator=(const InputCaptureListNode &) = default;

    InputCapture *_pCapture;
    InputCaptureListNode *_pPrev;
    InputCaptureListNode *_pNext;
};

class InputCaptureQueue {
public:
    InputCaptureQueue(const InputCaptureQueue &) = default;
    InputCaptureQueue();
    ~InputCaptureQueue() = default;
    bool SetFocus(InputCapture *pCapture);
    bool ReleaseFocus(InputCapture *pCapture);
    void ReleaseAll();
    void ResetFocus();
    // The capture that gets the input: the one that asked last
    InputCapture *GetFocus() const {
        return _CaptureList.IsLinked() ? _CaptureList._pNext->_pCapture : nullptr;
    }
    InputCaptureQueue &operator=(const InputCaptureQueue &) = default;

    InputCaptureListNode _CaptureList;
};

}  // namespace fswth
