#include "../Source/RootsAudioEngine.h"
#include <cassert>
#include <iomanip>
#include <cmath>
#include <iostream>
#include <numbers>
#include <utility>
#include <vector>

namespace {
struct Result {double energy=0,peak=-144;};
struct PhaseResult {double error=0,rms=0,correlation=0;};
PhaseResult phaseAlignment(bool correction,double offset=1.10,
                           prism::bands::v2::Domain domain=prism::bands::v2::Domain::stereo,
                           int sr=48000,double frequency=350.0){
    const int count=2*sr;
    prism::bands::v2::Engine engine(sr);
    using namespace prism::bands::v2;
    Config low=engine.get(6),high=engine.get(7);
    low.hz=250;high.hz=500;low.phase=correction;low.enabled=true;low.domain=high.domain=domain;
    engine.config(6,low);engine.config(7,high);
    std::vector<float> l(count),r(count);
    for(int i=0;i<count;++i){
        const double phase=2*std::numbers::pi*frequency*i/sr;
        l[(size_t)i]=(float)(.4*std::sin(phase));
        r[(size_t)i]=(float)(.4*std::sin(phase-offset));
    }
    engine.process(l.data(),r.data(),count);
    double ls=0,lc=0,rs=0,rc=0,ll=0,rr=0,lr=0;
    const int begin=count/2;
    for(int i=begin;i<count;++i){
        const double phase=2*std::numbers::pi*frequency*i/sr;
        const double sn=std::sin(phase),cs=std::cos(phase);
        ls+=l[(size_t)i]*sn;lc+=l[(size_t)i]*cs;
        rs+=r[(size_t)i]*sn;rc+=r[(size_t)i]*cs;
        ll+=l[(size_t)i]*l[(size_t)i];
        rr+=r[(size_t)i]*r[(size_t)i];
        lr+=l[(size_t)i]*r[(size_t)i];
    }
    const double phaseL=std::atan2(lc,ls);
    const double phaseR=std::atan2(rc,rs);
    const double error=std::abs(std::remainder(
        phaseR-phaseL,2*std::numbers::pi));
    const double n=(double)(count-begin);
    return {error,std::sqrt((ll+rr)/(2*n)),
            lr/std::sqrt(std::max(1.0e-20,ll*rr))};
}
Result run(bool phase,double limit,bool opposing,double amplitude){
    constexpr int sr=48000,count=48000;
    prism::bands::v2::Engine engine(sr);
    using namespace prism::bands::v2;
    Config low=engine.get(6),high=engine.get(7);
    low.hz=250;high.hz=500;
    low.phase=phase;low.limit=limit;low.enabled=true;
    engine.config(6,low);engine.config(7,high);
    std::vector<float> l(count),r(count);
    for(int i=0;i<count;++i){
        const float x=(float)(amplitude*std::sin(2*std::numbers::pi*350*i/sr));
        l[(size_t)i]=x;r[(size_t)i]=opposing?-x:x;
    }
    engine.process(l.data(),r.data(),count);
    double rms=0;
    for(int i=count/2;i<count;++i){
        assert(std::isfinite(l[(size_t)i])&&std::isfinite(r[(size_t)i]));
        rms+=(double)l[(size_t)i]*l[(size_t)i]+(double)r[(size_t)i]*r[(size_t)i];
    }
    return {std::sqrt(rms/count),engine.meter().bandTerritoryPeakDb[3]};
}
double bandRms(double hz,bool bandEnabled,bool mono=false,bool antiPhase=false,bool muted=false,double gain=0){
    constexpr int sr=48000,count=48000;
    using namespace prism::bands::v2;
    Engine engine(sr);
    auto lo=engine.get(6),hi=engine.get(7);
    lo.hz=250;hi.hz=500;lo.enabled=bandEnabled;hi.enabled=bandEnabled;
    lo.muted=hi.muted=muted;
    engine.setBandTerritoryGain(3,gain);
    engine.config(6,lo);engine.config(7,hi);
    engine.setBandTerritoryMono(3,mono);
    std::vector<float> l(count),r(count);
    for(int i=0;i<count;++i){
        const float v=(float)(0.6*std::sin(2*std::numbers::pi*hz*i/sr));
        l[(size_t)i]=v;r[(size_t)i]=antiPhase?-v:v;
    }
    engine.process(l.data(),r.data(),count);
    double rms=0;
    for(int i=count/2;i<count;++i){
        const double v=antiPhase?(l[(size_t)i]-r[(size_t)i])*0.5:l[(size_t)i];
        assert(std::isfinite(v));rms+=v*v;
    }
    return std::sqrt(rms/(count/2));
}
std::pair<double,double> domainRms(prism::bands::v2::Domain domain,bool solo){
    constexpr int sr=48000,count=48000;
    using namespace prism::bands::v2;
    Engine engine(sr);
    auto lo=engine.get(0),hi=engine.get(1);
    lo.hz=200;hi.hz=2300;lo.domain=hi.domain=domain;
    engine.config(0,lo);engine.config(1,hi);
    engine.setBandTerritoryGain(0,solo?0:9);
    if(solo)engine.setSoloBandTerritory(0);
    std::vector<float> l(count),r(count);
    for(int i=0;i<count;++i){
        const double a=2*std::numbers::pi*900*i/sr;
        const double m=.18*std::sin(a),s=.12*std::cos(a);
        l[(size_t)i]=(float)(m+s);r[(size_t)i]=(float)(m-s);
    }
    engine.process(l.data(),r.data(),count);
    double mid=0,side=0;
    for(int i=count/2;i<count;++i){
        const double m=(l[(size_t)i]+r[(size_t)i])*.5;
        const double s=(l[(size_t)i]-r[(size_t)i])*.5;
        mid+=m*m;side+=s*s;
    }
    return {std::sqrt(mid/(count/2)),std::sqrt(side/(count/2))};
}
double soloMonoResidual(){
    constexpr int sr=48000,count=32768;
    using namespace prism::bands::v2;
    Engine engine(sr);
    auto lo=engine.get(8),hi=engine.get(9);
    lo.hz=500;hi.hz=2000;lo.tape=.5;lo.sparkle=.5;
    engine.config(8,lo);engine.config(9,hi);
    engine.setBandTerritoryGain(4,12);engine.setBandTerritoryMono(4,true);engine.setSoloBandTerritory(4);
    std::vector<float> l(count),r(count);
    for(int i=0;i<count;++i){
        const double x=.12*std::sin(2*std::numbers::pi*900*i/sr)
            +.035*std::sin(2*std::numbers::pi*6200*i/sr);
        l[(size_t)i]=(float)x;r[(size_t)i]=(float)(.85*x);
    }
    engine.process(l.data(),r.data(),count);
    double maximum=0;
    for(int i=count/2;i<count;++i)
        maximum=std::max(maximum,std::abs((double)l[(size_t)i]-r[(size_t)i]));
    return maximum;
}
}
// Run the same CARVE-before-dynamics path used by the production adapter.
double preUiRender(double gain,prism::bands::v2::Compressor comp,double offset,
                   double level,bool side,bool solo,double* other=nullptr,double ratio=0.0) {
    using namespace prism::bands::v2;
    constexpr int rate=48000;
    Engine engine(rate);
    surgery::CarveEngine carve;
    carve.prepare(rate);
    carve.bounds(4,500,2000);
    const auto channel=side?surgery::Channel::side:surgery::Channel::mid;
    carve.bandTerritoryDomain(4,channel);
    surgery::CarveConfig eq;
    eq.enabled=true;eq.hz=1000;eq.q=2;eq.gainDb=gain;
    carve.configure(4,0,eq);
    auto band=engine.get(8);
    band.comp=comp;band.compOffsetDb=offset;band.compRatio=ratio;
    band.domain=side?Domain::side:Domain::mid;
    engine.config(8,band);
    if(solo)engine.setSoloBandTerritory(4);
    std::vector<float> left(rate),right(rate);
    for(int i=0;i<rate;++i){
        const double x=level*std::sin(2*std::numbers::pi*i*1000/rate);
        left[(size_t)i]=(float)x;
        right[(size_t)i]=(float)(side?-x:x);
    }
    engine.process(left.data(),right.data(),left.size(),&carve);
    double energy=0.0,leak=0.0;
    for(int i=rate/2;i<rate;++i){
        const double l=left[(size_t)i],r=right[(size_t)i];
        const double processed=(side?l-r:l+r)*0.5;
        const double untouched=(side?l+r:l-r)*0.5;
        energy+=processed*processed;
        leak+=untouched*untouched;
    }
    if(other)*other=std::sqrt(leak/(rate/2));
    return 10.0*std::log10(energy/(level*level*rate/4));
}

