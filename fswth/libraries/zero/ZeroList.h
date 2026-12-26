#pragma once
#include "fswth/fwd.h"

namespace fswth {

// Doubly linked list with its nodes on the heap. The original can also take the nodes from a fixed array
// (ZeroList(int), ZeroList(ZeroMemoryArray *)): the count is only a size hint here.
template <typename T>
class ZeroList {
public:
    class Node {
    public:
        Node(Node *nextNode, Node *prevNode) : info(), next(nextNode), prev(prevNode) { Link(); }
        Node(const T &item, Node *nextNode, Node *prevNode) : info(item), next(nextNode), prev(prevNode) { Link(); }
        Node *GetNext() const { return next; }
        Node *GetPrev() const { return prev; }
        void Unlink() {
            if (prev)
                prev->next = next;
            if (next)
                next->prev = prev;
            prev = next = nullptr;
        }

        T info;
        Node *next;
        Node *prev;

    private:
        void Link() {
            if (prev)
                prev->next = this;
            if (next)
                next->prev = this;
        }
    };

    class Iterator {
    public:
        Iterator() : ptr(nullptr), list(nullptr) {}
        Iterator(const ZeroList &l) : ptr(l.first), list(&l) {}
        Iterator(const ZeroList &l, Node *node) : ptr(node), list(&l) {}
        bool Begin() {
            ptr = list ? list->first : nullptr;
            return ptr != nullptr;
        }
        void End() { ptr = list ? list->last : nullptr; }
        void Set(Node *node) { ptr = node; }
        void SetList(const ZeroList &l) { list = &l; }
        explicit operator bool() const { return ptr != nullptr; }
        bool operator==(const Iterator &o) const { return ptr == o.ptr; }
        bool operator!=(const Iterator &o) const { return ptr != o.ptr; }
        Iterator operator++(int) {
            Iterator old = *this;
            ptr = ptr->next;
            return old;
        }
        Iterator &operator++() {
            ptr = ptr->next;
            return *this;
        }
        Iterator operator--(int) {
            Iterator old = *this;
            ptr = ptr->prev;
            return old;
        }
        Iterator &operator--() {
            ptr = ptr->prev;
            return *this;
        }
        T &operator*() { return ptr->info; }
        Node *GetNode() { return ptr; }
        bool ExistNext() { return ptr && ptr->next; }
        bool ExistPrev() { return ptr && ptr->prev; }
        int GetIndex() {
            int i = 0;
            for (Node *n = list->first; n && n != ptr; n = n->next)
                i++;
            return i;
        }

        Node *ptr;
        const ZeroList *list;
    };

    constexpr ZeroList(int = 0) : count(0), last(nullptr), first(nullptr) {}
    explicit ZeroList(ZeroMemoryArray *) : ZeroList() {}
    ZeroList(const ZeroList &o) : ZeroList() { *this = o; }
    ZeroList &operator=(const ZeroList &o) {
        if (this != &o) {
            RemoveAll();
            for (Node *n = o.first; n; n = n->next)
                Append(n->info);
        }
        return *this;
    }
    ~ZeroList() { RemoveAll(); }

    int GetCount() const { return count; }
    Node *GetFirst() const { return first; }
    Node *GetLast() const { return last; }
    Node *GetNth(int index) const {
        Node *n = first;
        while (n && index-- > 0)
            n = n->next;
        return n;
    }
    int CalcIndex(const T &item) const {
        int i = 0;
        for (Node *n = first; n; n = n->next, i++)
            if (n->info == item)
                return i;
        return -1;
    }
    Iterator GetHead() { return Iterator(*this, first); }
    Iterator GetTail() { return Iterator(*this, last); }

    Node *Append() { return Appended(new Node(nullptr, last)); }
    Node *Append(const T &item) { return Appended(new Node(item, nullptr, last)); }
    Node *Prepend() { return Prepended(new Node(first, nullptr)); }
    Node *Prepend(const T &item) { return Prepended(new Node(item, first, nullptr)); }
    Node *InsertAfter(Node *node) { return Inserted(node, new Node(node->next, node)); }
    Node *InsertAfter(const T &item, Node *node) { return Inserted(node, new Node(item, node->next, node)); }
    Node *InsertAfter(Iterator &it) { return InsertAfter(it.ptr); }
    Node *InsertAfter(const T &item, Iterator &it) { return InsertAfter(item, it.ptr); }
    // Inserts before the first element that is greater than item.
    void InsertSortedFunc(const T &item, bool (*aIsGreaterThanB)(const T &, const T &)) {
        if (!first || aIsGreaterThanB(first->info, item)) {
            Prepend(item);
            return;
        }
        for (Node *n = first->next; n; n = n->next) {
            if (aIsGreaterThanB(n->info, item)) {
                InsertAfter(item, n->prev);
                return;
            }
        }
        Append(item);
    }
    void InsertSorted(const T &item) { InsertSortedFunc(item, CmpItem); }
    void InsertSortedPtr(const T &item) { InsertSortedFunc(item, CmpPtr); }
    static bool CmpItem(const T &a, const T &b) { return a > b; }
    static bool CmpPtr(const T &a, const T &b) { return *a > *b; }

    void RotateToEnd(Node *node) {
        if (node == last)
            return;
        Unlink(node);
        node->prev = last;
        if (last)
            last->next = node;
        count++;
        last = node;
        if (!first)
            first = node;
    }
    void RotateToBegin(Node *node) {
        if (node == first)
            return;
        Unlink(node);
        node->next = first;
        if (first)
            first->prev = node;
        count++;
        first = node;
        if (!last)
            last = node;
    }

    Node *Find(const T &item) const {
        for (Node *n = first; n; n = n->next)
            if (n->info == item)
                return n;
        return nullptr;
    }
    bool Remove(const T &item) {
        Node *n = Find(item);
        if (n)
            Remove(n);
        return n != nullptr;
    }
    Iterator Remove(Iterator &it) {
        Node *following = it.ptr->next;
        Remove(it.ptr);
        return Iterator(*this, following);
    }
    void Remove(Node *node) {
        Unlink(node);
        delete node;
    }
    void RemoveFirst() { Remove(first); }
    void RemoveLast() { Remove(last); }
    void RemoveAll() {
        while (first)
            Remove(first);
    }
    void ReleaseAll() {
        while (first) {
            Node *n = first;
            Unlink(n);
            n->info->Release();
            delete n;
        }
    }
    void DeleteAll() {
        while (first) {
            Node *n = first;
            Unlink(n);
            delete n->info;
            delete n;
        }
    }

    int count;
    Node *last;
    Node *first;

private:
    Node *Appended(Node *n) {
        count++;
        last = n;
        if (!first)
            first = n;
        return n;
    }
    Node *Prepended(Node *n) {
        count++;
        first = n;
        if (!last)
            last = n;
        return n;
    }
    Node *Inserted(Node *after, Node *n) {
        count++;
        if (last == after)
            last = n;
        return n;
    }
    void Unlink(Node *n) {
        count--;
        if (n == first)
            first = n->next;
        if (n == last)
            last = n->prev;
        n->Unlink();
    }
};

template <typename T>
class ZeroOnlineList : public ZeroList<T> {
public:
    using ZeroList<T>::ZeroList;
};

}  // namespace fswth
