#include "../Source/ScalpelBlackBlood.h"
#include <iostream>
#include <limits>
using namespace scalpel::blood;
int main(){
    Field f,reference;Field::Columns input{};
    auto bounded=[](const auto& p,float lo,float hi){return std::all_of(p.begin(),p.end(),[=](float x){return std::isfinite(x)&&x>=lo&&x<=hi;});};
    for(int n=0;n<60;++n)f.step(input);
    if(!std::all_of(f.energy().begin(),f.energy().end(),[](float x){return x==0;}))return 1;
    if(f.shade(.5f,.5f,0,Mode::onyx,{1,1,1}).r!=0)return 2;
    for(int n=0;n<720;++n){
        input.fill(n<480?1.f:0.f);
        if(n>=480&&n<540)input[140]=.08f;
        f.step(input);reference.step(input);
        for(int mode=0;mode<4;++mode){
            const auto rgb=f.shade(.77f,.4f,input[140],static_cast<Mode>(mode),{.2f,.65f,.9f});
            if(!bounded(std::array{rgb.r,rgb.g,rgb.b},0,1))return 3;
        }
        if(!bounded(f.energy(),0,1)||!bounded(f.optics(),0,1)||!bounded(f.displacement(),-18,18))return 4;
        if(f.energy()!=reference.energy()||f.velocity()!=reference.velocity()||f.displacement()!=reference.displacement())return 5;
        if(n==479&&*std::max_element(f.energy().begin(),f.energy().end())>=1)return 6;
    }
    std::array<float,512> db;db.fill(-144);db[400]=-20;db[401]=std::numeric_limits<float>::quiet_NaN();
    const auto c=Field::columns(db);
    if(*std::max_element(c.begin(),c.end())<.66f)return 7;
    Field active;input.fill(.7f);for(int n=0;n<180;++n)active.step(input);
    const auto a=active.shade(.5f,.4f,.7f,Mode::onyx,{.2f,.65f,.9f});
    const auto b=active.shade(.5f,.4f,.7f,Mode::fusion,{.2f,.65f,.9f});
    const auto h=active.shade(.5f,.4f,.7f,Mode::heatmap,{.2f,.65f,.9f});
    const auto m=active.shade(.5f,.4f,.7f,Mode::matrix,{.2f,.65f,.9f});
    if(a.r==b.r||a.g==h.g||a.g==m.g)return 8;
    active.clear();if(*std::max_element(active.optics().begin(),active.optics().end())!=0)return 9;
    std::cout<<"BLACK BLOOD: bounded local energy admission, silence, 720-step replay, four optical modes, peak mapping, render/state independence PASS\n";
}
