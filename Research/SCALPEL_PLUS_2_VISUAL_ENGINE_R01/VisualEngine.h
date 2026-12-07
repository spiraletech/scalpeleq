#pragma once
#include "CloudReferenceLut.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <limits>
namespace scalpel::visual2 {
constexpr int N=256,D=32;
using Bands=std::array<float,N>;
struct RGB {float r{},g{},b{};};
inline float unit(float x){return std::isfinite(x)?std::clamp(x,0.f,1.f):0.f;}
inline float db(float x){return std::isfinite(x)?std::clamp(x,-144.f,12.f):-144.f;}
inline float smooth(float x){x=unit(x);return x*x*(3-2*x);}
inline RGB rgb(unsigned c){return {float((c>>16)&255)/255,float((c>>8)&255)/255,float(c&255)/255};}
inline RGB operator+(RGB a,RGB b){return {a.r+b.r,a.g+b.g,a.b+b.b};}
inline RGB operator-(RGB a,RGB b){return {a.r-b.r,a.g-b.g,a.b-b.b};}
inline RGB operator*(RGB a,float x){return {a.r*x,a.g*x,a.b*x};}
inline RGB mix(RGB a,RGB b,float t){return a*(1-t)+b*t;}
inline float luma(RGB a){return .2126f*a.r+.7152f*a.g+.0722f*a.b;}
inline RGB chroma(RGB a){float y=luma(a);return a-RGB{y,y,y};}
inline float norm(RGB a){return std::sqrt(a.r*a.r+a.g*a.g+a.b*a.b);}
inline RGB gamut(float y,RGB c){y=unit(y);float s=1;for(float v:{c.r,c.g,c.b}){if(v>0)s=std::min(s,(1-y)/v);if(v<0)s=std::min(s,-y/v);}return {unit(y+s*c.r),unit(y+s*c.g),unit(y+s*c.b)};}
template<std::size_t K> RGB ramp(const std::array<unsigned,K>& a,float x){float p=unit(x)*(K-1);int i=std::min(int(K)-2,int(p));return mix(rgb(a[i]),rgb(a[i+1]),smooth(p-i));}
inline float hz(float u){return 20*std::pow(1000.f,unit(u));}
inline float sample(const Bands& a,float u){float p=std::clamp(u*N-.5f,0.f,float(N-1));int i=int(p);return std::lerp(a[i],a[std::min(i+1,N-1)],p-i);}
inline constexpr std::array<float,9> references{174,285,396,417,528,639,741,852,963};
inline constexpr std::array<std::array<unsigned,6>,4> palette{{
 {0x19132e,0x513479,0x9962ba,0xcb86b1,0x8abcb9,0xf0e6c9},
 {0x142639,0x385c83,0x80a8d6,0xa9c9e9,0x91c9d0,0xe6ecf4},
 {0x142d2e,0x356c64,0x79ae9c,0xacd9ba,0x8fcac4,0xe4f1e8},
 {0x351a30,0x80445e,0xba7197,0xe7a0ae,0xb7a8d3,0xf5e0df}}};
inline constexpr std::array<unsigned,6> phantom{0x210b32,0x480b68,0x710c94,0xa023bf,0xd824b3,0xff419f};
inline constexpr std::array<unsigned,5> heat{0x160f1b,0x592a4e,0xaf3b3e,0xebb975,0xffedc1};
inline constexpr std::array<std::array<float,4>,9> signature{{{.65,.10,.10,.15},{.18,.55,.13,.14},{.15,.10,.10,.65},{.15,.15,.60,.10},{.10,.12,.66,.12},{.12,.64,.14,.10},{.57,.13,.10,.20},{.12,.12,.12,.64},{.32,.22,.24,.22}}};
enum class Mode {Phantom,Reactive,Cloud,Custom,HeatMap};
// Preserve old choice ordinals and conflicting legacy flags, exactly one mode.
constexpr Mode resolve(int ordinal,bool liquid,bool thermal){if(thermal)return Mode::HeatMap;if(liquid)return Mode::Cloud;if(ordinal==2)return Mode::HeatMap;if(ordinal==1)return Mode::Reactive;if(ordinal>=3)return Mode::Custom;return Mode::Phantom;}
struct Settings {Mode mode=Mode::Cloud;float range=60;unsigned custom=0x85878d;bool frozen=false,reducedMotion=false;};
struct Frame {Bands measured{},display{},tonality{};std::array<float,9> referenceConfidence{};std::array<float,4> energy{};float centroid=.5f,transient=0,rms=0;bool current=false;std::uint64_t epoch=0,sequence=0,route=0;double publicationSeconds=0; Frame(){measured.fill(-144);display.fill(-144);}};
struct Pixel {RGB color{};bool covered=false;};
inline float thermalThreshold(float measured,float row){return std::min(db(measured),db(row));}
inline RGB thermal(float v){v=db(v);if(v>=-60)return ramp(heat,(v+60)/60);if(v<=-120)return mix(rgb(0x07090d),rgb(0x0b0b19),unit((v+144)/24));if(v<=-90)return mix(rgb(0x0b0b19),rgb(0x100e23),unit((v+120)/30));return mix(rgb(0x100e23),rgb(heat[0]),unit((v+90)/30));}
inline float bottomGate(float d){return 1-smooth((d-.50f)/.22f);}
inline float opticalGain(float d,float front){return 1-.18f*(1-unit(front))*bottomGate(d)*smooth(d/.10f);}
template<std::size_t K> std::array<float,K> normalize(std::array<float,K> a){float sum=0;for(auto& x:a){x=std::isfinite(x)?std::max(0.f,x):0;sum+=x;}for(auto& x:a)x=sum>1e-12f?x/sum:1.f/K;return a;}
// Bounded simplex via water filling. Keeps total 1 and every concentration legal.
inline std::array<float,4> bounded(std::array<float,4> a,float lo,float hi){a=normalize(a);std::array<float,4> out{};std::array<bool,4> fixed{};float remain=1;for(int iter=0;iter<5;++iter){float sum=0;int n=0;for(int i=0;i<4;++i)if(!fixed[i]){sum+=a[i];++n;}if(!n)break;bool changed=false;for(int i=0;i<4;++i)if(!fixed[i]){float q=sum>1e-10f?remain*a[i]/sum:remain/n;if(q>hi+1e-6f){out[i]=hi;fixed[i]=true;remain-=hi;changed=true;break;}if(q<lo-1e-6f){out[i]=lo;fixed[i]=true;remain-=lo;changed=true;break;}}if(!changed){for(int i=0;i<4;++i)if(!fixed[i])out[i]=sum>1e-10f?remain*a[i]/sum:remain/n;break;}}return out;}
inline RGB cloudColor(float u,float d){float x=unit(u)*96,y=unit(d)*16;int i=std::min(95,int(x)),j=std::min(15,int(y));auto a=[&](int k,int l){return rgb(cloudReference[l*97+k]);};return mix(mix(a(i,j),a(i+1,j),x-i),mix(a(i,j+1),a(i+1,j+1),x-i),y-j);}
struct Chemistry {std::array<float,4> family{},optical{};std::array<float,6> pigment{};float resonance=0;};
class Engine {
 Frame f_{};Settings s_{};Bands short_{},wide_{},motion_{},ignition_{};std::array<Chemistry,N> chemistry_{};std::array<std::array<RGB,D+1>,N> lut_{};bool have_=false,frozen_=false;double last_=0;
 float thickness(int i)const{return unit((db(f_.measured[i])+90)/90);}
 static float advance(float old,float target,float dt,float a,float r){return unit(old+(target-old)*(-std::expm1(-dt/(target>old?a:r))));}
 void prepare(){
 for(int i=0;i<N;++i){float a=0,b=0;int na=0,nb=0;for(int j=-14;j<=14;++j){float v=thickness(std::clamp(i+j,0,N-1));b+=v;++nb;if(std::abs(j)<=2){a+=v;++na;}}short_[i]=a/na;wide_[i]=b/nb;}
 for(int i=0;i<N;++i){float u=(i+.5f)/N,t=unit(f_.tonality[i]),m=unit(f_.transient),c=unit(f_.centroid),b=.55f*c+.45f*u;float ep=unit(u)*3;int ei=std::min(2,int(ep));float localEnergy=std::lerp(unit(f_.energy[ei]),unit(f_.energy[ei+1]),ep-ei);float energy=unit((db(f_.measured[i])+72)/66)*(.65f+.35f*localEnergy);float broad=unit(wide_[i]/std::max(.03f,short_[i]));
 auto family=normalize<4>({.25f+.65f*t*(1-m),.25f+.65f*b*(.5f+.5f*t),.25f+.65f*(1-t)+.25f*(1-b),.25f+.90f*m+.25f*(1-b)});
 float mass=1;for(int r=0;r<9;++r){float q=std::log2(hz(u)/references[r])/.45f;float k=unit(f_.referenceConfidence[r])*std::exp(-.5f*q*q)*2.f;for(int j=0;j<4;++j)family[j]+=k*signature[r][j];mass+=k;}for(auto& q:family)q/=mass;
 family=bounded(family,.045f,.68f);auto opt=family;for(auto& q:opt)q=std::pow(q,1.2f+.35f*broad);opt=bounded(opt,.025f,.78f);
 auto pig=normalize<6>({.035f+.08f*(1-b),.055f+.12f*(1-t),.12f+.25f*t*(1-b),.20f+.45f*m,.20f+.40f*t,.20f+.25f*b*(1-m)});
 chemistry_[i]={family,opt,pig,energy*t};
 if(s_.mode==Mode::Reactive)for(int j=0;j<=D;++j){float d=float(j)/D;lut_[i][j]=reactiveChroma(i,d);}
 }}
 RGB reactiveChroma(int i,float d)const{auto C=chemistry_[i];float arch=std::sin(std::numbers::pi_v<float>*d);float path=thickness(i)*arch;float slope=std::tanh((short_[std::min(i+1,N-1)]-short_[std::max(i-1,0)])*12);std::array<float,4> weights=C.optical;
 // Local optical selection, not chemical replacement; all 24 anchors remain available.
 float pref[4]{.5f*arch-.35f*slope,-.4f*slope-.25f*d,.4f*slope+.25f*d,-.25f*arch+.35f*slope};for(int k=0;k<4;++k)weights[k]*=std::exp(pref[k]*arch);weights=bounded(weights,.025f,.78f);
 RGB rad{};float total=0,expected=0;constexpr float absorb[6]{1.55f,1.2f,.94f,.70f,.62f,.38f};
 // 12-point quadrature; symmetric depth modulation conserves chemistry before attenuation.
 float mean=0;for(int q=0;q<6;++q)mean+=C.pigment[q]*(q-2.5f)/2.5f;
 for(int p=0;p<6;++p){float integral=0;float role=(p-2.5f)/2.5f;for(int z=0;z<12;++z){float v=(z+.5f)/12;integral+=(1+.28f*arch*(role-mean)*std::cos(std::numbers::pi_v<float>*v))*std::exp(-1.2f*path*v*absorb[p])/12;}for(int k=0;k<4;++k){RGB a=rgb(palette[k][p]);float w=weights[k]*C.pigment[p]*integral;rad=rad+a*w;total+=w;expected+=w*norm(chroma(a));}}
 RGB c=chroma(rad*(1/std::max(total,1e-9f)));float factor=std::clamp(1+.4f*(expected/std::max(total*norm(c),1e-8f)-1),1.f,1.65f);c=c*factor;
 // Champagne is a zero-luma optical chroma contribution, never a new yellow pigment.
 RGB gold=chroma(RGB{1,.955f,.95f});c=c+gold*(1.7f*C.resonance*arch*bottomGate(d));return c;
 }
 public:
 void update(const Frame& in,Settings settings,double now){
 settings.range=std::isfinite(settings.range)?std::clamp(settings.range,24.f,144.f):60.f;settings.custom&=0xffffffu;
 if(settings.frozen){bool modeChanged=settings.mode!=s_.mode;s_=settings;frozen_=true;last_=now;if(modeChanged)prepare();return;}bool reset=!have_||frozen_||in.epoch!=f_.epoch||in.route!=f_.route;frozen_=false;s_=settings;
 float dt=std::isfinite(now)&&std::isfinite(last_)?float(std::clamp(now-last_,0.,.1)):0;last_=now;
 bool fresh=in.current&&std::isfinite(now)&&std::isfinite(in.publicationSeconds)&&now>=in.publicationSeconds&&now-in.publicationSeconds<=.25;
 if(reset){motion_.fill(0);ignition_.fill(0);}if(fresh){f_=in;for(auto& x:f_.measured)x=db(x);for(auto& x:f_.display)x=db(x);have_=true;}
 else {f_.measured.fill(-144);f_.display.fill(-144);f_.tonality.fill(0);f_.referenceConfidence.fill(0);f_.transient=0;f_.rms=0;}
 Bands next=motion_;for(int i=0;i<N;++i){float u=(i+.5f)/N;float power=fresh?unit((f_.measured[i]+72)/66):0;float bass=1-smooth((u-.17f)/.24f);float target=power*(.25f+.75f*bass);float neighbor=.5f*(motion_[std::max(0,i-1)]+motion_[std::min(N-1,i+1)]);target=unit(.82f*target+.18f*neighbor);next[i]=advance(motion_[i],target,dt,.12f,.78f);ignition_[i]=advance(ignition_[i],fresh?power*unit(f_.transient):0,dt,.065f,.28f);}motion_=next;if(settings.reducedMotion){motion_.fill(0);ignition_.fill(0);}prepare();
 }
 // Native adapter consumes the prepared chroma only. Its existing calibrated
 // luminance and authoritative coverage remain independent.
 RGB preparedChroma(float u,float d)const{
    u=unit(u);d=unit(d);float p=std::clamp(u*N-.5f,0.f,float(N-1)),z=d*D;
    int k=int(p),j=std::min(D-1,int(z));
    return mix(mix(lut_[k][j],lut_[k][j+1],z-j),mix(lut_[std::min(k+1,N-1)][j],lut_[std::min(k+1,N-1)][j+1],z-j),p-k);
 }
 const Chemistry& chemistry(int i)const{return chemistry_[std::clamp(i,0,N-1)];}
 float motion(int i)const{return motion_[std::clamp(i,0,N-1)];}
 Pixel pixel(float u,float v)const{u=unit(u);v=unit(v);float displayed=sample(f_.display,u),raw=sample(f_.measured,u);float top=unit(-displayed/s_.range);if(top>=1||v<top)return {};float d=unit((v-top)/std::max(1-top,1e-7f));int i=std::clamp(int(u*N),0,N-1);float arch=std::sin(std::numbers::pi_v<float>*d);float local=sample(short_,u),slope=std::tanh((short_[std::min(N-1,i+1)]-short_[std::max(0,i-1)])*12);float front=unit(.57f+.25f*arch+.18f*slope);float gain=opticalGain(d,front);float threshold=thermalThreshold(raw,-s_.range*v);RGB c{};
 switch(s_.mode){
 case Mode::Cloud: c=cloudColor(u,d);break; // reference-calibrated, not native R12 parity
 case Mode::HeatMap:c=thermal(threshold)*gain;break;
 case Mode::Custom: c=s_.custom==0x85878d?RGB{.52f,.53f,.55f}*gain:rgb(s_.custom)*gain;break;
 case Mode::Phantom:{float flow=sample(motion_,u),flash=sample(ignition_,u);float dc=.61f+.12f*(1-local)-.16f*flow*arch;float q=std::exp(-.5f*std::pow((d-dc)/(.24f+.08f*local),2));float q2=std::exp(-.5f*std::pow((d-.36f+.07f*flow*arch)/.26f,2));float chamber=unit(.35f+.65f*local);float p=unit(.23f+.27f*local+.61f*q*chamber+.09f*flow*arch+.07f*flash*arch);c=ramp(phantom,p);c=mix(c,rgb(phantom[3]),.115f*q2*(.55f+.45f*arch));c=c*std::lerp(.90f+.10f*(.5f+.5f*q2)*arch*arch,1.f,smooth((d-.66f)/.24f));break;}
 case Mode::Reactive:{float p=std::clamp(u*N-.5f,0.f,float(N-1)),z=d*D;int k=int(p),j=std::min(D-1,int(z));RGB q=mix(mix(lut_[k][j],lut_[k][j+1],z-j),mix(lut_[std::min(k+1,N-1)][j],lut_[std::min(k+1,N-1)][j+1],z-j),p-k);float level=unit((threshold+90)/90);float exposure=(.20f+.56f*std::pow(level,.60f))*gain;float presence=smooth((raw+144)/45);c=gamut(exposure*presence,q*presence);break;}
 }return {{unit(c.r),unit(c.g),unit(c.b)},true};}
};
} // namespace
