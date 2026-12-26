#include "fswth/libraries/zero/ZeroNode.h"

#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"

#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/runtime/unported.h"

namespace fswth {

bool ZeroBaseNode::s_bCloneRecursive = true;
const ZeroRttiInfo ZeroBaseNode::rtti("ZeroBaseNode");
CBFind g_CBFind;
CBCollect g_CBCollect;

ZeroBaseNode::ZeroBaseNode(const ZeroBaseNode &clone)
    : ZeroUnknown(clone.id), parent(nullptr), child(nullptr), sibling(nullptr) {
    if (!s_bCloneRecursive)
        return;
    for (ZeroBaseNode *node = clone.child; node; node = node->sibling) {
        auto *copy = static_cast<ZeroBaseNode *>(node->CreateClone());
        copy->ZeroBaseNode::Attach(this);  // (this one isn't there yet as what it will be)
        copy->Release();
    }
}

void ZeroBaseNode::PostProcess(ZeroBaseNode *pOriginal) {
    ZeroBaseNode *original = pOriginal ? pOriginal->child : nullptr;
    for (ZeroBaseNode *node = child; node; node = node->sibling) {
        node->PostProcess(original);
        original = original ? original->sibling : nullptr;
    }
}

// The first of a row of nodes that nobody else holds takes the rest of its row with it.
static void ReleaseRow(ZeroBaseNode *node) {
    while (node) {
        if (--node->ref == 0) {
            delete node;
            return;
        }
        ZeroBaseNode *next = node->sibling;
        node->parent = nullptr;
        node->sibling = nullptr;
        node = next;
    }
}

ZeroBaseNode::~ZeroBaseNode() {
    ReleaseRow(child);
    ReleaseRow(sibling);
}

void ZeroBaseNode::Attach(ZeroBaseNode *parentArg) {
    if (!parentArg)
        return;
    parent = parentArg;
    ZeroBaseNode **end = &parentArg->child;
    while (*end)
        end = &(*end)->sibling;
    *end = this;
    AddRef();
}

void ZeroBaseNode::Detach() {
    if (!parent)
        return;
    ZeroBaseNode **node = &parent->child;
    while (*node != this)
        node = &(*node)->sibling;
    *node = sibling;
    parent = nullptr;
    sibling = nullptr;
    Release();
}

ZeroBaseNode *ZeroBaseNode::GetRoot() const {
    auto *node = const_cast<ZeroBaseNode *>(this);
    while (node->parent)
        node = node->parent;
    return node;
}

ZeroBaseNode *ZeroBaseNode::GetFirst() const {
    auto *node = const_cast<ZeroBaseNode *>(this);
    while (node->child)
        node = node->child;
    return node;
}

ZeroBaseNode *ZeroBaseNode::GetNext() const {
    if (sibling)
        return sibling->GetFirst();
    const ZeroBaseNode *node = this;
    ZeroBaseNode *up = parent;
    while (up && node == up->sibling) {
        node = up;
        up = up->parent;
    }
    return up;
}

ZeroBaseNode *ZeroBaseNode::GetLast() const {
    auto *node = const_cast<ZeroBaseNode *>(this);
    while (node->sibling)
        node = node->sibling;
    return node;
}

ZeroBaseNode *ZeroBaseNode::GetPrev() const {
    if (child)
        return child->GetNext();
    const ZeroBaseNode *node = this;
    for (ZeroBaseNode *up = parent; up; up = up->parent) {
        if (node != up->child)
            return up;
        node = up;
    }
    return nullptr;
}

ZeroBaseNode *ZeroBaseNode::Find(CRC nameCRC) const {
    if (nameCRC == CRC())
        return nullptr;
    for (ZeroBaseNode *node = GetFirst(); node; node = node->GetNext())
        if (node->id == nameCRC)
            return node;
    return nullptr;
}

ZeroBaseNode *ZeroBaseNode::FindChild(CRC nameCRC) const {
    if (nameCRC == CRC())
        return nullptr;
    ZeroBaseNode *node = child;
    while (node && node->id != nameCRC)
        node = node->sibling;
    return node;
}

void ZeroBaseNode::ReplaceNode(ZeroBaseNode *newNode) {
    while (child) {
        ZeroBaseNode *node = child;
        node->AddRef();
        node->Detach();
        node->Attach(newNode);
        node->Release();
    }
    if (!parent)
        return;
    if (sibling) {
        newNode->sibling = sibling;
        sibling = nullptr;
    }
    newNode->Attach(parent);
    Detach();
}

void ZeroBaseNode::EnumerateByTypeID(CRC typeId, const ZeroBaseNode **bufferOut, int &count) const {
    bufferOut[count++] = IsTypeID(typeId) ? this : nullptr;
    for (const ZeroBaseNode *node = child; node; node = node->sibling)
        node->EnumerateByTypeID(typeId, bufferOut, count);
}

ZeroBaseNode *ZeroBaseNode::GetChild() const {
    return child;  // inlined
}

ZeroBaseNode *ZeroBaseNode::GetSibling() const {
    return sibling;  // inlined
}

ZeroBaseNode *ZeroBaseNode::GetParent() const {
    return parent;  // inlined
}

bool ZeroBaseNode::IsRoot() const {
    return !parent;  // inlined
}

int ZeroBaseNode::EnumerateByTypeID(CRC typeId, const ZeroBaseNode **bufferOut) const {
    int count = 0;  // inlined
    EnumerateByTypeID(typeId, bufferOut, count);
    return count;
}

bool ZeroBaseNode::SanityCheck() {
    UNPORTED_RETURN("ZeroBaseNode::SanityCheck", bool);  // inlined
}

ZeroBaseNode::ZeroBaseNode(CLoadData *) {
    UNPORTED("ZeroBaseNode::ZeroBaseNode");  // inlined
}

ZeroBaseNode::ZeroBaseNode(CRC name) : ZeroUnknown(name), parent(nullptr), child(nullptr), sibling(nullptr) {}  // inlined

ZeroBaseNode::ZeroBaseNode(const char *name) : ZeroBaseNode(CRC(name)) {}  // inlined

ZeroBaseNode::ZeroBaseNode() : parent(nullptr), child(nullptr), sibling(nullptr) {}  // inlined

void ZeroBaseNode::Clear() {
    UNPORTED("ZeroBaseNode::Clear");  // inlined
}

CRC ZeroBaseNode::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

CBCollect &CBCollect::All(ZeroBaseNode **pArray, int nMaxCount) {
    return ByID(pArray, nMaxCount, CRC());  // inlined
}

CBCollect &CBCollect::ByID(ZeroBaseNode **pArray, int nMaxCount, CRC TypeID) {
    _pArray = pArray;  // inlined
    _nMaxCount = nMaxCount;
    _TypeID = TypeID;
    _nCount = 0;
    return *this;
}

bool CBCollect::operator()(ZeroBaseNode &node) {
    if (_TypeID == CRC() || node.IsTypeID(_TypeID))  // inlined
        _pArray[_nCount++] = &node;
    return true;
}

CBFind &CBFind::First(CRC NameCRC) {
    _NameCRC = NameCRC;  // inlined
    _pResult = nullptr;
    return *this;
}

bool CBFind::operator()(ZeroBaseNode &node) {
    if (node.id != _NameCRC)  // inlined
        return true;
    _pResult = &node;
    return false;
}

MyCollect &MyCollect::ByNotID(ZeroBaseNode **pArray, int nMaxCount, CRC TypeID) {
    _pArray = pArray;  // inlined
    _nMaxCount = nMaxCount;
    _TypeID = TypeID;
    _nCount = 0;
    return *this;
}

bool MyCollect::operator()(ZeroBaseNode &node) {
    const ZeroMesh *pMesh = static_cast<ZeroObject &>(node)._pMesh;  // inlined
    if (!pMesh || !pMesh->IsTypeID(_TypeID))
        _pArray[_nCount++] = &node;
    return true;
}

bool ZeroBaseNode::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroUnknown::rtti.IsTypeID(idcrc);
}

CRC ZeroBaseNode::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
