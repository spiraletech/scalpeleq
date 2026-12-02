#include "../Source/ScalpelLoudness.h"
#include <iostream>
#include <cmath>
#include <numbers>
using namespace scalpel::loudness;
int main(){
    const auto a=shelf(48000),b=rlb(48000);
    if(std::abs(a.b0-1.53512485958697)>1e-10||
       std::abs(a.b1+2.69169618940638)>1e-10||
       std::abs(a.b2-1.19839281085285)>1e-10||
       std::abs(a.a1+1.69065929318241)>1e-10||
       std::abs(a.a2-.73248077421585)>1e-10||
       std::abs(b.a1+1.99004745483398)>1e-10||
       std::abs(b.a2-.99007225036621)>1e-10)return 1;
    int cases=0;
    for(int rate:{44100,48000,96000,192000}){
        for(double e:{0.,.0001,.01,.25,1.}){
            Windows w;w.prepare(rate);
            for(int i=0;i<3*rate;++i){
                const bool published=w.accept(e);
                const auto v=w.reading();
                if(published!=((i+1)%(rate/10)==0))return 2;
                if(v.momentaryValid!=(i+1>=4*rate/10)||v.shortValid!=(i+1>=3*rate))return 3;
                if(v.momentaryValid&&std::abs(v.momentary-toLufs(e))>1e-5)return 4;
                if(v.shortValid&&std::abs(v.shortTerm-toLufs(e))>1e-5)return 5;
            }
            w.accept(-1.);
            if(w.reading().shortValid||w.reading().momentaryValid)return 6;
            ++cases;
        }
        for(int mode=0;mode<3;++mode){
            StereoWeighting filter;filter.prepare(rate);
            Windows w;w.prepare(rate);
            for(int i=0;i<4*rate;++i){
                const float x=static_cast<float>(.1*std::sin(2*std::numbers::pi*997.*i/rate));
                w.accept(filter.energy(x,mode==0?x:mode==1?0.f:-x));
            }
            const float expected=mode==1?-23.0103f:-20.f;
            if(!w.reading().shortValid||std::abs(w.reading().shortTerm-expected)>.10f){
                std::cerr<<rate<<" "<<mode<<" "<<w.reading().shortTerm<<"\n";return 7;
            }
            ++cases;
        }
        // Step change: verify overlapping windows use the latest complete
        // 100 ms energy blocks rather than DAW callback length.
        Windows w;w.prepare(rate);
        for(int i=0;i<3*rate;++i)w.accept(.01);
        for(int i=0;i<rate/10;++i)w.accept(.04);
        if(std::abs(w.reading().momentary-toLufs((3*.01+.04)/4))>1e-5||
           std::abs(w.reading().shortTerm-toLufs((29*.01+.04)/30))>1e-5)return 8;
        ++cases;
    }
    Windows unsupported;unsupported.prepare(44101);
    for(int i=0;i<44101;++i)if(unsupported.accept(1.))return 9;
    std::cout<<"PGA-P03A weighting and windows "<<cases<<"/36 PASS\n";
}