bool verifyBandGain(){
    using namespace prism::bands::v2;
    for(const double rate:{44100.,48000.,96000.}){
        for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal){
            const auto low=Engine::defaults[(size_t)(bandOrdinal*2)];
            const auto high=Engine::defaults[(size_t)(bandOrdinal*2+1)];
            const auto band=scalpel::bands::GainBand::fromEdges(rate,low,high);
            const auto z=[rate](double hz){return std::polar(1.0,-2*std::numbers::pi*hz/rate);};
            for(const double target:{-60.,-12.,12.,60.}){
                const scalpel::bands::TerritoryGainResponse response(rate,low,high,target);
                for(const auto& sample:std::array<std::pair<double,double>,3>{{
                    {low,target*.5},{band.centerHz,target},{high,target*.5}}}){
                    const auto measured=20.0*std::log10(std::abs(response.transfer(z(sample.first))));
                    if(!std::isfinite(measured)||std::abs(measured-sample.second)>.003)return false;
                }
                if((bandOrdinal!=0&&bandOrdinal!=3&&bandOrdinal!=6)||std::abs(target)!=60.)continue;
                Engine engine(rate);
                engine.setBandTerritoryGain(bandOrdinal,target);
                constexpr double amplitude=.0005;
                const int count=(int)(rate*2.6),start=(int)(rate*2.);
                std::vector<float> l(count),r(count);
                for(int i=0;i<count;++i)
                    r[(size_t)i]=l[(size_t)i]=(float)(amplitude*std::sin(2*std::numbers::pi*band.centerHz*i/rate));
                engine.process(l.data(),r.data(),l.size());
                double out=0.0,in=0.0;
                for(int i=start;i<count;++i){
                    const auto dry=amplitude*std::sin(2*std::numbers::pi*band.centerHz*i/rate);
                    in+=dry*dry;
                    out+=(double)l[(size_t)i]*l[(size_t)i];
                }
                const auto measured=10.0*std::log10(out/in);
                if(!std::isfinite(measured)||std::abs(measured-target)>.12){
                    std::cerr<<"Band gain endpoint "<<rate<<' '<<bandOrdinal+1<<' '<<target<<' '<<measured<<"\n";
                    return false;
                }
            }
        }
    }
    return true;
}

