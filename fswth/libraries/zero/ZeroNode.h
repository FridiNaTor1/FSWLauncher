#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

struct MyCollect {
    MyCollect &ByNotID(ZeroBaseNode **, int, CRC);
    bool operator()(ZeroBaseNode &);

    ZeroBaseNode **_pArray;
    int _nMaxCount;
    CRC _TypeID;
    int _nCount;
};

struct CBFind {
    CBFind &First(CRC);
    bool operator()(ZeroBaseNode &);

    CRC _NameCRC;
    ZeroBaseNode *_pResult;
};

struct CBCollect {
    CBCollect &All(ZeroBaseNode **, int);
    CBCollect &ByID(ZeroBaseNode **, int, CRC);
    bool operator()(ZeroBaseNode &);

    ZeroBaseNode **_pArray;
    int _nMaxCount;
    CRC _TypeID;
    int _nCount;
};

class ZeroBaseNode : public ZeroUnknown {
public:
    ZeroBaseNode *GetChild() const;
    ZeroBaseNode *GetSibling() const;
    ZeroBaseNode *GetParent() const;
    bool IsRoot() const;
    virtual void Attach(ZeroBaseNode *parentArg);
    virtual void Detach();
    ZeroBaseNode *GetRoot() const;
    ZeroBaseNode *GetFirst() const;
    ZeroBaseNode *GetLast() const;
    ZeroBaseNode *GetNext() const;
    ZeroBaseNode *GetPrev() const;
    void ReplaceNode(ZeroBaseNode *newNode);
    ZeroBaseNode *Find(CRC) const;
    ZeroBaseNode *FindChild(CRC) const;
    void EnumerateByTypeID(CRC, const ZeroBaseNode **, int &) const;
    int EnumerateByTypeID(CRC, const ZeroBaseNode **) const;
    bool SanityCheck();
    // Until the callback returns false
    template <typename T>
    bool EnumDepthFirst(T &callback) {
        if (!callback(*this))
            return false;
        for (ZeroBaseNode *node = child; node; node = node->sibling)
            if (!node->EnumDepthFirst(callback))
                return false;
        return true;
    }
    ZeroBaseNode(CLoadData *);
    ZeroBaseNode(const ZeroBaseNode &clone);
    ZeroBaseNode(CRC);
    ZeroBaseNode(const char *);
    ZeroBaseNode();
    virtual ~ZeroBaseNode();
    virtual void PostProcess(ZeroBaseNode *pOriginal);
    void Clear();
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroBaseNode &operator=(const ZeroBaseNode &) = default;

    ZeroBaseNode *parent;
    ZeroBaseNode *child;
    ZeroBaseNode *sibling;
    static bool s_bCloneRecursive;
    static const ZeroRttiInfo rtti;
};

extern CBFind g_CBFind;
extern CBCollect g_CBCollect;

template <typename T>
class ZeroNode : public ZeroBaseNode {
public:
    using ZeroBaseNode::ZeroBaseNode;
    ZeroNode() {}
    T *GetChild() const { return static_cast<T *>(ZeroBaseNode::GetChild()); }
    T *GetSibling() const { return static_cast<T *>(ZeroBaseNode::GetSibling()); }
    T *GetParent() const { return static_cast<T *>(ZeroBaseNode::GetParent()); }
    T *GetRoot() const { return static_cast<T *>(ZeroBaseNode::GetRoot()); }
    T *GetFirst() const { return static_cast<T *>(ZeroBaseNode::GetFirst()); }
    T *GetLast() const { return static_cast<T *>(ZeroBaseNode::GetLast()); }
    T *GetNext() const { return static_cast<T *>(ZeroBaseNode::GetNext()); }
    T *GetPrev() const { return static_cast<T *>(ZeroBaseNode::GetPrev()); }
    T *Find(const char *pName) const { return Find(CRC(pName)); }
    T *Find(CRC name) const { return static_cast<T *>(ZeroBaseNode::Find(name)); }
    T *FindChild(const char *pName) const { return FindChild(CRC(pName)); }
    T *FindChild(CRC name) const { return static_cast<T *>(ZeroBaseNode::FindChild(name)); }
    void ReplaceNode(T *newNode) { ZeroBaseNode::ReplaceNode(newNode); }
};

}  // namespace fswth
