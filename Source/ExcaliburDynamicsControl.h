#pragma once
#include <algorithm>
#include <cmath>
namespace excalibur::dynamics {
inline double displayFromLegacy(double value) noexcept {return -std::clamp(value,-9.,9.);}
inline double legacyFromDisplay(double value) noexcept {return -std::clamp(value,-9.,9.);}
inline double appliedGainDb(double linearGain,double wet) noexcept {
    return 20.*std::log10(std::max(1e-12,1.+std::clamp(wet,0.,1.)*(linearGain-1.)));
}
}
