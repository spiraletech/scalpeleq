#include "ScalpelCloudMembraneR15.h"
#include "ScalpelCloudPrismaticaR12.h"
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace scalpel::cloudmembrane;
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(){
    const auto& lut=palette();
    static_assert(width*height*4==184320);
    static_assert(width*depthSteps*4==122880);
    float minL=1,maxNeighbor=0;
    for(int x=0;x<width;++x)for(int d=0;d<depthSteps;++d){
        const float u=(x+.5f)/width,t=float(d)/(depthSteps-1);
        const auto c=unpack(lut[x][d]),p=pigment(u),q=shade(u,t,1.f);
        const auto l=[](RGB z){return .2126f*z.r+.7152f*z.g+.0722f*z.b;};
        minL=std::min(minL,l(c));
        require(l(c)+.004f>=l(p)&&l(q)+1.e-6f>=l(shade(u,t)),"shadow or negative ORCA gain");
        require(std::max({c.r,c.g,c.b})-std::min({c.r,c.g,c.b})>.06f,"neutral gray pigment");
        if(x>0){auto prev=unpack(lut[x-1][d]);maxNeighbor=std::max(maxNeighbor,std::abs(l(c)-l(prev)));}
    }
    require(minL>.55f&&maxNeighbor<.015f,"dark/streak discontinuity");
    require(firstRow(1.f)==height&&firstRow(0.f)==0&&firstRow(.999f)==height-1,"coverage");
    for(float top:{0.f,.1f,.3f,.7f,.999f})for(int y=firstRow(top);y<height;++y)
        require(depthIndex(top,y)>=0&&depthIndex(top,y)<depthSteps,"depth bounds");
    using Clock=std::chrono::steady_clock;
    auto contour=[](double u){return .42+.2*std::sin(u*9.);};
    std::uint64_t checksum=0;
    auto start=Clock::now();
    for(int i=0;i<30;++i){
        scalpel::prismatica::Frame old;old.prepare(width,height,contour);
        for(int x=0;x<width;++x)for(int y=0;y<height;++y)checksum+=std::uint64_t(old.renderClean(x,y).r*255);
    }
    double oldMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/30;
    start=Clock::now();
    for(int i=0;i<30;++i)for(int x=0;x<width;++x){
        const float t=float(contour((x+.5)/width));
        for(int y=firstRow(t);y<height;++y)checksum+=(lut[x][depthIndex(t,y)]>>16)&255u;
    }
    const double newMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/30;
    std::cout<<"CLOUD R15 shadowless LUT: min_luma="<<minL<<" max_neighbor_luma_step="<<maxNeighbor
             <<" old_kernel_ms="<<oldMs<<" new_kernel_ms="<<newMs<<" checksum="<<checksum<<" PASS\n";
}
