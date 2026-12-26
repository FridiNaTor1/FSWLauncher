#pragma once
// Where a thing lies on the front of a soldier's vest: on the skin that is drawn, however he bends. The spot is looked for once on the skin at rest.
#include "scene/mesh_data.h"
#include "scene/body_pose.h"
#include <array>
#include <optional>
#include <vector>

namespace fsw::game::own {
using scene::Mat4;
using scene::Vec3;

class Vest {
public:
    // Half of the thing's width and height, and how thick it is from its middle to the side that lies on the vest
    static constexpr float kWide=.068f, kHigh=.066f, kThick=.034f;
    static constexpr float kSlide=.14f;   // so far up the vest it goes out of the way
    static constexpr float kSmall=1.22f;  // (a small player's vest is a scaled one, the thing isn't)
    static constexpr Vec3 kUsual{.045f,-.08f,.175f};  // on the chest bone: left, up, forward. For a skin that cannot be read

    // `skins`: the drawn geometry. `rest`: from the skin's space to the chest bone's, both at rest. `usable`: whether a bone belongs to the trunk
    template<class Usable> void find(const std::vector<std::shared_ptr<const scene::MeshGeometry>>& skins,const Mat4& rest,Usable usable) {
        points.clear();
        at=kUsual;
        std::vector<Face> faces;
        for (const auto& skin:skins) {
            if (!skin) continue;
            const auto& v=skin->vertices;
            for (size_t i=0;i+2<skin->indices.size();i+=3) {
                Face f;
                bool trunk=true;
                for (int k=0;k<3 && trunk;++k) {
                    const auto& p=f.corner[k]=v[skin->indices[i+size_t(k)]];
                    const int n=std::clamp(int(p.flags>>8&3),1,3);
                    for (int b=0;b<n;++b) trunk&=share(p,n,b)<.3f || usable(p.bones[b]);
                    f.at[k]=TransformPoint({p.pos[0],p.pos[1],p.pos[2]},rest);
                }
                const auto [x0,x1]=std::minmax({f.at[0].x,f.at[1].x,f.at[2].x});
                const auto [y0,y1]=std::minmax({f.at[0].y,f.at[1].y,f.at[2].y});
                f.x0=x0, f.x1=x1, f.y0=y0, f.y1=y1;
                if (trunk && std::max({f.at[0].z,f.at[1].z,f.at[2].z})>.03f) faces.push_back(f);
            }
        }
        // Left of the middle where it lies flattest, at the lowest ribs: higher up they would fill his view, lower down lie on his thighs
        float best=1e9f;
        const float wide=kSmall*kWide,high=kSmall*kHigh;
        for (float x:{.06f,.045f,.03f,.015f}) for (float y:{-.06f,-.08f,-.10f}) {
            float top=-1,mean=0;
            int n=0;
            for (int i=0;i<kColumns;++i) for (int j=0;j<kColumns;++j)
                if (const auto p=front(faces,x+wide*(2.f*i/(kColumns-1)-1),y+high*(2.f*j/(kColumns-1)-1))) top=std::max(top,p->depth), mean+=p->depth, ++n;
            if (n<kColumns*kColumns*3/4) continue;
            const float cost=top-mean/float(n)+.10f*std::fabs(x-.045f)+.10f*std::fabs(y+.08f);
            if (cost<best) best=cost, at={x,y,top};
        }
        if (best>1e8f) return;
        for (int j=0;j<kRows;++j) for (int i=0;i<kColumns;++i) {
            if (const auto p=front(faces,at.x+wide*(2.f*i/(kColumns-1)-1),at.y-high+(kSlide+2*high)*j/(kRows-1))) points.push_back(*p);
        }
    }
    bool found() const { return !points.empty(); }
    // The thing's middle and axes in the level: right, away from the chest, up along it. `chest`: the bone (left, up, forward).
    // `bone(b)`: what takes the skin at rest to where bone b of it is now. `free(p)`: how far its lower edge, there, is from what may push it up
    // (a crouching man's thighs), beyond what it needs
    template<class Bone,class Free> Mat4 place(const Mat4& chest,float scale,Bone bone,Free free) const {
        const Vec3 left=Normalize(chest.Row(0)),up=Normalize(chest.Row(1)),out=Normalize(chest.Row(2)),o=chest.Translation();
        float height[kRows*kColumns];
        for (size_t i=0;i<points.size();++i) {
            Vec3 q;
            for (int k=0;k<3;++k) q=q+drawn(points[i].corner[k],bone)*points[i].share[k];
            height[i]=Dot(q-o,out);
        }
        auto middle=[&](float y) {
            float top=found() ? -1 : at.z*scale;
            // (what is beside it holds it off the less the farther it is away: it glides over an edge)
            for (size_t i=0;i<points.size();++i) {
                const float beside=std::max(std::fabs(points[i].x-at.x)*scale-kWide,std::fabs(points[i].y-y)*scale-kHigh);
                top=std::max(top,height[i]-2*std::max(0.f,beside));
            }
            return o+left*(at.x*scale)+up*(y*scale)+out*(top+kThick+.002f);
        };
        float y=at.y;
        if (free(middle(y)-up*kHigh)<0) {
            float low=0,high=kSlide;
            for (int i=0;i<6;++i) { const float t=(low+high)*.5f; (free(middle(at.y+t)-up*kHigh)<0 ? low : high)=t; }
            y+=high;
        }
        const Vec3 p=middle(y);
        return {{{-left.x,-left.y,-left.z,0},{out.x,out.y,out.z,0},{up.x,up.y,up.z,0},{p.x,p.y,p.z,1}}};
    }
    Vec3 at=kUsual;

private:
    static constexpr int kColumns=7,kRows=16;
    struct Face { std::array<render::MeshVertex,3> corner; Vec3 at[3]; float x0,x1,y0,y1; };
    struct Point { std::array<render::MeshVertex,3> corner; float share[3]; float depth,x=0,y=0; };
    std::vector<Point> points;

    // (mesh_data.h, `weights`)
    static float share(const render::MeshVertex& v,int n,int b) {
        if (n==1) return 1;
        if (n==2) return b ? 1-v.weights[0] : v.weights[0];
        return b==2 ? 1-v.weights[0]-v.weights[1] : v.weights[b];
    }
    template<class Bone> static Vec3 drawn(const render::MeshVertex& v,Bone& bone) {
        const int n=std::clamp(int(v.flags>>8&3),1,3);
        Vec3 sum;
        for (int b=0;b<n;++b) sum=sum+TransformPoint({v.pos[0],v.pos[1],v.pos[2]},bone(v.bones[b]))*share(v,n,b);
        return sum;
    }
    static std::optional<Point> front(const std::vector<Face>& faces,float x,float y) {
        std::optional<Point> best;
        for (const auto& f:faces) {
            if (x<f.x0 || x>f.x1 || y<f.y0 || y>f.y1) continue;
            const Vec3 &a=f.at[0],&b=f.at[1],&c=f.at[2];
            const float area=(b.x-a.x)*(c.y-a.y)-(c.x-a.x)*(b.y-a.y);
            if (std::fabs(area)<1e-9f) continue;
            const float u=((x-a.x)*(c.y-a.y)-(c.x-a.x)*(y-a.y))/area, w=((b.x-a.x)*(y-a.y)-(x-a.x)*(b.y-a.y))/area;
            if (u<0 || w<0 || u+w>1) continue;
            const float depth=a.z+(b.z-a.z)*u+(c.z-a.z)*w;
            if (!best || depth>best->depth) best=Point{f.corner,{1-u-w,u,w},depth,x,y};
        }
        return best;
    }
};
} // namespace fsw::game::own
