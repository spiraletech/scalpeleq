#pragma once
#include "../Research/SCALPEL_PLUS_2_VISUAL_ENGINE_R01/VisualEngine.h"
#include "ScalpelAnalyzerHealth.h"
namespace scalpel::visual2::native {
inline constexpr unsigned defaultColour=0x85878d;
inline RGB customColour(RGB graphite,unsigned selected) noexcept {
    if(selected==defaultColour)return graphite;
    auto c=rgb(selected);
    const float gain=std::clamp(luma(graphite)/.65f,.12f,1.15f);
    return {unit(c.r*gain),unit(c.g*gain),unit(c.b*gain)};
}
// REACTIVE chemistry updates at most 30 Hz from settled, fresh publications.
// The native PRISMATICA coverage, lighting and calibrated luma stay authoritative.
// Low-cost CUSTOM-inspired chromatic material. All 24 pigment anchors
// remain available; weighted families are evaluated once per spectral column,
// never by quadrature in every depth cell or per-pixel thermal shading.
class ReactiveMaterial {
    static constexpr int C=97;
    struct Column {RGB body{},pearl{};float energy=0;};
    std::array<Column,C> columns_{};
    bool valid_=false,active_=false,wasFrozen_=false;
    std::uint64_t epoch_=0,route_=0,first_=0;
    double last_=-1.;
    static Column prepareColumn(const Bands& bars,const scalpel::visualfeatures::Frame& f,float u){
        const float t=unit(sample(f.tonality,u)),m=unit(f.transient),centroid=unit(f.centroid);
        const float b=.55f*centroid+.45f*u,energy=unit((db(sample(bars,u))+72)/66);
        const float ep=u*3;const int e=std::min(2,int(ep));
        const float local=std::lerp(unit(f.energy[e]),unit(f.energy[e+1]),ep-e);
        auto weights=normalize<4>({.14f+.85f*t*(1-m),.14f+.95f*b*(.35f+.65f*t),
             .14f+.85f*(1-t)*(1-.45f*m),.14f+.95f*m+.35f*(1-b)});
        if(f.referencesResolved)for(int r=0;r<9;++r){
            const float q=std::log2(hz(u)/references[r])/.45f;
            const float k=unit(f.referenceConfidence[r])*std::exp(-.5f*q*q);
            for(int j=0;j<4;++j)weights[j]+=k*signature[r][j];
        }
        for(auto& w:weights)w=w*w;
        weights=bounded(weights,.045f,.68f);
        RGB body{},pearl{};
        // Local spectrum determines pigment role; all six roles contribute.
        const auto pigment=normalize<6>({.045f,.07f+.1f*(1-energy),.28f+.18f*t,
            .22f+.22f*m,.12f+.2f*local,.065f+.1f*energy});
        for(int k=0;k<4;++k){
            RGB c{};
            for(int j=0;j<6;++j)c=c+rgb(palette[k][j])*pigment[j];
            body=body+c*weights[k];
            pearl=pearl+rgb(palette[k][5])*weights[k];
        }
        // Keep a distinct chromatic body instead of washing every mixture to grey.
        const float y=luma(body);body=gamut(y,chroma(body)*1.55f);
        return {body,pearl,energy};
    }
    Column at(float u)const{
        const float p=unit(u)*(C-1);const int i=int(p),j=std::min(C-1,i+1);const float t=p-i;
        const auto& a=columns_[i];const auto& b=columns_[j];
        return {mix(a.body,b.body,t),mix(a.pearl,b.pearl,t),std::lerp(a.energy,b.energy,t)};
    }
public:
    static constexpr int materialColumns=C;
    bool update(const Bands& bars,const scalpel::analysis::AnalyzerFrameContext& context,
                bool selected,bool frozen,bool fresh,bool reduced,double now) {
        const bool old=valid_;
        if(!selected){active_=false;valid_=false;wasFrozen_=false;return old;}
        if(frozen){wasFrozen_=true;return false;}
        const bool entered=!active_||wasFrozen_;
        active_=true;wasFrozen_=false;
        // Retain only the last genuine palette on stale/mixed/layout-motion
        // frames. Do not promote stale data to measurements or switch to
        // fallback pigment mid-gesture. A new valid frame resumes blending.
        if(!fresh||!context.visualFeatures.valid)return false;
        const bool changed=entered||!valid_||epoch_!=context.epoch||route_!=context.routing.token;
        if(valid_&&(now-last_<1./30.||(!changed&&first_==context.first)))return false;
        auto f=context.visualFeatures;if(reduced)f.transient=0;
        const float blend=valid_?.38f:1.f;
        for(int i=0;i<C;++i){
            const auto target=prepareColumn(bars,f,float(i)/(C-1));
            auto& a=columns_[i];
            a={mix(a.body,target.body,blend),mix(a.pearl,target.pearl,blend),std::lerp(a.energy,target.energy,blend)};
        }
        epoch_=context.epoch;route_=context.routing.token;first_=context.first;last_=now;
        valid_=true;return true;
    }
    bool valid()const noexcept{return valid_;}
    RGB chromaAt(float u,float d)const{
        const auto a=at(u);return chroma(mix(a.body,a.pearl,.12f*std::sin(std::numbers::pi_v<float>*unit(d))));
    }
    RGB shade(float u,float depth,float graphV,float graphiteLuma)const{
        const auto a=at(u);
        const float d=unit(depth),arch=4*d*(1-d);
        const float y=std::min(.66f,unit(graphiteLuma)*(.62f+.18f*a.energy)+.025f*arch);
        // Restrained champagne reflection is an optical accent, not yellow paint.
        const auto c=chroma(mix(a.body,a.pearl,.14f*arch));
        const auto champagne=chroma(RGB{1,.955f,.95f});
        const float presence=1.f-.20f*smooth((graphV-.78f)/.22f);
        return gamut(y,(c*1.20f+champagne*(.10f*arch*a.energy))*presence);
    }
};
inline constexpr double decayBaseline=.18;
inline double decayReadout(double raw) noexcept {return raw-decayBaseline;}
inline double decayRaw(double relative) noexcept {return std::clamp(relative+decayBaseline,0.,10.);}
// ORCA CREST / ABYSS: optical-only contrast from a real contour valley.
// No modification to threshold dB, palette anchor values or lower floor.
inline float orcaGain(float centre,float left,float right,float depth)noexcept{
    const float valley=unit((.5f*(left+right)-centre)/18.f);
    const float interior=smooth(depth/.15f)*(1.f-smooth((depth-.50f)/.22f));
    return 1.f-.07f*valley*interior;
}
// Shared ORCA SONIC field: prepare once per display column from measured
// spectrum and its existing release envelope. No FFT, simulation, allocation,
// fabricated frequency or additional audio processing.
struct OrcaSonic {
    float crest=0,abyss=0,current=0;
    static OrcaSonic measure(float raw,float left,float right,float held) noexcept {
        const float center=db(raw),average=.5f*(db(left)+db(right));
        const float presence=smooth((center+120.f)/48.f);
        return {presence*unit((center-average)/18.f),
                presence*unit((average-center)/18.f),
                presence*unit((db(held)-center)/24.f)};
    }
    RGB shade(RGB c,float depth,float amount,int material,bool thermal)const noexcept {
        const float a=unit(amount);
        if(a==0.f)return c; // bit-identical native material at zero
        const float d=unit(depth),arch=4.f*d*(1.f-d);
        const float gate=smooth(d/.12f)*(1.f-smooth((d-.50f)/.22f));
        const float intensity=thermal?.10f:material==3?.08f:material==1?.15f:material==0?.16f:.18f;
        const float gain=1.f+a*intensity*(crest*arch-.65f*abyss*gate+.45f*current*arch);
        const float y=luma(c);
        // Thermal hues and anchors protected: scalar gain, no chroma remapping.
        if(thermal)return c*std::min(gain,1.f/std::max({c.r,c.g,c.b,1.e-6f}));
        const float saturation=1.f+a*(material==1?.22f:.08f)*crest*arch;
        return gamut(unit(y*gain),chroma(c)*saturation);
    }
};
// Presentation-only. No transport or FFT ownership and no contour deformation.
class PhantomMotion {
    Bands motion_{},ignition_{},short_{};
    bool active_=false,wasFrozen_=false,have_=false;
    std::uint64_t epoch_=0,route_=0;
    double last_=-1.;
    static float step(float old,float target,float dt,float attack,float release) noexcept {
        return unit(old+(target-old)*(-std::expm1(-dt/(target>old?attack:release))));
    }
public:
    bool update(const Bands& bars,bool selected,bool frozen,bool reduced,bool fresh,
                std::uint64_t epoch,std::uint64_t route,double now,float transient) noexcept {
        if(!selected){active_=false;return false;}
        const bool entered=!active_;
        if(entered){motion_.fill(0);ignition_.fill(0);short_.fill(0);have_=false;last_=now;}
        active_=true;
        if(frozen){wasFrozen_=true;last_=now;return entered;}
        const float dt=wasFrozen_?0.f:float(std::clamp(now-last_,0.,.1));
        wasFrozen_=false;last_=now;
        if(fresh&&(!have_||epoch!=epoch_||route!=route_)){
            motion_.fill(0);ignition_.fill(0);epoch_=epoch;route_=route;have_=true;
        }
        if(fresh)for(int i=0;i<N;++i){
            float sum=0;
            for(int k=-2;k<=2;++k)sum+=unit((db(bars[std::clamp(i+k,0,N-1)])+90)/90);
            short_[i]=sum/5;
        }
        const auto old=motion_,oldIgnition=ignition_;
        for(int i=0;i<N;++i){
            const float u=(i+.5f)/N,power=fresh?unit((db(bars[i])+72)/66):0;
            const float bass=1-smooth((u-.17f)/.24f);
            const float neighbor=.5f*(old[std::max(0,i-1)]+old[std::min(N-1,i+1)]);
            const float target=fresh?unit(.82f*power*(.25f+.75f*bass)+.18f*neighbor):0.f;
            motion_[i]=reduced?0:step(old[i],target,dt,.12f,.78f);
            ignition_[i]=reduced?0:step(oldIgnition[i],fresh?power*unit(transient):0,dt,.065f,.28f);
        }
        return entered||old!=motion_||oldIgnition!=ignition_;
    }
    float motion(int i)const noexcept{return motion_[std::clamp(i,0,N-1)];}
    RGB shade(float u,float d,float rawDb)const noexcept {
        d=unit(d);
        const float local=have_?sample(short_,u):unit((db(rawDb)+90)/90);
        const float arch=std::sin(std::numbers::pi_v<float>*d),flow=sample(motion_,u),flash=sample(ignition_,u);
        const float dc=.61f+.12f*(1-local)-.16f*flow*arch;
        const float q=std::exp(-.5f*std::pow((d-dc)/(.24f+.08f*local),2));
        const float q2=std::exp(-.5f*std::pow((d-.36f+.07f*flow*arch)/.26f,2));
        const float chamber=unit(.35f+.65f*local);
        const float t=unit(.23f+.27f*local+.61f*q*chamber+.09f*flow*arch+.07f*flash*arch);
        auto c=mix(ramp(phantom,t),rgb(phantom[3]),.115f*q2*(.55f+.45f*arch));
        // Exposure is independent of pigment: preserve six anchors, prevent neon washout.
        const float exposure=.56f+.12f*flash*arch;
        return c*(exposure*std::lerp(.90f+.10f*(.5f+.5f*q2)*arch*arch,1.f,smooth((d-.66f)/.24f)));
    }
};
}
