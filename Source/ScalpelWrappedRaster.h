#pragma once
// WP09D.10: software front/rear depth compositor for wrapped LAB-109.
// Editor-owned fixed storage. No GPU or audio-thread work.
#include "ScalpelWrappedAnatomy.h"
#include <vector>
namespace scalpel::optics {
class WrappedRaster final {
public:
    // Linear interpolation of Beer–Lambert transmission over thickness [0,1].
    // 2048 intervals: analytic interpolation error <= 2.4^2/(8*2048^2)
    // before floating-point rounding. Preserve endpoints and monotonicity.
    static float opticalTransmission(float thickness) noexcept {
        constexpr int steps=2048;
        static const auto table=[] {
            std::array<float,steps+1> values{};
            for(int i=0;i<=steps;++i)values[(size_t)i]=std::exp(-2.4f*(float(i)/steps));
            return values;
        }();
        const float p=unit(thickness)*steps;
        const int k=std::min(steps-1,(int)p);
        return std::lerp(table[(size_t)k],table[(size_t)k+1],p-k);
    }
    struct Layer {float z=0;Cell material{};float nx=0,ny=0,nz=1;};
    struct Pixel {
        Layer front{},rear{};
        bool valid=false;
        void add(float z,Cell material,float nx=0,float ny=0,float nz=1) noexcept {
            if(material.opacity<=0.f||!std::isfinite(z))return;
            if(!valid){front=rear={z,material,nx,ny,nz};valid=true;return;}
            if(z>front.z)front={z,material,nx,ny,nz};
            if(z<rear.z)rear={z,material,nx,ny,nz};
        }
        // Analytic participating medium between the nearest and farthest
        // measured projected intersections. No extra geometry, no ray march.
        // Depth is in viewport pixels; normalize to the same optical scale
        // used by the wrapped mesh. Coefficients are provisional.
        Cell volume(RGB pigment,float viewportHeight,float excitation,const RGB* refractedRear=nullptr)const noexcept{
            if(!valid)return {};
            const float span=std::max(0.f,front.z-rear.z);
            if(span<1.e-4f)return composite();
            const float thickness=unit(span/std::max(1.f,viewportHeight));
            const float transmission=WrappedRaster::opticalTransmission(thickness);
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
            const auto& f=front.material.colour;const auto& back=refractedRear?*refractedRear:rear.material.colour;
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
    void triangle(WrappedAnatomy::Node a,WrappedAnatomy::Node b,WrappedAnatomy::Node c,Cell material,float nx=0,float ny=0,float nz=1)noexcept{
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
                pixels_[(size_t)y*width_+x].add(wa*a.z+wb*b.z+wc*c.z,material,nx,ny,nz);
        }
    }
    template<class Frame>
    void render(const WrappedAnatomy& mesh,const Frame& shown,float range,int material,const TemporalAnatomy* temporal,const MaterialContext* context=nullptr)noexcept{
        clear();
        for(int i=0;i<WrappedAnatomy::U;++i){
            const float u=(i+.5f)/WrappedAnatomy::U;
            const float level=unit((interpolate(shown,u)+range)/range);
            const float presence=smooth(level/.035f);
            if(presence<=0.f)continue;
            const auto history=temporal?temporal->sample(u):TemporalAnatomy::Local{};
            const auto base=primaryPigment(u,material,context);
            for(int j=0;j<WrappedAnatomy::V;++j){
                const auto& face=mesh.faces[(size_t)i*WrappedAnatomy::V+j];
                const auto& a=mesh.nodes[(size_t)face.a];const auto& b=mesh.nodes[(size_t)face.b];
                const auto& c=mesh.nodes[(size_t)face.c];const auto& d=mesh.nodes[(size_t)face.d];
                const float back=face.normalZ<0.f?.66f:1.f;
                const float rim=unit(1.f-std::abs(face.normalZ));
                const float bass=1.f-smooth((u-.22f)/.20f);
                const float diffuse=.43f+.34f*face.diffuse+.10f*bass+.07f*rim;
                const bool matte=context&&context->phantom&&material==0;
                const float reflectance=matte
                    ?diffuse*back+.035f*face.specular
                    :diffuse*history.gain*back+.17f*face.specular+liquidReflectance(face.opposite)+.07f*history.focus;
                auto color=scale(base,reflectance);
                color=mix(color,rgb(0xc5cbd0),(matte?.035f:.20f)*face.specular*presence);
                const float alpha=presence*(.43f+.32f*(1.f-face.transmission));
                const Cell cell{color,alpha};
                triangle(a,b,c,cell,face.normalX,face.normalY,face.normalZ);triangle(a,c,d,cell,face.normalX,face.normalY,face.normalZ);
            }
        }
    }
    // Small screen-space optical displacement of the REAR colour only.
    // Front surface, depth interval, alpha and silhouette remain authoritative.
    // Reject missing or non-overlapping neighbour intervals rather than
    // borrowing pigment across silence or between disconnected peaks.
    static std::array<float,2> refractionOffset(const Pixel& p,float viewportHeight)noexcept{
        if(!p.valid||p.front.z-p.rear.z<=1.e-4f)return {0.f,0.f};
        const float thickness=unit((p.front.z-p.rear.z)/std::max(1.f,viewportHeight));
        const float grazing=unit(1.f-std::abs(p.front.nz));
        const float amount=2.2f*smooth(thickness/.35f)*(.35f+.65f*grazing);
        return {std::clamp(-p.front.nx*amount,-2.2f,2.2f),
                std::clamp(-p.front.ny*amount,-2.2f,2.2f)};
    }
    static bool compatibleRear(const Pixel& p,const Pixel& q)noexcept{
        if(!p.valid||!q.valid||q.front.z-q.rear.z<=1.e-4f)return false;
        const float overlap=std::min(p.front.z,q.front.z)-std::max(p.rear.z,q.rear.z);
        return overlap>0.f&&overlap>=.5f*(p.front.z-p.rear.z);
    }
    Cell refractedVolume(int x,int y,RGB pigment,float viewportHeight,float excitation)const noexcept{
        const auto& p=pixel(x,y);
        if(!p.valid)return {};
        const auto offset=refractionOffset(p,viewportHeight);
        if(std::abs(offset[0])+std::abs(offset[1])<1.e-5f)
            return p.volume(pigment,viewportHeight,excitation);
        const float sx=x+offset[0],sy=y+offset[1];
        const int ix=(int)std::floor(sx),iy=(int)std::floor(sy);
        const float fx=sx-ix,fy=sy-iy;
        RGB sampled{};float weight=0.f;
        for(int j=0;j<2;++j)for(int i=0;i<2;++i){
            const int xx=ix+i,yy=iy+j;
            if(xx<0||xx>=width_||yy<0||yy>=height_)continue;
            const auto& q=pixel(xx,yy);
            if(!compatibleRear(p,q))continue;
            const float w=(i?fx:1.f-fx)*(j?fy:1.f-fy);
            sampled.r+=q.rear.material.colour.r*w;
            sampled.g+=q.rear.material.colour.g*w;
            sampled.b+=q.rear.material.colour.b*w;
            weight+=w;
        }
        if(weight<=1.e-5f)return p.volume(pigment,viewportHeight,excitation);
        sampled={unit(sampled.r/weight),unit(sampled.g/weight),unit(sampled.b/weight)};
        const auto rearColour=mix(p.rear.material.colour,sampled,.55f*unit(weight));
        return p.volume(pigment,viewportHeight,excitation,&rearColour);
    }
private:
    int width_,height_;
    std::vector<Pixel> pixels_;
};
}
