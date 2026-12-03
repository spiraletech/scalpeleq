#include "../Source/RootsAudioEngine.h"
#include <chrono>
#include <iostream>
#include <vector>

namespace {
using scalpel::bands::TerritoryGainResponse;
using prism::bands::v2::Engine;
double dbAt(const TerritoryGainResponse& h,double rate,double hz){
    return 20.*std::log10(std::abs(h.transfer(std::polar(1.,-2.*std::numbers::pi*hz/rate))));
}
// Independent closed-form magnitude oracle (no roots or biquad coefficients).
double expected(double rate,double low,double high,double hz,double db){
    const auto warp=[rate](double f){return std::tan(std::numbers::pi*f/rate);};
    const double l=warp(low),h=warp(high),f=warp(hz);
    const double u=std::abs((l*h-f*f)/((h-l)*f));
    const double power=std::pow(u,2*TerritoryGainResponse::order),g=std::pow(10.,db/20.);
    return 10.*std::log10((power+g)/(power+1./g));
}
double measured(double rate,int band,double frequency,double gain){
    // One-second RMS window contains an exact integer number of cycles,
    // avoiding phase-dependent truncation error on the lowest band.
    frequency=std::round(frequency);
    Engine engine(rate);engine.setBandTerritoryGain(band,gain);
    const int count=(int)(rate*2.5),start=(int)(rate*1.5);
    std::vector<float> l((size_t)count),r((size_t)count);
    double input=0.,output=0.;
    for(int i=0;i<count;++i){
        l[(size_t)i]=r[(size_t)i]=(float)(.0001*std::sin(2.*std::numbers::pi*frequency*i/rate));
        if(i>=start)input+=(double)l[(size_t)i]*l[(size_t)i];
    }
    engine.process(l.data(),r.data(),l.size());
    for(int i=start;i<count;++i){
        if(!std::isfinite(l[(size_t)i])||!std::isfinite(r[(size_t)i]))return 1.e9;
        output+=(double)l[(size_t)i]*l[(size_t)i];
    }
    return 10.*std::log10(output/input);
}
}
int main(){
    int points=0,tones=0;
    for(double rate:{44100.,48000.,96000.,192000.}){
        for(int band=0;band<7;++band){
            const double low=Engine::defaults[(size_t)band*2],high=Engine::defaults[(size_t)band*2+1];
            for(double db:{-60.,-24.,-12.,0.,12.,24.,60.}){
                const TerritoryGainResponse response(rate,low,high,db);
                for(const auto& s:response.sections){
                    if(!std::isfinite(s.b0)||s.a2>=1.||std::abs(s.a1)>=1.+s.a2)return 1;
                }
                // Analytic agreement includes both shoulders and exterior.
                for(int i=0;i<=60;++i){
                    const double hz=20.*std::pow(1000.,i/60.);
                    const double actual=dbAt(response,rate,hz),want=expected(rate,low,high,hz,db);
                    if(!std::isfinite(actual)||std::abs(actual-want)>.00005){
                        std::cerr<<"oracle "<<rate<<' '<<band<<' '<<db<<' '<<hz<<' '<<actual<<' '<<want<<'\n';return 2;
                    }
                    ++points;
                }
                // A bell fails these quarter/three-quarter BAND level checks.
                for(double position:{.25,.5,.75}){
                    const double hz=low*std::pow(high/low,position);
                    if(std::abs(dbAt(response,rate,hz)-db)>.01)return 3;
                }
            }
            // Actual engine output, not only coefficients or graph pixels.
            if(rate!=192000.)for(double position:{.25,.75})for(double db:{-24.,24.}){
                const double hz=low*std::pow(high/low,position);
                const double result=measured(rate,band,hz,db);
                if(std::abs(result-db)>.025){
                    std::cerr<<"audio "<<rate<<' '<<band<<' '<<position<<' '<<db<<' '<<result<<'\n';return 4;
                }
                ++tones;
            }
        }
        // Very narrow legal bands remain stable and retain their own width.
        for(double low:{20.,1000.,19000.})for(double db:{-60.,60.}){
            const double high=low*1.0011;
            const TerritoryGainResponse response(rate,low,high,db);
            const double l=std::tan(std::numbers::pi*low/rate),h=std::tan(std::numbers::pi*high/rate);
            const double center=rate/std::numbers::pi*std::atan(std::sqrt(l*h));
            if(std::abs(dbAt(response,rate,center)-db)>.001)return 5;
        }
    }
    // Fast level automation through zero and back must stay finite and bounded.
    // Stream partitioning cannot change smoothing, state, or processed audio.
    constexpr int size=96000;
    Engine a(48000),b(48000);
    std::vector<float> al(size),ar(size),bl(size),br(size);
    double largest=0.;
    const auto begin=std::chrono::steady_clock::now();
    for(int offset=0;offset<size;offset+=128){
        const int n=std::min(128,size-offset);
        for(int band=0;band<7;++band){
            const double gain=12.*std::sin((offset/128+band)*.07);
            a.setBandTerritoryGain(band,gain);b.setBandTerritoryGain(band,gain);
        }
        for(int i=0;i<n;++i){
            const auto x=(float)(.001*(std::sin(.037*(offset+i))+.3*std::cos(.271*(offset+i))));
            al[(size_t)offset+i]=bl[(size_t)offset+i]=x;
            ar[(size_t)offset+i]=br[(size_t)offset+i]=x*.7f;
        }
        a.process(al.data()+offset,ar.data()+offset,n);
        for(int sub=0;sub<n;sub+=31)b.process(bl.data()+offset+sub,br.data()+offset+sub,std::min(31,n-sub));
        for(int i=0;i<n;++i){
            const int p=offset+i;
            if(!std::isfinite(al[(size_t)p])||al[(size_t)p]!=bl[(size_t)p]||ar[(size_t)p]!=br[(size_t)p])return 6;
            largest=std::max(largest,std::max(std::abs((double)al[(size_t)p]),std::abs((double)ar[(size_t)p])));
        }
    }
    // Dragging non-intersecting territories while changing their levels
    // exercises recursive state under moving boundaries, not only fixed EQ.
    Engine dragging(48000);
    auto layout=scalpel::bands::Model::linkedFactory();
    std::array<float,128> dl{},dr{};
    for(int block=0;block<1500;++block){
        layout.moveGroup(block%7,.03*std::sin(block*.3));
        if(!layout.valid())return 8;
        for(int band=0;band<7;++band){
            dragging.setBandTerritoryGain(band,12.*std::sin(block*.07+band));
            for(int anchor=0;anchor<2;++anchor){
                const int node=2*band+anchor;auto config=dragging.get(node);
                config.hz=layout.frequency(band,anchor?scalpel::bands::Anchor::right:scalpel::bands::Anchor::left);
                dragging.config(node,config);
            }
        }
        for(int i=0;i<128;++i)dl[(size_t)i]=dr[(size_t)i]=(float)(.001*std::sin((block*128+i)*.037));
        dragging.process(dl.data(),dr.data(),dl.size());
        for(double value:dl){
            if(!std::isfinite(value))return 9;
            largest=std::max(largest,std::abs(value));
        }
    }
    if(largest>.1){std::cerr<<"automation peak "<<largest<<'\n';return 7;}
    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
    std::cout<<"BAND LEVEL PASS: "<<points<<" oracle probes, "<<tones
             <<" measured tones, four rates, narrow bands, automation/partition invariance; peak="
             <<largest<<"; two-engine automation seconds="<<seconds<<'\n';
}
