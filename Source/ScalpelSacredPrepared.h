#pragma once
#include "ScalpelSacredUnion.h"
namespace scalpel::sacred {
struct Prepared {
 static constexpr int D=1024;
 std::array<std::array<float,4>,D+1> lut{};
 std::array<std::array<float,4>,97> cols{};
 Prepared(){for(int j=0;j<=D;++j){float d=float(j)/D;lut[j]={std::exp(-d*.48f),std::exp(-d*.38f),std::exp(-d*.22f),std::exp(-.5f*std::pow((d-.22f)/.24f,2.f))};}prepare(State{});}
 void prepare(const State& s){for(int k=0;k<97;++k){float o=s.cells[k].o2;constexpr float pal[6][3]={{25,19,46},{81,52,121},{153,98,186},{203,134,177},{138,188,185},{240,230,201}};constexpr float a[]={.08,.12,.24,.38,.12,.06},b[]={.02,.03,.05,.10,.55,.25};for(int c=0;c<3;++c){cols[k][c]=0;for(int j=0;j<6;++j)cols[k][c]+=std::lerp(a[j],b[j],o)*pal[j][c]/255.f;}cols[k][3]=s.cells[k].i2;}}
 RGB shade(float u,float d,float light,float optical)const {float p=unit(u)*96,q=unit(d)*D;int k=int(p),j=int(q);auto mix=[&](int c){return std::lerp(cols[k][c],cols[std::min(k+1,96)][c],p-k);};auto depth=[&](int c){return std::lerp(lut[j][c],lut[std::min(j+1,D)][c],q-j);};float ridge=depth(3),i=mix(3),out[3];constexpr float pearl[]={240/255.f,230/255.f,201/255.f};for(int c=0;c<3;++c){float v=mix(c)*std::clamp(std::isfinite(light)?light:1.f,.7f,1.f)*depth(c);v=std::lerp(v,pearl[c],.25f*i*ridge);out[c]=unit(std::lerp(v,pearl[c],.25f*unit(optical)*ridge));}return {out[0],out[1],out[2]};}
};
}
