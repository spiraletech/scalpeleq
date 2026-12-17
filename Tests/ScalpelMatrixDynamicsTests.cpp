#include "../Source/ExcaliburPolyMatrix.h"
#include <iostream>
#include <memory>

int main(){
    using namespace prism::bands::v2;
    using excalibur::poly::Matrix;
    constexpr int band=4;
    const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
    auto fast=std::make_unique<Matrix>(),reference=std::make_unique<Matrix>();
    for(double sr:{44100.,96000.}){
        fast->prepare(sr);
        reference->prepare(sr,false);
        for(int n=0;n<480;++n){
            Config c;
            c.comp=(n/120)%2?Compressor::dynamicsCE1B:Compressor::dynamics176E;
            c.compOffsetDb=std::array<double,6>{-9.,-3.,0.,3.,9.,0.}[(n/20)%6];
            for(auto* matrix:{fast.get(),reference.get()})
                matrix->configureBand(0,band,lo,hi,c,0.,1.);
            std::array<float,256> l{},r{};
            for(int i=0;i<256;++i){
                const double t=(n*256+i)/sr;
                const double amp=std::pow(10.,(-92.+88.*(n%120)/119.)/20.);
                l[i]=float(amp*std::sin(2.*std::numbers::pi*std::sqrt(lo*hi)*t));
                r[i]=.7f*l[i];
            }
            auto a=l,b=r;
            fast->processStageForDiagnostics(0,l.data(),r.data(),l.size());
            reference->processStageForDiagnostics(0,a.data(),b.data(),a.size());
            const auto x=fast->meter(0).dynamics[band],y=reference->meter(0).dynamics[band];
            if(l!=a||r!=b||x.detectorDb!=y.detectorDb||x.liftDb!=y.liftDb||
               x.reductionDb!=y.reductionDb||x.appliedDb!=y.appliedDb){
                std::cerr<<"Matrix dynamics mismatch at "<<sr<<" Hz, block "<<n<<'\n';
                return 1;
            }
        }
    }
    std::cout<<"960 automated blocks matched dense audio and dynamics meters\n";
}
