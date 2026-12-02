#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace scalpel::psionic {
struct Pixel { float r,g,b,alpha; };
inline constexpr int columns=112, layers=23;
inline double unit(double x) noexcept {return std::isfinite(x)?std::clamp(x,0.,1.):0.;}
inline double smooth(double x) noexcept {x=unit(x);return x*x*(3.-2.*x);}
inline double bell(double x) noexcept {return std::exp(-x*x);}
// Exact R04 material function; normalized frequency and depth only.
// Geometry and spectral data are owned by the existing measured clip.
inline Pixel render(double u,double depth,double level) noexcept {
    if(!std::isfinite(level)||level<=0.)return {};
    u=unit(u);depth=unit(depth);
    constexpr double pi=3.14159265358979323846;
    const double interior=std::sin(pi*depth);
    const double v=unit(depth+.025*std::sin(2*pi*(u*4.1+.13))*interior);
    const double uf=unit(u+.002*std::sin(depth*pi*2));
    const double q=(std::min(double(columns-1),std::floor(uf*columns))+.5)/columns;
    const double k=(std::min(double(layers-1),std::floor(v*layers))+.5)/layers;
    const double f=.84*k+.16*v;
    const double fine=.94+.055*std::cos(2*pi*(q*8.3+.21*std::sin(q*20)))+.02*std::cos(2*pi*q*31);
    double light=(.13+.40*bell((f-.27)/.18)+.13*bell((f-.53)/.13))*fine;
    const double cq=std::cos(q*17);
    light+=.12*bell((f-.39)/.12)*(.65+.35*cq*cq);
    light+=.105*bell((f-(.43+.045*std::sin(q*17)))/.055);
    light+=.07*bell((f-.84)/.055);
    light*=.94+.06*std::cos(2*pi*q*12);
    const double join=std::max(unit(1-std::abs(uf*columns-std::round(uf*columns))/.045),unit(1-std::abs(v*layers-std::round(v*layers))/.045));
    light*=1-.10*join*interior*unit(u/.02)*unit((1-u)/.02);
    constexpr std::array<std::array<int,3>,5> palette{{{19,12,28},{47,29,70},{81,48,120},{137,100,178},{205,186,236}}};
    const double p=unit(light)*4;const int i=std::min(3,int(p));const double t=p-i;
    const auto c=[&](int ch){return float((palette[i][ch]*(1-t)+palette[i+1][ch]*t)/255.);};
    return {c(0),c(1),c(2),float(.94*smooth(level/.035))};
}
// Only PHANTOM + X-RAY; heat takes priority and CLOUD remains independent.
inline bool selected(bool xray,bool heat,bool cloud,int material,int companion) noexcept {
    return xray&&!heat&&!cloud&&material==0&&companion==0;
}
}
