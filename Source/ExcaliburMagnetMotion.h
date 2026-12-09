#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace scalpel::excalibur {
// Model contract: bands, minimumRatio, valid(), unlink(), clearSeparatedReleases().
// Movement is a transaction; ordinary body dragging never changes other geometry.
// Quantize to the existing 0.01 Hz host grid before validating.
template<class Model, class Anchor>
bool translate(Model& model,int selected,double octaves,bool global,Anchor left,Anchor right) noexcept {
    if(!model.valid() || !std::isfinite(octaves)) return false;
    const int count=static_cast<int>(model.bands.size());
    if(selected<0 || selected>=count || !model.bands[static_cast<std::size_t>(selected)].present) return false;
    const auto& source=model.bands[static_cast<std::size_t>(selected)];
    double lower=20.0/source.left, upper=20000.0/source.right;
    if(global){
        for(const auto& b:model.bands) if(b.present){lower=std::max(lower,20.0/b.left);upper=std::min(upper,20000.0/b.right);}
    }else{
        for(int i=0;i<count;++i){const auto& b=model.bands[static_cast<std::size_t>(i)];
            if(i==selected||!b.present)continue;
            if(b.right<=source.left)lower=std::max(lower,b.right/source.left);
            if(b.left>=source.right)upper=std::min(upper,b.left/source.right);
        }
    }
    if(lower>upper) return false;
    const double requested=std::exp2(std::clamp(octaves,-32.0,32.0));
    const double shift=std::clamp(requested,lower,upper);
    auto candidate=model;
    const auto grid=[](double f){return std::round(f*100.0)/100.0;};
    bool changed=false;
    for(int i=0;i<count;++i){auto& b=candidate.bands[static_cast<std::size_t>(i)];
        if(!b.present||(!global&&i!=selected))continue;
        const double lo=grid(b.left*shift),hi=grid(b.right*shift);
        changed|=lo!=b.left||hi!=b.right;b.left=lo;b.right=hi;
    }
    if(!changed)return false;
    if(!global){
        // A real translation detaches only the selected band's links.
        // Explicit seam dragging remains a separate gesture.
        candidate.unlink(selected,left);candidate.unlink(selected,right);
    }
    candidate.clearSeparatedReleases();
    if(!candidate.valid())return false; // never commit a rounding-induced overlap
    model=candidate;
    return true;
}
}
