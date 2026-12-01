#include "../Source/Experimental/ScalpelRealtimeKill.h"
#include <iostream>
#include <fstream>
using namespace scalpel::experimental;
int main(){
    std::ofstream out("realtime-kill-static.csv"),drag("realtime-kill-drag.csv");
    out<<"sr,lo,hi,worst_stop_db,lower_guard_db,upper_guard_db,100ms_db,500ms_db\n";
    drag<<"sr,peak,max_jump,last_100ms_db\n";
    const auto db=[](double a){return 20*std::log10(std::max(1.e-15,a));};
    int failures=0;double worst=-300,slowest=-300,guard=0;
    for(int sr:{44100,48000,96000,192000}){
        for(auto range:{std::pair{20.,60.},std::pair{60.,120.},std::pair{120.,250.},std::pair{250.,500.},std::pair{500.,2000.},std::pair{2000.,6000.},std::pair{6000.,20000.},std::pair{950.,1050.},std::pair{1000.,1001.},std::pair{100.,10000.}}){
            auto [lo,hi]=range;RealtimeKill f;if(!f.configure(sr,lo,hi))return 2;
            double stop=-300;
            for(int i=0;i<=2048;++i)stop=std::max(stop,db(std::abs(f.response(sr,lo*std::pow(hi/lo,i/2048.)))));
            const double lower=db(std::abs(f.response(sr,lo*.8))),upper=db(std::abs(f.response(sr,std::min(sr*.499,hi*1.25))));
            double early=0,late=0,refEarly=0,refLate=0;
            for(int i=0;i<sr*3/5;++i){const double x=.25*std::sin(2*std::numbers::pi*std::sqrt(lo*hi)*i/sr),y=f.sample(x);
                if(!std::isfinite(y))return 3;
                if(i>=sr/10&&i<sr*15/100){early+=y*y;refEarly+=x*x;}
                if(i>=sr/2&&i<sr*55/100){late+=y*y;refLate+=x*x;}}
            const double e=db(std::sqrt(early/refEarly)),l=db(std::sqrt(late/refLate));
            out<<sr<<','<<lo<<','<<hi<<','<<stop<<','<<lower<<','<<upper<<','<<e<<','<<l<<'\n';
            worst=std::max(worst,stop);slowest=std::max(slowest,l);guard=std::min({guard,lower,upper});
            if(stop>-70)++failures;
        }
        MovingRealtimeKill f;if(!f.configure(sr,250,500))return 4;
        double peak=0,jump=0,previous=0,power=0,ref=0;
        for(int i=0;i<sr*2;++i){double t=(double)i/sr;
            if(i<sr&&i%256==0){const double lo=250+50*std::sin(2*std::numbers::pi*3*t);if(!f.configure(sr,lo,lo+250))return 5;}
            if(i==sr&&!f.configure(sr,250,500))return 6;
            const double x=.25*std::sin(2*std::numbers::pi*350*t),y=f.sample(x);
            if(!std::isfinite(y))return 7;
            peak=std::max(peak,std::abs(y));jump=std::max(jump,std::abs(y-previous));previous=y;
            if(i>=sr*19/10){power+=y*y;ref+=x*x;}}
        const double tail=db(std::sqrt(power/ref));drag<<sr<<','<<peak<<','<<jump<<','<<tail<<'\n';
        if(peak>=1||tail>-60)++failures;
    }
    std::cout<<"Static worst stop "<<worst<<" dB; 500ms worst leakage "<<slowest<<" dB; worst guard "<<guard<<" dB; diagnostic failures "<<failures<<'\n';
    return failures?1:0;
}
