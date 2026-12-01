#pragma once
// MATRIX GRID ANATOMY R01: display-only frequency/depth scaffold.
// The planar lattice is parameterized by the measured contour. The
// volumetric lattice is projected from the existing wrapped mesh rings
// and interior chords; depth tests use the actual front/rear intervals.
// All storage is editor-owned; never runs on the audio thread.
#include "ScalpelWrappedRaster.h"
namespace scalpel::optics {
inline float matrixLine(float coordinate,float period,float halfWidth=.60f) noexcept{
    const float distance=std::abs(coordinate-period*std::round(coordinate/period));
    return 1.f-smooth((distance-halfWidth)/.85f);
}
inline float planarMatrixGrid(float u,float depth,float level,int width,int height)noexcept{
    if(level<=0.f||depth<0.f||depth>1.f)return 0.f;
    const float x=u*width, body=level*height;
    const float vertical=matrixLine(x,std::max(5.f,width/36.f));
    // Contour-relative depth ribs: taper the count in thin regions to
    // avoid aliased stacks of lines; preserve the measured floor.
    const float count=std::clamp(body/12.f,1.f,10.f);
    const float ribs=matrixLine(depth*body,body/count);
    return unit(std::max(.78f*vertical,.72f*ribs)+.22f*vertical*ribs);
}
inline RGB matrixGridColour(RGB base,float grid,float energy,float illumination)noexcept{
    const float response=.28f+.72f*smooth(energy);
    const auto dark=scale(base,.43f);
    const auto line=mix(rgb(0x397b57),rgb(0xb1f7ca),response);
    return mix(dark,scale(line,std::clamp(illumination,.82f,1.f)),unit(grid)*(.60f+.40f*response));
}
class MatrixVolumeGrid final {
public:
    MatrixVolumeGrid(int width,int height):width_(std::max(1,width)),height_(std::max(1,height)),lines_((size_t)width_*height_){}
    float at(int x,int y)const noexcept{return lines_[(size_t)y*width_+x];}
    void build(const WrappedAnatomy& mesh,const WrappedRaster& raster)noexcept{
        std::fill(lines_.begin(),lines_.end(),0.f);
        const auto node=[&](int i,int j){return mesh.nodes[(size_t)WrappedAnatomy::index(i,j)];};
        const auto chord=[&](int i,int j,float fraction){
            const auto a=node(i,j),b=node(i,WrappedAnatomy::V-j);
            auto n=a;n.x=std::lerp(a.x,b.x,fraction);n.y=std::lerp(a.y,b.y,fraction);
            n.z=std::lerp(a.z,b.z,fraction);return n;
        };
        // Longitudinal rails wrap around the actual front/rear surfaces.
        for(int j=0;j<WrappedAnatomy::V;j+=4)
            for(int i=0;i<WrappedAnatomy::U;++i)
                segment(node(i,j),node(i+1,j),raster,.72f);
        // One section per three frequency rings; major slices every 12.
        for(int i=0;i<=WrappedAnatomy::U;i+=3){
            const float strength=i%12==0?.96f:.66f;
            for(int j=0;j<WrappedAnatomy::V;++j)
                segment(node(i,j),node(i,j+1),raster,strength);
            // Real projected cross-sectional chords through the shell.
            // Not an inferred source separation or physical sound volume.
            for(int j:{4,8,12})
                segment(chord(i,j,0.f),chord(i,j,1.f),raster,.72f*strength);
        }
        // Longitudinal interior rails tie consecutive cross-sections into
        // a scaffold. Quarter-depth chords preserve distinct inner planes.
        for(int j:{4,8,12})for(float f:{.25f,.75f})
            for(int i=0;i<WrappedAnatomy::U;++i)
                segment(chord(i,j,f),chord(i+1,j,f),raster,.48f);
    }
private:
    void segment(WrappedAnatomy::Node a,WrappedAnatomy::Node b,const WrappedRaster& raster,float strength)noexcept{
        const float ax=a.x*width_,ay=a.y*height_,bx=b.x*width_,by=b.y*height_;
        const float dx=bx-ax,dy=by-ay,len2=dx*dx+dy*dy;
        if(len2<.01f)return;
        const int x0=std::max(0,(int)std::floor(std::min(ax,bx)-1.5f));
        const int x1=std::min(width_-1,(int)std::ceil(std::max(ax,bx)+1.5f));
        const int y0=std::max(0,(int)std::floor(std::min(ay,by)-1.5f));
        const int y1=std::min(height_-1,(int)std::ceil(std::max(ay,by)+1.5f));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            const auto& p=raster.pixel(x,y);
            if(!p.valid)continue;
            const float q=unit(((x+.5f-ax)*dx+(y+.5f-ay)*dy)/len2);
            const float ex=x+.5f-(ax+q*dx),ey=y+.5f-(ay+q*dy);
            const float d2=ex*ex+ey*ey;
            if(d2>2.25f)continue;
            const float z=std::lerp(a.z,b.z,q),span=p.front.z-p.rear.z;
            // Small raster tolerance permits surface edges but rejects
            // disconnected lines and chords outside the actual volume.
            constexpr float tolerance=2.f;
            if(z<p.rear.z-tolerance||z>p.front.z+tolerance)continue;
            const float depth=span>1.e-4f?unit((z-p.rear.z)/span):1.f;
            const float transmission=.42f+.58f*depth;
            const float coverage=1.f-smooth((std::sqrt(d2)-.35f)/1.15f);
            auto& pixel=lines_[(size_t)y*width_+x];
            pixel=std::max(pixel,unit(strength*transmission*coverage));
        }
    }
    int width_,height_;
    std::vector<float> lines_;
};
}
