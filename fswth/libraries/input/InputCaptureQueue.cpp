#include "fswth/libraries/input/InputCaptureQueue.h"

#include "fswth/libraries/input/InputCapture.h"

namespace fswth {

bool InputCaptureQueue::SetFocus(InputCapture *pCapture) {
    InputCapture *focus = GetFocus();
    if (!pCapture || pCapture == focus)
        return false;
    if (focus)
        focus->SetFocus(false);
    pCapture->_ListNode.Unlink();
    pCapture->_ListNode.LinkAfter(&_CaptureList);
    pCapture->SetFocus(true);
    return true;
}

bool InputCaptureQueue::ReleaseFocus(InputCapture *pCapture) {
    if (!pCapture)
        return false;
    InputCapture *focus = GetFocus();
    pCapture->SetFocus(false);
    pCapture->_ListNode.Unlink();
    if (pCapture == focus)
        if (InputCapture *next = GetFocus())
            next->SetFocus(true);
    return pCapture == focus;
}

void InputCaptureQueue::ReleaseAll() {
    while (InputCapture *focus = GetFocus())
        ReleaseFocus(focus);
}

void InputCaptureQueue::ResetFocus() {
    if (InputCapture *focus = GetFocus()) {
        focus->SetFocus(false);
        focus->SetFocus(true);
    }
}

InputCaptureQueue::InputCaptureQueue() = default;

InputCaptureListNode::InputCaptureListNode() : _pCapture(nullptr), _pPrev(this), _pNext(this) {}

void InputCaptureListNode::LinkAfter(InputCaptureListNode *node) {
    _pPrev = node;
    _pNext = node->_pNext;
    node->_pNext->_pPrev = this;
    node->_pNext = this;
}

void InputCaptureListNode::SetCapture(InputCapture *value) {
    _pCapture = value;  // inlined
}

InputCapture *InputCaptureListNode::GetCapture() const {
    return _pCapture;  // inlined
}

InputCaptureListNode *InputCaptureListNode::GetPrev() const {
    return _pPrev;  // inlined
}

InputCaptureListNode *InputCaptureListNode::GetNext() const {
    return _pNext;  // inlined
}

void InputCaptureListNode::LinkBefore(InputCaptureListNode *node) {
    _pNext = node;
    _pPrev = node->_pPrev;
    node->_pPrev->_pNext = this;
    node->_pPrev = this;
}

void InputCaptureListNode::Unlink() {
    _pPrev->_pNext = _pNext;
    _pNext->_pPrev = _pPrev;
    _pNext = this;
    _pPrev = this;
}

bool InputCaptureListNode::IsLinked() const {
    return _pNext != this;
}

bool InputCaptureListNode::IsUnlinked() const {
    return _pNext == this;
}

}  // namespace fswth