double halfReleaseMs(prism::bands::v2::Compressor profile,int burstMs,double& firstDb){
    using namespace prism::bands::v2;
    constexpr int rate=48000,frame=48,bandOrdinal=4;
    Engine engine(rate);
    auto c=engine.get(bandOrdinal*2);
    c.comp=profile;
    c.compOffsetDb=-9;
    engine.config(bandOrdinal*2,c);
    std::array<float,frame> left{},right{};
    for(int t=0;t<500;++t)engine.process(left.data(),right.data(),frame);
    double endDb=0.0;
    for(int t=0;t<burstMs+500;++t){
        for(int i=0;i<frame;++i){
            const auto phase=2*std::numbers::pi*1000*(t*frame+i)/rate;
            left[(size_t)i]=right[(size_t)i]=t<burstMs?(float)(.35*std::sin(phase)):0.f;
        }
        engine.process(left.data(),right.data(),frame);
        const auto gr=engine.meter().dynamics[bandOrdinal].reductionDb;
        if(t==0)firstDb=gr;
        if(t==burstMs-1)endDb=gr;
        if(t>=burstMs&&endDb>0.0&&gr<=endDb*.5)return t-burstMs+1;
    }
    return 0.0;
}


// PGA-P01: isolated full-engine lifecycle verification, no production changes.
namespace pga_p01 {
using namespace prism::bands::v2;
constexpr std::array<int,4> rates{44100,48000,96000,192000};
constexpr std::array<double,8> edges{20,60,120,250,500,2000,6000,20000};
void configure(Engine& e,int b,double lo,double hi,Domain d,bool mono,bool mute){
 for(int i=0;i<2;++i){auto c=e.get(b*2+i);c.hz=i?hi:lo;c.domain=d;c.muted=mute;c.comp=Compressor::off;c.phase=false;c.limit=0.;e.config(b*2+i,c);}
 e.setBandTerritoryMono(b,mono);
}
struct Render{std::vector<float> l,r;};
Render render(Engine& e,int sr,double lo,double hi,int n,bool pureSide){
 Render z{std::vector<float>(n),std::vector<float>(n)};
 for(int i=0;i<n;++i){const auto t=double(i)/sr;const float s=.15f*std::sin(2*std::numbers::pi*std::sqrt(lo*hi)*t),m=pureSide?0.f:.03f*std::cos(2*std::numbers::pi*lo*t);z.l[i]=m+s;z.r[i]=m-s;}
 e.process(z.l.data(),z.r.data(),z.l.size());return z;
}
double diff(const Render& a,const Render& b){double x=0;for(size_t i=0;i<a.l.size();++i){if(!std::isfinite(a.l[i])||!std::isfinite(a.r[i])||!std::isfinite(b.l[i])||!std::isfinite(b.r[i]))return 1e99;x=std::max({x,std::abs(double(a.l[i])-b.l[i]),std::abs(double(a.r[i])-b.r[i])});}return x;}
int run(){int failed=0;std::cout<<std::setprecision(17)<<"test,old_rate,new_rate,band,mode,error,pass\n";
 for(int old:rates)for(int sr:rates)for(int b=0;b<7;++b)for(int mode=0;mode<5;++mode){
  const double lo=edges[b],hi=edges[b+1],w=hi-lo;bool mono=mode<2,mute=!mono;
  Domain d=mode==1||mode==4?Domain::side:mode==3?Domain::mid:Domain::stereo;
  Engine reused(old),fresh(sr);
  configure(reused,b,lo+.10*w,hi-.10*w,d,mono,mute);reused.prepare(old);render(reused,old,lo,hi,old/30,false);
  configure(reused,b,lo,hi,d,mono,mute);reused.prepare(sr);
  configure(fresh,b,lo,hi,d,mono,mute);fresh.prepare(sr);
  double e=diff(render(reused,sr,lo,hi,4096,false),render(fresh,sr,lo,hi,4096,false));bool pass=e==0.;failed+=!pass;
  std::cout<<"reprepare,"<<old<<','<<sr<<','<<b+1<<','<<mode<<','<<e<<','<<pass<<'\n';
 }
 for(int sr:rates)for(int b=0;b<7;++b)for(int mode=0;mode<2;++mode){
  const double lo=edges[b],hi=edges[b+1],w=hi-lo,L=lo+.08*w,H=hi-.08*w;bool mono=mode==0,mute=!mono;
  Engine moved(sr),ref(sr);
  configure(moved,b,lo,hi,Domain::stereo,mono,mute);moved.prepare(sr);
  configure(ref,b,L,H,Domain::stereo,mono,mute);ref.prepare(sr);
  render(moved,sr,lo,hi,sr/30,true);render(ref,sr,lo,hi,sr/30,true);
  configure(moved,b,L,H,Domain::mid,mono,mute);configure(ref,b,L,H,Domain::mid,mono,mute);
  render(moved,sr,lo,hi,1,true);render(ref,sr,lo,hi,1,true);
  configure(moved,b,L,H,Domain::stereo,mono,mute);configure(ref,b,L,H,Domain::stereo,mono,mute);
  double e=diff(render(moved,sr,lo,hi,4096,true),render(ref,sr,lo,hi,4096,true));bool pass=e==0.;failed+=!pass;
  std::cout<<"live_reset,"<<sr<<','<<sr<<','<<b+1<<','<<mode<<','<<e<<','<<pass<<'\n';
 }
 std::cout<<"PGA-P01 full-engine lifecycle: "<<616-failed<<"/616 PASS\n";
 return failed?1:0;
}
}

