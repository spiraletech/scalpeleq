#pragma once
#include "VisualEngine.h"
#include <cmath>
namespace scalpel::visual2 {
struct CustomPickerModel {
 float hue=0,saturation=0,value=.55f; bool open=false;
 static constexpr unsigned graphite=0x85878d;
 unsigned selected=graphite;
 void recall(unsigned color){selected=color&0xffffff;auto c=rgb(selected);float hi=std::max({c.r,c.g,c.b}),lo=std::min({c.r,c.g,c.b}),d=hi-lo;value=hi;saturation=hi>0?d/hi:0;if(d<1e-6f){hue=0;return;}float h=hi==c.r?(c.g-c.b)/d:hi==c.g?2+(c.b-c.r)/d:4+(c.r-c.g)/d;hue=h/6;if(hue<0)hue+=1;}
 void select(){open=true;}
 void dismiss(){open=false;}
 void reset(){recall(graphite);}
 void commit(){float h=std::clamp(hue,0.f,1.f)*6;int i=int(h)%6;float f=h-std::floor(h);float p=value*(1-saturation),q=value*(1-f*saturation),t=value*(1-(1-f)*saturation);RGB a;switch(i){case 0:a={value,t,p};break;case 1:a={q,value,p};break;case 2:a={p,value,t};break;case 3:a={p,q,value};break;case 4:a={t,p,value};break;default:a={value,p,q};break;}selected=(unsigned(std::lround(unit(a.r)*255))<<16)|(unsigned(std::lround(unit(a.g)*255))<<8)|unsigned(std::lround(unit(a.b)*255));}
 void wheel(float x,float y){if(!std::isfinite(x)||!std::isfinite(y))return;float d=std::hypot(x,y);saturation=unit(d);if(d>1e-6f){hue=std::atan2(y,x)/(2*std::numbers::pi_v<float>);if(hue<0)hue+=1;}commit();}
 void brightness(float v){value=unit(v);commit();}
};
}
