#pragma once
// LAB-109 temporal reconstruction. Recorded settings are preserved; recurrence
// is new, display-only, causal, local, and bounded. No original-source claim.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
namespace scalpel::optics {
class TemporalAnatomy final {
public:
    static constexpr int bands=97;
    static constexpr float adaptation=.16f, recall=.69f, attention=.62f, recovery=.52f;
    static constexpr double memorySeconds=3.405, attentionRelease=.894;
    struct Local {float fast=0,context=0,focus=0,gain=1;};
    const auto& state()const noexcept{return state_;}
    void clear()noexcept{state_.fill(Local{});}
    static float unit(float x)noexcept{return std::isfinite(x)?std::clamp(x,0.f,1.f):0.f;}
    static float energy(float db)noexcept{return unit((db+60.f)/60.f);}
    template<class Frame>
    bool advance(const Frame& frame,double seconds,bool reduced=false)noexcept{
        if(!std::isfinite(seconds)||seconds<=0)return false;
        // Limit suspended-host jumps. Time constants otherwise use elapsed time,
        // not GUI frame count. No catch-up loop and no repaint-driven advance.
        const double dt=std::min(seconds,.25);
        const auto alpha=[dt](double tau){return (float)-std::expm1(-dt/tau);};
        const float fastAttack=alpha(.035), fastRelease=alpha(.105);
        const float slowAlpha=alpha(memorySeconds), focusAttack=alpha(.055),focusRelease=alpha(attentionRelease);
        const float gainAlpha=alpha(.18+.82*recovery);
        bool changed=false;
        for(int i=0;i<bands;++i){
            const float u=float(i)/(bands-1);
            const float p=std::clamp(u*(float)frame.size()-.5f,0.f,(float)frame.size()-1);
            const int k=(int)p;
            const float input=std::lerp(energy(frame[(size_t)k]),energy(frame[(size_t)std::min(k+1,(int)frame.size()-1)]),p-k);
            auto& s=state_[(size_t)i];const auto before=s;
            s.fast=unit(s.fast+(input-s.fast)*(input>s.fast?fastAttack:fastRelease));
            s.context=unit(s.context+(s.fast-s.context)*slowAlpha);
            // No global competition, autonomous pulse or inverse energy lift.
            // Local onset salience falls naturally toward equilibrium.
            const float target=unit((s.fast-recall*s.context)*attention);
            s.focus=unit(s.focus+(target-s.focus)*(target>s.focus?focusAttack:focusRelease));
            const float requested=std::clamp(.32f/(.15f+s.context),.65f,2.2f);
            const float gainTarget=1.f+adaptation*(requested-1.f);
            s.gain=std::lerp(s.gain,gainTarget,gainAlpha);
            if(reduced)s.focus=std::min(s.focus,.25f);
            if(input==0.f&&s.fast<1.e-6f&&s.context<1.e-6f&&s.focus<1.e-6f)s=Local{};
            changed|=std::abs(s.fast-before.fast)>1.e-5f||std::abs(s.context-before.context)>1.e-5f||std::abs(s.focus-before.focus)>1.e-5f||std::abs(s.gain-before.gain)>1.e-5f;
        }
        return changed;
    }
    Local sample(float u)const noexcept{
        const float p=unit(u)*(bands-1);const int i=(int)p;
        const auto& a=state_[(size_t)i];const auto& b=state_[(size_t)std::min(i+1,bands-1)];
        const float f=p-i;
        return {std::lerp(a.fast,b.fast,f),std::lerp(a.context,b.context,f),std::lerp(a.focus,b.focus,f),std::lerp(a.gain,b.gain,f)};
    }
private:
    std::array<Local,bands> state_{};
};
}
