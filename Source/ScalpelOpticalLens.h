#pragma once
// WP09D: native reconstruction against LAB-109 and R98 visual specimens.
// No GPU, audio DSP, or claim of recovering the missing original renderer.
#include "ScalpelBlackBlood.h"
#include "ScalpelTemporalAnatomy.h"
#include "ScalpelCloudR05.h"
#include "SurgerySynesthesia.h"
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
    // WP09D.2: reference-calibrated pigment anchors, nonuniform log-frequency
    // coordinates. These are new fitted parameters, not original LAB-109 code.
    constexpr std::array<float,10> positions{0.f,.10f,.18f,.25f,.36f,.50f,.63f,.76f,.89f,1.f};
    constexpr std::array<unsigned,10> stops{0x90849e,0x94657f,0x8f4b62,0x966e89,0x8f8ba3,0x9a9fab,0x878f96,0x99a3a9,0x959fa6,0x9da6ac};
    u=unit(u);
    const auto i=(size_t)std::clamp((int)(std::upper_bound(positions.begin(),positions.end(),u)-positions.begin())-1,0,8);
    return mix(rgb(stops[i]),rgb(stops[i+1]),smooth((u-positions[i])/(positions[i+1]-positions[i])));
}
// One companion pigment for both the wrapped faces and narrow-peak/floor
// fallback. GLACIER has its own cold blue pigment, independent of the
// anatomical, thermal and synesthetic palettes.
inline RGB xrayPigment(float u,int material) noexcept {
    if(material==3)return rgb(0x83b4c8); // GLACIER, legacy slot 3
    const auto base=anatomical(u);
    return material==1?mix(base,fusion(u),.40f):base;
}
// WP09D.33: material identity shared by the actual planar and wrapped
// renderers. Compute the chromatic field once per frame, not per pixel.
// SYNESTHESIA is an internal perceptual component, not a new selector.
struct MaterialContext {
    static constexpr int samples=97;
    bool phantom=false,adaptiveFusion=false;
    std::array<RGB,samples> pigment{};
    std::array<float,samples> illumination{};
    static constexpr float neutralMix=.13f;
    void prepare(int selected,const surgery::weather::Meaning& meaning) noexcept {
        phantom=selected==0;adaptiveFusion=selected==1;
        for(int i=0;i<samples;++i){
            const float u=float(i)/(samples-1);
            const float local=unit(surgery::synesthesia::localEnergy(meaning,u));
            // Shared acoustic interpretation for thermal and volumetric
            // lighting, independent of the primary pigment. A scalar
            // attenuation cannot replace the calibrated thermal hue or
            // push RGB channels into saturation. No geometry modulation.
            const float accent=unit(.65f*local+.20f*unit(meaning.crest)+.15f*unit(meaning.flux));
            illumination[(size_t)i]=.82f+.18f*accent;
            if(!adaptiveFusion)continue;
            // REACTIVE alone owns this feature-to-hue mapping. No violet
            // stops, PHANTOM pigment, or fixed seven-band rainbow.
            // The continuous position follows spectral balance, local
            // energy and transient features, not a fabricated note or key.
            const float position=unit(.44f+.44f*(u-.5f)+.36f*(local-meaning.level)
                +.62f*(unit(meaning.centroid)-.5f)+.12f*unit(meaning.crest)
                +.10f*unit(meaning.flux));
            const auto perceived=ramp(std::array<unsigned,5>{
                0x2859b4,0x219bc5,0x38c4ac,0xf0b54e,0xe97b4f},position);
            pigment[(size_t)i]=mix(perceived,rgb(0x808080),neutralMix);
        }
    }
    float lightAt(float u)const noexcept{
        const float p=unit(u)*(samples-1);const int i=(int)p;
        return std::lerp(illumination[(size_t)i],illumination[(size_t)std::min(i+1,samples-1)],p-i);
    }
    RGB fusionAt(float u)const noexcept{
        const float p=unit(u)*(samples-1);const int i=(int)p;
        return mix(pigment[(size_t)i],pigment[(size_t)std::min(i+1,samples-1)],p-i);
    }
};
inline RGB primaryPigment(float u,int material,const MaterialContext* context=nullptr)noexcept{
    if(context&&context->adaptiveFusion&&material==1)return context->fusionAt(u);
    if(context&&context->phantom&&material==0){
        const auto a=anatomical(u);
        const float l=.2126f*a.r+.7152f*a.g+.0722f*a.b;
        return {l*.80f,l*.43f,l*1.12f}; // PHANTOM: muted violet, not neutral graphite
    }
    return xrayPigment(u,material);
}
// BLACK BLOOD optical response. Compress the field's display-only
// reflectance transfer, not its energy state or measured spectrum.
// Zero local optical memory contributes exactly zero light.
inline float liquidReflectance(float optical) noexcept {
    return .32f*std::sqrt(unit(optical));
}
// Mechanical resonance: increase sensitivity to actual field displacement,
// not the underlying spring energy. Keep the certified +/-18% radius cap.
// Zero or invalid displacement cannot create autonomous movement.
inline float liquidRadialScale(float displacement) noexcept {
    if(!std::isfinite(displacement))return 1.f;
    return 1.f+.18f*std::tanh(1.75f*displacement);
}
inline RGB scale(RGB c,float n) noexcept {return {unit(c.r*n),unit(c.g*n),unit(c.b*n)};}
// GLACIER R01 — approved ice material study. Depth is normalized within
// the existing measured silhouette; no new geometry or autonomous motion.
// Soft ice layers and two restrained internal crystalline reflections.
inline RGB glacierSurface(float u,float depth,float energy) noexcept {
    depth=unit(depth);u=unit(u);energy=unit(energy);
    constexpr std::array<unsigned,4> ice{0xd8f4ff,0x83b4c8,0x3c647c,0x142730};
    // Broad tonal transition, blended fine facets rather than grid lines.
    const float layer=(std::min(19.f,std::floor(depth*20.f))+.5f)/20.f;
    const float d=std::lerp(depth,layer,.35f);
    auto colour=ramp(ice,unit(.10f+.90f*d));
    const float tilt=.035f*std::sin(9.f*u);
    const float q=(depth-.31f-tilt)/.095f;
    const float glint=std::exp(-q*q);
    const float q2=(depth-.63f+.5f*tilt)/.046f;
    const float inner=std::exp(-q2*q2);
    const float strength=.55f+.45f*smooth(energy/.35f);
    colour=mix(colour,rgb(ice[0]),.22f*glint*strength);
    colour=mix(colour,rgb(ice[1]),.12f*inner*strength);
    // Silence remains handled by the measured coverage; no white fill.
    return scale(colour,.76f+.24f*strength);
}

