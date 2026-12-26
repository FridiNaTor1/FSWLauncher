#include "fswth/renderer/LightTree.h"

#include <cstdint>
#include <cstring>

#include "scene/light_tree.h"
#include "fswth/import/leveldata.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/PakScene.h"

namespace fswth {

static constexpr int MAX_LIT_SEGMENTS = 512;
static ZeroRenderDescriptor *g__litSegmentsHash[MAX_LIT_SEGMENTS];
static ZeroRenderDescriptor *g__litSegments[MAX_LIT_SEGMENTS];
static unsigned int g__dwNumLitSegments;

// True: the descriptor is known already. Else it is entered
static bool findPrim(ZeroRenderDescriptor *lpDesc) {
    const unsigned int start = static_cast<unsigned int>((reinterpret_cast<uintptr_t>(lpDesc) >> 4) % 0x1ca5) & 0x1ff;
    for (unsigned int i = 0; i < MAX_LIT_SEGMENTS; i++) {
        ZeroRenderDescriptor *&entry = g__litSegmentsHash[(start + i) & 0x1ff];
        if (entry == lpDesc)
            return true;
        if (!entry) {
            entry = lpDesc;
            return false;
        }
    }
    return false;
}

static void Lit(ZeroRenderDescriptor *lpDesc) {
    if (!findPrim(lpDesc))
        g__litSegments[g__dwNumLitSegments++] = lpDesc;
}

static bool Touches(const CLightSegment &segment, const ZeroVector3 &p, float r) {
    return p.x - r <= segment._fMaxX && segment._fMinX <= p.x + r && p.z - r <= segment._fMaxZ &&
            segment._fMinZ <= p.z + r && p.y - r <= segment._fMaxY && segment._fMinY <= p.y + r;
}

bool CLightNode::CollectSphere(ZeroList<CLightSegment *> &kSegments, const ZeroVector3 &kPosition, float fRadius) {
    if (_bLeaf) {
        for (unsigned int i = 0; i < _nSegments; i++) {
            CLightSegment *segment = _ppSegments[i];
            if (!segment->_pPrimitive || segment->_pPrimitive->tag || !Touches(*segment, kPosition, fRadius))
                continue;
            kSegments.Append(segment);
            if (g__dwNumLitSegments < MAX_LIT_SEGMENTS)
                Lit(segment->_pPrimitive);
            segment->_pPrimitive->tag = 1;
        }
        return _nSegments != 0;
    }
    const float p = _bAxisX ? kPosition.x : kPosition.z;
    bool found = false;
    if (p - fRadius < _fPos)
        found = _apNodes[0]->CollectSphere(kSegments, kPosition, fRadius);
    if (p + fRadius > _fPos)
        found |= _apNodes[1]->CollectSphere(kSegments, kPosition, fRadius);
    return found;
}

bool CLightNode::CollectSphere(CLightSegment **lplpOutSegments, int buffSize, int *lpOutNumSegments,
        const ZeroVector3 &kPosition, float fRadius) {
    if (_bLeaf) {
        for (unsigned int i = 0; i < _nSegments && *lpOutNumSegments < buffSize; i++) {
            CLightSegment *segment = _ppSegments[i];
            if (!segment->_pPrimitive || segment->_pPrimitive->tag || !Touches(*segment, kPosition, fRadius))
                continue;
            if (g__dwNumLitSegments >= MAX_LIT_SEGMENTS)
                break;
            lplpOutSegments[(*lpOutNumSegments)++] = segment;
            Lit(segment->_pPrimitive);
            segment->_pPrimitive->tag = 1;
        }
        return _nSegments != 0;
    }
    const float p = _bAxisX ? kPosition.x : kPosition.z;
    bool found = false;
    if (p - fRadius < _fPos)
        found = _apNodes[0]->CollectSphere(lplpOutSegments, buffSize, lpOutNumSegments, kPosition, fRadius);
    if (p + fRadius > _fPos)
        found |= _apNodes[1]->CollectSphere(lplpOutSegments, buffSize, lpOutNumSegments, kPosition, fRadius);
    return found;
}

CLightTree::CLightTree() : _nSegments(0), _pSegments(nullptr), _nNodes(0), _pNodes(nullptr), _pRoot(nullptr) {
    memset(g__litSegmentsHash, 0, sizeof(g__litSegmentsHash));
    g__dwNumLitSegments = 0;
}

CLightTree::~CLightTree() {
    for (int i = 0; i < _nNodes; i++) {
        if (_pNodes[i]._bLeaf)
            delete[] _pNodes[i]._ppSegments;
    }
    delete[] _pSegments;
    delete[] _pNodes;
    // The descriptors in the list go away with their pak
    memset(g__litSegmentsHash, 0, sizeof(g__litSegmentsHash));
    g__dwNumLitSegments = 0;
}

int CLightTree::GetMaxSegments() {
    return MAX_LIT_SEGMENTS;
}

bool CLightTree::CollectSphere(ZeroList<CLightSegment *> &kSegments, const ZeroVector3 &kPosition, float fRadius) {
    if (!_pRoot)
        return false;
    const bool found = _pRoot->CollectSphere(kSegments, kPosition, fRadius);
    for (auto *node = kSegments.GetFirst(); node; node = node->GetNext())
        node->info->_pPrimitive->tag = 0;
    return found;
}

bool CLightTree::CollectSphere(CLightSegment **lplpOutSegments, int buffSize, int *lpOutNumSegments,
        const ZeroVector3 &kPosition, float fRadius) {
    if (!_pRoot)
        return false;
    *lpOutNumSegments = 0;
    const bool found = _pRoot->CollectSphere(lplpOutSegments, buffSize, lpOutNumSegments, kPosition, fRadius);
    for (int i = 0; i < *lpOutNumSegments; i++)
        lplpOutSegments[i]->_pPrimitive->tag = 0;
    return found;
}

bool CLightTree::Load(const char *pszFilename) {
    const import::WldPak *pak = GetPAK();
    fsw::scene::LightTree tree;
    if (!pak || strcmp(pszFilename, "level.ltr") != 0 || !import::ReadLightTree(*pak, tree) || tree.nodes.empty())
        return false;
    const std::vector<ZeroRenderDescriptor *> &descriptors = GetPakScene().GetDescriptors();
    _nSegments = static_cast<int>(tree.segments.size());
    _pSegments = new CLightSegment[tree.segments.size()];
    for (int i = 0; i < _nSegments; i++) {
        const fsw::scene::LightTree::Segment &from = tree.segments[i];
        const bool known = from.mesh >= 0 && from.mesh < static_cast<int>(descriptors.size());
        _pSegments[i] = {known ? descriptors[from.mesh] : nullptr, from.min.x, from.max.x, from.min.y, from.max.y,
                from.min.z, from.max.z};
    }
    _nNodes = static_cast<int>(tree.nodes.size());
    _pNodes = new CLightNode[tree.nodes.size()];
    for (int i = 0; i < _nNodes; i++) {
        const fsw::scene::LightTree::Node &from = tree.nodes[i];
        CLightNode &node = _pNodes[i];
        node._bAxisX = from.axisX;
        node._bAxisZ = !from.axisX;
        node._bLeaf = from.leaf;
        node._nSegments = static_cast<unsigned int>(from.segments.size());
        node._fPos = from.split;
        if (!from.leaf) {
            node._apNodes[0] = _pNodes + from.child[0];
            node._apNodes[1] = _pNodes + from.child[1];
            continue;
        }
        node._ppSegments = new CLightSegment *[from.segments.size()];
        for (size_t n = 0; n < from.segments.size(); n++)
            node._ppSegments[n] = _pSegments + from.segments[n];
    }
    _pRoot = _pNodes;
    return true;
}

void CLightTree::ClearSegments() {
    for (unsigned int i = 0; i < g__dwNumLitSegments; i++)
        g__litSegments[i]->lightIndex = 1;
    memset(g__litSegmentsHash, 0, sizeof(g__litSegmentsHash));
    g__dwNumLitSegments = 0;
}

}  // namespace fswth
