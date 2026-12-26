#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

// Open-addressing hash table over memory the caller hands to Init; linear probing, one slot always stays free.
template <typename K>
class ZeroDoNothingHash {
public:
    static unsigned int Hash(const K &key) {
        if constexpr (requires { key.GetCRC(); })
            return key.GetCRC();
        else
            return key;
    }
};

template <typename V, typename H>
class ZeroHashSet {
public:
    class CNode {
    public:
        CNode() : Hash(0xffffffff), Value() {}
        CNode(const V &value, unsigned int hash) : Hash(hash), Value(value) {}

        unsigned int Hash;
        V Value;
    };

    ZeroHashSet() : _pTable(nullptr), _BitMask(0), _Size(0), _NumElements(0) {}
    static unsigned int CalcBitShift(unsigned int size) {
        unsigned int shift = 0;
        while (shift < 31 && (1u << shift) < size)
            shift++;
        return shift;
    }
    static unsigned int QueryMemSize(unsigned int size) { return sizeof(CNode) << CalcBitShift(size); }
    bool Init(void *pMemory, unsigned int size) {
        if (_pTable || !pMemory)
            return false;
        unsigned int slots = 1u << CalcBitShift(size);
        if (slots < 4)
            return false;
        _pTable = static_cast<CNode *>(pMemory);
        _Size = slots;
        _BitMask = slots - 1;
        _NumElements = 0;
        for (unsigned int i = 0; i < slots; i++)
            new (&_pTable[i]) CNode();
        return true;
    }
    void Cleanup() {
        _pTable = nullptr;
        _BitMask = _Size = _NumElements = 0;
    }
    bool IsValid() const { return _pTable != nullptr; }
    V *Insert(const V &value) {
        if (!_pTable || _NumElements >= _Size - 1)
            return nullptr;
        unsigned int hash = H::Hash(value);
        CNode *n = Probe(value, hash);
        if (n->Hash == 0xffffffff)
            _NumElements++;
        *n = CNode(value, hash);
        return &n->Value;
    }
    V *Find(const V &value) {
        if (!_pTable)
            return nullptr;
        CNode *n = Probe(value, H::Hash(value));
        return n->Hash == 0xffffffff ? nullptr : &n->Value;
    }
    bool Remove(const V &value) {
        if (!_pTable)
            return false;
        CNode *n = Probe(value, H::Hash(value));
        if (n->Hash == 0xffffffff)
            return false;
        *n = CNode();
        _NumElements--;
        // the ones behind it may now have a place nearer to theirs
        for (unsigned int i = (n - _pTable + 1) & _BitMask; _pTable[i].Hash != 0xffffffff; i = (i + 1) & _BitMask) {
            unsigned int to = _pTable[i].Hash & _BitMask;
            while (to != i && _pTable[to].Hash != 0xffffffff)
                to = (to + 1) & _BitMask;
            if (to != i) {
                _pTable[to] = _pTable[i];
                _pTable[i] = CNode();
            }
        }
        return true;
    }
    void RemoveAll() {
        for (unsigned int i = 0; i < _Size; i++)
            _pTable[i] = CNode();
        _NumElements = 0;
    }

    CNode *_pTable;
    unsigned int _BitMask;
    unsigned int _Size;
    unsigned int _NumElements;

private:
    CNode *Probe(const V &value, unsigned int hash) {
        unsigned int i = hash & _BitMask;
        while (_pTable[i].Hash != 0xffffffff && !(_pTable[i].Value == value))
            i = (i + 1) & _BitMask;
        return &_pTable[i];
    }
};

template <typename K, typename V, typename H>
class ZeroHashMap {
public:
    struct CEntry {
        CEntry() : Key(), Value() {}
        CEntry(const K &key) : Key(key), Value() {}
        CEntry(const K &key, const V &value) : Key(key), Value(value) {}
        bool operator==(const CEntry &o) const { return Key == o.Key; }

        K Key;
        V Value;
    };
    class CMapHash {
    public:
        static unsigned int Hash(const CEntry &entry) { return H::Hash(entry.Key); }
    };

    static unsigned int QueryMemSize(unsigned int size) { return ZeroHashSet<CEntry, CMapHash>::QueryMemSize(size); }
    bool Init(void *pMemory, unsigned int size) { return _Set.Init(pMemory, size); }
    void Cleanup() { _Set.Cleanup(); }
    V *Insert(const K &key, const V &value) {
        CEntry *e = _Set.Insert(CEntry(key, value));
        return e ? &e->Value : nullptr;
    }
    V *Find(const K &key) {
        CEntry *e = _Set.Find(CEntry(key));
        return e ? &e->Value : nullptr;
    }
    bool Remove(const K &key) { return _Set.Remove(CEntry(key)); }
    void RemoveAll() { _Set.RemoveAll(); }
    bool IsValid() const { return _Set.IsValid(); }

    ZeroHashSet<CEntry, CMapHash> _Set;
};

}  // namespace fswth