// Apply measured-feature illumination once to a finished pigment, after
// depth/refraction and thermal hue mapping. Preserve alpha and silhouette.
// Restrict the effect to HEAT MAP or X-RAY; planar nonthermal materials
// retain their own identity and LIQUID retains its mechanical field.
inline RGB interpretedLight(RGB c,float depth,float light,bool xray,bool heat) noexcept{
    if(!xray&&!heat)return c;
    const float influence=xray?.35f+.65f*unit(depth):.75f;
    return scale(c,std::lerp(1.f,std::clamp(light,.82f,1.f),influence));
}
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
    void build(const Frame& shown,const Frame& measured,float range,const blood::Field& fluid,bool liquid,bool heat,int mode,float aspect=2.05f,const TemporalAnatomy* temporal=nullptr) noexcept {
        constexpr float pi=3.14159265359f;
        aspect=std::clamp(aspect,1.f,8.f);
        const auto height=[&](float u){return unit((interpolate(shown,u)+range)/range);};
        for(int x=0;x<=columns;++x){
            const float u=float(x)/columns,L=height(u);
            const float left=height(std::max(0.f,u-1.f/columns)),right=height(std::min(1.f,u+1.f/columns));
            const float curl=std::clamp((left+right-2*L)*18.f,-1.f,1.f);
            const auto history=temporal?temporal->sample(u):TemporalAnatomy::Local{};
            const float tension=history.focus*(.06f+.04f*history.fast);
            // Preserve interior curvature, but never lift the outer floor.
            for(int y=0;y<=layers;++y){
                const float d=float(y)/layers,arch=(y==0||y==layers)?0.f:std::max(0.f,std::sin(pi*d));
                const float motion=liquid?std::tanh(blood::Field::sample(fluid.displacement(),u,d)*.25f):0.f;
                // Shared vertices. Depth is an inflated cross-section, not a stack of lines.
                // Top edge remains anchored to measured contour; lower edge stays on the floor.
                const float z=L*arch*(.42f+.06f*curl+.05f*motion+tension);
                const float lateral=.012f*arch*L*(1.f-2.f*u)+.005f*arch*motion*L;
                const float body=std::lerp(1.f-L,1.f,d);
                vertex(x,y)={unit(u+lateral),unit(body+.035f*z*curl),z};
            }
        }
        for(int y=0;y<layers;++y)for(int x=0;x<columns;++x){
            const float u=(x+.5f)/columns,d=(y+.5f)/layers,L=height(u);
            const auto& a=vertex(x,y);const auto& b=vertex(x+1,y);const auto& c=vertex(x,y+1);
            // Normals operate in physical viewport proportions, not a square
            // coordinate field that changes shading as the graph widens.
            const float dx=(b.x-a.x)*aspect,dy=b.y-a.y,dz=b.z-a.z;
            const float ex=(c.x-a.x)*aspect,ey=c.y-a.y,ez=c.z-a.z;
            float nx=dy*ez-dz*ey,ny=dz*ex-dx*ez,nz=dx*ey-dy*ex;
            const float norm=std::sqrt(nx*nx+ny*ny+nz*nz);
            if(norm>1.e-10f){nx/=norm;ny/=norm;nz/=norm;}
            const float light=unit(-.28f*nx-.48f*ny+.83f*nz);
            const float bass=1.f-smooth((u-.22f)/.20f);
            const auto history=temporal?temporal->sample(u):TemporalAnatomy::Local{};
            // The remembered material refracts deeper after sustained energy.
            // Local salience raises the broad reflection without changing FFT y.
            const float q=(d-(.43f+.05f*history.context-.035f*history.focus))/.27f;
            const float reflection=std::exp(-q*q);
            const float broad=std::lerp(.43f+.61f*reflection,.90f+.10f*reflection,bass);
            const float rear=1.f-(.48f-.26f*bass)*smooth((d-.56f)/.44f);
            const float energy=unit((interpolate(measured,u)+60.f)/60.f);
            const float local=liquid?blood::Field::sample(fluid.optics(),u,d):0.f;
            const float presence=smooth(L/.035f);
            // Broad diffuse silver ridge, dark rear, bounded Fresnel shoulder.
            const float radiance=presence*(broad*rear*(.88f+.19f*light)*history.gain+.09f*local+.12f*history.focus*reflection);
            auto base=anatomical(u);
            if(mode==1)base=mix(base,fusion(u),.27f);
            if(mode==3)base=glacierSurface(u,d,energy);
            if(heat||mode==2)base=mix(base,thermal(unit(.19f+.94f*energy-.29f*d)),(mode==2?.82f:.62f)*smooth(energy/.12f));
            auto colour=scale(base,radiance);
            cells[(size_t)y*columns+x]={colour,presence*(.96f-.10f*d)};
        }
    }
};
inline RGB surface(float u,float d,float energy,int mode,bool heat,bool liquid,const blood::Field& field,const TemporalAnatomy* temporal=nullptr,const MaterialContext* context=nullptr) noexcept {
    constexpr float pi=3.14159265359f;
    // PHANTOM: deep violet matte body, no fluid ridge or glint layer.
    if(context&&context->phantom&&!heat&&!liquid&&mode==0){
        const float diffuse=.27f+.50f*std::exp(-2.6f*d);
        const auto native=scale(primaryPigment(u,0,context),diffuse*(.55f+.45f*smooth(energy/.12f)));
        const float attenuation=.12f*4.f*d*(1.f-d)*smooth(energy/.12f);
        return scale(native,1.f-attenuation);
    }
    if(mode==3&&!heat)return glacierSurface(u,d,energy);
    const float local=liquid?blood::Field::sample(field.optics(),u,d):0.f;
    const float displacement=liquid?blood::Field::sample(field.displacement(),u,d):0.f;
    const auto history=temporal?temporal->sample(u):TemporalAnatomy::Local{};
    const float curve=std::sin(pi*d);
    const float glint=std::pow(unit(.5f+.5f*std::cos(pi*(d-.22f)+.30f*displacement)),8.f);
    const float ridges=std::pow(.5f+.5f*std::cos(2.f*pi*(24.f*d+.07f*displacement)),12.f);
    const float layer=.065f*ridges*std::exp(-2.3f*d);
    const float light=(.16f+.35f*std::exp(-2.8f*d)+.19f*glint +liquidReflectance(local)+layer)*history.gain+.08f*history.focus*glint;
    RGB pigment=rgb(0x53555a);
    if(mode==1)pigment=context&&context->adaptiveFusion?context->fusionAt(u):mix(rgb(0x77777d),fusion(u),.45f);
    if(mode==3)pigment=rgb(0x83b4c8);
    if(heat||mode==2){
        const auto warm=thermal(unit(.20f+.93f*energy-.48f*d));
        // Thermal color is a material pigment, not an opaque layer on top.
        pigment=mix(pigment,warm,mode==2?.95f:.88f*smooth(energy/.15f));
        return scale(pigment,.64f+.36f*glint+.05f*curve);
    }
    return scale(pigment,light*(.55f+.45f*smooth(energy/.12f)));
}
// Apply thermal pigment to the actual subpixel material coverage. Preserve
// the local normal/reflection brightness instead of painting a flat RGB wash.
// No color change at the legacy calibrated -60 dBFS threshold.
inline RGB heatPigment(RGB material,float measuredStrength,float depth) noexcept {
    measuredStrength=unit(measuredStrength);depth=unit(depth);
    if(measuredStrength<=0.f)return material;
    const float brightness=unit(.2126f*material.r+.7152f*material.g+.0722f*material.b);
    const auto pigment=thermal(unit(.26f+.94f*measuredStrength-.36f*depth));
    const float contrast=.55f+.45f*brightness;
    return mix(material,scale(pigment,contrast),.88f*smooth(measuredStrength/.16f)*(.86f+.14f*(1.f-depth)));
}
// CLOUD R05: exact normalized pigment sampling from the approved lab.
// 80% nearest face / 20% bilinear interpolation, no spectral deformation.
inline RGB cloudR05Field(float u,float depth) noexcept {
    const float px=unit(u)*(cloudr05::frequencyNodes-1);
    const float py=unit(depth)*(cloudr05::depthNodes-1);
    const int i=std::min(cloudr05::frequencyNodes-2,(int)px);
    const int j=std::min(cloudr05::depthNodes-2,(int)py);
    const auto at=[](int x,int y){return rgb(cloudr05::pigment[(size_t)y*cloudr05::frequencyNodes+x]);};
    const auto blend=mix(mix(at(i,j),at(i+1,j),px-i),
                         mix(at(i,j+1),at(i+1,j+1),px-i),py-j);
    const auto facet=at((int)std::floor(px+.5f),(int)std::floor(py+.5f));
    return mix(blend,facet,.80f);
}
inline Cell cloudReferenceFinish(Cell source,RGB /*pigment*/,float u,float depth,
                                 float level,float /*measuredSpan*/) noexcept {
    if(level<=0.f||source.opacity<=0.f)return {};
    // Retain 10% of native live mesh reflectance/refraction for motion;
    // the approved fitted pigment supplies the dominant 90%.
    // Keep coverage, measured envelope and independent X-RAY untouched.
    source.colour=mix(cloudR05Field(u,depth),source.colour,.10f);
    return source;
}
// LAB-106 THERMOGENESIS: CLOUD-specific connected silver anatomical
// faces. This is a modeled interior, never a new acoustic measurement.
// The measured contour alone determines coverage. No wrapped-raster holes,
// exposed side ribs, displacement, separate wireframe or external glow.
inline Cell cloudXrayR03(float u,float depth,float level,float profileSlope,
                         float excitation,float energy) noexcept {
    if(!std::isfinite(level)||level<=0.f)return {};
    u=unit(u);depth=unit(depth);level=unit(level);
    const float pi=3.14159265358979323846f;
    const float slope=std::clamp(profileSlope,-2.f,2.f);
    const float interior=std::sin(pi*depth);
    const float warp=(.045f*std::sin(2.f*pi*u*5.5f)+.02f*slope)*interior;
    const float v=unit(depth+warp);
    const float U=unit(u+.0018f*slope*interior);
    const float fi=std::min(79.f,std::floor(U*80.f));
    const float ji=std::min(15.f,std::floor(v*16.f));
    const float f=(fi+.5f)/80.f,k=(ji+.5f)/16.f;
    const float vv=.84f*k+.16f*v;
    constexpr std::array<float,10> nodes{0.f,.06f,.18f,.32f,.45f,.58f,.70f,.82f,.93f,1.f};
    constexpr std::array<float,10> values{.28f,.43f,.73f,.91f,.88f,.73f,.56f,.37f,.19f,.10f};
    const int n=std::clamp((int)(std::upper_bound(nodes.begin(),nodes.end(),vv)-nodes.begin())-1,0,8);
    float light=std::lerp(values[(size_t)n],values[(size_t)n+1],(vv-nodes[(size_t)n])/(nodes[(size_t)n+1]-nodes[(size_t)n]));
    const float bass=f/.135f;
    light=unit(light+.17f*std::exp(-bass*bass)*std::pow(std::max(0.f,std::sin(pi*vv)),.55f));
    const float face=.93f+.055f*std::cos(2.f*pi*(f*9.2f+.22f*slope))+.04f*std::tanh(-slope);
    light=unit(light*face);
    RGB colour{(7.f+184.f*light)/255.f,(8.f+200.f*light)/255.f,(9.f+205.f*light)/255.f};
    // 6% maximum embedded pigment, with restrained excitation-dependent
    // circulation phase. No autonomous oscillator; frozen input is stable.
    const float phase=.64f+.64f*unit(excitation);
    const float wave=std::sin(2.f*pi*(u*2.3f+depth*.4f+phase));
    const float embedded=.06f*4.f*depth*(1.f-depth)*(.55f+.45f*wave*wave)*unit(energy);
    colour=mix(colour,rgb(0x8b54a1),embedded);
    const float du=std::abs(U*80.f-std::round(U*80.f));
    const float dv=std::abs(v*16.f-std::round(v*16.f));
    const float joint=std::max(unit(1.f-du/.055f),unit(1.f-dv/.045f));
    // Fade face joins away at both sidewalls as well as crest and floor.
    const float side=smooth(u/.025f)*smooth((1.f-u)/.025f);
    const float recess=.08f*std::pow(std::max(0.f,interior),1.3f)*joint*side;
    colour=scale(colour,1.f-recess);
    // Sealed shell: uniform alpha in each measured active column, no
    // geometry-dependent opacity or side perforations.
    return {colour,.94f*smooth(level/.035f)};
}
// X-RAY anatomical depth transfer. The original wrapped raster produces
// real near/far intersections, but averaging both matte surfaces made the
// image resemble a brighter planar material. Use a continuous elliptic
// cross-section normal, optical path length and rear shell separately.
// This also avoids per-face lighting steps on broad bass columns.
// Neither measured contour, floor, nor coverage is changed.
inline Cell xrayDepthFinish(Cell source,RGB pigment,float depth,float level,
                            float measuredSpan,float excitation) noexcept {
    if(level<=0.f||source.opacity<=0.f)return {};
    depth=unit(depth);level=unit(level);
    const float normalY=2.f*depth-1.f;
    const float normalZ=std::sqrt(std::max(0.f,1.f-normalY*normalY));
    // Analytic cross-section is the subpixel limit of the wrapped body;
    // actual mesh intersections supply a bounded thickness correction.
    const float analyticPath=normalZ*level;
    const float path=std::lerp(analyticPath,unit(measuredSpan),.16f);
    const float key=unit(-.73f*normalY+.68f*normalZ);
    const float grazing=1.f-normalZ;
    const float spec=unit(-.48f*normalY+.88f*normalZ);
    const float spec2=spec*spec;
    const float specular=spec2*spec2*spec2;
    const float shoulder=smooth(depth/.095f)*(1.f-smooth((depth-.28f)/.26f));
    // A darker internal core, visible rear shell and broad upper reflection
    // produce actual spatial contrast rather than a uniform gain multiplier.
    const float occlusion=smooth(path/.52f)*smooth((depth-.32f)/.34f);
    const float rearRim=smooth((depth-.72f)/.15f)*(1.f-smooth((depth-.94f)/.06f));
    const auto front=scale(pigment,.23f+.69f*key+.20f*specular+.20f*shoulder);
    const auto core=scale(pigment,.13f+.10f*unit(excitation));
    const auto rear=scale(pigment,.26f+.38f*rearRim+.10f*grazing);
    auto anatomy=mix(front,core,.70f*occlusion);
    anatomy=mix(anatomy,rear,.62f*rearRim);
    // Keep the source material's dynamic refraction and local identity.
    // No white overlay, no fabricated energy and no horizontal extrusion.
    source.colour=mix(source.colour,anatomy,.79f);
    return source;
}
// Calibrated thermal intensity is a fixed dBFS transfer, independent of
// display range, spectral centroid, surface depth and visual morph.
// This is spectral level pseudocolour, not a temperature measurement.
inline float thermalLevel(float db) noexcept {
    return std::isfinite(db)?unit((db+60.f)/60.f):0.f;
}
// HEAT MAP R02 approved anchors: -60, -45, -30, -15, 0 dBFS.
// The row is a threshold under the measured curve, not a second measured
// frequency bin. Cap it at raw local dBFS so display decay cannot inflate it.
inline RGB thermalR02(float db) noexcept {
    return ramp(std::array<unsigned,5>{0x160f1b,0x592a4e,0xaf3b3e,0xebb975,0xffedc1},thermalLevel(db));
}
inline float thermalThresholdDb(float measuredDb,float rowDb) noexcept {
    if(!std::isfinite(measuredDb)||!std::isfinite(rowDb))return -144.f;
    return std::min(measuredDb,rowDb);
}
inline RGB calibratedThermal(float db,float /*depth*/,float lighting=1.f) noexcept {
    return scale(thermalR02(db),std::clamp(lighting,.70f,1.f));
}
// REACTIVE is the calibrated HEAT MAP with an audio-feature-driven chroma
// transfer. Preserve the thermal RGB luma proxy (not physical luminance),
// keeping each channel in gamut without clipping or altering the FFT.
// Wave-derived spectral balance and transient features supply the hue seed.
inline float thermalLuma(RGB c) noexcept {
    return .2126f*c.r+.7152f*c.g+.0722f*c.b;
}
inline RGB reactiveHeatPigment(float db,RGB hue) noexcept {
    const auto heat=thermalR02(db);
    const float y=thermalLuma(heat);
    const float hy=thermalLuma(hue);
    const RGB d{hue.r-hy,hue.g-hy,hue.b-hy};
    float chroma=1.f;
    for(float v:{d.r,d.g,d.b}){
        if(v>0.f)chroma=std::min(chroma,(1.f-y)/v);
        else if(v<0.f)chroma=std::min(chroma,-y/v);
    }
    const RGB matched{y+chroma*d.r,y+chroma*d.g,y+chroma*d.b};
    // Fade from neutral cold, not the thermal palette's purple shadow.
    return mix(RGB{y,y,y},matched,.90f*smooth(thermalLevel(db)/.12f));
}
inline RGB reactiveThermal(float db,float /*depth*/,RGB hue,float lighting=1.f) noexcept {
    return scale(reactiveHeatPigment(db,hue),std::clamp(lighting,.70f,1.f));
}
// Display-only shadow extension (PROBE-SHADOW-001).
// Keep the approved R02 transfer and archived helpers exact at and above
// -60 dBFS. Lower anchors are absolute, not normalized to the display range.
// A fixed dBFS value must keep its pigment when the graph is zoomed.
// These new shadow anchors are proposed visual calibration, not new FFT data.
inline RGB displayThermalPigment(float db) noexcept {
    if(!std::isfinite(db))return rgb(0x07090d);
    if(db>=-60.f)return thermalR02(db);
    if(db<=-120.f)return mix(rgb(0x07090d),rgb(0x0b0b19),unit((db+144.f)/24.f));
    if(db<=-90.f)return mix(rgb(0x0b0b19),rgb(0x100e23),unit((db+120.f)/30.f));
    return mix(rgb(0x100e23),thermalR02(-60.f),unit((db+90.f)/30.f));
}
inline RGB displayCalibratedThermal(float db,float /*depth*/,float lighting=1.f) noexcept {
    return scale(displayThermalPigment(db),std::clamp(lighting,.70f,1.f));
}
inline RGB displayReactivePigment(float db,RGB hue) noexcept {
    if(std::isfinite(db)&&db>=-60.f)return reactiveHeatPigment(db,hue);
    const float y=thermalLuma(displayThermalPigment(db));
    if(!std::isfinite(db))return {y,y,y};
    const float t=unit((db+144.f)/84.f);
    // Fade to neutral at the absolute floor and the protected -60 dB anchor.
    // Reintroduce restrained feature hue within the low-level shadow band.
    const float weight=.55f*smooth(t/.22f)*smooth((1.f-t)/.22f);
    const float hy=thermalLuma(hue);
    const RGB d{hue.r-hy,hue.g-hy,hue.b-hy};
    float chroma=1.f;
    for(float v:{d.r,d.g,d.b}){
        if(v>0.f)chroma=std::min(chroma,(1.f-y)/v);
        else if(v<0.f)chroma=std::min(chroma,-y/v);
    }
    return mix(RGB{y,y,y},RGB{y+chroma*d.r,y+chroma*d.g,y+chroma*d.b},weight);
}
inline RGB displayReactiveThermal(float db,float /*depth*/,RGB hue,float lighting=1.f) noexcept {
    return scale(displayReactivePigment(db,hue),std::clamp(lighting,.70f,1.f));
}
// X-RAY 4.0 proposal: show isosurfaces of the modeled optical thickness,
// not fabricated acoustic depth bins. No physical tomography is claimed.
// Actual front/rear intersections gate the interior structure; a narrow
// peak fallback remains the original surface and cannot invent a chamber.
inline Cell xrayInspection(Cell cell,RGB pigment,float span,float excitation,float depth) noexcept {
    if(cell.opacity<=0.f||span<=0.f)return cell;
    span=unit(span);depth=unit(depth);
    const float shell=smooth(span/.07f);
    const float path=span*7.f;
    const float phase=path-std::floor(path);
    const float contour=1.f-smooth(std::abs(phase-.5f)/.19f);
    const float interior=shell*smooth(depth/.12f)*(1.f-smooth((depth-.80f)/.20f));
    const float transmission=1.f-.46f*smooth(span/.65f);
    const auto attenuated=scale(cell.colour,transmission);
    const auto slice=scale(pigment,.65f+.28f*unit(excitation));
    cell.colour=mix(attenuated,slice,.60f*contour*interior);
    return cell;
}
// Finish only pixels INSIDE the displayed measured silhouette. Preserve the
// inner mesh, but give its deepest material a continuous visible foundation.
// No baseline line, fabricated silent energy, or movement of the FFT contour.
inline Cell anchorFloor(Cell cell,RGB pigment,float depth,float level) noexcept {
    level=unit(level);depth=unit(depth);
    if(level<=0.f)return {};
    const float presence=smooth(level/.035f);
    const float footing=smooth((depth-.82f)/.18f);
    const RGB base=scale(pigment,.36f);
    cell.colour=mix(cell.colour,base,.42f*footing);
    cell.opacity=std::max(unit(cell.opacity),.80f*presence*footing);
    return cell;
}
inline RGB rim(float u,float energy,int mode,bool heat,bool xray,const MaterialContext* context=nullptr) noexcept {
    if(xray)return rgb(0xb8bcc0);
    if(heat||mode==2)return mix(rgb(0xa5829a),rgb(0xe9c891),smooth(energy/.2f));
    if(mode==1)return context&&context->adaptiveFusion?context->fusionAt(u):fusion(u);
    if(mode==3)return rgb(0xd8f4ff);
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
