#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

RedBlackNode::RedBlackNode(RedBlackNode *parentnode) : alive(1), ref(1) {
    InitData(parentnode);
}

RedBlackNode::~RedBlackNode() = default;

void RedBlackNode::InitData(RedBlackNode *parentnode) {
    color = RED;
    inTree = 1;
    left = nullptr;
    right = nullptr;
    parent = parentnode;
}

RedBlackNode *RedBlackNode::Minimum() const {
    const RedBlackNode *n = this;
    while (n->left)
        n = n->left;
    return const_cast<RedBlackNode *>(n);
}

RedBlackNode *RedBlackNode::Maximum() const {
    const RedBlackNode *n = this;
    while (n->right)
        n = n->right;
    return const_cast<RedBlackNode *>(n);
}

RedBlackNode *RedBlackNode::Prev() const {
    if (left)
        return left->Maximum();
    const RedBlackNode *n = this;
    RedBlackNode *p = parent;
    while (p && n == p->left) {
        n = p;
        p = p->parent;
    }
    return p;
}

RedBlackNode *RedBlackNode::Next() const {
    if (right)
        return right->Minimum();
    const RedBlackNode *n = this;
    RedBlackNode *p = parent;
    while (p && n == p->right) {
        n = p;
        p = p->parent;
    }
    return p;
}

void RedBlackNode::RotateLeft(RedBlackNode **head) {
    RedBlackNode *up = right;
    right = up->left;
    if (up->left)
        up->left->parent = this;
    up->parent = parent;
    if (!parent)
        *head = up;
    else if (this == parent->left)
        parent->left = up;
    else
        parent->right = up;
    up->left = this;
    parent = up;
}

void RedBlackNode::RotateRight(RedBlackNode **head) {
    RedBlackNode *up = left;
    left = up->right;
    if (up->right)
        up->right->parent = this;
    up->parent = parent;
    if (!parent)
        *head = up;
    else if (this == parent->right)
        parent->right = up;
    else
        parent->left = up;
    up->right = this;
    parent = up;
}

void RedBlackNode::InsertFixup(RedBlackNode **head) {
    RedBlackNode *n = this;
    while (n != *head && n->parent->color == RED) {
        RedBlackNode *up = n->parent;
        bool leftSide = up == up->parent->left;
        RedBlackNode *uncle = leftSide ? up->parent->right : up->parent->left;
        if (uncle && uncle->color == RED) {
            up->color = BLACK;
            uncle->color = BLACK;
            up->parent->color = RED;
            n = up->parent;
        } else if (leftSide) {
            if (n == up->right) {
                n = up;
                n->RotateLeft(head);
            }
            n->parent->color = BLACK;
            if (n->parent->parent) {
                n->parent->parent->color = RED;
                n->parent->parent->RotateRight(head);
            }
        } else {
            if (n == up->left) {
                n = up;
                n->RotateRight(head);
            }
            n->parent->color = BLACK;
            if (n->parent->parent) {
                n->parent->parent->color = RED;
                n->parent->parent->RotateLeft(head);
            }
        }
    }
    (*head)->color = BLACK;
}

// 'this' is the parent of x, which may be null.
void RedBlackNode::RemoveFixup(RedBlackNode *x, RedBlackNode **head) {
    RedBlackNode *n = this;
    while (x != *head && (!x || x->color == BLACK)) {
        bool leftSide = x == n->left;
        RedBlackNode *w = leftSide ? n->right : n->left;
        if (!w)
            return;
        if (w->color == RED) {
            w->color = BLACK;
            n->color = RED;
            if (leftSide)
                n->RotateLeft(head);
            else
                n->RotateRight(head);
            w = leftSide ? n->right : n->left;
            if (!w)
                return;
        }
        RedBlackNode *nearChild = leftSide ? w->left : w->right;
        RedBlackNode *farChild = leftSide ? w->right : w->left;
        if ((!nearChild || nearChild->color == BLACK) && (!farChild || farChild->color == BLACK)) {
            w->color = RED;
            x = n;
            n = n->parent;
            continue;
        }
        if (!farChild || farChild->color == BLACK) {
            nearChild->color = BLACK;
            w->color = RED;
            if (leftSide)
                w->RotateRight(head);
            else
                w->RotateLeft(head);
            w = leftSide ? n->right : n->left;
            if (!w)
                return;
            farChild = leftSide ? w->right : w->left;
        }
        w->color = n->color;
        if (farChild)
            farChild->color = BLACK;
        n->color = BLACK;
        if (leftSide)
            n->RotateLeft(head);
        else
            n->RotateRight(head);
        x = *head;
    }
    if (x)
        x->color = BLACK;
}

void RedBlackNode::Remove(RedBlackNode **head) {
    inTree = 0;
    alive = 0;
    RedBlackNode *x, *xParent;
    bool black;
    if (left && right) {
        RedBlackNode *next = right->Minimum();
        x = next->right;
        next->left = left;
        left->parent = next;
        xParent = next;
        if (next != right) {
            if (x)
                x->parent = next->parent;
            next->parent->left = x;
            next->right = right;
            right->parent = next;
            xParent = next->parent;
        }
        if (this == *head)
            *head = next;
        else if (this == parent->left)
            parent->left = next;
        else
            parent->right = next;
        next->parent = parent;
        black = next->color == BLACK;
        next->color = color;
    } else {
        x = left ? left : right;
        xParent = parent;
        if (x)
            x->parent = parent;
        if (!parent)
            *head = x;
        else if (this == parent->left)
            parent->left = x;
        else
            parent->right = x;
        black = color == BLACK;
    }
    if (black && xParent)
        xParent->RemoveFixup(x, head);
    else if (black && x)
        x->color = BLACK;
    Release();
}

void RedBlackNode::RemoveAllLow() {
    if (left)
        left->RemoveAllLow();
    if (right)
        right->RemoveAllLow();
    Release();
}

void RedBlackNode::RemoveAll() {
    RedBlackNode *n = this;
    while (n->parent)
        n = n->parent;
    n->RemoveAllLow();
}

ZeroUnknown *RedBlackNode::CreateClone(bool) {
    return nullptr;
}

void RedBlackNode::AddRef() {
    ref++;
}

int RedBlackNode::Release() {
    int count = --ref;
    if (count <= 0) {
        delete this;
        return 0;
    }
    return count;
}

void RedBlackNode::Kill() {
    alive = 0;
}

void RedBlackNode::Unkill() {
    alive = 1;
}

bool RedBlackNode::IsAlive() const {
    return alive != 0;
}

}  // namespace fswth
