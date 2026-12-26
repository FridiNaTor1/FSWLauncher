#pragma once
#include <algorithm>
#include <array>
#include <span>
#include <vector>
#include "scene/arm_ik.h"

// Fingers that close on a thing until they meet its surface. All of it is in the glove's axes (vr_glove.h): x away from the thumb, y along the
// fingers, z out of the back of the hand; the left hand's are the right one's in a mirror.
namespace fsw::game::grip {
using scene::Vec3;
using scene::Mat4;

using Ways=std::array<Vec3,15>;  // where the segments of the five digits point: thumb, index .. little finger, three each
struct Digit {
    // How far each joint may bend from straight, and how fast it closes beside the others
    float most[3], pace[3];
};
constexpr Digit finger{{1.45f,1.75f,1.05f},{1.25f,.72f,.55f}};
constexpr float girth[5][3]={{.0125f,.0102f,.0105f},{.0108f,.0090f,.0095f},{.0112f,.0090f,.0105f},{.0105f,.0083f,.0105f},{.0093f,.0077f,.0092f}};

struct Triangle { Vec3 a,b,c; };
// The nearest point of a triangle
inline Vec3 nearest(const Triangle& t,Vec3 p) {
    const auto ab=t.b-t.a, ac=t.c-t.a, ap=p-t.a;
    const float d1=Dot(ab,ap), d2=Dot(ac,ap);
    if (d1<=0 && d2<=0) return t.a;
    const auto bp=p-t.b;
    const float d3=Dot(ab,bp), d4=Dot(ac,bp);
    if (d3>=0 && d4<=d3) return t.b;
    const float vc=d1*d4-d3*d2;
    if (vc<=0 && d1>=0 && d3<=0) return t.a+ab*(d1/(d1-d3));
    const auto cp=p-t.c;
    const float d5=Dot(ab,cp), d6=Dot(ac,cp);
    if (d6>=0 && d5<=d6) return t.c;
    const float vb=d5*d2-d1*d6;
    if (vb<=0 && d2>=0 && d6<=0) return t.a+ac*(d2/(d2-d6));
    const float va=d3*d6-d5*d4;
    if (va<=0 && d4-d3>=0 && d5-d6>=0) return t.b+(t.c-t.b)*((d4-d3)/((d4-d3)+(d5-d6)));
    const float k=va+vb+vc;
    return k>0 ? t.a+ab*(vb/k)+ac*(vc/k) : t.a;
}

class Surface {
public:
    // `thing`: three corners a triangle; `to`: from its axes to the glove's
    Surface(std::span<const Vec3> thing,const Mat4& to) {
        for (size_t i=0;i+2<thing.size();i+=3) {
            Ball b;
            b.t={TransformPoint(thing[i],to),TransformPoint(thing[i+1],to),TransformPoint(thing[i+2],to)};
            b.middle=(b.t.a+b.t.b+b.t.c)*(1.f/3);
            for (auto p:{b.t.a,b.t.b,b.t.c}) b.radius=std::max(b.radius,scene::ik::distance(p-b.middle));
            balls.push_back(b);
        }
    }
    float distance(Vec3 p,float most) const {
        float best=most;
        for (const auto& b:balls) {
            const auto d=p-b.middle;
            const float far=best+b.radius;
            if (Dot(d,d)<far*far) best=std::min(best,scene::ik::distance(nearest(b.t,p)-p));
        }
        return best;
    }
    // The part of it that is near a finger
    Surface near(Vec3 from,float reach) const {
        Surface s;
        for (const auto& b:balls) if (scene::ik::distance(b.middle-from)<reach+b.radius) s.balls.push_back(b);
        return s;
    }
private:
    Surface()=default;
    struct Ball { Triangle t; Vec3 middle; float radius=0; };
    std::vector<Ball> balls;
};

inline Vec3 turned(Vec3 v,Vec3 axis,float angle) {
    const float c=std::cos(angle), s=std::sin(angle);
    return v*c+Cross(axis,v)*s+axis*(Dot(axis,v)*(1-c));
}

// How a hand closes on something: the thumb goes from one way to the other, the fingers bend; `spread` turns them apart (index to little finger).
struct Close {
    Vec3 thumbOpen[3], thumbShut[3];
    float spread[4]{};
    float from[4]{.12f,.12f,.12f,.12f};  // (the fingers' bend when they begin)
};

inline Vec3 mixed(Vec3 a,Vec3 b,float t) {
    a=Normalize(a), b=Normalize(b);
    const float angle=std::acos(std::clamp(Dot(a,b),-1.f,1.f));
    if (angle<1e-3f) return b;
    return Normalize(a*std::sin((1-t)*angle)+b*std::sin(t*angle));
}

// The bend of a finger from straight, turned to the side by `spread`
inline void bent(const Vec3 (&j)[4],const float (&bend)[3],float spread,Vec3 (&ways)[3]) {
    float sum=0;
    for (int k=0;k<3;++k) {
        sum+=bend[k];
        ways[k]=turned(turned(Normalize(j[k+1]-j[k]),{1,0,0},-sum),{0,0,1},spread);
    }
}
// The way of an open thumb, turned as little as it must be to stay clear of the thing
inline void apart(const Vec3 (&j)[4],const Surface& thing,const Close& way,Vec3 (&ways)[3]) {
    const auto surface=thing.near(j[0],.14f);
    const auto clear=[&] {
        auto p=j[0];
        for (int k=0;k<3;++k) {
            const float length=scene::ik::distance(j[k+1]-j[k]);
            // (the first one's root is in the palm, which lies on the thing)
            for (float t:{.25f,.5f,.75f,1.f})
                if ((k || t>.4f) && surface.distance(p+ways[k]*(length*t-(k==2 ? .007f : 0)),.03f)<girth[0][k]-.002f) return false;
            p=p+ways[k]*length;
        }
        return true;
    };
    const auto along=Normalize(way.thumbOpen[0]);
    const auto side=Normalize(Cross(along,std::abs(along.y)<.8f ? Vec3{0,1,0} : Vec3{1,0,0})), up=Cross(side,along);
    for (float angle=0;angle<1.6f;angle+=.1f) for (int i=0;i<(angle>0 ? 16 : 1);++i) {
        const float a=i*.39269908f;
        for (int k=0;k<3;++k) ways[k]=turned(Normalize(way.thumbOpen[k]),side*std::cos(a)+up*std::sin(a),angle);
        if (clear()) return;
    }
    for (int k=0;k<3;++k) ways[k]=Normalize(way.thumbOpen[k]);
}
// Ready for the thing: a little wider than it is, each finger as straight as it must be to stay clear of it
inline Ways opened(const Vec3 (&joints)[5][4],const Surface& thing,const Close& way) {
    Ways out;
    Vec3 thumb[3];
    apart(joints[0],thing,way,thumb);
    std::copy_n(thumb,3,out.begin());
    constexpr float loose[3]={.22f,.42f,.28f};
    for (int d=1;d<5;++d) {
        Vec3 ways[3];
        const auto& j=joints[d];
        const auto surface=thing.near(j[0],.14f);
        const auto clear=[&] {
            auto p=j[0];
            for (int k=0;k<3;++k) {
                const float length=scene::ik::distance(j[k+1]-j[k]);
                for (float t:{.25f,.5f,.75f,1.f})
                    if (surface.distance(p+ways[k]*(length*t-(k==2 ? .007f : 0)),.03f)<girth[d][k]) return false;
                p=p+ways[k]*length;
            }
            return true;
        };
        for (float t=1;t>-.6f;t-=.1f) {
            const float bend[3]{loose[0]*t,loose[1]*std::max(0.f,t),loose[2]*std::max(0.f,t)};
            bent(j,bend,way.spread[d-1]+(2.4f-d)*.05f,ways);
            if (clear()) break;
        }
        std::copy_n(ways,3,out.begin()+3*d);
    }
    return out;
}

// `joints`: glove::pivots(). `gap`: how much air stays between the glove and the thing (below 0: it is pressed in).
inline Ways close(const Vec3 (&joints)[5][4],const Surface& thing,const Close& way,float gap=-.0015f) {
    Ways out;
    Vec3 thumb[3];
    apart(joints[0],thing,way,thumb);
    for (int d=0;d<5;++d) {
        const auto& j=joints[d];
        const auto surface=thing.near(j[0],.14f);
        float bend[3]{};
        bool stopped[3]{};
        const auto pose=[&](Vec3 (&ways)[3]) {
            if (d) bent(j,bend,way.spread[d-1],ways);
            else for (int k=0;k<3;++k) ways[k]=mixed(thumb[k],way.thumbShut[k],bend[k]);
        };
        // Which segment meets the thing first in this pose (3: none)
        const auto meets=[&] {
            Vec3 ways[3];
            pose(ways);
            auto p=j[0];
            for (int k=0;k<3;++k) {
                const float length=scene::ik::distance(j[k+1]-j[k])-(k==2 ? girth[d][k]*.8f : 0);
                for (float t:{.3f,.65f,1.f})
                    if (!stopped[k] && surface.distance(p+ways[k]*(length*t),.03f)<girth[d][k]+gap) return k;
                p=p+ways[k]*scene::ik::distance(j[k+1]-j[k]);
            }
            return 3;
        };
        for (int k=0;k<3;++k) bend[k]=d ? way.from[d-1]*(k ? 1.f : .5f) : 0;
        // (one that begins inside of the thing goes back first)
        while (d && meets()<3 && bend[0]>-.45f) bend[0]-=.03f, bend[1]=std::max(0.f,bend[1]-.03f), bend[2]=std::max(0.f,bend[2]-.03f);
        for (float step=.09f;step>.006f;) {
            const float was[3]{bend[0],bend[1],bend[2]};
            bool moved=false;
            for (int k=0;k<3;++k) if (!stopped[k]) {
                const float most=d ? finger.most[k] : 1;
                const float to=std::min(most,bend[k]+step*(d ? finger.pace[k] : .8f));
                moved|=to>bend[k];
                bend[k]=to;
            }
            if (!moved) break;
            const int hit=meets();
            if (hit==3) continue;
            std::copy_n(was,3,bend);
            if (step>.012f) { step*=.5f; continue; }
            // (what is nearer to the palm than where it touches stays; the rest goes on round the thing)
            for (int k=0;k<=hit;++k) stopped[k]=true;
            step=.09f;
        }
        Vec3 ways[3];
        pose(ways);
        std::copy_n(ways,3,out.begin()+3*d);
    }
    return out;
}
}
