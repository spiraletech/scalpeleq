#pragma once
#include "ScalpelBlackBlood.h"
#include <cmath>
// WP09D.63B — BASIC R01. Approved 49/72/85 calibration.
// Fixed graph-space color field, clipped by existing measured spectrum.
// No frost, mesh, refraction, particles, temporal or audio dependence.
namespace scalpel::basic {
using blood::RGB;
using blood::unit;
using blood::mix;
inline constexpr float warmth=.49f, shading=.72f, softness=.85f;
inline RGB rgb(int r,int g,int b) noexcept {return {r/255.f,g/255.f,b/255.f};}
inline RGB calibrated(RGB a,RGB b,float t) noexcept {
    const auto c=mix(a,b,t);
    return {std::round(c.r*255.f)/255.f,std::round(c.g*255.f)/255.f,std::round(c.b*255.f)/255.f};
}
inline RGB cream() noexcept {return calibrated(rgb(207,209,211),rgb(234,219,185),warmth);}
inline RGB mid() noexcept {return calibrated(rgb(125,129,134),rgb(165,151,126),warmth);}
inline RGB floor() noexcept {return calibrated(rgb(78,79,80),rgb(17,18,20),shading);}
inline constexpr float shoulder=.15f+.25f*softness;
inline RGB gradient(float t) noexcept {
    t=unit(t);
    if(t<=shoulder)return cream();
    if(t<=.65f)return mix(cream(),mid(),(t-shoulder)/(.65f-shoulder));
    return mix(mid(),floor(),(t-.65f)/.35f);
}
inline RGB surface(float u,float v) noexcept {
    u=unit(u);v=unit(v);
    // The approved SVG's rectangle spans y=26..176, graph y=14..176.
    // Project its diagonal gradient in normalized object-bounding-box space.
    const float y=(14.f+162.f*v-26.f)/150.f;
    auto c=gradient((.15f*u+y)/1.0225f);
    // Default horizontal SVG side tint, interpolated in premultiplied alpha.
    if(u<=.60f)return mix(c,rgb(238,226,202),.09f*(1.f-u/.60f));
    return mix(c,rgb(41,42,44),.20f*(u-.60f)/.40f);
}
}
