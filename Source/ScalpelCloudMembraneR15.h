#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
// CLOUD R15: fixed, highlight-only chromatic membrane. No directional
// lighting, shadow map, gray pigment, dynamic allocations or depth simulation.
// Exact graph coverage is still supplied by the measured contour/path.
namespace scalpel::cloudmembrane {
inline constexpr int width=480,height=96,depthSteps=64;
struct RGB{float r,g,b;};
inline float unit(float v) noexcept {return std::clamp(v,0.f,1.f);}
inline RGB mix(RGB a,RGB b,float t) noexcept {
    return {std::lerp(a.r,b.r,t),std::lerp(a.g,b.g,t),std::lerp(a.b,b.b,t)};
}
inline RGB unpack(std::uint32_t rgb) noexcept {
    return {float((rgb>>16)&255u)/255.f,float((rgb>>8)&255u)/255.f,float(rgb&255u)/255.f};
}
inline std::uint32_t pack(RGB c) noexcept {
    auto byte=[](float x){return std::uint32_t(unit(x)*255.f+.5f);};
    return 0xff000000u|(byte(c.r)<<16)|(byte(c.g)<<8)|byte(c.b);
}
// Continuous rose/lilac/ice family; remove baked neutral and dark streaks.
// Volume is communicated by positive, smooth membrane highlights only.
inline RGB pigment(float u) noexcept {
    constexpr std::array<std::uint32_t,6> anchors{0xc393c6,0xd18ca7,0xb09bd5,0x96a9dc,0x9abfe3,0xb2cbe9};
    const float p=unit(u)*5.f;const int i=std::min(4,int(p));const float t=p-i;
    return mix(unpack(anchors[i]),unpack(anchors[i+1]),t*t*(3.f-2.f*t));
}
inline RGB shade(float u,float depth,float resonance=0.f) noexcept {
    const float d=unit(depth),arch=4.f*d*(1.f-d);
    // Broad inflated surface and narrow positive rim. Never darken pigment.
    const float rim=(1.f-d)*(1.f-d)*(1.f-d)*(1.f-d);
    const float balloon=1.f-.32f*unit(u);
    const float highlight=unit(.22f*arch*balloon+.09f*rim+.10f*unit(resonance)*arch);
    return mix(pigment(u),RGB{.98f,.96f,1.f},highlight);
}
inline const auto& palette() noexcept {
    static const auto table=[]{
        std::array<std::array<std::uint32_t,depthSteps>,width> out{};
        for(int x=0;x<width;++x)for(int d=0;d<depthSteps;++d)
            out[x][d]=pack(shade((x+.5f)/width,float(d)/(depthSteps-1)));
        return out;
    }();
    return table;
}
inline int firstRow(float top) noexcept {
    if(!std::isfinite(top)||top>=1.f)return height;
    return std::clamp(int(std::floor(unit(top)*height)),0,height-1);
}
inline int depthIndex(float top,int y) noexcept {
    const float level=std::max(1.f-unit(top),1.e-6f);
    return std::clamp(int(unit(((y+.5f)/height-unit(top))/level)*(depthSteps-1)+.5f),0,depthSteps-1);
}
}
