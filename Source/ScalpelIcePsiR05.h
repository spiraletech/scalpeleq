#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
// WP09D.62C — ICE PSI R05. Captain-approved 62/63/66/84 calibration.
// Port of the interactive R05 material equations. Only GLACIER+X-RAY.
// All coordinates describe display material; no FFT or DSP modifications.
namespace scalpel::icepsi {
inline constexpr double softness=.62, frost=.63, psi=.66, shade=.84;
inline constexpr int columns=40,layers=6,particles=185;
struct Pixel {float r=0,g=0,b=0,alpha=0;};
inline double unit(double v) noexcept {return std::isfinite(v)?std::clamp(v,0.,1.):0.;}
inline double smooth(double v) noexcept {v=unit(v);return v*v*(3.-2.*v);}
inline bool selected(bool xray,bool heat,bool cloud,int material) noexcept {
    return xray&&!heat&&!cloud&&material==3;
}
// Exact R05 facet-center RGB equation from the approved interactive study.
inline Pixel body(double u,double depth,double level) noexcept {
    if(!std::isfinite(level)||level<=0.||!std::isfinite(depth)||depth<0.||depth>1.)return {};
    const int i=std::min(columns-1,int(unit(u)*columns));
    const int j=std::min(layers-1,int(unit(depth)*layers));
    u=(i+.5)/columns;const double d=(j+.5)/layers;
    const double shoulder=std::exp(-std::pow((d-.32)/(.19+softness*.2),2));
    const double facet=.93+.07*std::cos(u*48+d*4+i*.24);
    const double l=unit((.13+.65*shoulder+.13*(1-d))*facet*(1-.29*shade*d));
    const double t=psi*std::exp(-std::pow((d-.57)/.25,2))*(.5+.5*std::sin(u*24));
    const auto c=[](double x){return float(std::round(std::clamp(x,0.,255.))/255.);};
    return {c(18+148*l+36*t),c(32+158*l-12*t),c(47+160*l+32*t),float(.94*smooth(level/.035))};
}
// Reference-space frost points: exact sequence, square sizes, pigment and
// opacity from R05. Project the depth into the *current* measured contour.
// The 302x156 reference coordinate lattice is independent of editor size.
struct Dot {double x=0,y=0,size=0,opacity=0;bool lavender=false;};
struct FrostColumn {
    std::array<Dot,particles> dots{};std::size_t count=0;
    Pixel apply(Pixel p,double v) const noexcept {
        if(p.alpha<=0.f)return p;
        const double y=13.+156.*v;
        for(std::size_t i=0;i<count;++i){
            const auto& a=dots[i];
            if(y<a.y||y>=a.y+a.size)continue;
            const float k=float(a.opacity);
            p.r=std::lerp(p.r,(a.lavender?192.f:175.f)/255.f,k);
            p.g=std::lerp(p.g,(a.lavender?178.f:212.f)/255.f,k);
            p.b=std::lerp(p.b,(a.lavender?220.f:225.f)/255.f,k);
        }
        return p;
    }
};
struct FrostField {
    std::array<Dot,particles> dots{};
    template<class SampleLevel> void prepare(SampleLevel sample) noexcept {
        for(int i=0;i<particles;++i){
            const double position=std::fmod(i*73.17,300.);
            const double d=.12+std::fmod(i*31.73,76.)/100.;
            const double level=unit(sample(position/302.));
            const double y=169.-156.*level*(1.-d);
            const bool large=i%13==0;
            dots[(std::size_t)i]={26.+std::floor(position/1.6)*1.6,
                std::floor(y/1.6)*1.6,large?2.4:1.25,
                level>0.?frost*(large?.64:.28):0.,i%7==0};
        }
    }
    FrostColumn column(double u) const noexcept {
        FrostColumn c;
        const double x=26.+302.*unit(u);
        for(const auto& d:dots)
            if(d.opacity>0.&&x>=d.x&&x<d.x+d.size)c.dots[c.count++]=d;
        return c;
    }
};
}
