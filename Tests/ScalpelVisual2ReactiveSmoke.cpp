#include "ScalpelVisual2Native.h"
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <vector>
using namespace scalpel;
void require(bool v,const char* name){if(!v){std::cerr<<name<<" FAIL\n";std::exit(1);}}
int main(){
    constexpr int n=4096;
    // Direct DFT of Hann-windowed tone: independent of JUCE FFT machinery.
    auto spectrum=[](double hz,double sr){
        std::vector<float> mag(n/2+1,0);
        const int k0=int(hz*n/sr);
        for(int k=std::max(1,k0-8);k<=std::min(n/2,k0+8);++k){
            double re=0,im=0;
            for(int i=0;i<n;++i){
                const double x=.4*std::sin(2*std::numbers::pi*hz*i/sr)*(.5-.5*std::cos(2*std::numbers::pi*i/(n-1)));
                const double a=2*std::numbers::pi*k*i/n;re+=x*std::cos(a);im-=x*std::sin(a);
            }
            mag[k]=float(std::hypot(re,im));
        }return mag;
    };
    auto measure=[&](double f,double sr){auto m=spectrum(f,sr);return visualfeatures::measure(m.data(),int(m.size()),n,sr,(n-1)/2.,3*(n-1)/8.);};
    auto a=measure(528,48000),b=measure(550,48000),c=measure(528,96000);
    require(a.valid&&a.referencesResolved&&a.referenceConfidence[4]>.3f,"528 isolated");
    require(b.referenceConfidence[4]==0,"550 rejected");
    require(!c.referencesResolved&&c.referenceConfidence[4]==0,"coarse FFT no classification");
    std::array<float,n/2+1> zero{};
    auto silent=visualfeatures::measure(zero.data(),int(zero.size()),n,48000,(n-1)/2.,3*(n-1)/8.);
    require(silent.valid&&silent.rms==0&&silent.referenceConfidence[4]==0,"silence");
    visual2::native::ReactiveMaterial material;visual2::Bands bars;bars.fill(-20);
    analysis::AnalyzerFrameContext ctx;ctx.visualFeatures=a;ctx.epoch=1;ctx.first=1;ctx.publicationSeconds=1.;
    require(material.update(bars,ctx,true,false,true,false,1.)&&material.valid(),"fresh material");
    auto q=material.chromaAt(.5f,.5f);auto out=visual2::gamut(.4f,q);
    require(std::abs(visual2::luma(out)-.4f)<1.e-5f,"luma conservation");
    require(!material.update(bars,ctx,true,true,false,false,2.)&&material.valid(),"freeze");
    require(material.update(bars,ctx,true,false,false,false,3.)&&!material.valid(),"stale fallback");
    std::cout<<"REACTIVE feature sidecar smoke PASS\n";
}
