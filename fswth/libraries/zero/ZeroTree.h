#pragma once
#include <type_traits>

#include "fswth/fwd.h"

namespace fswth {

class RedBlackNode {
public:
    enum REDBLACK_COLOR : int {
        RED, BLACK,
    };

    RedBlackNode(const RedBlackNode &) = default;
    RedBlackNode(RedBlackNode *);
    ZeroUnknown *CreateClone(bool);
    void AddRef();
    int Release();
    void Kill();
    void Unkill();
    bool IsAlive() const;
    void RemoveAllLow();
    void RotateLeft(RedBlackNode **head);
    void RotateRight(RedBlackNode **head);
    void RemoveFixup(RedBlackNode *x, RedBlackNode **head);
    void InitData(RedBlackNode *parentnode);
    void RemoveAll();
    RedBlackNode *Prev() const;
    RedBlackNode *Next() const;
    RedBlackNode *Minimum() const;
    RedBlackNode *Maximum() const;
    void Remove(RedBlackNode **head);
    void InsertFixup(RedBlackNode **head);
    virtual ~RedBlackNode();
    RedBlackNode &operator=(const RedBlackNode &) = default;

    unsigned int color : 1;
    unsigned int inTree : 1;
    unsigned int alive : 1;
    int ref : 5;
    RedBlackNode *left;
    RedBlackNode *right;
    RedBlackNode *parent;
};

template <typename K>
int ZeroCompare(const K &a, const K &b) {
    return a < b ? -1 : b < a ? 1 : 0;
}

// Red-black tree, one entry per key; Insert refuses a key that is already there.
template <typename T, typename K>
class ZeroTree {
public:
    struct Node : public RedBlackNode {
        Node(const K &k, Node *parentNode) : RedBlackNode(parentNode), key(k), info() {}
        Node(const T &item, const K &k, Node *parentNode) : RedBlackNode(parentNode), key(k), info(item) {}
        Node *GetLeft() { return static_cast<Node *>(left); }
        Node *GetRight() { return static_cast<Node *>(right); }
        Node *GetParent() { return static_cast<Node *>(parent); }
        Node *Next() const { return static_cast<Node *>(RedBlackNode::Next()); }
        Node *Prev() const { return static_cast<Node *>(RedBlackNode::Prev()); }

        K key;
        T info;
    };

    ZeroTree(bool = false) : count(0), head(nullptr) {}
    ZeroTree(const ZeroTree &o) : ZeroTree() { *this = o; }
    ZeroTree &operator=(const ZeroTree &o) {
        if (this != &o) {
            RemoveAll();
            for (Node *n = o.Minimum(); n; n = n->Next()) {
                T item = n->info;
                Insert(item, n->key);
            }
        }
        return *this;
    }
    virtual ~ZeroTree() { RemoveAll(); }
    virtual void DoNothing() {}

    unsigned int GetCount() const { return count; }
    Node *GetRoot() const { return head; }
    Node *Minimum() const { return head ? static_cast<Node *>(head->RedBlackNode::Minimum()) : nullptr; }
    Node *Maximum() const { return head ? static_cast<Node *>(head->RedBlackNode::Maximum()) : nullptr; }
    Node *Find(const K &key) const {
        Node *n = head;
        while (n) {
            int c = cmp(key, n->key);
            if (c == 0)
                return n;
            n = c < 0 ? n->GetLeft() : n->GetRight();
        }
        return nullptr;
    }
    Node *FindGreater(const K &key) const { return Above(key, false); }
    Node *FindGreaterEqual(const K &key) const { return Above(key, true); }
    Node *FindLessEqual(const K &key) const {
        Node *best = nullptr;
        for (Node *n = head; n;) {
            int c = cmp(key, n->key);
            if (c == 0)
                return n;
            if (c > 0)
                best = n;
            n = c < 0 ? n->GetLeft() : n->GetRight();
        }
        return best;
    }

    Node *Insert(const T &item, const K &key) {
        bool found;
        Node *n = Place(key, found, &item);
        return found ? nullptr : n;
    }
    // 'found' tells whether the key was there already
    Node *FindInsert(const T &item, const K &key, bool &found) { return Place(key, found, &item); }
    Node *FindInsertEmpty(const K &key, bool &found) { return Place(key, found, nullptr); }
    Node *Replace(const T &item, const K &key) {
        bool found;
        Node *n = Place(key, found, &item);
        n->info = item;
        return n;
    }
    void Remove(const K &key) {
        if (Node *n = Find(key))
            Remove(n);
    }
    void Remove(Node *node) {
        count--;
        RedBlackNode *root = head;
        node->RedBlackNode::Remove(&root);
        head = static_cast<Node *>(root);
    }
    void RemoveAll() {
        if (head)
            head->RedBlackNode::RemoveAll();
        head = nullptr;
        count = 0;
    }
    int cmp(const K &a, const K &b) const { return ZeroCompare(a, b); }

    unsigned int count;
    Node *head;

private:
    Node *Above(const K &key, bool orEqual) const {
        Node *best = nullptr;
        for (Node *n = head; n;) {
            int c = cmp(key, n->key);
            if (c == 0 && orEqual)
                return n;
            if (c < 0)
                best = n;
            n = c < 0 ? n->GetLeft() : n->GetRight();
        }
        return best;
    }
    Node *Place(const K &key, bool &found, const T *item) {
        Node *parent = nullptr;
        int c = 0;
        for (Node *n = head; n;) {
            parent = n;
            c = cmp(key, n->key);
            if (c == 0) {
                found = true;
                return n;
            }
            n = c < 0 ? n->GetLeft() : n->GetRight();
        }
        found = false;
        Node *n = nullptr;
        if (item)
            n = new Node(*item, key, parent);
        else if constexpr (std::is_default_constructible_v<T>)
            n = new Node(key, parent);
        RedBlackNode *root = head;
        if (!parent)
            root = n;
        else if (c < 0)
            parent->left = n;
        else
            parent->right = n;
        n->InsertFixup(&root);
        head = static_cast<Node *>(root);
        count++;
        return n;
    }
};

}  // namespace fswth
