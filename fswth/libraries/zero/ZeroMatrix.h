#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroPlane.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

// Rows: front (x), up (y), right (z) and the position; a vector is multiplied from the left.
class ZeroMatrix {
public:
    ZeroMatrix(float Nplane, float Fplane, float FovY, float Aspect);
    ZeroMatrix(const ZeroQuaternion &rotation, const ZeroVector4 &position);
    ZeroMatrix(const ZeroVector4 &front, const ZeroVector4 &up, const ZeroVector4 &right, const ZeroVector4 &posit)
        : front___(front), up___(up), right___(right), posit___(posit) {}
    ZeroMatrix() {}
    ZeroMatrix &operator+=(const ZeroMatrix &m) {
        for (int i = 0; i < 16; i++)
            Element(i) += m.Element(i);
        return *this;
    }
    const ZeroVector4 &operator[](int i) const { return Rows()[i]; }
    ZeroVector4 &operator[](int i) { return Rows()[i]; }
    ZeroVector3 operator*(const ZeroVector3 &v) const { return TransformVector(v); }
    ZeroVector4 operator*(const ZeroVector4 &v) const { return FullTransformVector(v); }
    void operator*=(const ZeroMatrix &m);
    ZeroMatrix &operator*=(float s) {
        for (int i = 0; i < 16; i++)
            Element(i) *= s;
        return *this;
    }
    float Element(int i) const { return Rows()[i >> 2][i & 3]; }
    float &Element(int i) { return Rows()[i >> 2][i & 3]; }
    const ZeroVector4 *Rows() const { return &front___; }
    ZeroVector4 *Rows() { return &front___; }
    ZeroMatrix GetInverse() const;
    // The inverse of a rotation: the position becomes 0
    ZeroMatrix GetTranspose() const;
    ZeroMatrix GetFullTranspose() const;
    ZeroVector3 RotateVector(float x, float y, float z) const { return RotateVector(ZeroVector3(x, y, z)); }
    ZeroVector3 RotateVector(const ZeroVector3 &v) const {
        return ZeroVector3(right___.x * v.z + up___.x * v.y + v.x * front___.x,
                right___.y * v.z + up___.y * v.y + v.x * front___.y, right___.z * v.z + up___.z * v.y + v.x * front___.z);
    }
    ZeroVector4 RotateVector(const ZeroVector4 &v) const {
        return ZeroVector4(RotateVector(static_cast<const ZeroVector3 &>(v)), v.w);
    }
    ZeroVector3 UnrotateVector(float x, float y, float z) const { return UnrotateVector(ZeroVector3(x, y, z)); }
    ZeroVector3 UnrotateVector(const ZeroVector3 &v) const { return ZeroVector3(front___.Dot(v), up___.Dot(v), right___.Dot(v)); }
    ZeroVector4 UnrotateVector(const ZeroVector4 &v) const {
        return ZeroVector4(UnrotateVector(static_cast<const ZeroVector3 &>(v)), v.w);
    }
    ZeroVector3 TransformVector(float x, float y, float z) const { return TransformVector(ZeroVector3(x, y, z)); }
    ZeroVector3 TransformVector(const ZeroVector3 &v) const {
        return ZeroVector3(posit___.x + right___.x * v.z + up___.x * v.y + v.x * front___.x,
                posit___.y + right___.y * v.z + up___.y * v.y + v.x * front___.y,
                posit___.z + right___.z * v.z + up___.z * v.y + v.x * front___.z);
    }
    ZeroVector4 TransformVector(const ZeroVector4 &v) const {
        return ZeroVector4(TransformVector(static_cast<const ZeroVector3 &>(v)), v.w);
    }
    ZeroVector3 UntransformVector(const ZeroVector3 &v) const {
        return UnrotateVector(ZeroVector3(v.x - posit___.x, v.y - posit___.y, v.z - posit___.z));
    }
    ZeroVector4 UntransformVector(const ZeroVector4 &v) const {
        return ZeroVector4(UntransformVector(static_cast<const ZeroVector3 &>(v)), v.w);
    }
    ZeroPlane TransformPlane(const ZeroPlane &p) const {
        const ZeroVector3 n = RotateVector(static_cast<const ZeroVector3 &>(p));
        return ZeroPlane(n.x, n.y, n.z, p.w - n.Dot(posit___));
    }
    ZeroPlane UntransformPlane(const ZeroPlane &p) const {
        const ZeroVector3 n = UnrotateVector(static_cast<const ZeroVector3 &>(p));
        return ZeroPlane(n.x, n.y, n.z, posit___.Dot(p) + p.w);
    }
    ZeroVector4 FullTransformVector(const ZeroVector4 &v) const {
        ZeroVector4 r;
        for (int i = 0; i < 4; i++)
            r[i] = v.x * front___[i] + v.y * up___[i] + v.z * right___[i] + v.w * posit___[i];
        return r;
    }
    ZeroVector4 FullTransformPos(const ZeroVector3 &v) const { return FullTransformVector(ZeroVector4(v, 1.0f)); }
    ZeroMatrix Orthonormalize();
    const ZeroMatrix &SetSkew(const ZeroVector3 &vector);
    ZeroMatrix _Invert() { return *this = GetInverse(); }
    ZeroMatrix _Transpose() { return *this = GetTranspose(); }
    ZeroMatrix _FullTranspose() { return *this = GetFullTranspose(); }
    const ZeroMatrix &SetRotation(const ZeroQuaternion &q, const ZeroVector3 &pos);
    const ZeroMatrix &Scale(float x, float y, float z);
    ZeroVector3 CalcYawPitchRollAngles() const;
    void TransformVectors(void *dstPtr, int dstStrideInBytes, const void *srcPtr, int srcStrideInBytes, int count) const;
    ZeroMatrix EigenVectors(ZeroVector4 &eigenvalues) const;
    uint32_t HashState() const {
        return front___.HashState() ^ up___.HashState() ^ right___.HashState() ^ posit___.HashState();
    }
    bool AlmostEqual(const ZeroMatrix &m, float epsilon) const {
        return front___.AlmostEqual(m.front___, epsilon) && up___.AlmostEqual(m.up___, epsilon) &&
            right___.AlmostEqual(m.right___, epsilon) && posit___.AlmostEqual(m.posit___, epsilon);
    }
    inline bool IsIdentity() const;

