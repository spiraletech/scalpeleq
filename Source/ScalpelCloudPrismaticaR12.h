#pragma once
#include "ScalpelCloudR05.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>
// R12 joined-facet experiment: original R05 RGB, stable interior projection,
// R10 calibrated illumination. All modeled geometry affects color only.
namespace scalpel::prismatica {
struct Pixel {float r=0,g=0,b=0,alpha=0;};
// Shared geometry/illumination contract; pigment is a separate material policy.
struct SurfaceSample {double u=0,depth=0,light=1;float alpha=0;};
inline double unit(double v) noexcept {return std::isfinite(v)?std::clamp(v,0.,1.):0.;}
inline double smooth(double v) noexcept {v=unit(v);return v*v*(3.-2.*v);}
inline double joined(double z) noexcept {const double lo=std::floor(z);return lo+smooth((z-lo-.34)/.32);}
inline double channel(double x,double y,int c) noexcept {
    x=std::clamp(x,0.,96.);y=std::clamp(y,0.,16.);
    const int i=std::min(95,int(x)),j=std::min(15,int(y));
    const auto at=[&](int a,int b){return double((optics::cloudr05::pigment[b*97+a]>>(16-8*c))&255u);};
    return std::lerp(std::lerp(at(i,j),at(i+1,j),x-i),std::lerp(at(i,j+1),at(i+1,j+1),x-i),y-j);
}
struct Frame {
    int width=0,height=0;
    std::vector<double> top,support,slope;
    std::array<std::array<double,16>,96> gain{};
    double interp(const std::vector<double>& a,double u) const noexcept {
        const double p=std::clamp(u*width-.5,0.,double(width-1));const int i=int(p);
        return std::lerp(a[i],a[std::min(i+1,width-1)],p-i);
    }
    template<class SampleTop> void prepare(int w,int h,SampleTop sample) {
        width=std::max(1,w);height=std::max(1,h);
        top.resize(width);support.resize(width);slope.resize(width);
        for(int x=0;x<width;++x)top[x]=unit(sample((x+.5)/width));
        const double sigma=width*.012;const int radius=int(4*sigma+.5);
        std::vector<double> kernel(2*radius+1);double sum=0;
        for(int k=-radius;k<=radius;++k){const double q=k/sigma;sum+=(kernel[k+radius]=std::exp(-.5*q*q));}
        for(auto& k:kernel)k/=sum;
        for(int x=0;x<width;++x){double s=0;for(int k=-radius;k<=radius;++k)s+=kernel[k+radius]*top[std::clamp(x+k,0,width-1)];support[x]=s;}
        for(int x=0;x<width;++x){const int a=std::max(0,x-1),b=std::min(width-1,x+1);slope[x]=b>a?(support[b]-support[a])*width/(b-a):0.;}
        const double lightNorm=std::sqrt(.38*.38+.50*.50+.78*.78);
        const double lx=-.38/lightNorm,ly=-.50/lightNorm,lz=.78/lightNorm;
        const double hn=std::sqrt(lx*lx+ly*ly+(lz+1)*(lz+1));
        for(int i=0;i<96;++i)for(int j=0;j<16;++j){
            const double df=(j+.5)/16.,s=interp(slope,(i+.5)/96.);
            const double cross=std::sqrt(std::max(.01,1-(2*df-1)*(2*df-1))),g=-2*(2*df-1)/cross;
            const double zy=.22*g,zx=.22*(-s*cross+g*s*(df-1))*height/width;
            const double norm=std::sqrt(zx*zx+zy*zy+1),nx=-zx/norm,ny=-zy/norm,nz=1/norm;
            const double di=unit(nx*lx+ny*ly+nz*lz),sp=std::pow(std::max(0.,(nx*lx+ny*ly+nz*(lz+1))/hn),18);
            gain[i][j]=std::clamp(1.-.11598081839206073+.3085485905429751*(di-.65)+.08125302761408412*sp+.18*(df-.5),.78,1.22);
        }
    }
    SurfaceSample sample(int x,int y) const noexcept {
        const double u=(x+.5)/width,v=(y+.5)/height,t=top[x],level=1-t;
        if(level<=0||v<t)return {};
        const double raw=unit((v-t)/std::max(level,1e-9)),stable=unit((v-support[x])/std::max(1-support[x],1e-9));
        const double a=.85*smooth(raw/.22),d=raw*(1-a)+stable*a;
        const double px=u*96,py=d*16;
        return {u,d,gain[std::min(95,int(px))][std::min(15,int(py))],float(smooth(level/.035))};
    }
    // CLOUD retains its original R05 pigment and R12 illumination arithmetic.
    Pixel render(int x,int y) const noexcept {
        const auto s=sample(x,y);
        if(s.alpha<=0.f)return {};
        const double px=s.u*96,py=s.depth*16,qx=joined(px),qy=joined(py);
        const double light=s.light;
        auto c=[&](int k){return float(unit((.2*channel(px,py,k)+.8*channel(qx,qy,k))*light/255.));};
        return {c(0),c(1),c(2),s.alpha};
    }
    // R05 candidate: remove joined-cell smudging and lower optical shadow
    // without repainting the native pigment or changing measured coverage.
    Pixel renderClean(int x,int y) const noexcept {
        const auto s=sample(x,y);
        if(s.alpha<=0.f)return {};
        const double lower=smooth((s.depth-.50)/.22);
        const double px=s.u*96,py=s.depth*16;
        const double light=std::lerp(std::clamp(s.light,.92,1.12),1.,lower);
        auto c=[&](int k){
            const double base=channel(px,py,k);
            // Smooth local pigment variations only in the lower body.
            const double neighbors=(channel(px-1.5,py,k)+2*base+channel(px+1.5,py,k))*.25;
            return float(unit(std::lerp(base,neighbors,.60*lower)*light/255.));
        };
        return {c(0),c(1),c(2),s.alpha};
    }
    // REACTIVE consumes the same surface geometry but supplies its own pigment.
    // The shade callback receives depth and illumination; it cannot move coverage.
    template<class Shade> Pixel renderWith(int x,int y,Shade shade) const noexcept {
        const auto s=sample(x,y);
        if(s.alpha<=0.f)return {};
        const auto c=shade(s);
        return {c.r,c.g,c.b,s.alpha};
    }
};
}
