#pragma once
// Captain correction: X-RAY admits exactly one optical companion.
// Preserve existing host IDs and enum values. Resolve conflicting legacy
// states without writing automation on the timer or the audio thread.
namespace scalpel::optics {
struct Companion {
    bool heat=false,liquid=false;
    int material=0; // legacy ONYX/FUSION/HEATMAP/MATRIX ordinal
    int selected=0; // lower slots 0/1/2/3, HEAT MAP = 4
};
constexpr Companion resolveCompanion(bool xray,bool heat,bool liquid,int material) noexcept {
    material=material<0?0:material>3?3:material;
    if(!xray)return {heat,liquid,material,material};
    if(heat)return {true,false,0,4};
    if(liquid)return {false,true,0,2};
    if(material==2)return {true,false,0,4}; // historical hidden HEATMAP preset
    return {false,false,material,material};
}
}
