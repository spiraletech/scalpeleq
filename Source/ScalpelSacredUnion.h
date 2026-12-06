#pragma once
#include <array>
#include <algorithm>
#include <cmath>
namespace scalpel::sacred {
struct RGB {float r,g,b;};
inline float unit(float x){return std::isfinite(x)?std::clamp(x,0.f,1.f):0.f;}
struct State {
 static constexpr int N=97;
 struct Cell {float i=0,i2=0,o=0,o2=0;};
 std::array<Cell,N> cells{};
 void clear(){cells={};}
 void advance(const std::array<float,N>& hit,const std::array<float,N>& resonance,float dt){
 if(!std::isfinite(dt)||dt<=0)return;
 dt=std::min(dt,.25f);
 auto step=[dt](float s,float t,float a,float r){t=unit(t);return unit(s+(t-s)*(-std::expm1(-dt/(t>s?a:r))));};
 for(int k=0;k<N;++k){auto& c=cells[k];c.i=step(c.i,hit[k],.025f,.12f);c.i2=step(c.i2,c.i,.025f,.12f);c.o=step(c.o,resonance[k],.12f,.42f);c.o2=step(c.o2,c.o,.12f,.42f);}}
};
}
