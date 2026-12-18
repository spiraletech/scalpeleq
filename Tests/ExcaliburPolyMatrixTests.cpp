#include "../Source/ExcaliburPolyMatrix.h"
#include "../Source/ExcaliburPolyVision.h"
#include <cmath>
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using excalibur::poly::Matrix;
using prism::bands::v2::Config;
using prism::bands::v2::Engine;
constexpr int band=4;
struct Result{double mid,side;};
Result measure(double rate,std::array<double,4> gains,int carveDomain=-1,double carveGain=0.,int type=0,bool mute=false,bool allSolo=false,
               unsigned soloMask=0,prism::bands::v2::Domain suppression=prism::bands::v2::Domain::stereo){
    auto m=std::make_unique<Matrix>();m->prepare(rate);
    const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
    const double hz=std::round(std::sqrt(lo*hi));
    for(int d=0;d<4;++d)for(int b=0;b<7;++b){
        Config c;c.muted=mute&&b==band;
        m->configureBand(d,b,Engine::defaults[b*2],Engine::defaults[b*2+1],c,b==band?gains[(size_t)d]:0.,1.,false,suppression);
    }
    if(carveDomain>=0){
        surgery::CarveConfig c;c.enabled=true;c.hz=hz;c.q=2.;c.gainDb=carveGain;c.filterType=type;
        m->configureCarve(carveDomain,band,0,c);
    }
    if(allSolo)m->setSoloMask(127);
    else if(soloMask)m->setSoloMask(soloMask);
    std::vector<float> l((size_t)(rate*2)),r(l.size());
    double inputM=0,inputS=0;
    for(size_t i=0;i<l.size();++i){
        const double x=.005*std::sin(2.*std::numbers::pi*hz*i/rate);
        const double y=.003*std::cos(2.*std::numbers::pi*hz*i/rate);
        l[i]=float(x+y);r[i]=float(x-y);
        if(i>=size_t(rate)){inputM+=x*x;inputS+=y*y;}
    }
    for(size_t offset=0;offset<l.size();offset+=256)
        m->process(l.data()+offset,r.data()+offset,std::min(size_t(256),l.size()-offset));
    double outM=0,outS=0;
    for(size_t i=(size_t)rate;i<l.size();++i){
        const double a=.5*(l[i]+r[i]),b=.5*(l[i]-r[i]);
        if(!std::isfinite(a)||!std::isfinite(b))return {1.e9,1.e9};
        outM+=a*a;outS+=b*b;
    }
    return {10.*std::log10(std::max(1.e-30,outM)/inputM),10.*std::log10(std::max(1.e-30,outS)/inputS)};
}
bool close(double a,double b,double tolerance=.08){return std::isfinite(a)&&std::abs(a-b)<tolerance;}
}
int main(){
    int measured=0;
    for(double sr:{44100.,48000.,96000.}){
        for(int d=0;d<4;++d){
            std::array<double,4> gains{};gains[(size_t)d]=6.;
            const auto x=measure(sr,gains);
            if(!close(x.mid,d==2?0.:6.)||!close(x.side,d==1?0.:6.)){
                std::cerr<<"R13 MATRIX gain isolation "<<sr<<" "<<d<<" "<<x.mid<<" "<<x.side<<"\n";return 1;
            }
            ++measured;
        }
        const auto x=measure(sr,{2.,-3.,6.,3.});
        if(!close(x.mid,2.)||!close(x.side,11.))return 2;
        ++measured;
        const auto neutral=measure(sr,{});
        if(!close(neutral.mid,0.,.001)||!close(neutral.side,0.,.001))return 3;
        ++measured;
    }
    for(int d=0;d<4;++d){
        const auto x=measure(48000.,{},d,6.);
        if((d==2?!close(x.mid,0.,.01):!close(x.mid,6.,.3))||
           (d==1?!close(x.side,0.,.01):!close(x.side,6.,.3))){
            std::cerr<<"R13 MATRIX CARVE isolation "<<d<<" "<<x.mid<<" "<<x.side<<"\n";return 4;
        }
        ++measured;
    }
    // Each type has an audible signed gain adjustment. Shape-only
    // types preserve their zero-dB shape and trim the filtered branch.
    for(double rate:{44100.,48000.,96000.})for(int type=0;type<10;++type){
        using namespace excalibur::precision;
        if(!supportsGain(type))return 24;
        Bell zero,boost,cut;
        if(!designType(rate,1200.,2.,0.,2,type,zero)||
           !designType(rate,1200.,2.,6.,2,type,boost)||
           !designType(rate,1200.,2.,-6.,2,type,cut))return 24;
        double delta=0.;
        for(double hz:{300.,600.,1200.,2400.,4800.}){
            const auto z=std::polar(1.,-2.*std::numbers::pi*hz/rate);
            const auto a=transfer(zero,z),b=transfer(boost,z),c=transfer(cut,z);
            delta=std::max(delta,std::abs(b-c));
            if(!usesGain(type)&&std::abs(a)>1.e-5){
                if(std::abs(b/a-std::pow(10.,.3))>1.e-7||
                   std::abs(c/a-std::pow(10.,-.3))>1.e-7)return 24;
            }
        }
        if(delta<.1)return 24;
    }
    std::cout<<"R10 all ten CARVE types expose measured signed gain at three sample rates\n";
    for(int type=0;type<10;++type){
        const auto x=measure(48000.,{},3,-6.,type);
        if(!std::isfinite(x.mid)||!std::isfinite(x.side)||std::abs(x.mid)>200.||std::abs(x.side)>200.)return 5;
        excalibur::poly::Vision v;
        const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
        const double hz=std::round(std::sqrt(lo*hi));
        auto& b=v.stages[3].bands[band];b.configure(48000.,lo,hi,true,0.);
        surgery::CarveConfig c;c.enabled=true;c.hz=hz;c.q=2.;c.gainDb=-6.;c.filterType=type;
        b.configureCarve(48000.,0,c,true);
        const auto h=v.transfer(48000.,std::polar(1.,-2.*std::numbers::pi*hz/48000.));
        const auto target=excalibur::poly::Vision::db(h[0]);
        if(!close(x.mid,target,.3)||!close(x.side,target,.3)){
            std::cerr<<"VISION target versus measured shape "<<type<<" "<<target<<" "<<x.mid<<" "<<x.side<<"\n";return 8;
        }
        ++measured;
    }
    {
        excalibur::poly::Vision v;constexpr std::array<double,4> gains{2.,-3.,6.,3.};
        const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
        const double hz=std::round(std::sqrt(lo*hi));
        for(int d=0;d<4;++d)v.stages[(size_t)d].bands[band].configure(48000.,lo,hi,true,gains[(size_t)d]);
        const auto h=v.transfer(48000.,std::polar(1.,-2.*std::numbers::pi*hz/48000.));
        const auto x=measure(48000.,gains);
        if(!close(x.mid,excalibur::poly::Vision::db(h[0]))||!close(x.side,excalibur::poly::Vision::db(h[1])))return 8;
        std::cout<<"VISION ten shape targets and independent combined gain comparison PASS\n";
    }
    const auto muted=measure(48000.,{6.,6.,6.,6.},3,6.,0,true);
    if(muted.mid>-40.||muted.side>-40.){
        std::cerr<<"R13 MATRIX final mute "<<muted.mid<<" "<<muted.side<<"\n";return 6;
    }
    const auto normal=measure(48000.,{2.,-3.,6.,3.}),solo=measure(48000.,{2.,-3.,6.,3.},-1,0.,0,false,true);
    if(!close(normal.mid,solo.mid,.001)||!close(normal.side,solo.side,.001))return 7;
    std::cout<<"R13 MATRIX measured "<<measured<<" gain/neutral/CARVE cases plus final mute and all-solo equivalence PASS\n";
    // R05: normal playback and explicit SOLO must preserve the same
    // unaffected lane when MUTE is assigned to a physical M/S domain.
    {
        using prism::bands::v2::Domain;
        std::ofstream audit("polyprecision-mute-lane-audit.csv");
        audit<<"rate,solo,domain,mid_delta_db,side_delta_db\n";
        for(double rate:{44100.,48000.,96000.})
        for(unsigned soloMask:{0u,1u<<band}){
            const auto baseline=measure(rate,{},-1,0.,0,false,false,soloMask);
            for(auto domain:{Domain::mid,Domain::side,Domain::stereo}){
                const auto muted=measure(rate,{},-1,0.,0,true,false,soloMask,domain);
                const double mid=muted.mid-baseline.mid,side=muted.side-baseline.side;
                audit<<rate<<','<<soloMask<<','<<int(domain)<<','<<mid<<','<<side<<'\n';
                audit.flush();
                const bool midOK=domain==Domain::side?close(mid,0.,.08):std::isfinite(mid)&&mid<-40.;
                const bool sideOK=domain==Domain::mid?close(side,0.,.08):std::isfinite(side)&&side<-40.;
                if(!midOK||!sideOK){
                    std::cerr<<"R05 MUTE physical lane drift "<<rate<<" "<<soloMask<<" "<<int(domain)
                             <<" "<<mid<<" "<<side<<'\n';return 22;
                }
            }
        }
        std::cout<<"R05 MUTE normal/SOLO lane isolation: 18 measured cases PASS\n";
    }
    // R03: the historical detector selector is hidden and retained for
    // compatibility. It must not silently alter either approved modern
    // profile, even while automated during active gain reduction.
    {
        using prism::bands::v2::Compressor;
        using prism::bands::v2::Detector;
        std::ofstream audit("polyprecision-compressor-detector-audit.csv");
        audit<<"rate,domain,profile,max_sample_delta,maximum_reduction_db\n";
        for(double rate:{44100.,48000.,96000.})
        for(int d=0;d<4;++d)
        for(auto profile:{Compressor::dynamics176E,Compressor::dynamicsCE1B}){
            auto reference=std::make_unique<Matrix>();
            auto automated=std::make_unique<Matrix>();
            reference->prepare(rate);automated->prepare(rate);
            const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
            const double hz=std::sqrt(lo*hi);
            Config c;c.comp=profile;c.compOffsetDb=-9.;c.compRatio=12.;
            constexpr size_t block=256;
            std::array<float,block> l{},r{},al{},ar{};
            double maximumReduction=0.,maximumDelta=0.;
            for(int n=0;n<64;++n){
                c.detector=Detector::linked;
                reference->configureBand(d,band,lo,hi,c,0.,1.);
                c.detector=static_cast<Detector>((n/8)%4);
                automated->configureBand(d,band,lo,hi,c,0.,1.);
                for(size_t i=0;i<block;++i){
                    const double angle=2.*std::numbers::pi*hz*(n*block+i)/rate;
                    const double mid=.25*std::sin(angle),side=.17*std::cos(angle);
                    l[i]=float(mid+side);r[i]=float(mid-side);
                }
                al=l;ar=r;
                reference->processStageForDiagnostics(d,l.data(),r.data(),block);
                automated->processStageForDiagnostics(d,al.data(),ar.data(),block);
                const auto x=reference->meter(d).dynamics[(size_t)band];
                const auto y=automated->meter(d).dynamics[(size_t)band];
                if(!std::isfinite(x.detectorDb)||!std::isfinite(x.reductionDb)||
                   !std::isfinite(x.appliedDb)||x.detectorDb!=y.detectorDb||
                   x.reductionDb!=y.reductionDb||x.liftDb!=y.liftDb||x.appliedDb!=y.appliedDb){
                    std::cerr<<"R03 detector meter drift "<<rate<<" "<<d<<" "<<int(profile)<<" "<<n<<'\n';return 21;
                }
                maximumReduction=std::max(maximumReduction,x.reductionDb);
                for(size_t i=0;i<block;++i){
                    if(!std::isfinite(l[i])||!std::isfinite(r[i])||!std::isfinite(al[i])||!std::isfinite(ar[i]))return 21;
                    maximumDelta=std::max({maximumDelta,std::abs(double(l[i])-al[i]),std::abs(double(r[i])-ar[i])});
                }
            }
            audit<<rate<<','<<d<<','<<int(profile)<<','<<maximumDelta<<','<<maximumReduction<<'\n';
            audit.flush();
            // Reject a vacuous null from a compressor that never engages.
            if(maximumDelta!=0.||maximumReduction<1.){
                std::cerr<<"R03 detector compatibility "<<rate<<" "<<d<<" "<<int(profile)
                         <<" delta="<<maximumDelta<<" reduction="<<maximumReduction<<'\n';return 21;
            }
        }
        std::cout<<"R03 modern compressor hidden detector automation: 24 active cases, exact samples and meters PASS\n";
    }
    // Full occupancy, not a neutral fast path. Measure actual processing
    // against block deadlines across common rates and host block sizes.
    std::ofstream evidence("polyprecision-realtime-budget.csv");
    evidence<<"rate,block,active_bands,active_carves,mean_deadline_fraction,p95_deadline_fraction,maximum_deadline_fraction,peak\n";
    // Exact coefficient and packed-lane checks independent of the full DSP.
    for(double rate:{44100.,48000.,96000.})for(double db:{-60.,-6.,-.75,0.,.75,6.,60.}){
        for(int b=0;b<7;++b){
            const double lo=Engine::defaults[b*2],hi=Engine::defaults[b*2+1];
            scalpel::bands::TerritoryGainGeometry geometry;geometry.configure(rate,lo,hi);
            const scalpel::bands::TerritoryGainResponse dense(rate,lo,hi,db),cached(geometry,db);
            scalpel::bands::TerritoryGainFilter l,r;
            scalpel::bands::TerritoryGainPair pair;
            l.setResponse(dense);r.setResponse(dense);pair.setResponse(cached);
            for(int i=0;i<2048;++i){
                double a=.1*std::sin(.13*i),b=.07*std::cos(.19*i);
                const auto al=l.sample(a),br=r.sample(b);
                pair.sample(a,b);
                if(a!=al||b!=br){std::cerr<<"Cached geometry / packed gain mismatch\n";return 11;}
            }
        }
    }
    // Distinct, changing gains and nonidentical filter geometry: prove cache
    // misses and replacement are correct, not just repeated settings.
    {
        auto cache=std::make_unique<scalpel::bands::TerritoryGainCache>();
        for(double rate:{44100.,48000.,96000.}){
            cache->reset();
            for(int i=0;i<192;++i)for(int b=0;b<7;++b){
                const double lo=Engine::defaults[b*2],hi=Engine::defaults[b*2+1];
                const double db=std::sin(i*.11+b*.37)*35.;
                const double moved=lo+(hi-lo)*.003*(i%5);
                scalpel::bands::TerritoryGainGeometry g;g.configure(rate,moved,hi);
                const auto& got=cache->get(b,moved,hi,db,g);
                const scalpel::bands::TerritoryGainResponse expected(rate,moved,hi,db);
                for(size_t j=0;j<got.sections.size();++j){
                    const auto& x=got.sections[j];const auto& y=expected.sections[j];
                    if(x.b0!=y.b0||x.b1!=y.b1||x.b2!=y.b2||x.a1!=y.a1||x.a2!=y.a2){
                        std::cerr<<"Territory cache coefficient mismatch\n";return 12;
                    }
                }
            }
        }
    }
    // Verify exact output through live parameter changes and overlapping
    // profile crossfades. Independent stereo state is mandatory.
    {
        auto cache=std::make_unique<excalibur::precision::BellDesignCache>();
        for(double rate:{44100.,48000.,96000.}){
            cache->reset();
            std::array<excalibur::precision::LiveBell,2> dense{},packed{};
            for(int step=0;step<160;++step){
                const double hz=80.+step*37.,q=.5+(step%23)*.25,db=(step%17)-8.;
                const int type=(step/4)%10,shape=step%4;
                for(int lane=0;lane<2;++lane){
                    const auto a=dense[(size_t)lane].configure(rate,hz,q,db,shape,type);
                    const auto b=packed[(size_t)lane].configure(rate,hz,q,db,shape,type,cache.get(),4);
                    if(a!=b)return 13;
                }
                for(int i=0;i<512;++i)for(int lane=0;lane<2;++lane){
                    const double x=.05*std::sin((step*512+i)*(.13+lane*.07));
                    if(dense[(size_t)lane].sample(x)!=packed[(size_t)lane].sample(x)){
                        std::cerr<<"CARVE coefficient cache / live transition mismatch\n";return 13;
                    }
                }
            }
        }
    }
    std::ofstream profile("polyprecision-stage-profile.csv");
    profile<<"rate,block,stage,mean_deadline_fraction\n";
    bool budgetPass=true;
    for(double rate:{44100.,48000.,96000.})for(int block:{64,256,512}){
        auto engine=std::make_unique<Matrix>();engine->prepare(rate);
        auto reference=std::make_unique<Matrix>();reference->prepare(rate,false);
        const auto configure=[&](Matrix& target){
        for(int d=0;d<4;++d)for(int b=0;b<7;++b){
            const double lo=Engine::defaults[b*2],hi=Engine::defaults[b*2+1];
            Config c;c.comp=d%2?prism::bands::v2::Compressor::dynamics176E:prism::bands::v2::Compressor::dynamicsCE1B;
            c.compOffsetDb=-3.;c.limit=.15;
            target.configureBand(d,b,lo,hi,c,(b+d)%2?-.75:.75,1.);
            for(int slot=0;slot<4;++slot){
                surgery::CarveConfig cv;cv.enabled=true;cv.hz=lo*std::pow(hi/lo,(slot+1.)/5.);
                cv.q=2.+slot;cv.gainDb=slot%2?-2.:1.;cv.steepness=3;
                cv.filterType=slot%2?0:3;cv.dynamic=slot==3;cv.thresholdDb=-48.;
                target.configureCarve(d,b,slot,cv);
            }
        }};
        configure(*engine);configure(*reference);
        std::vector<float> l((size_t)block),r(l.size()),rl(l.size()),rr(l.size());
        std::vector<double> timings;timings.reserve(192);double peak=0.,sum=0.;
        for(int n=0;n<224;++n){
            for(int i=0;i<block;++i){
                const double t=(n*block+i)/rate;
                l[(size_t)i]=float(.018*std::sin(2.*std::numbers::pi*110.*t)+.01*std::cos(2.*std::numbers::pi*1731.*t));
                r[(size_t)i]=float(.015*std::sin(2.*std::numbers::pi*110.*t)-.012*std::cos(2.*std::numbers::pi*1731.*t));
            }
            // Compare the first 32 warmup blocks with the unchanged dense
            // computation, including all four stages and dynamic slots.
            if(n<32){rl=l;rr=r;reference->process(rl.data(),rr.data(),rl.size());}
            const auto start=std::chrono::steady_clock::now();
            engine->process(l.data(),r.data(),l.size());
            const double ratio=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()*rate/block;
            if(n>=32){timings.push_back(ratio);sum+=ratio;}
            else for(size_t i=0;i<l.size();++i)
                if(l[i]!=rl[i]||r[i]!=rr[i]){
                    std::cerr<<"MATRIX optimized/dense sample mismatch "<<rate<<" "<<block<<" "<<n<<" "<<i<<"\n";return 10;
                }
            for(size_t i=0;i<l.size();++i){
                if(!std::isfinite(l[i])||!std::isfinite(r[i]))return 9;
                peak=std::max({peak,std::abs(double(l[i])),std::abs(double(r[i]))});
            }
        }
        std::sort(timings.begin(),timings.end());
        const double mean=sum/timings.size(),p95=timings[(timings.size()*95)/100],maximum=timings.back();
        evidence<<rate<<','<<block<<",28,112,"<<mean<<','<<p95<<','<<maximum<<','<<peak<<'\n';
        evidence.flush();
        std::cout<<"MATRIX stress "<<rate<<" Hz "<<block<<" samples mean="<<mean<<" p95="<<p95<<" max="<<maximum<<" peak="<<peak<<'\n';
        // Mean must remain within realtime; p95 must also meet the block
        // deadline. Retain max separately because shared CI can preempt.
        if(mean>=1.||p95>=1.||peak>4.)budgetPass=false;
        // Untimed by the acceptance gate: independent stage attribution.
        // Fresh engine reproduces the settling window used by the gate.
        if(rate==96000.&&block==64){
            auto probe=std::make_unique<Matrix>();probe->prepare(rate);configure(*probe);
            std::array<double,4> stageSum{};
            for(int n=0;n<224;++n){
                for(int i=0;i<block;++i){
                    const double t=(n*block+i)/rate;
                    l[(size_t)i]=float(.018*std::sin(2.*std::numbers::pi*110.*t)+.01*std::cos(2.*std::numbers::pi*1731.*t));
                    r[(size_t)i]=float(.015*std::sin(2.*std::numbers::pi*110.*t)-.012*std::cos(2.*std::numbers::pi*1731.*t));
                }
                for(int d=0;d<4;++d){
                    const auto start=std::chrono::steady_clock::now();
                    probe->processStageForDiagnostics(d,l.data(),r.data(),l.size());
                    if(n>=32)stageSum[(size_t)d]+=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()*rate/block;
                }
            }
            for(int d=0;d<4;++d){
                profile<<rate<<','<<block<<','<<d<<','<<stageSum[(size_t)d]/192.<<'\n';
                std::cout<<"MATRIX stage "<<d<<" mean deadline fraction="<<stageSum[(size_t)d]/192.<<'\n';
            }
        }
    }
    if(!budgetPass)return 9;
}
