#pragma once
// WP09D: native reconstruction against LAB-109 and R98 visual specimens.
// No GPU, audio DSP, or claim of recovering the missing original renderer.
#include "ScalpelBlackBlood.h"
#include <array>
#include <algorithm>
#include <cmath>
namespace scalpel::optics {
using blood::RGB;
using blood::unit;
using blood::smooth;
using blood::mix;
inline constexpr int columns=96, layers=16; // 1536 connected quads / 3072 triangles
inline RGB rgb(unsigned c) noexcept {return {float((c>>16)&255)/255.f,float((c>>8)&255)/255.f,float(c&255)/255.f};}
template<size_t N> inline RGB ramp(const std::array<unsigned,N>& stops,float u) noexcept {
    const float p=unit(u)*float(N-1);const int i=std::min((int)N-2,(int)p);
    return mix(rgb(stops[(size_t)i]),rgb(stops[(size_t)i+1]),smooth(p-i));
}
inline RGB fusion(float u) noexcept {
    // R98 frequency-locked red / amber / green / cyan / blue / violet / rose.
    return ramp(std::array<unsigned,7>{0xbc202a,0xd48631,0x559d64,0x43a5a9,0x426aa9,0x9061b1,0xcb779b},u);
}
inline RGB thermal(float energy) noexcept {
    // R98 thermal: quiet purple, red mid-body, amber-gold high energy.
    return ramp(std::array<unsigned,5>{0x201526,0x57304f,0xa43a40,0xdb8154,0xeac997},energy);
}
inline RGB anatomical(float u) noexcept {
    // LAB-109 screenshot: violet left, local crimson bass, neutral silver upper mids.
    constexpr std::array<unsigned,8> stops{0x8a7995,0xa05364,0x914653,0x726276,0x8d8e9a,0x89969b,0x869298,0x949da4};
    return ramp(stops,u);
}
inline RGB scale(RGB c,float n) noexcept {return {unit(c.r*n),unit(c.g*n),unit(c.b*n)};}
inline float interpolate(const auto& frame,float u) noexcept {
    const float p=std::clamp(u*(float)frame.size()-.5f,0.f,(float)frame.size()-1);
    const int i=(int)p;return std::lerp(frame[(size_t)i],frame[(size_t)std::min(i+1,(int)frame.size()-1)],p-i);
}
struct Vertex {float x=0,y=1,z=0;};
struct Cell {RGB colour{};float opacity=0;};
struct Mesh {
    std::array<Vertex,(columns+1)*(layers+1)> vertices{};
    std::array<Cell,columns*layers> cells{};
    Vertex& vertex(int x,int y) noexcept{return vertices[(size_t)y*(columns+1)+x];}
    const Vertex& vertex(int x,int y) const noexcept{return vertices[(size_t)y*(columns+1)+x];}
    const Cell& cell(int x,int y) const noexcept{return cells[(size_t)y*columns+x];}
    template<class Frame>
    void build(const Frame& shown,const Frame& measured,float range,const blood::Field& fluid,bool liquid,bool heat,int mode) noexcept {
        constexpr float pi=3.14159265359f;
        const auto height=[&](float u){return unit((interpolate(shown,u)+range)/range);};
        for(int x=0;x<=columns;++x){
            const float u=float(x)/columns,L=height(u);
            const float left=height(std::max(0.f,u-1.f/columns)),right=height(std::min(1.f,u+1.f/columns));
            const float curl=std::clamp((left+right-2*L)*18.f,-1.f,1.f);
            const float recess=L*(.035f+.10f*smooth(std::abs(curl)));
            for(int y=0;y<=layers;++y){
                const float d=float(y)/layers,arch=(y==0||y==layers)?0.f:std::max(0.f,std::sin(pi*d));
                const float motion=liquid?std::tanh(blood::Field::sample(fluid.displacement(),u,d)*.25f):0.f;
                // Shared vertices. Depth is an inflated cross-section, not a stack of lines.
                // Top edge remains anchored to measured contour; lower edge hangs above floor.
                const float z=L*arch*(.42f+.06f*curl+.05f*motion);
                const float lateral=.012f*arch*L*(1.f-2.f*u)+.005f*arch*motion*L;
                const float body=std::lerp(1.f-L,1.f-recess,d);
                vertex(x,y)={unit(u+lateral),unit(body+.035f*z*curl),z};
            }
        }
        for(int y=0;y<layers;++y)for(int x=0;x<columns;++x){
            const float u=(x+.5f)/columns,d=(y+.5f)/layers,L=height(u);
            const auto& a=vertex(x,y);const auto& b=vertex(x+1,y);const auto& c=vertex(x,y+1);
            const float dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z;
            const float ex=c.x-a.x,ey=c.y-a.y,ez=c.z-a.z;
            float nx=dy*ez-dz*ey,ny=dz*ex-dx*ez,nz=dx*ey-dy*ex;
            const float norm=std::sqrt(nx*nx+ny*ny+nz*nz);
            if(norm>1.e-10f){nx/=norm;ny/=norm;nz/=norm;}
            const float light=unit(-.28f*nx-.48f*ny+.83f*nz);
            const float shoulder=std::sin(pi*d);
            const float rear=1.f-smooth((d-.58f)/.42f);
            const float energy=unit((interpolate(measured,u)+60.f)/60.f);
            const float local=liquid?blood::Field::sample(fluid.optics(),u,d):0.f;
            const float presence=smooth(L/.035f);
            // Broad diffuse silver ridge, dark rear, bounded Fresnel shoulder.
            const float radiance=presence*(.22f+.56f*shoulder*rear+.19f*light+.09f*local);
            auto base=anatomical(u);
            if(mode==1)base=mix(base,fusion(u),.27f);
            if(mode==3)base=mix(base,rgb(0x7eaca0),.24f);
            if(heat||mode==2)base=mix(base,thermal(unit(.19f+.94f*energy-.29f*d)),(mode==2?.82f:.62f)*smooth(energy/.12f));
            auto colour=scale(base,radiance);
            cells[(size_t)y*columns+x]={colour,presence*(.90f-.13f*d)};
        }
    }
};
inline RGB surface(float u,float d,float energy,int mode,bool heat,bool liquid,const blood::Field& field) noexcept {
    constexpr float pi=3.14159265359f;
    const float local=liquid?blood::Field::sample(field.optics(),u,d):0.f;
    const float displacement=liquid?blood::Field::sample(field.displacement(),u,d):0.f;
    const float curve=std::sin(pi*d);
    const float glint=std::pow(unit(.5f+.5f*std::cos(pi*(d-.22f)+.30f*displacement)),8.f);
    const float ridges=std::pow(.5f+.5f*std::cos(2.f*pi*(24.f*d+.07f*displacement)),12.f);
    const float layer=(mode==3?.22f:.065f)*ridges*std::exp(-2.3f*d);
    const float light=.16f+.35f*std::exp(-2.8f*d)+.19f*glint+.10f*local+layer;
    RGB pigment=rgb(0x53555a);
    if(mode==1)pigment=mix(rgb(0x77777d),fusion(u),.45f);
    if(mode==3)pigment=rgb(0x72978a);
    if(heat||mode==2){
        const auto warm=thermal(unit(.20f+.93f*energy-.48f*d));
        // Thermal color is a material pigment, not an opaque layer on top.
        pigment=mix(pigment,warm,mode==2?.95f:.88f*smooth(energy/.15f));
        return scale(pigment,.64f+.36f*glint+.05f*curve);
    }
    return scale(pigment,light*(.55f+.45f*smooth(energy/.12f)));
}
inline RGB rim(float u,float energy,int mode,bool heat,bool xray) noexcept {
    if(xray)return rgb(0xb8bcc0);
    if(heat||mode==2)return mix(rgb(0xa5829a),rgb(0xe9c891),smooth(energy/.2f));
    if(mode==1)return fusion(u);
    if(mode==3)return rgb(0xa0c3b5);
    return rgb(0xc0c2c5);
}
// Bounded projected triangle rasterizer. Shared edges, no allocations, no GPU.
// The bitmap callback owns the pixel storage and clips to actual FFT geometry.
template<class Put>
inline void triangle(Vertex a,Vertex b,Vertex c,int width,int height,Cell material,Put&& put) noexcept {
    a.x*=width;b.x*=width;c.x*=width;a.y*=height;b.y*=height;c.y*=height;
    const auto edge=[](Vertex p,Vertex q,float x,float y){return (q.x-p.x)*(y-p.y)-(q.y-p.y)*(x-p.x);};
    const float area=edge(a,b,c.x,c.y);if(std::abs(area)<1.e-7f||material.opacity<=0)return;
    const float sign=area>0?1.f:-1.f;
    const int x0=std::clamp((int)std::floor(std::min({a.x,b.x,c.x})),0,width-1);
    const int x1=std::clamp((int)std::ceil(std::max({a.x,b.x,c.x})),0,width-1);
    const int y0=std::clamp((int)std::floor(std::min({a.y,b.y,c.y})),0,height-1);
    const int y1=std::clamp((int)std::ceil(std::max({a.y,b.y,c.y})),0,height-1);
    for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
        const float px=x+.5f,py=y+.5f;
        if(sign*edge(a,b,px,py)>=-1.e-5f&&sign*edge(b,c,px,py)>=-1.e-5f&&sign*edge(c,a,px,py)>=-1.e-5f)put(x,y,material);
    }
}
}
