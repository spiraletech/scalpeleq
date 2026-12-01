#pragma once
// WP09D.10: software front/rear depth compositor for wrapped LAB-109.
// Editor-owned fixed storage. No GPU or audio-thread work.
#include "ScalpelWrappedAnatomy.h"
#include <vector>
namespace scalpel::optics {
class WrappedRaster final {
public:
    struct Layer {float z=0;Cell material{};};
    struct Pixel {
        Layer front{},rear{};
        bool valid=false;
        void add(float z,Cell material) noexcept {
            if(material.opacity<=0.f||!std::isfinite(z))return;
            if(!valid){front=rear={z,material};valid=true;return;}
            if(z>front.z)front={z,material};
            if(z<rear.z)rear={z,material};
        }
        // Analytic participating medium between the nearest and farthest
        // measured projected intersections. No extra geometry, no ray march.
        // Depth is in viewport pixels; normalize to the same optical scale
        // used by the wrapped mesh. Coefficients are provisional.
        Cell volume(RGB pigment,float viewportHeight,float excitation)const noexcept{
            if(!valid)return {};
            const float span=std::max(0.f,front.z-rear.z);
            if(span<1.e-4f)return composite();
            const float thickness=unit(span/std::max(1.f,viewportHeight));
            const float transmission=std::exp(-2.4f*thickness);
            const float mediumAlpha=1.f-transmission;
            const float a=unit(front.material.opacity);
            const float m=(1.f-a)*mediumAlpha;
            const float b=(1.f-a)*transmission*unit(rear.material.opacity);
            const float total=a+m+b;
            if(total<=0.f)return {};
            // Broad diffuse scattering retains local pigment; stronger optical
            // paths accumulate a deeper core rather than a flat white overlay.
            const auto core=mix(scale(pigment,.48f+.20f*unit(excitation)),
                                rgb(0xb3bac0),.10f*unit(excitation));
            const auto& f=front.material.colour;const auto& back=rear.material.colour;
            return {{unit((a*f.r+m*core.r+b*back.r)/total),
                     unit((a*f.g+m*core.g+b*back.g)/total),
                     unit((a*f.b+m*core.b+b*back.b)/total)},unit(total)};
        }
        Cell composite()const noexcept{
            if(!valid)return {};
            if(front.z-rear.z<1.e-4f)return front.material;
            const float a=unit(front.material.opacity),b=unit(rear.material.opacity)*(1.f-a);
            const float total=a+b;
            if(total<=0.f)return {};
            const auto& f=front.material.colour;const auto& r=rear.material.colour;
            return {{unit((a*f.r+b*r.r)/total),unit((a*f.g+b*r.g)/total),unit((a*f.b+b*r.b)/total)},total};
        }
    };
    WrappedRaster(int width=720,int height=144):width_(std::max(1,width)),height_(std::max(1,height)),pixels_((size_t)width_*height_){}
    void clear()noexcept{std::fill(pixels_.begin(),pixels_.end(),Pixel{});}
    const Pixel& pixel(int x,int y)const noexcept{return pixels_[(size_t)y*width_+x];}
    void triangle(WrappedAnatomy::Node a,WrappedAnatomy::Node b,WrappedAnatomy::Node c,Cell material)noexcept{
        if(material.opacity<=0.f)return;
        a.x*=width_;b.x*=width_;c.x*=width_;a.y*=height_;b.y*=height_;c.y*=height_;
        const auto edge=[](const auto& p,const auto& q,float x,float y){return (q.x-p.x)*(y-p.y)-(q.y-p.y)*(x-p.x);};
        const float area=edge(a,b,c.x,c.y);if(std::abs(area)<1.e-7f)return;
        const int x0=std::clamp((int)std::floor(std::min({a.x,b.x,c.x})),0,width_-1);
        const int x1=std::clamp((int)std::ceil(std::max({a.x,b.x,c.x})),0,width_-1);
        const int y0=std::clamp((int)std::floor(std::min({a.y,b.y,c.y})),0,height_-1);
        const int y1=std::clamp((int)std::ceil(std::max({a.y,b.y,c.y})),0,height_-1);
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            const float px=x+.5f,py=y+.5f;
            const float wa=edge(b,c,px,py)/area,wb=edge(c,a,px,py)/area,wc=1.f-wa-wb;
            if(wa>=-1.e-6f&&wb>=-1.e-6f&&wc>=-1.e-6f)
                pixels_[(size_t)y*width_+x].add(wa*a.z+wb*b.z+wc*c.z,material);
        }
    }
    template<class Frame>
    void render(const WrappedAnatomy& mesh,const Frame& shown,float range,int material,const TemporalAnatomy* temporal)noexcept{
        clear();
        for(int i=0;i<WrappedAnatomy::U;++i){
            const float u=(i+.5f)/WrappedAnatomy::U;
            const float level=unit((interpolate(shown,u)+range)/range);
            const float presence=smooth(level/.035f);
            if(presence<=0.f)continue;
            const auto history=temporal?temporal->sample(u):TemporalAnatomy::Local{};
            auto base=anatomical(u);
            if(material==1)base=mix(base,fusion(u),.40f);
            if(material==3)base=mix(base,rgb(0x7eaca0),.38f);
            for(int j=0;j<WrappedAnatomy::V;++j){
                const auto& face=mesh.faces[(size_t)i*WrappedAnatomy::V+j];
                const auto& a=mesh.nodes[(size_t)face.a];const auto& b=mesh.nodes[(size_t)face.b];
                const auto& c=mesh.nodes[(size_t)face.c];const auto& d=mesh.nodes[(size_t)face.d];
                const float back=face.normalZ<0.f?.66f:1.f;
                const float rim=unit(1.f-std::abs(face.normalZ));
                const float bass=1.f-smooth((u-.22f)/.20f);
                const float diffuse=.43f+.34f*face.diffuse+.10f*bass+.07f*rim;
                const float reflectance=diffuse*history.gain*back+.17f*face.specular+.10f*face.opposite+.07f*history.focus;
                auto color=scale(base,reflectance);
                color=mix(color,rgb(0xc5cbd0),.20f*face.specular*presence);
                const float alpha=presence*(.43f+.32f*(1.f-face.transmission));
                const Cell cell{color,alpha};
                triangle(a,b,c,cell);triangle(a,c,d,cell);
            }
        }
    }
private:
    int width_,height_;
    std::vector<Pixel> pixels_;
};
}
