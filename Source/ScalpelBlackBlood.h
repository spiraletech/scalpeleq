#pragma once
// BLACK BLOOD convergence candidate. UI-only; not the original full AMIG/PRAESIDIUM.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
namespace scalpel::blood {
enum class Mode { onyx, fusion, heatmap, matrix };
inline constexpr const char* names[]{"ONYX","FUSION","HEATMAP","MATRIX"};
inline float unit(float x) noexcept {return std::isfinite(x)?std::clamp(x,0.f,1.f):0.f;}
inline float smooth(float x) noexcept {x=unit(x);return x*x*(3.f-2.f*x);}
struct RGB {float r,g,b;};
inline RGB mix(RGB a,RGB b,float t) noexcept {t=unit(t);return {std::lerp(a.r,b.r,t),std::lerp(a.g,b.g,t),std::lerp(a.b,b.b,t)};}
class Field {
public:
    static constexpr int W=180,H=36,N=W*H;
    using Plane=std::array<float,N>;
    using Columns=std::array<float,W>;
    Field() noexcept {for(int y=0;y<H;++y) depth_[y]=std::exp(-3.4f*y/(H-1));}
    void clear() noexcept {h_.fill(0);v_.fill(0);e_.fill(0);o_.fill(0);prior_.fill(0);accumulator_=0;}
    template<std::size_t Bins>
    static Columns columns(const std::array<float,Bins>& db) noexcept {
        static_assert(Bins>1);
        Columns a{};std::array<bool,W> occupied{};
        auto normalized=[](float d){return unit((d+60.f)/60.f);};
        for(std::size_t i=0;i<Bins;++i){const int x=std::min(W-1,(int)((i+.5)*W/Bins));a[x]=std::max(a[x],normalized(db[i]));occupied[x]=true;}
        for(int x=0;x<W;++x)if(!occupied[x]){
            const float p=std::clamp((x+.5f)*Bins/W-.5f,0.f,(float)Bins-1);
            const int i=(int)p;a[x]=std::lerp(normalized(db[i]),normalized(db[std::min(i+1,(int)Bins-1)]),p-i);
        }
        return a;
    }
    void advance(const Columns& drive,double seconds,bool reduced=false) noexcept {
        if(!std::isfinite(seconds)||seconds<=0)return;
        // Bounded catch-up, no unbounded GUI backlog. Fixed research recurrence at 60 Hz.
        accumulator_+=std::min(seconds,2./60.);
        for(int n=0;n<2&&accumulator_+1.e-9>=1./60.;++n){step(drive,reduced);accumulator_=std::max(0.,accumulator_-1./60.);}
    }
    void step(const Columns& drive,bool reduced=false) noexcept {
        constexpr float clock=.988f,k=.2474f,rest=.041975f,transport=.0504f;
        const float damp=std::pow(.9816f,clock),alpha=-std::expm1(-1.f/(60.f*.46f));
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            const int i=y*W+x,l=y*W+std::max(0,x-1),r=y*W+std::min(W-1,x+1),u=std::max(0,y-1)*W+x,d=std::min(H-1,y+1)*W+x;
            const float level=unit(drive[x]),onset=std::max(0.f,level-prior_[x]);
            const float v=v_[i]+.06f*onset*depth_[y]*(reduced?.22f:1.f);
            const float lap=h_[l]+h_[r]+h_[u]+h_[d]-4*h_[i];
            nv_[i]=(v+clock*(k*lap-rest*h_[i]))*damp;
            nh_[i]=std::clamp(h_[i]+clock*nv_[i]+transport*(h_[l]-h_[i]),-18.f,18.f);
            const float elap=e_[l]+e_[r]+e_[u]+e_[d]-4*e_[i];
            const float base=unit(e_[i]+.0476f*(1+.35f*std::tanh(v))*(e_[l]-e_[i])+.00975f*(e_[x<W*.55f?u:d]-e_[i])+.0278f*elap-.00948f*e_[i]);
            const float source=.015f*level*depth_[y]+std::min(.02f,.008f*std::abs(v));
            // NEW provisional local headroom admission; no global cross-band starvation.
            ne_[i]=base+source*(1-base);
            o_[i]=unit(o_[i]+alpha*(ne_[i]-o_[i]));
        }
        h_.swap(nh_);v_.swap(nv_);e_.swap(ne_);
        for(int x=0;x<W;++x)prior_[x]=unit(drive[x]);
    }
    const Plane& displacement() const noexcept{return h_;}
    const Plane& velocity() const noexcept{return v_;}
    const Plane& energy() const noexcept{return e_;}
    const Plane& optics() const noexcept{return o_;}
    static float sample(const Plane& p,float u,float depth) noexcept {
        const float x=unit(u)*(W-1),y=unit(depth)*(H-1);
        const int a=(int)x,b=(int)y,c=std::min(a+1,W-1),d=std::min(b+1,H-1);
        return std::lerp(std::lerp(p[b*W+a],p[b*W+c],x-a),std::lerp(p[d*W+a],p[d*W+c],x-a),y-b);
    }
    RGB shade(float u,float depth,float level,Mode mode,RGB chroma) const noexcept {
        level=unit(level);depth=unit(depth);if(level<=0)return {0,0,0};
        const float h=sample(h_,u,depth),o=sample(o_,u,depth);
        // Continuous depth-normal approximation; no independent clock or scrolling material.
        constexpr float pi=3.14159265f;
        const float du=1.f/(W-1),dv=1.f/(H-1);
        const float dx=(sample(h_,u+du,depth)-sample(h_,u-du,depth))*2.f;
        const float dy=.65f*std::cos(pi*depth)+1.5f*(sample(h_,u,depth+dv)-sample(h_,u,depth-dv));
        const float nz=1.f/std::sqrt(1.f+dx*dx+dy*dy);
        const float a=unit((.78f-.32f*dx-.38f*dy)*nz),a2=a*a,a4=a2*a2,a8=a4*a4;
        const float fresnel=.04258f+.95742f*std::pow(1-nz,5.f);
        const float weak=.18f*(-std::expm1(-100.f*o));
        const float strong=.018f+.085f*o+.13f*a8+.20f*fresnel*.35f;
        const float weight=smooth((level-.12f)/.68f);
        const float light=std::lerp(weak,strong,weight)*smooth(level/.035f);
        const RGB onyx{light*.86f,light*.94f,light};
        switch(mode){
        case Mode::onyx:return onyx;
        case Mode::fusion:return mix(onyx,{unit(light*(.65f+1.6f*chroma.r)),unit(light*(.65f+1.6f*chroma.g)),unit(light*(.65f+1.6f*chroma.b))},.68f);
        case Mode::heatmap:{const float intensity=unit(.2f+level*.65f+o*.15f);return {chroma.r*intensity,chroma.g*intensity,chroma.b*intensity};}
        case Mode::matrix:{const float detail=.3f+.7f*std::abs(std::sin(pi*depth*6.f+h*4.f));return {light*.30f,unit(light*(.65f+detail)),light*.8f};}
        }
        return onyx;
    }
private:
    Plane h_{},v_{},e_{},o_{},nh_{},nv_{},ne_{};
    Columns prior_{};std::array<float,H> depth_{};double accumulator_=0;
};
}
