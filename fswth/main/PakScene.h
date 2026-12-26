#pragma once
#include <string>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/import/level.h"

namespace fswth {

namespace prepared {
struct Level;
}
class XBMaterial;
class XBSurface;

// What the tables of a level's pak are in memory. The original built its classes over the records where they lay; here
// each one is an object of its own and this holds one reference to all of them, until Free().
class PakScene {
public:
    ~PakScene() { Free(); }
    // Everything but the objects of the game. False: the pak is damaged, nothing is left. pReady: a prepared level
    // has the textures and the meshes; the meshes move from there
    bool Build(const import::WldPak &Pak, std::string *pError = nullptr, prepared::Level *pReady = nullptr);
    void Free();
    // Children that came from elsewhere are taken off the pak's objects, as they outlive it
    void DetachForeign();
    // The surface with this index; null: a texture that is not there
    ZeroSurface *GetSurface(int nSurface) const;

    const import::ObjectTree &GetTree() const { return _Tree; }
    const std::vector<ZeroObject *> &GetObjects() const { return _Objects; }
    // Those that every copy of the game has, in one order
    const std::vector<uint32_t> &GetCommon() const { return _Common; }
    const std::vector<ZeroMesh *> &GetMeshes() const { return _Meshes; }
    const std::vector<ZeroMaterial *> &GetMaterials() const { return _Materials; }
    const std::vector<ZeroRenderDescriptor *> &GetDescriptors() const { return _Descriptors; }

private:
    bool BuildMeshes(const import::WldPak &Pak, prepared::Level *pReady, std::string *pError);
    void BuildObjects(const import::WldPak &Pak);
    void MarkPaletteMeshes();

    std::vector<XBSurface *> _Surfaces;
    std::vector<XBSurface *> _FlatNormals;  // of a prepared level, by surface: what a material lights by instead
    std::vector<ZeroMaterial *> _Materials;  // MATERIAL, SCROLLING_MATERIAL
    std::vector<ZeroRenderDescriptor *> _Descriptors;
    std::vector<ZeroMesh *> _Meshes;  // ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH
    std::vector<ZeroMatrix *> _BasePoses;
    std::vector<ZeroObject *> _Objects;  // in the order of _Tree
    std::vector<uint32_t> _Common;       // numbers in _Objects
    import::ObjectTree _Tree;
};

}  // namespace fswth
