#pragma once
// MATRIX GRID ANATOMY R01: display-only frequency/depth scaffold.
// Shared rectilinear lattice clipped by the measured contour. X-RAY
// retains its shaded volume; optical depth modulates grid transmission.
// All storage is editor-owned; never runs on the audio thread.
#include "ScalpelWrappedRaster.h"
namespace scalpel::optics {
inline float matrixLine(float coordinate,float period,float halfWidth=.60f) noexcept{
    const float distance=std::abs(coordinate-period*std::round(coordinate/period));
    return 1.f-smooth((distance-halfWidth)/.85f);
}
// Fixed screen-space lattice: the measured contour clips the grid, but
// does not bend or rescale the cells. Both projections share this geometry.
inline float rectilinearMatrixGrid(float x,float y,int width,int height)noexcept{
    const float step=std::max(7.f,width/36.f);
    const float horizontal=matrixLine(height-y,step,.48f);
    const float vertical=matrixLine(x,step,.48f);
    return unit(std::max(.82f*vertical,.72f*horizontal)+.18f*vertical*horizontal);
}
inline float planarMatrixGrid(float u,float depth,float level,int width,int height)noexcept{
    if(level<=0.f||depth<0.f||depth>1.f)return 0.f;
    const float y=(1.f-level+depth*level)*height;
    return rectilinearMatrixGrid(u*width,y,width,height);
}
inline RGB matrixGridColour(RGB base,float grid,float energy,float illumination)noexcept{
    const float response=.28f+.72f*smooth(energy);
    const auto dark=scale(base,.43f);
    const auto line=mix(rgb(0x397b57),rgb(0xb1f7ca),response);
    return mix(dark,scale(line,std::clamp(illumination,.82f,1.f)),unit(grid)*(.60f+.40f*response));
}
// GRID instrument study: major octave and 12 dB divisions, minor 6 dB
// divisions. Fixed calibrated coordinates, not a stretched decorative mesh.
// Preserve the established rectilinear lattice as a low-contrast substrate.
inline RGB gridInstrumentColour(RGB base,float lattice,float u,float v,
                               float range,int width,int height,float energy) noexcept {
    const float octavePx=width*std::log(2.f)/std::log(1000.f);
    const float dbPx=height*6.f/std::max(24.f,range);
    const float major=std::max(matrixLine(u*width,octavePx,.48f),
                               matrixLine(v*height,2.f*dbPx,.48f));
    const float minor=matrixLine(v*height,dbPx,.30f);
    const float response=.28f+.72f*smooth(unit(energy));
    const auto body=scale(base,.55f);
    const auto structure=mix(rgb(0x2f775b),rgb(0xa8e4c0),response);
    return mix(body,structure,unit(.20f*lattice+.32f*minor+.55f*major));
}
// GRID R02: calibrated spectral occupancy. Columns are third-octave
// intervals from 20 Hz, rows are 6 dBFS intervals from 0 dBFS.
// A cell's live/held fraction uses the analyzer's actual current and
// peak values at this frequency; the outer contour remains authoritative.
// This is a display of sampled level thresholds, not band-integrated power.
struct GridOccupancy {
    float live=0.f,held=0.f,edge=0.f,major=0.f;
};
inline GridOccupancy gridOccupancy(float u,float v,float range,int width,int height,
                                   float currentDb,float peakDb) noexcept {
    if(!std::isfinite(currentDb)||!std::isfinite(peakDb)||width<=0||height<=0)return {};
    range=std::clamp(range,24.f,144.f);
    u=unit(u);v=unit(v);
    const float column=u*(3.f*std::log(1000.f)/std::log(2.f));
    const float row=v*range/6.f;
    const float upper=-6.f*std::floor(row);
    const auto fraction=[upper](float db){return unit((db-upper+6.f)/6.f);};
    const float live=fraction(currentDb);
    const float held=std::max(live,fraction(peakDb));
    const float columnPx=width/(3.f*std::log(1000.f)/std::log(2.f));
    const float rowPx=height*6.f/range;
    const float x=u*width,y=v*height;
    const float edge=std::max(matrixLine(x,columnPx,.32f),matrixLine(y,rowPx,.32f));
    const float major=std::max(matrixLine(x,3.f*columnPx,.48f),matrixLine(y,2.f*rowPx,.48f));
    return {live,held,edge,major};
}
inline RGB gridOccupancyColour(RGB body,const GridOccupancy& cell,float depth,
                              bool xray) noexcept {
    const auto idle=rgb(0x121f1d);
    const auto memory=rgb(0x25463d);
    const auto occupied=rgb(0x4d9b82);
    const auto peak=rgb(0xb3d8c8);
    auto colour=mix(idle,memory,smooth(cell.held));
    colour=mix(colour,occupied,smooth(cell.live));
    // Strong top-row activity is visible without changing cell geometry.
    colour=mix(colour,peak,.48f*smooth(cell.live)*smooth((1.f-unit(depth))/.24f));
    colour=mix(colour,rgb(0x0c1513),.74f*cell.edge);
    colour=mix(colour,rgb(0x547c6e),.32f*cell.major);
    // X-RAY retains the actual optical interior, visible through the cells.
    return xray?mix(colour,body,.32f):colour;
}
class MatrixVolumeGrid final {
public:
    MatrixVolumeGrid(int width,int height):width_(std::max(1,width)),height_(std::max(1,height)),lines_((size_t)width_*height_){}
    float at(int x,int y)const noexcept{return lines_[(size_t)y*width_+x];}
    void build(const WrappedAnatomy&,const WrappedRaster& raster)noexcept{
        std::fill(lines_.begin(),lines_.end(),0.f);
        // A stable grid viewed through the optical volume, not contour-wrapped
        // noodles. The real raster contributes transmission, not line geometry.
        for(int y=0;y<height_;++y)for(int x=0;x<width_;++x){
            const auto& pixel=raster.pixel(x,y);
            if(!pixel.valid)continue;
            const float grid=rectilinearMatrixGrid(x+.5f,y+.5f,width_,height_);
            // No structural pigment outside a valid depth pixel.
            const float span=std::max(0.f,pixel.front.z-pixel.rear.z);
            const float transmission=.68f+.32f*unit(span/24.f);
            lines_[(size_t)y*width_+x]=grid*transmission;
        }
    }
private:
    int width_,height_;
    std::vector<float> lines_;
};
}
