#include "ScalpelVisual2Native.h"
#include <cstdlib>
#include <iostream>
using namespace scalpel::visual2;
void check(bool v){if(!v)std::exit(1);}
int main(){
    native::PhantomMotion m;Bands b{};b.fill(-12);
    auto legacy=RGB{.2f,.3f,.4f};auto c=native::customColour(legacy,native::defaultColour);
    check(c.r==legacy.r&&c.g==legacy.g&&c.b==legacy.b);
    c=native::customColour(legacy,0xff0000);check(c.r>0&&c.g==0&&c.b==0);
    for(int k=0;k<60;++k)m.update(b,true,false,false,true,1,1,k/60.,.8f);
    check(m.motion(0)>.6f);const auto a=m.motion(0);
    m.update(b,true,true,false,false,1,1,3.,0);check(m.motion(0)==a);
    m.update(b,true,false,false,false,1,1,4.,0);check(m.motion(0)==a);
    for(int k=1;k<60;++k)m.update(b,true,false,false,false,1,1,4+k/60.,0);
    check(m.motion(0)<a*.4f);
    m.update(b,true,false,true,true,1,1,5.,0);check(m.motion(0)==0);
    auto shade=m.shade(.5f,.5f,-12);check(shade.r>=0&&shade.r<=1&&shade.g>=0&&shade.g<=1&&shade.b>=0&&shade.b<=1);
    std::cout<<"native adapter smoke PASS\n";
}
