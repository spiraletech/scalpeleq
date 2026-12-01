#pragma once
// Exactly one effective primary optical mode in either X-RAY state.
// X-RAY changes dimensional projection only. Raw host IDs/ordinals
// remain compatible; resolving legacy conflicts never writes automation.
namespace scalpel::optics {
struct Companion {
    bool heat=false,liquid=false;
    int material=0; // neutral pigment for HEAT MAP or LIQUID
    int selected=0; // lower slots 0/1/2/3, HEAT MAP = 4
};
constexpr Companion resolveCompanion(bool /*xray*/,bool heat,bool liquid,int material) noexcept {
    material=material<0?0:material>3?3:material;
    if(heat)return {true,false,0,4};
    if(liquid)return {false,true,0,2};
    if(material==2)return {true,false,0,4}; // legacy hidden HEATMAP
    return {false,false,material,material};
}
}
