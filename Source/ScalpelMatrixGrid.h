#pragma once
// MATRIX R02: rigid rectilinear grid in shared graph coordinates.
// No contour-relative ribs or wrapped mesh rings. X-RAY adds a restrained
// rear lattice only inside actual depth-bearing pixels; FFT silhouette stays authoritative.
#include "ScalpelWrappedRaster.h"
namespace scalpel::optics {
inline float matrixLine(float coordinate,float period,float halfWidth=.44f) noexcept{
    const float distance=std::abs(coordinate-period*std::round(coordinate/period));
    return 1.f-smooth((distance-halfWidth)/.70f);
}
inline float rigidMatrixGrid(float x,float floorY,int width,int height) noexcept{
    const float dx=std::max(8.f,width/30.f),dy=std::max(9.f,height/9.f);
    return std::max(.84f*matrixLine(x,dx),.76f*matrixLine(floorY,dy));
}
inline float planarMatrixGrid(float u,float depth,float level,int width,int height)noexcept{
    if(level<=0.f||depth<0.f||depth>1.f)return 0.f;
    return rigidMatrixGrid(u*width,(1.f-depth)*level*height,width,height);
}
inline RGB matrixGridColour(RGB base,float grid,float energy,float illumination)noexcept{
    const float response=.28f+.72f*smooth(energy);
    const auto dark=mix(scale(base,.32f),rgb(0x10231e),.62f);
    const auto line=mix(rgb(0x397b57),rgb(0xb1f7ca),response);
    return mix(dark,scale(line,std::clamp(illumination,.82f,1.f)),unit(grid)*(.60f+.40f*response));
}
class MatrixVolumeGrid final {
public:
    MatrixVolumeGrid(int width,int height):width_(std::max(1,width)),height_(std::max(1,height)),lines_((size_t)width_*height_){}
    float at(int x,int y)const noexcept{return lines_[(size_t)y*width_+x];}
    void build(const WrappedAnatomy&,const WrappedRaster& raster)noexcept{
        std::fill(lines_.begin(),lines_.end(),0.f);
        const float dx=std::max(8.f,width_/30.f),dy=std::max(9.f,height_/9.f);
        for(int y=0;y<height_;++y)for(int x=0;x<width_;++x){
            const auto& p=raster.pixel(x,y);
            if(!p.valid)continue;
            const float px=x+.5f,fy=height_-y-.5f;
            const float front=rigidMatrixGrid(px,fy,width_,height_);
            const float thickness=unit((p.front.z-p.rear.z)/std::max(1.f,height_*.10f));
            const float rear=rigidMatrixGrid(px-.33f*dx,fy-.33f*dy,width_,height_);
            lines_[(size_t)y*width_+x]=unit(std::max(front,.24f*thickness*rear));
        }
    }
private:
    int width_,height_;
    std::vector<float> lines_;
};
}
