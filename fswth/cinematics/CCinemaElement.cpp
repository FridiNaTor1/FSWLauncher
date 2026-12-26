#include "fswth/cinematics/CCinemaElement.h"

#include <cstdlib>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/managers/CScoreManager.h"

namespace fswth {

int g_NodeCounter;
int g_StringCounter;

CCinemaElement::CCinemaElement(CCinemaElementSetup *pSetup) : _pSetup(pSetup), _pParent(nullptr), _bSkipOnFail(false) {
    g_NodeCounter++;
}

CCinemaElement::~CCinemaElement() {
    g_NodeCounter--;
    _ChildrenList.DeleteAll();
    delete _pSetup;
}

CCinemaCRCParam CCinemaElement::ParseParam(ZeroStrT<64> &sParam) {
    const float number = static_cast<float>(std::atof(sParam));
    ZeroStrT<64> child;
    if (sParam.GetAfterToken(child, '>')) {
        // "parent->child": the '-' goes too. So "<N/A>" becomes "<N/", which nothing looks for.
        const int end = static_cast<int>(sParam.GetLength()) - static_cast<int>(child.GetLength()) - 2;
        if (end >= 0)
            sParam._buf[end] = 0;
    }
    const bool wildcard = sParam.GetAfterToken(sParam, '*') || child.GetAfterToken(child, '*');
    return CCinemaCRCParam(CRC(sParam.GetString()), CRC(child.GetString()), wildcard, number);
}

void CCinemaElement::ParseParentName(ZeroStrT<64> sParentNames, ZeroList<CCinemaParentCRC> &cParentsList) {
    ZeroStrT<64> parent;
    bool more = true;
    while (sParentNames.GetToken(parent, '|') || more) {
        if (!sParentNames.Contains("|"))
            more = false;
        parent.Trim(' ');
        const bool skipOnFail = parent.BeginsWith("&");
        parent.Trim('&');
        cParentsList.Append(CCinemaParentCRC(CRC(parent.GetString()), skipOnFail));
        sParentNames.GetAfterToken(sParentNames, '|');
    }
}

bool CCinemaElement::ConnectMultipleParentsFromTree(ZeroTree<CCinemaElement *,CRC> &CinTree) {
    ZeroList<CCinemaElementParent> parents;
    for (auto *node = _pSetup->_cParentNames.GetFirst(); node; node = node->next) {
        auto *parent = CinTree.Find(node->info._cElement);
        if (!parent)
            return false;
        parents.Append(CCinemaElementParent(parent->info, node->info._bSkipOnFail));
    }
    SetParent(parents.GetFirst()->info._pElement, parents.GetFirst()->info._bSkipOnFail);
    _pParent->_ChildrenList.Append(this);
    for (auto *node = parents.GetFirst()->next; node; node = node->next) {
        _ExtraParentList.Append(node->info);
        node->info._pElement->_ExtraChildrenList.Append(this);
    }
    return true;
}

bool CCinemaElement::AlreadyHasNext() {
    for (auto *node = _ChildrenList.GetFirst(); node; node = node->next)
        if (node->info->_pSetup->_ParentType == NEXT_NODE)
            return true;
    return false;
}

bool CCinemaElement::ConnectFromTree(ZeroTree<CCinemaElement *,CRC> &CinTree) {
    if (!_pSetup->_cParentNames.GetCount())
        return true;
    if (_pSetup->_ParentType == MULTI_PARENT)
        return ConnectMultipleParentsFromTree(CinTree);
    const CCinemaParentCRC &name = _pSetup->_cParentNames.GetFirst()->info;
    auto *parent = CinTree.Find(name._cElement);
    if (!parent)
        return false;
    if (_pSetup->_ParentType != NEW_BRANCH_START && _pSetup->_fDelay == 0.0f && !parent->info->AlreadyHasNext())
        _pSetup->_ParentType = NEXT_NODE;
    parent->info->_ChildrenList.Append(this);
    SetParent(parent->info, name._bSkipOnFail);
    return true;
}

void CCinemaElement::SetParent(CCinemaElement *pParent, bool skipOnFail) {
    _pParent = pParent;
    _bSkipOnFail = skipOnFail;
}

CCinemaElement *CCinemaElement::FindElement(CRC cName) {
    if (_pSetup->_cName == cName)
        return this;
    for (auto *node = _ChildrenList.GetFirst(); node; node = node->next)
        if (CCinemaElement *found = node->info->FindElement(cName))
            return found;
    return nullptr;
}

CTimeLineData::CTimeLineData() {}

CTimeLineData::~CTimeLineData() {
    _TimeLine.DeleteAll();
}

CCinemaElement *CTimeLineData::FindElement(CRC cName) {
    for (auto *node = _TimeLine.GetFirst(); node; node = node->next)
        if (CCinemaElement *found = node->info->FindElement(cName))
            return found;
    return nullptr;
}

void CCinemaElement::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    for (auto *node = _ChildrenList.GetFirst(); node; node = node->next)
        node->info->LoadSave(pStream, pass);
}

