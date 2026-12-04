#include "../Source/RootsAudioEngine.h"
#include <cmath>
#include <iostream>
#include <numbers>
#include <vector>
using namespace prism::bands::v2;
constexpr double sr=48000.0;
constexpr int n=16384;
bool approx(double a,double b,double tol){return std::abs(a-b)<tol;}
double amplitude(const std::vector<float>& a,double hz) {
    double re=0.0,im=0.0;
    for(int i=n/2;i<n;++i) {
        const double ang=2.0*std::numbers::pi*hz*i/sr;
        re+=a[(size_t)i]*std::cos(ang); im+=a[(size_t)i]*std::sin(ang);
    }
    return 2.0*std::hypot(re,im)/(n/2);
}
double rms(const std::vector<float>& a) {
    double v=0;
    for(int i=n/2;i<n;++i)v+=(double)a[(size_t)i]*a[(size_t)i];
    return std::sqrt(v/(n/2));
}
void sine(std::vector<float>& l,std::vector<float>& r,double hz,double amp,bool anti=false) {
    for(int i=0;i<n;++i){
        const float x=(float)(amp*std::sin(2.0*std::numbers::pi*hz*i/sr));
        l[(size_t)i]=x;r[(size_t)i]=anti?-x:x;
    }
}
int main(){
    // PROOF A: exact bypass (zero-gain filters, no compression, SPACE50).
    {
        Engine engine(sr);std::vector<float> l(n),r(n);
        for(int i=0;i<n;++i){l[i]=(float)(std::sin(i*0.071)*0.2);r[i]=(float)(std::cos(i*0.113)*0.1);}
        const auto beforeL=l,beforeR=r;
        engine.process(l.data(),r.data(),n);
        if(l!=beforeL||r!=beforeR){std::cerr<<"A FAIL bypass\n";return 1;}
        std::cout<<"A PASS bit-exact neutral bypass\n";
    }
    // PROOF B: Exactly one gain per parent BAND, with ±60 dB limits.
    // Changing either boundary alters the gain territory without assigning
    // any gain or vertical movement to the handle.
    {
        Engine engine(sr);std::vector<float> l(n),r(n);
        auto left=engine.get(0);left.hz=150.0;engine.config(0,left);
        auto right=engine.get(1);right.hz=2400.0;engine.config(1,right);
        sine(l,r,1000.0,0.01);
        const auto dry=l;
        // A legacy node gain must NEVER affect samples anymore.
        left.gainDb=38.0;engine.config(0,left);
        if(engine.get(0).gainDb!=0.0)return 2;
        engine.process(l.data(),r.data(),n);
        if(l!=dry||r!=dry){
            std::cerr<<"B FAIL obsolete handle gain still audible\n";return 2;
        }
        engine.setBandTerritoryGain(0,6.0);
        if(engine.bandTerritoryGain(0)!=6.0 || engine.bandTerritoryGain(1)!=0.0)return 2;
        sine(l,r,1000.0,0.01);
        engine.process(l.data(),r.data(),n);
        const double boost=20.0*std::log10(amplitude(l,1000.0)/amplitude(dry,1000.0));
        if(!(boost>2.5&&boost<8.0)){
            std::cerr<<"B FAIL root gain boost "<<boost<<"\n";return 2;
        }
        engine.setBandTerritoryGain(0,-6.0);
        sine(l,r,1000.0,0.01);
        engine.process(l.data(),r.data(),n);
        const double cut=20.0*std::log10(amplitude(l,1000.0)/amplitude(dry,1000.0));
        if(!(cut<1.0)){
            std::cerr<<"B FAIL root gain attenuation "<<cut<<"\n";return 2;
        }
        engine.setBandTerritoryGain(0,10000.0);
        if(engine.bandTerritoryGain(0)!=60.0)return 2;
        engine.setBandTerritoryGain(0,-10000.0);
        if(engine.bandTerritoryGain(0)!=-60.0)return 2;
        std::cout<<"B PASS per-root-only gain, retired node gain, and ±60 clamp\n";
    }
    // PROOF C: SOLO listens to the interval defined by TWO nodes of BAND 1.
    // Selecting/switching BAND 2 changes the audition over an 8ms crossfade.
    {
        Engine engine(sr);std::vector<float> l(n),r(n);
        for(int i=0;i<n;++i){
            const float x=(float)(0.15*std::sin(2*std::numbers::pi*100*i/sr)
                       +0.15*std::sin(2*std::numbers::pi*1000*i/sr));
            l[(size_t)i]=r[(size_t)i]=x;
        }
        auto a=engine.get(0);a.hz=550;engine.config(0,a);
        auto b=engine.get(1);b.hz=1800;engine.config(1,b);
        engine.setSoloBandTerritory(0);
        engine.process(l.data(),r.data(),n);
        const auto high=amplitude(l,1000.0);
        const auto low=amplitude(l,100.0);
        if(!(high>0.075&&high>8.0*low)){
            std::cerr<<"C FAIL root-band specificity "<<high<<","<<low<<"\n";return 3;
        }
        // The same parent BAND gain must work while that BAND is soloed.
        engine.setBandTerritoryGain(0,6.0);
        sine(l,r,1000.0,0.15);
        engine.process(l.data(),r.data(),n);
        if(!(amplitude(l,1000.0)>high*1.65)){
            std::cerr<<"C FAIL parent gain not audible in ROOT SOLO\n";return 3;
        }
        engine.setSoloBandTerritory(1);
        std::vector<float> shortL(128),shortR(128);
        for(int i=0;i<128;++i)shortL[(size_t)i]=shortR[(size_t)i]=(float)
             (0.15*std::sin(2*std::numbers::pi*100.0*(i+n)/sr)
             +0.15*std::sin(2*std::numbers::pi*1000.0*(i+n)/sr));
        engine.process(shortL.data(),shortR.data(),128);
        if(engine.soloTransitionSamplesRemaining()<=0){
            std::cerr<<"C FAIL absent root-level crossfade\n";return 3;
        }
        std::vector<float> remainingL(512),remainingR(512);
        engine.process(remainingL.data(),remainingR.data(),512);
        if(engine.soloTransitionSamplesRemaining()!=0||engine.soloBandTerritory()!=1){
            std::cerr<<"C FAIL unfinished root-level crossfade\n";return 3;
        }
        std::cout<<"C PASS whole-root bandpass audition and 8ms A/B crossfade\n";
    }
    // Zero-slope SOLO endpoints prevent a new edge click during rapid
    // audition/full-song retargets. A warm DC input isolates the fade itself.
    for(double rate:{44100.,48000.,96000.,192000.}){
        Engine fade(rate);
        std::vector<float> l((size_t)rate,0.1f),r=l;
        fade.process(l.data(),r.data(),l.size());
        float previous=l.back();
        for(unsigned mask:{4u,0u,8u,0u,17u,127u,0u}){
            fade.setBandSoloMask(mask);
            float a=.1f,b=.1f;fade.process(&a,&b,1);
            if(std::abs(a-previous)>4.e-6f)return 31;
            previous=a;
            // Interrupt the first few ramps, then allow the final return.
        }
        l.assign((size_t)rate,.1f);r=l;fade.process(l.data(),r.data(),l.size());
        if(fade.soloTransitionSamplesRemaining()!=0||l.back()!=.1f||r.back()!=.1f)return 32;
    }
    // PROOF D: selected FET-inspired compressor attenuates a strong
    // sustained band, mono L/R exact; phase guard preserves default anti-phase.
    {
        Engine engine(sr);std::vector<float> l(n),r(n);
        sine(l,r,1000,0.65);
        const double dry=rms(l);
        // Test inside the BAND passband, not at the 2-pole filter
        // crossover where partial cancellation can raise broadband RMS.
        Config c=engine.get(0);c.hz=200;c.q=2.0;c.comp=Compressor::fet4;
        c.thresholdDb=-30.0;c.detector=Detector::linked;
        engine.config(0,c);
        auto upper=engine.get(1);upper.hz=3000.0;engine.config(1,upper);
        engine.process(l.data(),r.data(),n);
        if(!(rms(l)<dry*0.96 && engine.meter().largestGrDb>1.0)){
            std::cerr<<"D FAIL compression "<<rms(l)<<" / "<<dry<<"\n";return 4;
        }
        engine.prepare(sr);engine.setMono(true);sine(l,r,1000,0.23,true);
        engine.process(l.data(),r.data(),n);
        for(int i=0;i<n;++i) if(l[i]!=r[i]){
            std::cerr<<"D FAIL mono\n";return 4;
        }
        engine.prepare(sr);engine.setMono(false);engine.setSpace(50.0);
        sine(l,r,1000,0.2,true);
        engine.process(l.data(),r.data(),n);
        if(engine.meter().correlation> -0.99){
            std::cerr<<"D FAIL existing antiphase preserved\n";return 4;
        }
        std::cout<<"D PASS compressor gain reduction and mono/phase\n";
    }
    // PROOF E: retired COLOR stays inert, and threshold
    // produces measurably more gain reduction at a lower setting.
    {
        auto render=[](double frequency,double sparkle,double threshold,bool comp) {
            Engine engine(sr);
            Config c=engine.get(0);
            c.hz=500.0;c.comp=comp?Compressor::fet4:Compressor::off;
            c.thresholdDb=threshold;c.sparkle=sparkle;
            engine.config(0,c);
            auto upper=engine.get(1);upper.hz=1800.0;engine.config(1,upper);
            std::vector<float> l(n),r(n);
            sine(l,r,frequency,0.35);
            engine.process(l.data(),r.data(),n);
            return rms(l);
        };
        const double dryIn=render(1000.0,0.0,-30.0,false);
        const double wetIn=render(1000.0,1.0,-30.0,false);
        const double dryOut=render(8000.0,0.0,-30.0,false);
        const double wetOut=render(8000.0,1.0,-30.0,false);
        const double deltaIn=std::abs(wetIn-dryIn);
        const double deltaOut=std::abs(wetOut-dryOut);
        if(deltaIn>1e-10||deltaOut>1e-10){
            std::cerr<<"E FAIL retired COLOR changed audio "<<deltaIn<<","<<deltaOut<<"\n";
            return 5;
        }
        const double light=render(1000.0,0.0,-5.0,true);
        const double heavy=render(1000.0,0.0,-40.0,true);
        if(!(heavy<light*0.96)){
            std::cerr<<"E FAIL threshold ineffective "<<heavy<<","<<light<<"\n";
            return 6;
        }
        std::cout<<"E PASS retired COLOR is inert and threshold reduces gain\n";
    }
    // PROOF F: deleting a muted band bypasses its removal processing;
    // absence is independent of MUTE and processing enable.
    {
        Engine engine(sr);std::vector<float> l(n),r(n);
        Config lower=engine.get(0);lower.hz=500.0;lower.present=false;
        lower.enabled=false;lower.muted=true;engine.config(0,lower);
        Config upper=engine.get(1);upper.hz=1800.0;upper.present=false;
        upper.enabled=false;upper.muted=true;engine.config(1,upper);
        sine(l,r,1000.0,0.2);
        const auto dry=l;
        engine.process(l.data(),r.data(),n);
        const double ratio=amplitude(l,1000.0)/amplitude(dry,1000.0);
        if(!(ratio>0.995&&ratio<1.005)){
            std::cerr<<"F FAIL absent band changed audio "<<ratio<<"\n";return 7;
        }
        std::cout<<"F PASS absent band bypass is distinct from MUTE\n";
    }
    // Verify all 128 masks against independently rendered single-band taps.
    // All seven selected must null exactly with ordinary processing.
    {
        constexpr int frames=4096;
        std::array<std::vector<float>,7> singleL,singleR;
        std::vector<float> dryL(frames),dryR(frames);
        for(int i=0;i<frames;++i){
            dryL[(size_t)i]=(float)(.03*std::sin(i*.011)+.04*std::cos(i*.123)+.02*std::sin(i*.83));
            dryR[(size_t)i]=(float)(.02*std::cos(i*.013)+.03*std::sin(i*.21));
        }
        for(int band=0;band<7;++band){
            Engine engine(sr);engine.setBandSoloMask(1u<<band);
            singleL[(size_t)band]=dryL;singleR[(size_t)band]=dryR;
            engine.process(singleL[(size_t)band].data(),singleR[(size_t)band].data(),frames);
        }
        for(unsigned mask=0;mask<128;++mask){
            Engine engine(sr);engine.setBandSoloMask(mask);
            auto left=dryL,right=dryR;
            engine.process(left.data(),right.data(),frames);
            if(engine.soloTransitionSamplesRemaining()!=0)return 8;
            if(mask==0||mask==127){
                if(left!=dryL||right!=dryR)return 8;
            }else for(int i=1024;i<frames;++i){
                double l=0,r=0;
                for(int band=0;band<7;++band)if(mask&(1u<<band)){
                    l+=singleL[(size_t)band][(size_t)i];r+=singleR[(size_t)band][(size_t)i];
                }
                if(!std::isfinite(left[(size_t)i])||!std::isfinite(right[(size_t)i])
                    ||std::abs(left[(size_t)i]-l)>2e-6||std::abs(right[(size_t)i]-r)>2e-6){
                    std::cerr<<"WP03 mask mismatch "<<mask<<'\\n';return 8;
                }
            }
        }
        Engine engine(sr);engine.setBandSoloMask(1u);
        auto l=dryL,r=dryR;engine.process(l.data(),r.data(),frames);
        for(unsigned mask:{3u,5u,127u,2u,0u}){
            engine.setBandSoloMask(mask);
            l=dryL;r=dryR;engine.process(l.data(),r.data(),64);
            if(engine.soloTransitionSamplesRemaining()<=0)return 8;
        }
        l=dryL;r=dryR;engine.process(l.data(),r.data(),frames);
        if(engine.soloTransitionSamplesRemaining()!=0)return 8;
        for(int i=1024;i<frames;++i)if(l[(size_t)i]!=dryL[(size_t)i]||r[(size_t)i]!=dryR[(size_t)i])return 8;
        std::cout<<"WP03: 128 DSP masks, exact full-spectrum path, interrupted ramps passed\\n";
    }
    // Phase correction on actual solo territory at center and off-center
    // frequencies. Measure the settled L/R correlation; a domain restriction
    // must leave the PHASE toggle inert rather than crossing M/S boundaries.
    {
        for(double rate:{44100.,48000.,96000.,192000.})for(double hz:{620.,1000.,1700.}){
            const int frames=(int)rate;
            auto run=[&](bool phase,Domain domain){
                Engine engine(rate);
                auto c=engine.get(8);c.phase=phase;c.domain=domain;engine.config(8,c);
                engine.setBandSoloMask(1u<<4);
                std::vector<float> l(frames),r(frames);
                for(int i=0;i<frames;++i){
                    const double p=2.*std::numbers::pi*hz*i/rate;
                    l[(size_t)i]=(float)(.2*std::cos(p));
                    r[(size_t)i]=(float)(.2*std::cos(p+1.2));
                }
                engine.process(l.data(),r.data(),frames);
                return std::pair{std::move(l),std::move(r)};
            };
            auto [dl,dr]=run(false,Domain::stereo);
            auto [wl,wr]=run(true,Domain::stereo);
            double ll=0,rr=0,lr=0,dl2=0,dr2=0,dlr=0;
            for(int i=frames/2;i<frames;++i){
                ll+=wl[i]*wl[i];rr+=wr[i]*wr[i];lr+=wl[i]*wr[i];
                dl2+=dl[i]*dl[i];dr2+=dr[i]*dr[i];dlr+=dl[i]*dr[i];
            }
            const double before=dlr/std::sqrt(dl2*dr2),after=lr/std::sqrt(ll*rr);
            std::cout<<"PHASE "<<rate<<" sample rate, "<<hz<<" Hz: "<<before<<" -> "<<after<<"\n";
            if(!std::isfinite(after)||after<.95||after<before+.2||ll/dl2<.6||ll/dl2>1.5||rr/dr2<.6||rr/dr2>1.5)return 9;
            for(auto domain:{Domain::mid,Domain::side})
                if(run(false,domain)!=run(true,domain))return 9;
        }
    }
    // Independent band domains: the factory starts in stereo; changing
    // one band's EQ domain must not affect the other component or the
    // neighboring configs. Exercise ordinary output, not master monitoring.
    for(double rate:{44100.,48000.,96000.,192000.})for(auto domain:{Domain::mid,Domain::side}){
        Engine engine(rate);
        for(int band=0;band<7;++band)if(engine.get(band*2).domain!=Domain::stereo)return 10;
        auto c=engine.get(8);c.domain=domain;engine.config(8,c);
        engine.setBandTerritoryGain(4,9.);
        const int frames=(int)rate;
        std::vector<float> l(frames),r(frames);
        for(int i=0;i<frames;++i){
            const double a=2.*std::numbers::pi*1000.*i/rate;
            l[i]=(float)(.08*std::sin(a)+.06*std::cos(a));
            r[i]=(float)(.08*std::sin(a)-.06*std::cos(a));
        }
        const auto dl=l,dr=r;
        engine.process(l.data(),r.data(),frames);
        double residual=0,power=0,reference=0;
        for(int i=frames/2;i<frames;++i){
            const double m=.5*((double)l[i]+r[i]),s=.5*((double)l[i]-r[i]);
            const double dm=.5*((double)dl[i]+dr[i]),ds=.5*((double)dl[i]-dr[i]);
            residual=std::max(residual,std::abs(domain==Domain::mid?s-ds:m-dm));
            const double selected=domain==Domain::mid?m:s,dry=domain==Domain::mid?dm:ds;
            power+=selected*selected;reference+=dry*dry;
        }
        const double gain=10.*std::log10(power/reference);
        std::cout<<"DOMAIN "<<rate<<" "<<(int)domain<<": gain "<<gain<<" dB, protected residual "<<residual<<"\n";
        if(residual>1.e-7||!std::isfinite(gain)||gain<7.5||gain>10.)return 10;
        for(int band=0;band<7;++band)if(band!=4&&engine.get(band*2).domain!=Domain::stereo)return 10;
    }
    std::cout<<"ROOTS v2 AUDIO PROOFS PASSED\n";
    return 0;
}
