#include "fswth/script/CLocators.h"

#include <cstdio>

#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

CPath::~CPath() {
    Clear();
}

void CPath::Clear() {
    _kLocatorList.DeleteAll();
}

CLocator *CPath::GetLocator(CRC crcName) const {
    for (auto *node = _kLocatorList.GetFirst(); node; node = node->next)
        if (node->info->_crcName == crcName)
            return node->info;
    return nullptr;
}

CLocator *CPath::GetLocator(int lIndex) const {
    auto *node = _kLocatorList.GetFirst();
    while (node && lIndex--)
        node = node->next;
    return node ? node->info : nullptr;
}

void CPath::AddLocator(CLocator *pLoc) {
    _kLocatorList.Append(pLoc);
}

void CPath::Render(ZeroCamera *pCam, ZeroColor *pColor) {
    const ZeroColor color = pColor ? *pColor : ZeroColor(0xff00ff00);
    for (int i = 0; i < _kLocatorList.GetCount() - 1; i++) {
        const ZeroVector3 &a = GetLocator(i)->_position, &b = GetLocator(i + 1)->_position;
        WorldCLine(pCam, color, color, ZeroVector3(a.x, 0.5f, a.z), ZeroVector3(b.x, 0.5f, b.z));
    }
}

void CMultiPath::Render(ZeroCamera *pCam, ZeroColor *pColor) {
    const ZeroColor color = pColor ? *pColor : ZeroColor(0xff00ff00);
    for (int i = 0; i < _kLocatorList.GetCount(); i++)
        for (int id = 0; id < _NextNodeList[i].GetCount(); id++) {
            const ZeroVector3 &a = GetLocator(i)->_position, &b = GetLocator(NextNode_GetNodeID(i, id))->_position;
            WorldCLine(pCam, color, color, ZeroVector3(a.x, 0.5f, a.z), ZeroVector3(b.x, 0.5f, b.z));
        }
}

void CMultiPath::NextNode_AddNodeID(int lIndex, int id) {
    _NextNodeList[lIndex].Append(id);
}

int CMultiPath::NextNode_GetNodeCount(int lIndex) {
    return _NextNodeList[lIndex].GetCount();
}

int CMultiPath::NextNode_GetNodeID(int lIndex, int id) {
    auto *node = _NextNodeList[lIndex].GetFirst();
    while (node && id--)
        node = node->next;
    return node ? node->info : -1;
}

// From the position along the road to the next junction (a node with more than two ways)
void CMultiPath::GenerateRegularPath(CPath *path, ZeroVector3 &currPos, int node_current, int node_next,
        int &ret_lastnode, int &ret_lastnode_previous) {
    path->Clear();
    path->AddLocator(new CLocator(currPos, ZeroVector3(0.0f, 0.0f, 1.0f), CRC("no_name")));
    int prev = node_current, current = node_next;
    for (int i = 0; i < _kLocatorList.GetCount(); i++) {
        const CLocator *locator = GetLocator(current);
        if (_NextNodeList[current].GetCount() > 2) {
            path->AddLocator(new CLocator(locator->_position, locator->_position - GetLocator(prev)->_position,
                    locator->_crcName));
            break;
        }
        path->AddLocator(new CLocator(locator->_position, locator->_position, locator->_crcName));  // its place as the direction, as the original has it
        int next = NextNode_GetNodeID(current, 0);
        if (next == prev)
            next = NextNode_GetNodeID(current, 1);
        if (next < 0 || i + 1 == _kLocatorList.GetCount())  // the original reads on at the end of a road
            break;
        prev = current;
        current = next;
    }
    ret_lastnode = current;
    ret_lastnode_previous = prev;
}

// The points' matrices follow the description, then the links as pairs of point numbers.
bool CMultiPath::ParseAndCreate(WLDMultiPath *desc) {
    auto *path = new CMultiPath(desc->name, desc->points);
    const auto *matrix = reinterpret_cast<const ZeroMatrix *>(desc + 1);
    for (int i = 0; i < desc->points; i++, matrix++) {
        char str[24];
        std::snprintf(str, sizeof(str), "waypoint%d", i + 1);
        path->AddLocator(new CLocator(matrix->posit___, matrix->front___, CRC(str)));
    }
    const auto *links = reinterpret_cast<const int(*)[2]>(matrix);
    for (int i = 0; i < desc->points; i++)
        for (int k = 0; k < desc->links; k++)
            if (links[k][0] == i)
                path->NextNode_AddNodeID(i, links[k][1]);
    CScriptManager::Get()._PathList.Append(path);
    return true;
}