void CTimeLineData::LoadSaveElements(CBitStream *pStream, TLoadSavePass pass) {
    if (pass != LSP_SAVE && pass != LSP_LOAD)
        return;
    for (auto *node = _TimeLine.GetFirst(); node; node = node->next)
        node->info->LoadSave(pStream, pass);
}

TParentType CCinemaElement::GetParentType() {
    return _pSetup->_ParentType;  // inlined
}

float CCinemaElement::GetDelay() {
    return _pSetup->_fDelay;  // inlined
}

CCinemaElement *CCinemaElement::GetParent() {
    return _pParent;  // inlined
}

ZeroList<CCinemaElement *> &CCinemaElement::GetChildren() {
    return _ChildrenList;  // inlined
}

ZeroList<CCinemaElementParent> &CCinemaElement::GetExtraParents() {
    return _ExtraParentList;  // inlined
}

ZeroList<CCinemaElement *> &CCinemaElement::GetExtraChildren() {
    return _ExtraChildrenList;  // inlined
}

int CCinemaElement::GetCondition() {
    return _pSetup->_Condition;  // inlined
}

ZeroList<CCinemaParentCRC> &CCinemaElement::GetParentNames() {
    return _pSetup->_cParentNames;  // inlined
}

CRC CCinemaElement::GetName() {
    return _pSetup->_cName;  // inlined
}

ZeroList<CCinemaElement *> &CTimeLineData::GetTimeLine() {
    return _TimeLine;  // inlined
}

CCinemaCRCParam::CCinemaCRCParam(const CCinemaCRCParam &__that) = default;

CCinemaCRCParam::CCinemaCRCParam()
    : _fNum(0.0f), _bIsWildcard(false), _bDialogOnly(false), _bSelfPreservationWasLockedOut(false) {}

CCinemaCRCParam::CCinemaCRCParam(CRC cParam, CRC cChildObject, bool bIsWildcard, float fNum)
    : _cParam(cParam), _cChildObject(cChildObject), _fNum(fNum), _bIsWildcard(bIsWildcard), _bDialogOnly(false),
      _bSelfPreservationWasLockedOut(false) {}

bool CCinemaCRCParam::operator==(const CCinemaCRCParam &o) const {
    return _cParam == o._cParam;  // inlined
}

CCinemaElementParent::CCinemaElementParent(CCinemaElement *pElement, bool bSkipOnFail)
    : _pElement(pElement), _bSkipOnFail(bSkipOnFail) {}

CCinemaParentCRC::CCinemaParentCRC(CRC cElement, bool bSkipOnFail) : _cElement(cElement), _bSkipOnFail(bSkipOnFail) {}

CCinemaElementSetup::CCinemaElementSetup(TParentType myParentType, ZeroList<CCinemaParentCRC> &cParentNames, CRC cName,
        TCinDataType myDataType, float fDelay, CCinemaCRCParam Actor, CCinemaCRCParam Action,
        CCinemaCRCParam ExtraParam1, CCinemaCRCParam ExtraParam2, float fProximity, int Condition, char *sCue)
    : _ParentType(myParentType), _cParentNames(cParentNames), _cName(cName), _DataType(myDataType), _fDelay(fDelay),
      _fProximity(fProximity), _Actor(Actor), _Action(Action), _ExtraParam1(ExtraParam1),
      _ExtraParam2(ExtraParam2), _Condition(Condition), _sCue(sCue) {}

CCinemaElementSetup::~CCinemaElementSetup() {
    delete[] _sCue;
}

}  // namespace fswth
