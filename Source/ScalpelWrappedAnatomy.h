#pragma once
// WP09D.10: wrapped-body reconstruction. Original LAB-109 fragments:
// U=96,V=32; project scale=1100/(1100-z); tilt=.297; opposite half-turn;
// light(-.2,-.7,.685), specular(-.11,-.38,.918), attenuation exp(-abs(nz)*2.9).
// Elliptic reconstruction, contour normalization and material coupling below
// are new engineering choices. Connected to the native CPU compositor.
#include "ScalpelOpticalLens.h"
#include <array>
#include <algorithm>
#include <cmath>
namespace scalpel::optics {
class WrappedAnatomy final {
public:
    static constexpr int U=96,V=32,vertexCount=(U+1)*V,faceCount=U*V;
    static constexpr float tilt=.297f,focal=1100.f;
    struct Node {float x=0,y=1,z=0,worldY=0,worldZ=0;};
    struct Face {int a,b,c,d;float normalX=0,normalY=0,normalZ=0,depth=0,opposite=0,diffuse=0,specular=0,transmission=0;};
    std::array<Node,vertexCount> nodes{};
    std::array<Face,faceCount> faces{};
    std::array<float,U+1> bottom{};
    static constexpr int index(int u,int v) noexcept{return u*V+((v%V+V)%V);}
    static constexpr int oppositeIndex(int j)noexcept{return (j+V/2)%V;}
    template<class Frame>
    void build(const Frame& shown,float range,const blood::Field& fluid,bool liquid,
               const TemporalAnatomy* temporal=nullptr,float viewportHeight=255.f,float viewportWidth=921.f) noexcept {
        range=std::clamp(range,24.f,144.f);
        viewportHeight=std::clamp(viewportHeight,1.f,1024.f);
        viewportWidth=std::clamp(viewportWidth,1.f,4096.f);
        // The angular lattice is fixed for every frame. Reuse the original
        // float trigonometry at all rings, including opposite-side samples.
        struct Angles {std::array<float,V> cosine{},sine{};};
        static const Angles angles=[] {
            Angles a;
            for(int j=0;j<V;++j){
                const float theta=2.f*3.14159265358979323846f*j/V;
                a.cosine[(size_t)j]=std::cos(theta);
                a.sine[(size_t)j]=std::sin(theta);
            }
            return a;
        }();
        const float cs=std::cos(tilt),sn=std::sin(tilt);
        for(int i=0;i<=U;++i){
            const float u=float(i)/U,L=unit((interpolate(shown,u)+range)/range);
            const auto history=temporal?temporal->sample(u):TemporalAnatomy::Local{};
            // Captain floor lock: temporal anatomy may alter depth, never
            // detach the projected body from the display-range baseline.
            bottom[(size_t)i]=1.f;
            const float h=.5f*L*viewportHeight;
            const float thickness=h*(.88f+.16f*history.focus);
            float lo=1.e9f,hi=-1.e9f,topScale=1.f;
            std::array<float,V> projected{},perspective{};
            for(int j=0;j<V;++j){
                const float cosTheta=angles.cosine[(size_t)j],sinTheta=angles.sine[(size_t)j];
                const float d=.5f+.5f*cosTheta;
                const float displacement=liquid?std::tanh(blood::Field::sample(fluid.displacement(),u,d)*.25f):0.f;
                const float wy=-h*cosTheta;
                // Increase internal radial compliance; the normalized projected
                // top and bottom remain fixed by the existing floor lock.
                const float wz=thickness*sinTheta*(1.f+.18f*displacement);
                const float y=wy*cs-wz*sn,z=wy*sn+wz*cs;
                const float scale=focal/(focal-z);
                auto& n=nodes[(size_t)index(i,j)];
                // Ring-local y is suitable for perspective projection, but
                // not for normals along the frequency axis. Include the
                // actual baseline-anchored centreline in world coordinates.
                // Otherwise neighbouring rings are lit as if their centres
                // all occupied the same horizontal plane.
                n.worldY=(viewportHeight-h)+y;n.worldZ=z;n.z=z;
                projected[j]=y*scale;perspective[j]=scale;
                if(projected[j]<lo){lo=projected[j];topScale=scale;}
                hi=std::max(hi,projected[j]);
            }
            for(int j=0;j<V;++j){
                auto& n=nodes[(size_t)index(i,j)];
                const float t=hi-lo>1.e-6f?unit((projected[j]-lo)/(hi-lo)):0.f;
                // Normalize the projected ring to the authoritative measured
                // top and fixed bottom; perspective affects depth, not dB.
                n.y=std::lerp(1.f-L,1.f,t);
                const float offset=std::clamp((u-.5f)*(perspective[j]-topScale),-.012f*L,.012f*L)*(1.f-smooth(t));
                n.x=unit(u+offset);
            }
        }
        for(int i=0;i<U;++i)for(int j=0;j<V;++j){
            auto& f=faces[(size_t)i*V+j];
            f={index(i,j),index(i+1,j),index(i+1,j+1),index(i,j+1)};
            const auto& a=nodes[(size_t)f.a];const auto& b=nodes[(size_t)f.b];const auto& d=nodes[(size_t)f.d];
            // The actual 3D cross-section, not projected y, supplies normals.
            const float dx=viewportWidth/U,dy=b.worldY-a.worldY,dz=b.worldZ-a.worldZ;
            const float ey=d.worldY-a.worldY,ez=d.worldZ-a.worldZ;
            float nx=dy*ez-dz*ey,ny=-dx*ez,nz=dx*ey;
            const float length=std::sqrt(nx*nx+ny*ny+nz*nz);
            if(length>1.e-8f){nx/=length;ny/=length;nz/=length;}
            f.normalX=nx;f.normalY=ny;f.normalZ=nz;
            f.depth=(a.z+b.z+d.z+nodes[(size_t)f.c].z)*.25f;
            const float u=(i+.5f)/U;
            const float oppositeDepth=.5f+.5f*angles.cosine[(size_t)oppositeIndex(j)];
            f.opposite=liquid?unit(blood::Field::sample(fluid.optics(),u,oppositeDepth)):0.f;
            f.diffuse=unit(-.2f*nx-.7f*ny+.685f*nz);
            f.specular=std::pow(unit(-.11f*nx-.38f*ny+.918f*nz),12.f);
            f.transmission=std::exp(-std::abs(nz)*2.9f);
        }
    }
};
}