int main(){
    if(pga_p01::run()!=0)return 91;
    using prism::bands::v2::Compressor;
    using prism::bands::v2::Domain;
    using prism::bands::v2::Engine;
    if(!verifyBandGain())return 86;
    // Whole BAND level replaces the legacy bell. Recalled Q must never
    // narrow the owned interval or change its level. CARVE Q is independent.
    {
        using namespace prism::bands::v2;
        constexpr double sr=48000.0;
        constexpr int frames=48000;
        auto render=[](double q,double frequency,double gainDb){
            Engine engine(48000.0);
            engine.setBandTerritoryGain(4,gainDb);engine.setBandTerritoryQ(4,q);
            std::vector<float> l(frames),r(frames);
            double input=0.0,output=0.0;
            for(int i=0;i<frames;++i){
                const float x=(float)(.02*std::sin(2*std::numbers::pi*frequency*i/48000.0));
                l[(size_t)i]=r[(size_t)i]=x;
                if(i>=frames/2)input+=(double)x*x;
            }
            engine.process(l.data(),r.data(),frames);
            for(int i=frames/2;i<frames;++i)output+=(double)l[(size_t)i]*l[(size_t)i];
            return 10*std::log10(output/input);
        };
        const auto center=scalpel::bands::GainBand::fromEdges(sr,500,2000).centerHz;
        for(const double q:{0.5,1.0,2.0,4.0}){
            if(std::abs(render(q,center,12.0)-12.0)>.03
                ||std::abs(render(q,500,0.0))>1.e-7)return 89;
        }
        for(const double frequency:{650.,1000.,1550.})
            for(const double q:{.5,1.,4.})
                for(const double db:{-24.,12.,24.})
                    if(std::abs(render(q,frequency,db)-db)>.02)return 89;
        std::cout<<"Whole-band level: flat interior, neutral and legacy Q recall invariants passed\n";
    }

    std::cout<<"BAND LEVEL: shared analytic shoulders and flat interior in all seven bands; measured ±60 dB at 44.1/48/96 kHz\n";
    for(const double gain:{-40.,-12.,0.,12.,40.}){
        double leakage=1.0;
        const double measured=preUiRender(gain,Compressor::off,0.0,.001,true,false,&leakage);
        if(!std::isfinite(measured)||std::abs(measured-gain)>.03||leakage>1e-8){
            std::cerr<<"Signed CARVE mismatch: "<<gain<<" -> "<<measured<<" leakage "<<leakage<<"\n";
            return 80;
        }
    }
    const double clean=preUiRender(0,Compressor::dynamics176E,0,.35,false,false);
    const double dense=preUiRender(0,Compressor::dynamicsCE1B,0,.35,false,false);
    const double driven=preUiRender(0,Compressor::dynamics176E,-9,.35,false,false);
    const double quiet=preUiRender(0,Compressor::dynamics176E,0,.015,false,false);
    const double carved=preUiRender(12,Compressor::dynamics176E,0,.08,false,false);
    const double audition=preUiRender(12,Compressor::off,0,.005,true,true);
    if(!(clean<0&&dense<clean&&driven<clean&&quiet>0.5&&carved<11.5&&audition>9.0)){
        std::cerr<<"Pre-UI dynamics/solo: "<<clean<<' '<<dense<<' '<<driven<<' '<<quiet<<' '<<carved<<' '<<audition<<"\n";
        return 81;
    }
    for(const auto comp:{Compressor::dynamics176E,Compressor::dynamicsCE1B}){
        const double loudNeg=preUiRender(0,comp,-9,.35,false,false);
        const double loudCenter=preUiRender(0,comp,0,.35,false,false);
        const double loudPos=preUiRender(0,comp,9,.35,false,false);
        const double quietNeg=preUiRender(0,comp,-9,.012,false,false);
        const double quietCenter=preUiRender(0,comp,0,.012,false,false);
        const double quietPos=preUiRender(0,comp,9,.012,false,false);
        const double silenceFloor=preUiRender(0,comp,9,1e-5,false,false);
        if(!(loudNeg<loudCenter-1.0&&loudCenter<loudPos-1.0&&std::abs(quietNeg)<.04
            &&quietCenter>1.0&&quietPos>quietCenter+.50&&quietPos<=9.05&&std::abs(silenceFloor)<.04)){
            std::cerr<<"Signed comp threshold: "<<loudNeg<<' '<<loudCenter<<' '<<loudPos<<" / "
                <<quietNeg<<' '<<quietCenter<<' '<<quietPos<<" / "<<silenceFloor<<"\n";return 85;
        }
    }
    double fastAttack=0.0,opticalAttack=0.0;
    const auto fastRelease=halfReleaseMs(Compressor::dynamics176E,500,fastAttack);
    const auto shortRelease=halfReleaseMs(Compressor::dynamicsCE1B,10,opticalAttack);
    const auto sustainedRelease=halfReleaseMs(Compressor::dynamicsCE1B,500,opticalAttack);
    if(!(fastRelease>0.0&&shortRelease>0.0&&fastAttack>opticalAttack
        &&sustainedRelease>shortRelease*1.25)){
        std::cerr<<"Dynamics timing: "<<fastAttack<<' '<<opticalAttack<<' '
            <<shortRelease<<' '<<sustainedRelease<<"\n";
        return 87;
    }
    std::cout<<"Signed CARVE endpoints, threshold polarity, peak attack and optical release memory verified\n";

    // PHASE CORRECTION must reduce a measured L/R phase offset without
    // achieving the result by attenuating stereo energy.
    for(const auto profile:{Compressor::dynamics176E,Compressor::dynamicsCE1B}){
        const double low=preUiRender(0,profile,0,.5,false,false,nullptr,2.0);
        const double high=preUiRender(0,profile,0,.5,false,false,nullptr,12.0);
        if(!(high<low-1.0))return 82;
    }
    const auto phaseDry=phaseAlignment(false);
    const auto phaseCorrected=phaseAlignment(true);
    assert(phaseDry.error>0.80);
    assert(phaseCorrected.error<phaseDry.error*0.45);
    assert(phaseCorrected.correlation>phaseDry.correlation+0.30);
    assert(phaseCorrected.rms>phaseDry.rms*0.80);
    assert(phaseCorrected.rms<phaseDry.rms*1.20);
    for(const double offset:{-1.10,0.0,1.10,3.141592653589793}){
        const auto dry=phaseAlignment(false,offset);
        const auto corrected=phaseAlignment(true,offset);
        // The dry portion outside the band remains in the mix, including
        // at a full polarity reversal through finite filter skirts.
        const bool oppositePolarity=offset>3.0;
        if(corrected.error>(oppositePolarity?0.55:0.40)
            ||std::abs(corrected.rms/dry.rms-1.0)>(oppositePolarity?0.20:0.13)){
            std::cerr<<"Stereo phase error or energy: "<<offset<<' '<<corrected.error<<' '<<corrected.rms/dry.rms<<"\n";
            return 83;
        }
    }
    for(const auto domain:{prism::bands::v2::Domain::mid,prism::bands::v2::Domain::side}){
        const auto routedDry=phaseAlignment(false,1.1,domain);
        const auto routedWet=phaseAlignment(true,1.1,domain);
        if(routedDry.error!=routedWet.error||routedDry.rms!=routedWet.rms)return 84;
    }
    // WP09D.55B: verify the existing algorithm across host sample rates,
    // both offset polarities and a coherent already-aligned signal.
    for(int sr:{44100,48000,96000,192000}){
        for(double offset:{-1.10,0.0,1.10}){
            const auto dry=phaseAlignment(false,offset,Domain::stereo,sr);
            const auto wet=phaseAlignment(true,offset,Domain::stereo,sr);
            const double ratio=wet.rms/std::max(1.e-12,dry.rms);
            std::cout<<"PHASE sr="<<sr<<" offset="<<offset<<" dry_error="<<dry.error
                <<" wet_error="<<wet.error<<" energy_ratio="<<ratio<<'\n';
            if(!std::isfinite(ratio)||!std::isfinite(wet.error)
                ||ratio<.80||ratio>1.20||wet.error>std::max(.05,dry.error*.65))return 85;
        }
        for(auto domain:{Domain::mid,Domain::side}){
            const auto dry=phaseAlignment(false,1.10,domain,sr);
            const auto wet=phaseAlignment(true,1.10,domain,sr);
            if(dry.error!=wet.error||dry.rms!=wet.rms)return 86;
        }
    }
    // WP05: compressor and optical LEVEL gains multiply, using unchanged
    // independent detector inputs. In a single-band audition the four renders
    // obey wetBoth*dry == wetComp*wetLimit after the audition transition.
    for(const auto profile:{Compressor::dynamics176E,Compressor::dynamicsCE1B})
    for(const auto domain:{prism::bands::v2::Domain::stereo,
                           prism::bands::v2::Domain::mid,
                           prism::bands::v2::Domain::side})
    for(const double depth:{0.35,1.0}){
        using namespace prism::bands::v2;
        constexpr int sampleRate=48000,frames=96000;
        const double frequency=std::sqrt(500.0*2000.0);
        auto render=[&](bool comp,bool limit){
            Engine engine(sampleRate);
            auto low=engine.get(8),high=engine.get(9);
            low.hz=500;high.hz=2000;
            low.domain=high.domain=domain;
            low.comp=comp?profile:Compressor::off;
            low.compOffsetDb=-9.0;low.compRatio=20.0;
            low.limit=limit?depth:0.0;
            engine.config(8,low);engine.config(9,high);
            engine.setSoloBandTerritory(4);
            std::vector<float> l(frames),r(frames);
            for(int i=0;i<frames;++i){
                const float v=(float)(0.95*std::sin(2*std::numbers::pi*frequency*i/sampleRate));
                l[(size_t)i]=v;r[(size_t)i]=domain==Domain::side?-v:v;
            }
            engine.process(l.data(),r.data(),frames);
            return l;
        };
        const auto dry=render(false,false),comp=render(true,false);
        const auto limit=render(false,true),both=render(true,true);
        double peakError=0.0,peakDry=0.0;
        for(int i=frames/2;i<frames;++i){
            const auto j=(size_t)i;
            if(!std::isfinite(both[j]))return 88;
            peakDry=std::max(peakDry,std::abs((double)dry[j]));
            peakError=std::max(peakError,std::abs((double)both[j]*dry[j]-(double)comp[j]*limit[j]));
            if(std::abs(dry[j])>0.01&&both[j]*dry[j]<0.0f)return 88;
        }
        if(peakDry<0.1||peakError>2.e-6){
            std::cerr<<"WP05 gain composition failed: "<<(int)profile<<' '
                     <<(int)domain<<' '<<depth<<' '<<peakError<<'\n';
            return 88;
        }
    }
    std::cout<<"WP05 12 combined dynamics cases: positive gain and multiplicative identity passed\n";
    // Optical amount applies measurable reduction without brickwall claims.
    const auto loudDry=run(false,0,false,.95);
    const auto loudOpto=run(false,1,false,.95);
    assert(loudOpto.energy<loudDry.energy);
    assert(loudOpto.energy>0);
    assert(std::isfinite(loudOpto.peak));
    // Off is fully neutral to band processing where defaults are all zero.
    const auto neutral=run(false,0,false,.95);
    assert(neutral.energy==loudDry.energy);
    // BAND OFF is neutral, independent MUTE retains the spectral-removal gate.
    const auto inside=bandRms(350,true);
    const auto off=bandRms(350,false);
    const auto muted=bandRms(350,true,false,false,true);
    const auto offMuted=bandRms(350,false,false,false,true);
    const auto outside=bandRms(8000,true,false,false,true);
    const auto outsideReference=bandRms(8000,true);
    const auto offGain=bandRms(350,false,false,false,false,12);
    const auto onGain=bandRms(350,true,false,false,false,12);
    if(std::abs(off-inside)>1.e-6||std::abs(offGain-inside)>1.e-6
       ||muted>=inside*.35||offMuted>=inside*.35||outside<=outsideReference*.65
       ||onGain<=inside*1.2||std::abs(bandRms(350,false,true,true)-bandRms(350,true,false,true))>1.e-6){
        std::cerr<<"WP02 OFF/MUTE invariant failed: "<<inside<<" "<<off<<" "<<muted<<" "<<offMuted<<" "<<offGain<<" "<<onGain<<"\n";return 84;
    }
    std::cout<<"WP02 OFF neutral, MUTE independent, gain and MONO bypass PASS\n";
    // MONO works on the selected band's anti-phase SIDE signal.
    const auto stereoSide=bandRms(350,true,false,true);
    const auto monoSide=bandRms(350,true,true,true);
    assert(monoSide<stereoSide*.7);
    // EQ DOMAIN is a real per-band MID/SIDE processing target: with +9 dB
    // BAND gain, MID alters only MID and SIDE alters only SIDE.
    const auto mid=domainRms(prism::bands::v2::Domain::mid,false);
    const auto side=domainRms(prism::bands::v2::Domain::side,false);
    const double baselineM=.18/std::sqrt(2),baselineS=.12/std::sqrt(2);
    assert(mid.first>baselineM*1.08&&std::abs(mid.second-baselineS)<.005);
    assert(side.second>baselineS*1.08&&std::abs(side.first-baselineM)<.005);
    // WP09D.55A: MID route must immediately leave SIDE untouched, including
    // legacy SPACE and the residual MONO envelope after a live domain switch.
    for(int rate:{44100,48000,96000,192000}){
        Engine engine(rate);
        auto low=engine.get(6),high=engine.get(7);
        low.hz=250;high.hz=500;low.space=0;low.enabled=true;
        engine.config(6,low);engine.config(7,high);
        engine.setBandTerritoryMono(3,true);
        constexpr int frames=256;
        std::array<float,frames> l{},r{};
        auto fill=[&](int block){
            for(int i=0;i<frames;++i){
                const double t=(block*frames+i)/(double)rate;
                const double m=.15*std::sin(2*std::numbers::pi*350*t);
                const double s=.2*std::cos(2*std::numbers::pi*350*t);
                l[(size_t)i]=(float)(m+s);r[(size_t)i]=(float)(m-s);
            }
        };
        for(int block=0;block<rate/frames;++block){fill(block);engine.process(l.data(),r.data(),frames);}
        low.domain=high.domain=Domain::mid;engine.config(6,low);engine.config(7,high);
        engine.setBandTerritoryGain(3,9);
        double worst=0;
        for(int block=rate/frames;block<rate/frames+32;++block){
            fill(block);const auto inputL=l,inputR=r;
            engine.process(l.data(),r.data(),frames);
            for(int i=0;i<frames;++i)
                worst=std::max(worst,std::abs(.5*((double)l[(size_t)i]-r[(size_t)i]-inputL[(size_t)i]+inputR[(size_t)i])));
        }
        if(worst>2e-6){std::cerr<<"MID legacy SPACE/MONO side leakage: "<<rate<<' '<<worst<<'\n';return 89;}
    }
    // Phase research: independently measure the actual engine, not only the
    // center-frequency fixture. Broad-band phase offsets are not a single
    // universal rotation. Log the empirical error and energy for review.
    for(int rate:{44100,48000,96000,192000})for(double hz:{270.,350.,475.}){
        auto measure=[&](bool enabled){
            Engine engine(rate);auto lo=engine.get(6),hi=engine.get(7);
            lo.hz=250;hi.hz=500;lo.phase=enabled;
            engine.config(6,lo);engine.config(7,hi);
            std::vector<float> l(rate),r(rate);
            for(int i=0;i<rate;++i){const double p=2*std::numbers::pi*hz*i/rate;
                l[(size_t)i]=(float)(.25*std::sin(p));r[(size_t)i]=(float)(.18*std::sin(p-1.1));}
            engine.process(l.data(),r.data(),l.size());
            double ls=0,lc=0,rs=0,rc=0,e=0;
            for(int i=rate/2;i<rate;++i){const double p=2*std::numbers::pi*hz*i/rate;
                const auto a=l[(size_t)i],b=r[(size_t)i];ls+=a*std::sin(p);lc+=a*std::cos(p);
                rs+=b*std::sin(p);rc+=b*std::cos(p);e+=(double)a*a+(double)b*b;}
            return std::pair{std::abs(std::remainder(std::atan2(rc,rs)-std::atan2(lc,ls),2*std::numbers::pi)),std::sqrt(e/rate)};
        };
        const auto dry=measure(false),wet=measure(true);
        if(!std::isfinite(wet.first)||!std::isfinite(wet.second)||wet.second>dry.second*1.5)return 90;
        std::cout<<"PHASE EDGE diagnostic "<<rate<<' '<<hz<<' '<<dry.first<<' '<<wet.first<<' '<<wet.second/dry.second<<'\n';
    }
    // SOLO audition must obey the selected EQ DOMAIN even at neutral gain.
    const auto soloMid=domainRms(prism::bands::v2::Domain::mid,true);
    const auto soloSide=domainRms(prism::bands::v2::Domain::side,true);
    assert(soloMid.first>.01&&soloMid.second<1.0e-4);
    assert(soloSide.second>.01&&soloSide.first<1.0e-4);
    assert(soloMonoResidual()<1e-6);
    std::cout<<"Scalpel bands: OFF neutral bypass, independent MUTE, MONO selected-side reduction, MID/SIDE EQ DOMAIN routing and SOLO audition, PHASE CORRECTION, LIMIT optical leveling PASS\n";
}
