#include "../Source/ScalpelLoudness.h"
#include <iostream>
#include <cmath>
#include <numbers>
#include <limits>
#include <thread>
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
    int gateCases=0;
    for(double low:{0.,1e-9,1e-6,1e-4,.001,.01})
    for(double high:{.01,.1,1.})
    for(int quiet:{1,9,99,999}){
        IntegratedHistory history;history.prepare(1000);
        double absoluteSum=0.;int absoluteCount=0;
        const double absGate=std::pow(10.,(-70.+.691)/10.);
        for(int i=0;i<=quiet;++i){
            const double e=i==quiet?high:low;
            if(!history.append(e))return 10;
            if(e>absGate){absoluteSum+=e;++absoluteCount;}
        }
        const double threshold=std::max(absGate,.1*absoluteSum/absoluteCount);
        double gatedSum=0.;int gatedCount=0;
        for(int i=0;i<=quiet;++i){
            const double e=i==quiet?high:low;
            if(e>threshold){gatedSum+=e;++gatedCount;}
        }
        const auto r=history.reading();
        if(!r.valid||std::abs(r.lufs-toLufs(gatedSum/gatedCount))>1e-5||
           std::abs(r.relativeGateEnergy-threshold)>1e-12)return 11;
        ++gateCases;
    }
    IntegratedHistory h;h.prepare(4);
    if(h.reading().valid||!h.append(0.)||h.reading().valid)return 12;
    if(!h.append(.01)||!h.reading().valid||!h.append(0.)||!h.append(0.))return 13;
    if(h.append(0.)||!h.failed()||h.reading().valid)return 14;
    h.prepare(4);if(h.failed()||h.count()!=0||h.reading().valid)return 15;
    if(h.append(std::numeric_limits<double>::quiet_NaN())||h.reading().valid)return 16;
    EnergyQueue<8> queue;
    for(int i=0;i<8;++i)if(!queue.push(i))return 17;
    if(queue.push(8)||!queue.failed())return 18;
    double e=0.;
    for(int i=0;i<8;++i)if(!queue.pop(e)||e!=i)return 19;
    if(queue.pop(e)||queue.push(1))return 20;
    queue.reset();
    for(int j=0;j<100;++j){if(!queue.push(j)||!queue.pop(e)||e!=j)return 21;}
    if(queue.push(-1.)||!queue.failed())return 22;
    queue.reset();
    // Concurrent production uses pacing to avoid an intentional overflow;
    // actual full-queue semantics were verified above.
    std::atomic<int> consumed{0};
    std::atomic<bool> bad{false};
    std::thread reader([&]{
        for(int i=0;i<100000;++i){
            double v=0.;
            while(!queue.pop(v)){
                if(queue.failed()){bad.store(true);return;}
                std::this_thread::yield();
            }
            if(v!=i)bad.store(true);
            consumed.store(i+1,std::memory_order_release);
        }
    });
    for(int i=0;i<100000;++i){
        while(i-consumed.load(std::memory_order_acquire)>=7&&!bad.load())std::this_thread::yield();
        if(bad.load()||!queue.push(i)){bad.store(true);queue.invalidate();break;}
    }
    reader.join();
    if(bad.load()||queue.failed()||consumed.load()!=100000)return 23;
    std::cout<<"PGA-P03B integrated gates "<<gateCases<<"/72 PASS; lifecycle and concurrent transfer PASS\n";
    int recoveryCases=0;
    for(int rate:{44100,48000,96000,192000})
    for(float invalid:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()})
    for(int channel=0;channel<2;++channel){
        StereoWeighting meter,fresh;meter.prepare(rate);fresh.prepare(rate);
        Windows w;w.prepare(rate);
        for(int i=0;i<rate*3;++i)w.accept(meter.energy(.1f,-.1f));
        const auto error=meter.energy(channel==0?invalid:.1f,channel==1?invalid:.1f);
        if(std::isfinite(error)||!w.accept(error)||w.reading().momentaryValid||w.reading().shortValid)return 24;
        for(int i=0;i<rate*3;++i){
            const float x=static_cast<float>(.1*std::sin(2*std::numbers::pi*997.*i/rate));
            const auto observed=meter.energy(x,x),expected=fresh.energy(x,x);
            if(observed!=expected)return 25;
            w.accept(observed);
        }
        if(!w.reading().shortValid||!w.reading().momentaryValid)return 26;
        ++recoveryCases;
    }
    LiveMeterPublication live;
    IntegratedMeterPublication integrated;
    if(live.read().momentaryValid||live.read().shortValid||integrated.read().valid)return 27;
    for(bool m:{false,true})for(bool st:{false,true}){
        live.publish({-144.f,-23.f,m,st,0.});
        const auto v=live.read();
        if(v.momentaryValid!=m||v.shortValid!=st||v.momentary!=-144.f||v.shortTerm!=(st?-23.f:-144.f))return 28;
    }
    integrated.publish(-144.f,true,40);
    if(!integrated.read().valid||integrated.read().windows!=40||integrated.read().lufs!=-144.f)return 29;
    live.reset();integrated.reset();
    std::atomic<bool> publishingDone{false};
    std::thread publisher([&]{
        for(std::uint32_t i=1;i<=100000;++i){
            const float x=static_cast<float>(i);
            live.publish({x,-x,true,true,0.});
            integrated.publish(x,true,i);
        }
        publishingDone.store(true,std::memory_order_release);
    });
    bool coherent=true;
    do{
        const auto a=live.read();
        const auto b=integrated.read();
        if(a.momentaryValid!=a.shortValid||(a.momentaryValid&&a.momentary!=-a.shortTerm))coherent=false;
        if(b.valid&&b.lufs!=static_cast<float>(b.windows))coherent=false;
    }while(!publishingDone.load(std::memory_order_acquire));
    publisher.join();
    if(!coherent||live.read().momentary!=100000.f||integrated.read().windows!=100000)return 30;
    live.reset();integrated.reset();
    if(live.read().momentaryValid||integrated.read().valid||integrated.read().windows!=0)return 31;
    std::cout<<"PGA-P03C recovery "<<recoveryCases<<"/24 PASS; coherent publication PASS\n";
}