    ZeroVector4 front___;
    ZeroVector4 up___;
    ZeroVector4 right___;
    ZeroVector4 posit___;
};

void MatrixMultiply(ZeroMatrix &c, const ZeroMatrix &a, const ZeroMatrix &b);
void ZeroRotate(ZeroVector3a &Dst, const ZeroVector3a &Src, const ZeroMatrix &Mtx);
void ZeroTransform(ZeroVector3a &Dst, const ZeroVector3a &Src, const ZeroMatrix &Mtx);
ZeroMatrix operator*(const ZeroMatrix &A, const ZeroMatrix &B);
ZeroMatrix DirectionMatrix(const ZeroVector4 &front, const ZeroVector4 &up, const ZeroVector4 &pos);
ZeroMatrix NormalMatrix(const ZeroVector4 &front, const ZeroVector4 &up, const ZeroVector4 &pos);
ZeroMatrix RollMatrix(float roll);
ZeroMatrix YawMatrix(float yaw);
ZeroMatrix PitchMatrix(float pitch);
ZeroMatrix PitchYawMatrix(float pitch, float yaw, const ZeroVector4 &pos);
ZeroMatrix PitchYawRollMatrix(float pitch, float yaw, float roll, const ZeroVector4 &pos);
ZeroMatrix YawPitchRollMatrix(float Yaw, float Pitch, float Roll, const ZeroVector4 &pos);
const ZeroMatrix &GetIdentityMatrix();
const ZeroMatrix &GetNullMatrix();

inline bool ZeroMatrix::IsIdentity() const { return AlmostEqual(GetIdentityMatrix(), 0.0f); }
inline ZeroVector3 ZeroVector3::operator*(const ZeroMatrix &m) const { return m.TransformVector(*this); }

}  // namespace fswth