bool CAreaTriggerData::PointInside(const ZeroVector3 &point) {
    const ZeroVector3 tp(point.x - _Matrix.posit___.x, 0.0f, point.z - _Matrix.posit___.z);
    return Zero_abs(_Matrix.front___.y * 0.0f + tp.x * _Matrix.front___.x + tp.z * _Matrix.front___.z) <= _Extents.x &&
           Zero_abs(_Matrix.right___.y * 0.0f + tp.x * _Matrix.right___.x + tp.z * _Matrix.right___.z) <= _Extents.z;
}

bool CAreaTriggerData::CircleInside(const ZeroVector3 &pos, float radius) {
    const ZeroVector3 tp(pos.x - _Matrix.posit___.x, 0.0f, pos.z - _Matrix.posit___.z);
    if (Zero_abs(_Matrix.front___.y * 0.0f + tp.x * _Matrix.front___.x + tp.z * _Matrix.front___.z) >
                    radius + _Extents.x ||
            Zero_abs(_Matrix.right___.y * 0.0f + tp.x * _Matrix.right___.x + tp.z * _Matrix.right___.z) >
                    radius + _Extents.z)
        return false;
    // How far the box reaches in the circle's direction
    const ZeroVector3 n = tp.GetNormalize();
    const float x = Zero_abs(_Matrix.front___.z * n.z + _Matrix.front___.y * n.y + n.x * _Matrix.front___.x);
    const float y = Zero_abs(_Matrix.up___.z * n.z + _Matrix.up___.y * n.y + _Matrix.up___.x * n.x);
    const float z = Zero_abs(_Matrix.right___.z * n.z + _Matrix.right___.y * n.y + _Matrix.right___.x * n.x);
    return tp.GetLengthXZ() <= y * _Extents.y + z * _Extents.z + x * _Extents.x + radius;
}

void CAreaTriggerData::Render(ZeroCamera *pCam) {
    const ZeroColor color(0xffff0000);
    const ZeroVector3 center = _Matrix.posit___, x = _Matrix.front___.GetScale(_Extents.x),
                      z = _Matrix.right___.GetScale(_Extents.z);
    const ZeroVector3 p[] = {center + (x - z), center + (x + z), center + (z - x), center - (x + z)};
    for (int i = 0; i < 4; i++)
        WorldCLine(pCam, color, color, p[i], p[(i + 1) % 4]);
}

CLoadSave::TSaveLoadError CAreaTriggerData::IsReadyToSave() {
    UNPORTED_RETURN("CAreaTriggerData::IsReadyToSave", CLoadSave::TSaveLoadError);  // inlined
}

const char *CAreaTriggerData::GetDebugName() const {
    return "CAreaTriggerData";
}

void CAreaTriggerData::LoadSave(CBitStream *, TLoadSavePass) {
    UNPORTED("CAreaTriggerData::LoadSave");  // inlined
}

CAreaTriggerData::CAreaTriggerData(CRC crcName, const ZeroMatrix &matrix, const ZeroVector3 &extents)
        : _crcName(crcName), _Extents(extents), _Matrix(matrix) {}  // inlined

CRC CAreaTriggerData::GetNameCRC() const {
    return _crcName;  // inlined
}

const ZeroMatrix &CAreaTriggerData::GetMatrix() const {
    return _Matrix;  // inlined
}

const ZeroVector3 &CAreaTriggerData::GetExtents() const {
    return _Extents;  // inlined
}

uint32_t CAreaTriggerData::HashState() const {
    UNPORTED_RETURN("CAreaTriggerData::HashState", uint32_t);  // inlined
}

CPath::CPath(CRC crcName) : _crcName(crcName), _bPathFind(false) {}  // inlined

CPath::CPath() : _crcName(0), _bPathFind(false) {}  // inlined

bool CPath::ParseAndCreate() {
    UNPORTED_RETURN("CPath::ParseAndCreate", bool);  // inlined
}

int CPath::GetNbLocators() const {
    return _kLocatorList.GetCount();  // inlined
}

CRC CPath::GetNameCRC() const {
    return _crcName;  // inlined
}

void CPath::SetPathFind(bool value) {
    _bPathFind = value;  // inlined
}

bool CPath::ShouldPathFind() const {
    return _bPathFind;  // inlined
}

const ZeroVector3 &CLocator::GetPosition() const {
    return _position;  // inlined
}

const ZeroVector3 &CLocator::GetDirection() const {
    return _direction;  // inlined
}

CRC CLocator::GetNameCRC() const {
    return _crcName;  // inlined
}

void CLocator::Render(ZeroCamera *, ZeroColor *) {
    UNPORTED("CLocator::Render");  // inlined
}

uint32_t CLocator::HashState() const {
    UNPORTED_RETURN("CLocator::HashState", uint32_t);  // inlined
}

CLocator::CLocator(const ZeroVector3 &pos, const ZeroVector3 &dir, CRC crcName)
        : _position(pos), _direction(dir), _crcName(crcName) {}

CMultiPath::CMultiPath(CRC crcName, int count) : CPath(crcName), _NextNodeList(count) {}

}  // namespace fswth
