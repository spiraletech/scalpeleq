#include "../Source/ScalpelCloudPrismaticaR12.h"
#include "../Source/ScalpelCloudPremiumR07.h"
#include "../Source/ScalpelBasicR01.h"
#include "../Source/ScalpelIcePsiR05.h"
#include "../Source/ScalpelPsionicR04.h"
#include "../Source/ScalpelBlackBlood.h"
#include "../Source/ScalpelOpticalLens.h"
#include "../Source/ScalpelWrappedAnatomy.h"
#include "../Source/ScalpelWrappedRaster.h"
#include "../Source/ScalpelOpticalCompanion.h"
#include "../Source/ScalpelMatrixGrid.h"
#include <iostream>
#include <limits>
#include <chrono>
#include <fstream>
#include <memory>
using namespace scalpel::blood;
int main(){
    auto fStorage=std::make_unique<Field>(),referenceStorage=std::make_unique<Field>();
    auto& f=*fStorage;auto& reference=*referenceStorage;Field::Columns input{};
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
    auto activeStorage=std::make_unique<Field>();auto& active=*activeStorage;input.fill(.7f);for(int n=0;n<180;++n)active.step(input);
    const auto a=active.shade(.5f,.4f,.7f,Mode::onyx,{.2f,.65f,.9f});
    const auto b=active.shade(.5f,.4f,.7f,Mode::fusion,{.2f,.65f,.9f});
    const auto h=active.shade(.5f,.4f,.7f,Mode::heatmap,{.2f,.65f,.9f});
    const auto m=active.shade(.5f,.4f,.7f,Mode::matrix,{.2f,.65f,.9f});
    if(a.r==b.r||a.g==h.g||a.g==m.g)return 8;
    active.clear();if(*std::max_element(active.optics().begin(),active.optics().end())!=0)return 9;
    // LAB-109 reconstruction: connected mesh, true shared vertices, bounded
    // geometry, dark silence, local pigment and deterministic raster replay.
    {
        using namespace scalpel::optics;
        auto meshStorage=std::make_unique<Mesh>(),repeatStorage=std::make_unique<Mesh>();
        auto& mesh=*meshStorage;auto& repeat=*repeatStorage;
        std::array<float,256> frame{};frame.fill(-144.f);
        mesh.build(frame,frame,60.f,active,false,false,0);
        for(const auto& cell:mesh.cells)if(cell.opacity!=0.f)return 10;
        for(int i=0;i<256;++i){const float u=(i+.5f)/256;frame[(size_t)i]=-54.f+39.f*std::exp(-std::pow((u-.14f)/.075f,2.f));}
        mesh.build(frame,frame,60.f,active,false,false,0);
        repeat.build(frame,frame,60.f,active,false,false,0);
        for(size_t i=0;i<mesh.vertices.size();++i){
            const auto& a=mesh.vertices[i];const auto& b=repeat.vertices[i];
            if(!bounded(std::array{a.x,a.y,a.z},0,1)||a.x!=b.x||a.y!=b.y||a.z!=b.z)return 11;
        }
        for(int x=0;x<=columns;++x){
            const float u=float(x)/columns;
            if(std::abs(mesh.vertex(x,0).y-unit(-interpolate(frame,u)/60.f))>1.e-5f)return 12;
            if(mesh.vertex(x,0).z!=0.f||mesh.vertex(x,8).z<=0.f||mesh.vertex(x,16).z!=0.f||mesh.vertex(x,16).y>1.f)return 13;
        }
        // Reference color calibration: localized crimson in bass; upper
        // mids remain near-neutral silver. Both aspect ratios remain bounded.
        const auto red=anatomical(.18f),silver=anatomical(.76f),violet=anatomical(.04f);
        if(red.r<red.g+.20f||silver.b-silver.r>.10f||violet.b<=violet.g)return 16;
        repeat.build(frame,frame,60.f,active,false,false,0,4.5f);
        for(const auto& cell:repeat.cells)
            if(!bounded(std::array{cell.colour.r,cell.colour.g,cell.colour.b,cell.opacity},0,1))return 17;
        int count=0;const auto put=[&](int x,int y,Cell c){if(x>=0&&x<720&&y>=0&&y<144&&bounded(std::array{c.colour.r,c.colour.g,c.colour.b,c.opacity},0,1))++count;};
        for(int y=0;y<layers;++y)for(int x=0;x<columns;++x){
            const auto& a=mesh.vertex(x,y);const auto& b=mesh.vertex(x+1,y);
            const auto& c=mesh.vertex(x,y+1);const auto& d=mesh.vertex(x+1,y+1);
            triangle(a,b,c,720,144,mesh.cell(x,y),put);triangle(b,d,c,720,144,mesh.cell(x,y),put);
        }
        if(count<1000||count>720*144*2)return 14;
        const auto cold=surface(.15f,.2f,.8f,0,false,false,active);
        const auto warm=surface(.15f,.2f,.8f,0,true,false,active);
        if(warm.r<=cold.r||warm.r<=warm.b)return 15;
        const auto zero=heatPigment(cold,0.f,.2f);
        const auto colored=heatPigment(cold,.7f,.2f);
        if(zero.r!=cold.r||zero.g!=cold.g||zero.b!=cold.b||colored.r<=cold.r||colored.r<=colored.b)return 26;
        std::cout<<"OPTICS: bounded connected mesh, authoritative top contour, depth, raster coverage, silent material and thermal distinction PASS\n";
    }
    // Causal local temporal anatomy. Deterministic replay, no neighboring
    // energy injection, exact equilibrium/time constants, and finite bounds.
    {
        using scalpel::optics::TemporalAnatomy;
        TemporalAnatomy a,b;
        std::array<float,256> frame{};frame.fill(-144.f);
        for(int i=0;i<60;++i)a.advance(frame,1./60.);
        for(auto s:a.state())if(s.fast!=0||s.context!=0||s.focus!=0||s.gain!=1)return 18;
        for(int i=24;i<48;++i)frame[(size_t)i]=-12.f;
        for(int i=0;i<60;++i){a.advance(frame,1./60.);b.advance(frame,1./60.);}
        const auto initial=a.sample(.14f);
        if(initial.fast<.75f||initial.context<=0||initial.focus<=0||a.sample(.8f).focus!=0)return 19;
        for(int i=0;i<600;++i){a.advance(frame,1./60.);b.advance(frame,1./60.);}
        const auto settled=a.sample(.14f);
        if(settled.context<=initial.context||settled.focus>=initial.focus||settled.gain>=initial.gain)return 20;
        const auto same=b.sample(.14f);
        if(same.fast!=settled.fast||same.context!=settled.context||same.focus!=settled.focus||same.gain!=settled.gain)return 21;
        // Nonadvancing read/paint and zero-duration updates must retain state.
        a.advance(frame,0.);
        if(a.sample(.14f).context!=settled.context)return 22;
        frame.fill(-144.f);for(int i=0;i<60;++i)a.advance(frame,1./60.);
        const auto released=a.sample(.14f);
        if(released.fast>=.01f||released.context<=0||released.context>=settled.context||released.focus>=settled.focus)return 23;
        for(auto s:a.state())if(!bounded(std::array{s.fast,s.context,s.focus},0,1)||!std::isfinite(s.gain)||s.gain<.94f||s.gain>1.20f)return 24;
        a.clear();if(a.sample(.14f).context!=0||a.sample(.14f).gain!=1)return 25;
        std::cout<<"TEMPORAL: causal local attack, equilibrium, contextual release, deterministic replay, bounds, silence and clear PASS\n";
    }
    // Wrapped geometry and production depth raster share this proof.
    {
        using scalpel::optics::WrappedAnatomy;
        auto meshStorage=std::make_unique<WrappedAnatomy>();auto& mesh=*meshStorage;
        std::array<float,256> frame{};frame.fill(-144.f);
        mesh.build(frame,60.f,active,false);
        for(const auto& n:mesh.nodes)if(n.y!=1.f||n.z!=0.f)return 27;
        for(size_t i=0;i<frame.size();++i){
            const float u=(i+.5f)/frame.size();
            frame[i]=-55.f+39.f*std::exp(-std::pow((u-.14f)/.09f,2.f));
        }
        mesh.build(frame,60.f,active,false);
        for(int i=0;i<=WrappedAnatomy::U;++i){
            const float u=float(i)/WrappedAnatomy::U;
            float ymin=1.f,ymax=0.f,zmin=1.e9f,zmax=-1.e9f,centreY=0.f;
            for(int j=0;j<WrappedAnatomy::V;++j){
                const auto& n=mesh.nodes[(size_t)WrappedAnatomy::index(i,j)];
                if(!bounded(std::array{n.x,n.y},0,1)||!std::isfinite(n.z))return 28;
                ymin=std::min(ymin,n.y);ymax=std::max(ymax,n.y);zmin=std::min(zmin,n.z);zmax=std::max(zmax,n.z);
                centreY+=n.worldY/float(WrappedAnatomy::V);
                if(WrappedAnatomy::oppositeIndex(WrappedAnatomy::oppositeIndex(j))!=j)return 29;
            }
            const float top=1.f-scalpel::blood::unit((scalpel::optics::interpolate(frame,u)+60.f)/60.f);
            if(std::abs(ymin-top)>1.e-5f||zmax<=zmin||ymax!=1.f||mesh.bottom[(size_t)i]!=1.f)return 30;
            // The ring's world-space centre must follow the contour above
            // the fixed floor, not remain locally centred at zero.
            if(std::abs(centreY-255.f*(1.f-.5f*(1.f-top)))>.001f)return 46;
        }
        for(int i=0;i<WrappedAnatomy::U;++i){
            const auto& seam=mesh.faces[(size_t)i*WrappedAnatomy::V+WrappedAnatomy::V-1];
            if(seam.d!=WrappedAnatomy::index(i,0)||seam.c!=WrappedAnatomy::index(i+1,0))return 31;
        }
        int front=0,rear=0;
        for(const auto& f:mesh.faces){
            if(!bounded(std::array{f.diffuse,f.specular,f.transmission,f.opposite},0,1))return 32;
            if(f.normalZ>.1f)++front;if(f.normalZ<-.1f)++rear;
        }
        if(front==0||rear==0)return 33;
        using namespace scalpel::optics;
        // SILK60 transmission lookup must retain the original analytic
        // Beer-Lambert law within sub-channel precision, including endpoints.
        float maxTransmissionError=0.f,previousTransmission=1.f;
        for(int i=0;i<=16384;++i){
            const float thickness=float(i)/16384;
            const float actual=WrappedRaster::opticalTransmission(thickness);
            const float expected=std::exp(-2.4f*thickness);
            maxTransmissionError=std::max(maxTransmissionError,std::abs(actual-expected));
            if(actual>previousTransmission||actual<=0.f||actual>1.f)return 57;
            previousTransmission=actual;
        }
        if(maxTransmissionError>1.e-6f||WrappedRaster::opticalTransmission(0.f)!=1.f||
           WrappedRaster::opticalTransmission(1.f)!=std::exp(-2.4f))return 58;
        std::cout<<"SILK60 TRANSMISSION: max error="<<maxTransmissionError<<" PASS\n";
        WrappedRaster::Pixel p,q;
        const Cell nearCell{{.8f,.4f,.2f},.5f},farCell{{.2f,.4f,.8f},.5f};
        p.add(2.f,nearCell);p.add(-2.f,farCell);q.add(-2.f,farCell);q.add(2.f,nearCell);
        const auto pc=p.composite(),qc=q.composite();
        if(std::abs(pc.opacity-.75f)>1.e-6f||pc.colour.r!=qc.colour.r||pc.colour.b!=qc.colour.b||pc.colour.r<=pc.colour.b)return 38;
        // The volume must depend on the actual path through the body.
        // Same front/rear pigment and opacity, different optical thickness.
        const auto pigmentVolume=anatomical(.25f);
        WrappedRaster::Pixel shallow,deep,reverse,single,empty;
        shallow.add(2.f,nearCell);shallow.add(-2.f,farCell);
        deep.add(65.f,nearCell);deep.add(-65.f,farCell);
        reverse.add(-65.f,farCell);reverse.add(65.f,nearCell);
        single.add(2.f,nearCell);
        const auto sv=shallow.volume(pigmentVolume,255.f,.3f);
        const auto dv=deep.volume(pigmentVolume,255.f,.3f);
        const auto rv=reverse.volume(pigmentVolume,255.f,.3f);
        const auto edge=single.volume(pigmentVolume,255.f,.3f);
        if(dv.opacity<=sv.opacity||dv.colour.b>=sv.colour.b||
           dv.opacity!=rv.opacity||dv.colour.r!=rv.colour.r||
           edge.opacity!=nearCell.opacity||edge.colour.r!=nearCell.colour.r||
           empty.volume(pigmentVolume,255.f,.3f).opacity!=0.f)return 44;
        if(!bounded(std::array{dv.colour.r,dv.colour.g,dv.colour.b,dv.opacity},0,1))return 45;
        std::cout<<"VOLUME: thickness-dependent absorption and scattering, order-independent depth, edge and silence PASS\n";
        // VITRUM: bounded deflection; transparent and disconnected
        // neighbours are never used. Rear colour changes cannot change alpha.
        WrappedRaster::Pixel glass,disjoint,thin;
        glass.add(65.f,nearCell,.6f,-.6f,.529f);glass.add(-65.f,farCell);
        disjoint.add(300.f,nearCell);disjoint.add(250.f,farCell);
        thin.add(2.f,nearCell,.6f,-.6f,.529f);
        const auto offset=WrappedRaster::refractionOffset(glass,255.f);
        const auto noOffset=WrappedRaster::refractionOffset(thin,255.f);
        const auto shifted=glass.volume(pigmentVolume,255.f,.3f,&nearCell.colour);
        const auto direct=glass.volume(pigmentVolume,255.f,.3f);
        if(offset[0]>=0.f||offset[1]<=0.f||std::abs(offset[0])>2.2f||std::abs(offset[1])>2.2f||
           noOffset[0]!=0.f||noOffset[1]!=0.f||
           WrappedRaster::compatibleRear(glass,disjoint)||WrappedRaster::compatibleRear(glass,empty)||
           !WrappedRaster::compatibleRear(glass,glass)||
           shifted.opacity!=direct.opacity||shifted.colour.r<=direct.colour.r)return 47;
        WrappedRaster raster(180,72);
        raster.render(mesh,frame,60.f,0,nullptr);
        int filled=0,dual=0,refracted=0;
        for(int y=0;y<72;++y)for(int x=0;x<180;++x){
            const auto& pixel=raster.pixel(x,y);const auto cell=pixel.composite();
            if(!bounded(std::array{cell.colour.r,cell.colour.g,cell.colour.b,cell.opacity},0,1))return 39;
            if(pixel.valid)++filled;
            if(pixel.valid&&pixel.front.z-pixel.rear.z>.01f)++dual;
            const auto originalVolume=pixel.volume(pigmentVolume,255.f,.3f);
            const auto refractedVolume=raster.refractedVolume(x,y,pigmentVolume,255.f,.3f);
            if(!bounded(std::array{refractedVolume.colour.r,refractedVolume.colour.g,refractedVolume.colour.b,refractedVolume.opacity},0,1)||
               originalVolume.opacity!=refractedVolume.opacity)return 48;
            if(std::abs(originalVolume.colour.r-refractedVolume.colour.r)>1.e-5f)++refracted;
        }
        if(filled<500||dual<filled/2)return 40;
        if(refracted==0)return 49;
        // GLACIER identity: cold blue remains dominant through the entire
        // wrapped raster, volume, refraction and anchored lower material.
        raster.render(mesh,frame,60.f,3,nullptr);
        int glacierVisible=0,glacierBlue=0;
        for(int y=0;y<72;++y)for(int x=0;x<180;++x){
            const auto& p=raster.pixel(x,y);
            if(!p.valid)continue;
            const float u=(x+.5f)/180;
            const auto pigment=xrayPigment(u,3);
            const auto result=raster.refractedVolume(x,y,pigment,255.f,.3f);
            if(result.opacity<.25f)continue;
            ++glacierVisible;
            if(result.colour.b>result.colour.g&&result.colour.g>result.colour.r)++glacierBlue;
            const auto foot=anchorFloor(result,pigment,1.f,.8f);
            if(foot.colour.b<=foot.colour.g||foot.colour.g<=foot.colour.r)return 51;
        }
        if(glacierVisible<500||glacierBlue*100<glacierVisible*98)return 52;
        const auto base=xrayPigment(.18f,0),originalPigment=anatomical(.18f);
        if(base.r!=originalPigment.r||base.g!=originalPigment.g||base.b!=originalPigment.b)return 53;
        std::cout<<"GLACIER: "<<glacierBlue<<"/"<<glacierVisible<<" cold-blue volume pixels PASS\n";
        raster.render(mesh,frame,60.f,0,nullptr);
        std::cout<<"VITRUM: bounded interior rear sampling, unchanged alpha, no disconnected sampling PASS\n";
        // BLACK BLOOD reactivation: compare the same measured broadband
        // frame dry and wet, using a separately conditioned local field.
        // Evaluate premultiplied visible RGB, not just a shader coefficient.
        {
            std::array<float,256> liquidFrame{};
            for(size_t i=0;i<liquidFrame.size();++i){
                const float u=(i+.5f)/liquidFrame.size();
                liquidFrame[i]=-39.f+24.f*std::exp(-std::pow((u-.14f)/.13f,2.f))
                    +8.f*std::exp(-std::pow((u-.46f)/.15f,2.f))-6.f*u;
            }
            auto wetField=std::make_unique<Field>();
            const auto drive=Field::columns(liquidFrame);
            for(int n=0;n<240;++n)wetField->step(drive);
            WrappedRaster dryRaster(180,72),wetRaster(180,72);
            mesh.build(liquidFrame,60.f,*wetField,false);
            dryRaster.render(mesh,liquidFrame,60.f,0,nullptr);
            mesh.build(liquidFrame,60.f,*wetField,true);
            wetRaster.render(mesh,liquidFrame,60.f,0,nullptr);
            for(int i=0;i<=WrappedAnatomy::U;++i){
                float ymin=1.f,ymax=0.f;
                for(int j=0;j<WrappedAnatomy::V;++j){
                    const auto& node=mesh.nodes[(size_t)WrappedAnatomy::index(i,j)];
                    ymin=std::min(ymin,node.y);ymax=std::max(ymax,node.y);
                }
                const float top=1.f-unit((interpolate(liquidFrame,float(i)/WrappedAnatomy::U)+60.f)/60.f);
                if(std::abs(ymin-top)>1.e-5f||ymax!=1.f)return 54;
            }
            int eligible=0,changed=0;
            double delta=0;
            for(int x=0;x<180;++x)for(int y=0;y<72;++y){
                const float u=(x+.5f)/180,v=(y+.5f)/72;
                const float level=unit((interpolate(liquidFrame,u)+60.f)/60.f);
                if(level<=0||v<1.f-level)continue;
                const float depth=unit((v-1.f+level)/level);
                const auto pigment=xrayPigment(u,0);
                const auto dry=anchorFloor(dryRaster.refractedVolume(x,y,pigment,255.f,0),pigment,depth,level);
                const auto wet=anchorFloor(wetRaster.refractedVolume(x,y,pigment,255.f,0),pigment,depth,level);
                if(dry.opacity<.25f||wet.opacity<.25f)continue;
                const float d=std::max({std::abs(dry.colour.r*dry.opacity-wet.colour.r*wet.opacity),
                    std::abs(dry.colour.g*dry.opacity-wet.colour.g*wet.opacity),
                    std::abs(dry.colour.b*dry.opacity-wet.colour.b*wet.opacity)});
                if(!bounded(std::array{wet.colour.r,wet.colour.g,wet.colour.b,wet.opacity},0,1))return 55;
                ++eligible;delta+=d;changed+=d>=5.f/255.f;
            }
            if(eligible<500||changed*20<eligible||liquidReflectance(0.f)!=0.f||liquidReflectance(1.f)>.321f)return 56;
            std::cout<<"LIQUID: "<<changed<<"/"<<eligible<<" visibly changed pixels; mean max RGB delta="<<255.*delta/eligible<<" PASS\n";
        }
        // Mechanical resonance: isolate deformation from brightness and FFT
        // changes by holding a synthetic displayed contour constant throughout
        // a localized 12-tick pulse and 348-tick release.
        {
            std::array<float,256> held{};held.fill(-25.f);
            auto pulseField=std::make_unique<Field>();
            auto dryMesh=std::make_unique<WrappedAnatomy>();
            dryMesh->build(held,60.f,*pulseField,false);
            mesh.build(held,60.f,*pulseField,true);
            for(size_t i=0;i<mesh.nodes.size();++i)
                if(mesh.nodes[i].worldZ!=dryMesh->nodes[i].worldZ||mesh.nodes[i].y!=dryMesh->nodes[i].y)return 59;
            if(liquidRadialScale(0.f)!=1.f||liquidRadialScale(100.f)>1.180001f||
               liquidRadialScale(-100.f)<.819999f||
               liquidRadialScale(std::numeric_limits<float>::quiet_NaN())!=1.f)return 60;
            Field::Columns pulse{},silent{};
            for(int i=0;i<Field::W;++i){
                const float u=float(i)/(Field::W-1);
                pulse[(size_t)i]=.9f*std::exp(-std::pow((u-.14f)/.07f,2.f));
            }
            float peak=0.f,tail=0.f,remote=0.f;
            std::ofstream resonance("surgery-xray-mechanical-resonance.csv");
            resonance<<"tick,seconds,max_radius_fraction,remote_radius_fraction\n";
            constexpr float pi=3.14159265358979323846f;
            const float radius=.5f*(35.f/60.f)*255.f*.88f;
            const float projection=std::cos(WrappedAnatomy::tilt);
            for(int n=0;n<360;++n){
                pulseField->step(n<12?pulse:silent);
                if(n>=16&&n!=29&&n!=59&&n!=119&&n!=239&&n!=359)continue;
                mesh.build(held,60.f,*pulseField,true);
                float current=0.f,far=0.f;
                for(int i=0;i<=WrappedAnatomy::U;++i){
                    float top=1.f,bottom=0.f;
                    for(int j=0;j<WrappedAnatomy::V;++j){
                        const auto idx=(size_t)WrappedAnatomy::index(i,j);
                        const auto& node=mesh.nodes[idx];
                        if(!std::isfinite(node.worldZ))return 61;
                        top=std::min(top,node.y);bottom=std::max(bottom,node.y);
                        const float sine=std::abs(std::sin(2.f*pi*j/WrappedAnatomy::V));
                        if(sine<.18f)continue;
                        const float change=std::abs(node.worldZ-dryMesh->nodes[idx].worldZ)/(radius*sine*projection);
                        current=std::max(current,change);
                        if(i>=72)far=std::max(far,change);
                    }
                    if(std::abs(top-25.f/60.f)>1.e-5f||bottom!=1.f)return 62;
                }
                if(n<16){peak=std::max(peak,current);remote=std::max(remote,far);}
                if(n==359)tail=current;
                resonance<<n+1<<','<<(n+1)/60.f<<','<<current<<','<<far<<'\n';
            }
            if(peak<.035f||peak>.18f||tail>peak*.15f||remote>peak*.10f)return 63;
            std::cout<<"MECHANICAL RESONANCE: peak="<<peak<<" tail="<<tail<<" remote="<<remote<<" fixed contour and floor PASS\n";
        }
        // Fixed floor in all display ranges, with/without liquid and history.
        TemporalAnatomy history;for(int n=0;n<120;++n)history.advance(frame,1./60.);
        for(float range:{24.f,60.f,144.f})for(bool liquid:{false,true}){
            mesh.build(frame,range,active,liquid,&history);
            for(int i=0;i<=WrappedAnatomy::U;++i){
                float base=0.f;
                for(int j=0;j<WrappedAnatomy::V;++j)
                    base=std::max(base,mesh.nodes[(size_t)WrappedAnatomy::index(i,j)].y);
                if(base!=1.f||mesh.bottom[(size_t)i]!=1.f)return 42;
            }
        }
        const auto pigment=anatomical(.25f);
        const Cell original{{.2f,.3f,.4f},.3f};
        const auto upper=anchorFloor(original,pigment,.4f,.8f);
        const auto foot=anchorFloor({},pigment,1.f,.8f);
        const auto quiet=anchorFloor({},pigment,1.f,0.f);
        if(upper.colour.r!=original.colour.r||upper.opacity!=original.opacity||
           foot.opacity<.79f||foot.colour.r<=0.f||quiet.opacity!=0.f)return 43;
        std::cout<<"FLOOR LOCK: fixed lower geometry, interior-only depth, all ranges, liquid/history and silent coverage PASS\n";
        frame.fill(-144.f);mesh.build(frame,60.f,active,false);
        raster.render(mesh,frame,60.f,0,nullptr);
        for(int y=0;y<72;++y)for(int x=0;x<180;++x)if(raster.pixel(x,y).valid)return 41;
        std::cout<<"WRAPPED RASTER: front/rear translucency, dual-depth coverage and silence PASS\n";
        std::cout<<"WRAPPED ANATOMY: 3104 vertices, 3072 closed quads, measured contour, depth, normals and opposite-side indexing PASS\n";
    }
    // All 32 raw combinations: exactly one primary selection. Changing
    // X-RAY alone must not change the companion or reactivate PHANTOM.
    for(bool heat:{false,true})for(bool liquid:{false,true})for(int mode=0;mode<4;++mode){
        const auto flat=scalpel::optics::resolveCompanion(false,heat,liquid,mode);
        const auto deep=scalpel::optics::resolveCompanion(true,heat,liquid,mode);
        const int selected=heat?4:liquid?2:mode==2?4:mode;
        for(const auto r:{flat,deep}){
            if(r.heat!=(selected==4)||r.liquid!=(selected==2)||r.selected!=selected)return 34;
            if(r.heat&&r.liquid)return 35;
            if(r.material!=((selected==4||selected==2)?0:mode))return 36;
        }
        if(flat.selected!=deep.selected||flat.heat!=deep.heat||flat.liquid!=deep.liquid||flat.material!=deep.material)return 37;
    }
    // Material identities: hold geometry and local FFT constant while
    // changing only interpreted audio features; test real planar and
    // wrapped shading paths, including the PHANTOM matte separation.
    {
        using namespace scalpel::optics;
        surgery::weather::Meaning bass{},bright{};
        bass.centroid=.18f;bass.level=.65f;bass.musicEnergy={.9f,.7f,.2f,.1f};
        bright.centroid=.82f;bright.level=.65f;bright.musicEnergy={.1f,.2f,.7f,.9f};bright.crest=.65f;
        MaterialContext a,b,phantom,liquid,heat,matrix;
        a.prepare(1,bass);b.prepare(1,bright);phantom.prepare(0,bass);liquid.prepare(2,bass);
        heat.prepare(4,bass);matrix.prepare(3,bass);
        const auto distance=[](RGB x,RGB y){return std::max({std::abs(x.r-y.r),std::abs(x.g-y.g),std::abs(x.b-y.b)});};
        if(MaterialContext::neutralMix!=.13f||distance(a.fusionAt(.5f),b.fusionAt(.5f))<.06f)return 64;
        for(int i=0;i<=96;++i){
            const float u=i/96.f;
            for(auto c:{a.fusionAt(u),b.fusionAt(u),primaryPigment(u,0,&phantom)})
                if(!bounded(std::array{c.r,c.g,c.b},0,1))return 65;
            if(distance(primaryPigment(u,3,&matrix),xrayPigment(u,3))!=0||
               distance(primaryPigment(u,0,&heat),xrayPigment(u,0))!=0||
               distance(primaryPigment(u,0,&liquid),xrayPigment(u,0))!=0)return 66;
        }
        std::array<float,256> frame{};frame.fill(-25.f);
        auto mesh=std::make_unique<WrappedAnatomy>();mesh->build(frame,60.f,active,false);
        WrappedRaster ra(180,72),rb(180,72),rp(180,72);
        ra.render(*mesh,frame,60.f,1,nullptr,&a);rb.render(*mesh,frame,60.f,1,nullptr,&b);
        rp.render(*mesh,frame,60.f,0,nullptr,&phantom);
        int visible=0,changed=0;
        for(int y=0;y<72;++y)for(int x=0;x<180;++x){
            const auto& pa=ra.pixel(x,y);const auto& pb=rb.pixel(x,y);const auto& pp=rp.pixel(x,y);
            if(pa.valid!=pb.valid||pa.valid!=pp.valid)return 67;
            if(!pa.valid)continue;
            if(pa.front.z!=pb.front.z||pa.front.z!=pp.front.z||pa.front.material.opacity!=pb.front.material.opacity||pa.front.material.opacity!=pp.front.material.opacity)return 68;
            ++visible;
            changed+=distance(pa.front.material.colour,pb.front.material.colour)>.02f;
        }
        if(visible<500||changed*2<visible)return 69;
        if(distance(surface(.5f,.45f,.7f,1,false,false,active,nullptr,&a),
                    surface(.5f,.45f,.7f,1,false,false,active,nullptr,&b))<.02f)return 70;
        if(distance(surface(.5f,.45f,.7f,0,false,false,active,nullptr,&phantom),
                    surface(.5f,.45f,.7f,0,false,true,active,nullptr,&liquid))<.02f)return 71;
        std::cout<<"SYNESTHESIA: "<<changed<<"/"<<visible<<" changed front pixels at identical geometry; planar and wrapped material identities PASS\n";
    }
    // Shared interpreted lighting: verify a feature response at fixed
    // measured strength, preserved thermal hue, no fabricated black energy,
    // and bit-identical planar nonthermal material output.
    {
        using namespace scalpel::optics;
        surgery::weather::Meaning a{},b{};
        a.musicEnergy={.10f,.10f,.10f,.10f};
        b.musicEnergy={.90f,.90f,.90f,.90f};b.crest=.8f;b.flux=.7f;
        MaterialContext quiet,loud;
        quiet.prepare(4,a);loud.prepare(4,b);
        const auto distance=[](RGB x,RGB y){return std::max({std::abs(x.r-y.r),std::abs(x.g-y.g),std::abs(x.b-y.b)});};
        for(int i=0;i<=96;++i){
            const float u=i/96.f;
            const float l0=quiet.lightAt(u),l1=loud.lightAt(u);
            if(!bounded(std::array{l0,l1},.82f,1.f)||l1-l0<.10f)return 72;
            for(float d:{0.f,.5f,1.f})for(float e:{.1f,.5f,.9f}){
                const auto c=heatPigment(rgb(0x909090),e,d);
                for(bool xray:{false,true}){
                    const auto q=interpretedLight(c,d,l0,xray,true);
                    const auto p=interpretedLight(c,d,l1,xray,true);
                    if(distance(p,q)<.005f||!bounded(std::array{p.r,p.g,p.b},0,1))return 73;
                    if(std::abs(p.r*c.g-p.g*c.r)>1.e-6f||std::abs(p.r*c.b-p.b*c.r)>1.e-6f)return 74;
                    if(distance(interpretedLight(RGB{},d,l1,xray,true),RGB{})!=0)return 75;
                }
                if(distance(interpretedLight(c,d,l0,false,false),c)!=0)return 76;
                if(distance(interpretedLight(c,d,l0,true,false),interpretedLight(c,d,l1,true,false))<.005f)return 77;
            }
        }
        std::cout<<"SYNESTHESIA: shared thermal and X-RAY illumination, fixed hue, no added black energy PASS\n";
    }
    // X-RAY is not a uniform exposure adjustment. Identical measured
    // silhouettes must have a bright near shoulder, occluded core and
    // secondary rear shell, with bounded channels and unchanged coverage.
    {
        using namespace scalpel::optics;
        const auto pigment=rgb(0x9096a0);
        const Cell source{scale(pigment,.55f),.83f};
        const auto render=[&](float d,float level){
            const float n=2.f*d-1.f;
            return xrayDepthFinish(source,pigment,d,level,
                level*std::sqrt(std::max(0.f,1.f-n*n)),.2f);
        };
        const auto shoulder=render(.23f,.8f),core=render(.65f,.8f),rear=render(.89f,.8f);
        const auto luminance=[](RGB c){return .2126f*c.r+.7152f*c.g+.0722f*c.b;};
        if(luminance(shoulder.colour)-luminance(core.colour)<.12f
           ||luminance(rear.colour)-luminance(core.colour)<.015f
           ||luminance(core.colour)>=luminance(source.colour)
           ||luminance(shoulder.colour)<=luminance(source.colour))return 83;
        for(int i=0;i<=100;++i){
            const auto p=render(i*.01f,.8f);
            if(p.opacity!=source.opacity||!bounded(std::array{p.colour.r,p.colour.g,p.colour.b},0,1))return 84;
        }
        if(render(.5f,0.f).opacity!=0.f||xrayDepthFinish({},pigment,.5f,.8f,.8f,0.f).opacity!=0.f)return 85;
        std::cout<<"X-RAY ANATOMY: opposing near/rear illumination, occlusion, continuous profile and unchanged coverage PASS\n";
    }
    // PRISMATICA R12: coverage, silence and bounded shading at independent
    // raster sizes. Keep the previous R07 fixture as archived research.
    {
        scalpel::prismatica::Frame f;
        for(const auto& size:std::array<std::array<int,2>,3>{{{720,144},{1048,512},{1,1}}}){
            f.prepare(size[0],size[1],[](double u){return .40+.35*u+.07*std::sin(81*u);});
            int count=0;
            for(int x=0;x<f.width;++x)for(int y=0;y<f.height;++y){
                const auto p=f.render(x,y);
                const auto s=f.sample(x,y);
                const auto reactive=f.renderWith(x,y,[](const auto& optical){
                    return scalpel::optics::reactiveThermal(-20.f,float(optical.depth),
                        scalpel::optics::rgb(0x24b6c9),float(optical.light));
                });
                if(reactive.alpha!=p.alpha||s.alpha!=p.alpha||
                   !bounded(std::array{reactive.r,reactive.g,reactive.b,reactive.alpha},0,1))return 120;
                if(s.alpha>0.f){
                    // Verify exact original CLOUD channel arithmetic against the
                    // pre-refactor formula, including stabilized depth.
                    using namespace scalpel::prismatica;
                    const double u=(x+.5)/f.width,v=(y+.5)/f.height,top=f.top[x],level=1-top;
                    const double raw=unit((v-top)/std::max(level,1e-9));
                    const double stable=unit((v-f.support[x])/std::max(1-f.support[x],1e-9));
                    const double a=.85*smooth(raw/.22),d=raw*(1-a)+stable*a;
                    const double px=u*96,py=d*16,qx=joined(px),qy=joined(py);
                    const double light=f.gain[std::min(95,int(px))][std::min(15,int(py))];
                    const auto c=[&](int k){return float(unit((.2*channel(px,py,k)+.8*channel(qx,qy,k))*light/255.));};
                    if(p.r!=c(0)||p.g!=c(1)||p.b!=c(2)||p.alpha!=float(smooth(level/.035)))return 120;
                    const auto expected=scalpel::optics::reactiveThermal(-20.f,float(d),
                        scalpel::optics::rgb(0x24b6c9),float(light));
                    if(reactive.r!=expected.r||reactive.g!=expected.g||reactive.b!=expected.b)return 120;
                }
                const bool covered=(y+.5)/f.height>=f.top[x]&&f.top[x]<1.;
                if((p.alpha>0)!=covered||!bounded(std::array{p.r,p.g,p.b,p.alpha},0,1))return 120;
                count+=covered;
            }
            if(f.width>1&&count==0)return 121;
            f.prepare(size[0],size[1],[](double){return 1.;});
            for(int x=0;x<f.width;++x)for(int y=0;y<f.height;++y)
                if(f.render(x,y).alpha!=0.f||f.renderWith(x,y,[](const auto&){
                    return scalpel::optics::rgb(0xffffff);
                }).alpha!=0.f)return 122;
        }
        std::cout<<"CLOUD/REACTIVE PRISMATICA: exact legacy CLOUD RGB, shared coverage, bounded REACTIVE RGB and silence at three sizes PASS\n";
    }
    // CLOUD PREMIUM R07: verify the exact offline candidate tables and
    // one continuous measured body, independent of TRACE.
    {
        using namespace scalpel::cloudpremium;
        static_assert(facetWeight==.35f&&continuous.size()==75075&&facets.size()==4947);
        const auto checksum=[](const auto& data){
            unsigned h=2166136261u;for(auto v:data)h=(h^v)*16777619u;return h;
        };
        if(checksum(continuous)!=0x0a83c438u||checksum(facets)!=0x2d4c86b2u)return 117;
        for(int y=0;y<=256;++y)for(int x=0;x<=1536;++x){
            const float u=x/1536.f,d=y/256.f;
            const auto p=render(u,d,.8f);
            if(p.alpha!=1.f||!bounded(std::array{p.r,p.g,p.b},0,1)
                ||render(u,d,0.f).alpha!=0.f)return 118;
        }
        if(render(.5f,-.01f,.8f).alpha!=0.f||render(.5f,1.01f,.8f).alpha!=0.f)return 119;
        std::cout<<"CLOUD PREMIUM R07: exact lookup checksums, 395009 samples, bounded RGB, sealed coverage and silence PASS\n";
    }
    // BASIC R01: active slot 3 color field. Archived GLACIER/ICE PSI
    // research gates remain below for the retained experimental shaders.
    {
        using namespace scalpel::basic;
        static_assert(warmth==.49f&&shading==.72f&&softness==.85f);
        const auto equal=[](auto a,auto b){return std::abs(a.r-b.r)<1.e-6f&&std::abs(a.g-b.g)<1.e-6f&&std::abs(a.b-b.b)<1.e-6f;};
        if(!equal(cream(),rgb(220,214,198))||!equal(mid(),rgb(145,140,130))||
           !equal(scalpel::basic::floor(),rgb(34,35,37)))return 114;
        if(!equal(gradient(0.f),cream())||!equal(gradient(shoulder),cream())||
           !equal(gradient(.65f),mid())||!equal(gradient(1.f),scalpel::basic::floor()))return 115;
        for(int x=0;x<=128;++x){
            const float u=x/128.f;
            float prior=1.f;
            for(int y=0;y<=128;++y){
                const auto c=surface(u,y/128.f);
                const float l=.2126f*c.r+.7152f*c.g+.0722f*c.b;
                if(!bounded(std::array{c.r,c.g,c.b},0,1)||l>prior+1.e-6f||
                   std::max({c.r,c.g,c.b})-std::min({c.r,c.g,c.b})>.12f)return 116;
                prior=l;
            }
        }
        std::cout<<"BASIC R01: exact 49/72/85 stops, neutral continuous monotonic gradient PASS\n";
    }
    // ICE PSI R05: approved calibration, exclusive selector, no holes,
    // no added signal, subdued RGB and deterministic contour-relative frost.
    {
        using namespace scalpel::icepsi;
        static_assert(softness==.62&&frost==.63&&psi==.66&&shade==.84);
        static_assert(columns==40&&layers==6&&particles==185);
        FrostField field;field.prepare([](double){return .8;});
        int frosted=0;
        const float alpha=body(0.,0.,.8).alpha;
        for(int x=0;x<604;++x){
            const double u=(x+.5)/604.;
            const auto col=field.column(u);
            for(int y=0;y<312;++y){
                const double v=(y+.5)/312.;
                if(v<.2)continue;
                const double d=(v-.2)/.8;
                const auto base=body(u,d,.8);
                const auto p=col.apply(base,v);
                if(p.alpha!=alpha||p.alpha<.9f||!bounded(std::array{p.r,p.g,p.b},0,.90f)
                   ||col.apply(body(u,d,0.),v).alpha!=0.f)return 110;
                if(p.r!=base.r||p.g!=base.g||p.b!=base.b)++frosted;
            }
        }
        if(frosted<100||body(.5,-.01,.8).alpha!=0.f||body(.5,1.01,.8).alpha!=0.f)return 111;
        int matches=0;
        for(bool x:{false,true})for(bool h:{false,true})for(bool c:{false,true})
            for(int m=0;m<5;++m)matches+=selected(x,h,c,m);
        if(matches!=1||!selected(true,false,false,3))return 112;
        const auto upper=body(.5,.25,.8),lower=body(.5,.95,.8);
        if(upper.b-lower.b<.2f)return 113;
        std::cout<<"GLACIER ICE PSI R05: approved 62/63/66/84, sealed contour, restrained RGB, deterministic frost, exclusive selection PASS\n";
    }
    // PSIONIC R04: exact lab shader, fine facets and exclusive routing.
    {
        using namespace scalpel::psionic;
        const auto alpha=render(0.,0.,.8).alpha;
        for(int x=0;x<=224;++x)for(int y=0;y<=92;++y){
            const auto p=render(x/224.,y/92.,.8);
            if(p.alpha!=alpha||p.alpha<.9f||!bounded(std::array{p.r,p.g,p.b},0,1)
               ||!(p.b>p.r&&p.r>p.g)||render(x/224.,y/92.,0.).alpha!=0.f)return 108;
        }
        int matches=0;
        for(bool x:{false,true})for(bool h:{false,true})for(bool c:{false,true})
            for(int m=0;m<5;++m)for(int s=0;s<6;++s)
                matches+=selected(x,h,c,m,s);
        if(matches!=1||!selected(true,false,false,0,0))return 109;
        std::cout<<"PHANTOM PSIONIC R04: 20925 bounded pixels, sealed coverage, exclusive selection PASS\n";
    }
    // LAB-106 sealed CLOUD+X-RAY: constant coverage, no side perforation,
    // strong broad silver shoulder, restrained interior color.
    {
        using namespace scalpel::optics;
        const auto luma=[](RGB c){return .2126f*c.r+.7152f*c.g+.0722f*c.b;};
        const float alpha=cloudXrayR03(.5f,.5f,.8f,0.f,0.f,1.f).opacity;
        for(int x=0;x<=80;++x)for(int y=0;y<=32;++y)for(float slope:{-2.f,0.f,2.f}){
            const auto c=cloudXrayR03(x/80.f,y/32.f,.8f,slope,.64f,1.f);
            if(c.opacity!=alpha||c.opacity<.9f
               ||!bounded(std::array{c.colour.r,c.colour.g,c.colour.b},0,1))return 105;
            const auto neutral=cloudXrayR03(x/80.f,y/32.f,.8f,slope,.64f,0.f);
            if(std::max({std::abs(c.colour.r-neutral.colour.r),std::abs(c.colour.g-neutral.colour.g),std::abs(c.colour.b-neutral.colour.b)})>.06001f)return 106;
        }
        const auto shoulder=cloudXrayR03(.55f,.39f,.8f,0.f,0.f,0.f);
        const auto crest=cloudXrayR03(.55f,.01f,.8f,0.f,0.f,0.f);
        const auto rear=cloudXrayR03(.55f,.98f,.8f,0.f,0.f,0.f);
        if(luma(shoulder.colour)-luma(crest.colour)<.20f
           ||luma(shoulder.colour)-luma(rear.colour)<.30f
           ||cloudXrayR03(.5f,.5f,0.f,0.f,1.f,1.f).opacity!=0.f)return 107;
        std::cout<<"CLOUD X-RAY LAB-106: sealed coverage, silver shoulder, bounded embedded energy PASS\n";
    }
    // CLOUD has a broad LAB-109 bass face and a narrower mid/high
    // reflection, without requiring the independent X-RAY switch.
    {
        using namespace scalpel::optics;
        const auto shade=[](float u,float d,float level){
            const auto p=anatomical(u);
            return cloudReferenceFinish({scale(p,.5f),.92f},p,u,d,level,.5f);
        };
        // R05 source table is the approved lab specimen, not the former
        // analytic gradient. Assert exact source nodes and facet interpolation.
        const auto distance=[](RGB a,RGB b){return std::max({std::abs(a.r-b.r),std::abs(a.g-b.g),std::abs(a.b-b.b)});};
        for(int j=0;j<=16;++j)for(int i=0;i<=96;++i)
            if(distance(cloudR05Field(i/96.f,j/16.f),rgb(cloudr05::pigment[(size_t)j*97+i]))>2.e-6f)return 86;
        const auto a=rgb(cloudr05::pigment[0]),b=rgb(cloudr05::pigment[1]);
        if(distance(cloudR05Field(.25f/96.f,0.f),mix(mix(a,b,.25f),a,.8f))>2.e-6f)return 86;
        for(int i=0;i<=32;++i)for(int j=0;j<=32;++j){
            const auto cell=shade(i/32.f,j/32.f,.8f);
            if(cell.opacity!=.92f||!bounded(std::array{cell.colour.r,cell.colour.g,cell.colour.b},0,1))return 87;
        }
        if(shade(.5f,.5f,0.f).opacity!=0.f)return 88;
        std::cout<<"CLOUD R05: all 1649 source nodes, facet interpolation and unchanged coverage PASS\n";
    }
    // Optical family: violet PHANTOM, reactive pigment on CLOUD anatomy,
    // absolute thermal calibration, fixed instrument grid, and modeled
    // X-RAY depth inspection without a fabricated surface or opacity.
    {
        using namespace scalpel::optics;
        MaterialContext phantom;
        surgery::weather::Meaning neutral{};
        phantom.prepare(0,neutral);
        const auto purple=primaryPigment(.5f,0,&phantom);
        if(!(purple.b>purple.r&&purple.r>purple.g))return 89;
        if(thermalLevel(-60.f)!=0.f||thermalLevel(-30.f)!=.5f
            ||thermalLevel(0.f)!=1.f||thermalLevel(-90.f)!=0.f)return 90;
        const std::array<unsigned,5> expected{0x160f1b,0x592a4e,0xaf3b3e,0xebb975,0xffedc1};
        for(int i=0;i<5;++i){
            const auto c=thermalR02(-60.f+15.f*i),e=rgb(expected[(size_t)i]);
            if(std::abs(c.r-e.r)>1.e-6f||std::abs(c.g-e.g)>1.e-6f||std::abs(c.b-e.b)>1.e-6f)return 103;
        }
        if(thermalThresholdDb(-18.f,-30.f)!=-30.f||thermalThresholdDb(-40.f,-30.f)!=-40.f
            ||thermalThresholdDb(-144.f,-20.f)!=-144.f
            ||thermalThresholdDb(-18.f,-60.f*.5f)!=thermalThresholdDb(-18.f,-120.f*.25f))return 104;
        for(float db:{-55.f,-30.f,-5.f}){
            const auto a=calibratedThermal(db,0.f),b=calibratedThermal(db,1.f);
            if(std::abs(a.r*b.g-a.g*b.r)>1.e-6f
                ||std::abs(a.r*b.b-a.b*b.r)>1.e-6f)return 91;
        }
        const Cell source{rgb(0x778899),.8f};
        const auto none=xrayInspection(source,purple,0.f,.5f,.5f);
        const auto body=xrayInspection(source,purple,.5f,.5f,.5f);
        if(none.colour.r!=source.colour.r||body.opacity!=source.opacity
            ||std::abs(body.colour.r-source.colour.r)<.01f)return 92;
        // Replaces the active GRID appearance gate with approved ice.
        const auto iceFront=glacierSurface(.45f,.05f,.8f);
        const auto iceRear=glacierSurface(.45f,.95f,.8f);
        if(iceFront.b<=iceRear.b+.35f||iceFront.g<=iceFront.r
           ||iceRear.b<=iceRear.g||iceRear.g<=iceRear.r)return 93;
        for(int x=0;x<=96;++x)for(int y=0;y<=40;++y){
            const auto ice=glacierSurface(x/96.f,y/40.f,.65f);
            if(!bounded(std::array{ice.r,ice.g,ice.b},0,1)
               ||ice.b<ice.g||ice.g<ice.r)return 102;
        }
        std::cout<<"OPTICAL FAMILY: violet PHANTOM, absolute thermal hue, GLACIER and depth-gated X-RAY PASS\n";
    }
    // REACTIVE: same thermal luma and level transfer, different chroma
    // from the measured-feature palette. No clipping or signal inflation.
    {
        using namespace scalpel::optics;
        const RGB amber=rgb(0xf0b54e),cyan=rgb(0x219bc5);
        for(int db=-72;db<=0;++db)for(float d:{0.f,.5f,1.f})for(float light:{.7f,1.f}){
            const auto heat=calibratedThermal((float)db,d,light);
            for(auto hue:{amber,cyan}){
                const auto r=reactiveThermal((float)db,d,hue,light);
                if(!bounded(std::array{r.r,r.g,r.b},0,1)
                    ||std::abs(thermalLuma(heat)-thermalLuma(r))>2.e-6f)return 94;
            }
        }
        const auto a=reactiveHeatPigment(-18.f,amber),b=reactiveHeatPigment(-18.f,cyan);
        if(std::abs(a.r-b.r)+std::abs(a.g-b.g)+std::abs(a.b-b.b)<.10f)return 95;
        const auto silent=reactiveHeatPigment(-90.f,cyan),cold=thermalR02(-60.f);
        if(silent.r!=silent.g||silent.g!=silent.b
            ||std::abs(thermalLuma(silent)-thermalLuma(cold))>2.e-6f)return 96;
        // Protect the distinct hue families over a sweep of actual feature
        // combinations. PHANTOM alone retains the red+blue violet signature.
        for(int centroid=0;centroid<=10;++centroid)for(int transient=0;transient<=10;++transient){
            surgery::weather::Meaning meaning{};
            meaning.centroid=centroid*.1f;meaning.crest=meaning.flux=transient*.1f;
            meaning.level=.5f;meaning.musicEnergy={.9f,.6f,.3f,.1f};
            MaterialContext context;context.prepare(1,meaning);
            for(int i=0;i<=96;++i){
                const auto hue=context.fusionAt(i/96.f);
                const auto colour=reactiveHeatPigment(-20.f,hue);
                if(hue.g+1.e-6f<std::min(hue.r,hue.b)
                    ||colour.g+1.e-6f<std::min(colour.r,colour.b))return 97;
            }
        }
        std::cout<<"REACTIVE: shared HEAT MAP level/luma, wave-driven chroma, bounded gamut PASS\n";
    }
    // PROBE-SHADOW-001: extended display-only transfer. Historical R02
    // helpers remain unchanged; preserve every upper anchor and shared luma.
    {
        using namespace scalpel::optics;
        const auto equal=[](RGB a,RGB b){return a.r==b.r&&a.g==b.g&&a.b==b.b;};
        const auto dist=[](RGB a,RGB b){return std::abs(a.r-b.r)+std::abs(a.g-b.g)+std::abs(a.b-b.b);};
        const RGB amber=rgb(0xf0b54e),cyan=rgb(0x219bc5);
        float prior=0.f;
        for(int i=-1440;i<=0;++i){
            const float db=i*.1f;
            const auto heat=displayThermalPigment(db);
            const float y=thermalLuma(heat);
            if(!bounded(std::array{heat.r,heat.g,heat.b},0,1)||y+2.e-6f<prior)return 123;
            prior=y;
            if(db>=-60.f&&!equal(heat,thermalR02(db)))return 124;
            for(auto hue:{amber,cyan}){
                const auto p=displayReactivePigment(db,hue);
                if(!bounded(std::array{p.r,p.g,p.b},0,1)||std::abs(thermalLuma(p)-y)>2.e-6f)return 125;
                if(db>=-60.f&&!equal(p,reactiveHeatPigment(db,hue)))return 124;
                for(float light:{.78f,1.f,1.22f}){
                    const auto a=displayCalibratedThermal(db,.5f,light);
                    const auto b=displayReactiveThermal(db,.5f,hue,light);
                    if(!bounded(std::array{a.r,a.g,a.b,b.r,b.g,b.b},0,1)||
                       std::abs(thermalLuma(a)-thermalLuma(b))>2.e-6f)return 125;
                }
            }
        }
        if(dist(displayThermalPigment(-60.f),displayThermalPigment(-90.f))<.01f||
           dist(displayThermalPigment(-90.f),displayThermalPigment(-120.f))<.01f||
           dist(displayThermalPigment(-120.f),displayThermalPigment(-144.f))<.01f||
           dist(displayReactivePigment(-100.f,amber),displayReactivePigment(-100.f,cyan))<.01f)return 126;
        // At an identical dBFS, different display ranges produce identical
        // colors. A raw spectral cap is still authoritative.
        for(float range:{24.f,36.f,48.f,60.f,72.f,90.f,120.f,144.f}){
            for(float db:{-15.f,-30.f,-60.f,-75.f,-90.f,-120.f,-140.f}){
                if(-db>range)continue;
                const float threshold=thermalThresholdDb(-5.f,-(-db/range)*range);
                if(dist(displayThermalPigment(threshold),displayThermalPigment(db))>2.e-6f)return 127;
            }
            scalpel::prismatica::Frame silent;
            silent.prepare(72,48,[](double){return 1.;});
            for(int x=0;x<silent.width;++x)for(int y=0;y<silent.height;++y)
                if(silent.renderWith(x,y,[&](const auto& s){
                    return displayReactiveThermal(-144.f,float(s.depth),cyan,float(s.light));
                }).alpha!=0.f)return 128;
        }
        if(!equal(displayThermalPigment(thermalThresholdDb(-100.f,-30.f)),
                  displayThermalPigment(-100.f)))return 127;
        std::cout<<"SHADOW RANGE: preserved R02, differentiated -60 to -144 dBFS, shared luma, gamut, range invariance, raw cap and silence PASS\n";
    }
    // MATRIX: actual projected scaffold stays inside the depth raster.
    // Same geometry before/after grid generation, no energy on silence,
    // deterministic replay, energy-reactive emerald line contrast.
    {
        using namespace scalpel::optics;
        std::array<float,256> frame{};
        for(size_t i=0;i<frame.size();++i){const float u=(i+.5f)/frame.size();frame[i]=-49.f+35.f*std::exp(-std::pow((u-.22f)/.15f,2.f))+9.f*std::exp(-std::pow((u-.6f)/.1f,2.f));}
        auto mesh=std::make_unique<WrappedAnatomy>();
        mesh->build(frame,60.f,active,false);
        WrappedRaster raster(360,144);raster.render(*mesh,frame,60.f,3,nullptr);
        MatrixVolumeGrid grid(360,144),repeat(360,144);
        grid.build(*mesh,raster);repeat.build(*mesh,raster);
        int visible=0,lines=0,planarLines=0,planarBackground=0;
        for(int y=0;y<144;++y)for(int x=0;x<360;++x){
            const float a=grid.at(x,y);
            if(!std::isfinite(a)||a<0.f||a>1.f||a!=repeat.at(x,y))return 78;
            const auto& p=raster.pixel(x,y);
            if(!p.valid&&a!=0.f)return 79;
            if(p.valid){++visible;lines+=a>.25f;}
            const float u=(x+.5f)/360.f,level=unit((interpolate(frame,u)+60.f)/60.f);
            const float v=(y+.5f)/144.f,depth=(v-1.f+level)/std::max(level,1.e-6f);
            const float b=planarMatrixGrid(u,depth,level,360,144);
            if(depth<0.f&&b!=0.f)return 80;
            if(depth>=0.f&&depth<=1.f){planarLines+=b>.4f;planarBackground+=b<.1f;}
        }
        if(visible<500||lines*20<visible||lines*100>visible*90||planarLines<200||planarBackground<200)return 81;
        const auto dim=matrixGridColour(rgb(0x72978a),1.f,.1f,.82f);
        const auto lit=matrixGridColour(rgb(0x72978a),1.f,.9f,1.f);
        if(lit.g<=dim.g||lit.g<=lit.r||lit.g<=lit.b||!bounded(std::array{lit.r,lit.g,lit.b},0,1))return 82;
        frame.fill(-144.f);mesh->build(frame,60.f,active,false);raster.render(*mesh,frame,60.f,3,nullptr);grid.build(*mesh,raster);
        for(int y=0;y<144;++y)for(int x=0;x<360;++x)if(grid.at(x,y)!=0.f)return 83;
        std::cout<<"MATRIX GRID: "<<lines<<"/"<<visible<<" depth-tested structural pixels; planar lattice, deterministic replay and silence PASS\n";
    }
    // SILK60 diagnostic: serial CPU optical kernels representing 1–3
    // editor instances. This is NOT end-to-end host or paint FPS. Includes
    // geometry, depth raster, rear refraction, volume and floor shading;
    // excludes JUCE bitmap upload, host layout, audio and OS scheduling.
    {
        using namespace scalpel::optics;
        using Clock=std::chrono::steady_clock;
        constexpr int width=720,height=144,samples=30,warmup=4;
        auto mesh=std::make_unique<WrappedAnatomy>();
        std::array<std::unique_ptr<WrappedRaster>,3> rasters;
        for(auto& raster:rasters)raster=std::make_unique<WrappedRaster>(width,height);
        std::ofstream timings("surgery-xray-silk60-kernel.csv");
        timings<<"instances,samples,median_ms,p95_ms,max_ms,over_16_667ms,depth_pixel_storage_bytes,checksum\n";
        for(int instances=1;instances<=3;++instances){
            std::array<double,samples> elapsed{};
            double checksum=0;
            std::array<float,256> frame{};
            TemporalAnatomy history;
            auto fluidStorage=std::make_unique<Field>();auto& fluid=*fluidStorage;Field::Columns drive{};
            for(int n=-warmup;n<samples;++n){
                const auto begin=Clock::now();
                for(int instance=0;instance<instances;++instance){
                    for(size_t i=0;i<frame.size();++i){
                        const float u=(i+.5f)/frame.size();
                        const float centre=.13f+.025f*std::sin(.12f*n+.3f*instance);
                        frame[i]=-38.f+25.f*std::exp(-std::pow((u-centre)/.10f,2.f))
                            +9.f*std::exp(-std::pow((u-.43f)/.12f,2.f))-12.f*u
                            +1.8f*std::sin(45.f*u+.1f*n);
                    }
                    // A preconditioned local optical context and fluid
                    // update exercise the LIQUID companion, not silence.
                    drive=Field::columns(frame);fluid.step(drive);
                    history.advance(frame,1./60.);
                    mesh->build(frame,60.f,fluid,true,&history,255.f,921.f);
                    auto& raster=*rasters[(size_t)instance];
                    raster.render(*mesh,frame,60.f,0,&history);
                    for(int x=0;x<width;++x){
                        const float u=(x+.5f)/width;
                        const float level=unit((interpolate(frame,u)+60.f)/60.f);
                        if(level<=0.f)continue;
                        const auto pigment=anatomical(u);
                        const auto focus=history.sample(u).focus;
                        for(int y=std::max(0,(int)std::floor((1.f-level)*height));y<height;++y){
                            const float v=(y+.5f)/height;
                            if(v<1.f-level)continue;
                            const float depth=unit((v-1.f+level)/level);
                            auto cell=raster.refractedVolume(x,y,pigment,255.f,focus);
                            if(cell.opacity<=0.f)cell={scale(pigment,.42f+.27f*std::sin(3.14159265f*depth)),.88f*smooth(level/.035f)};
                            cell=anchorFloor(cell,pigment,depth,level);
                            checksum+=cell.colour.r+cell.opacity;
                        }
                    }
                }
                const double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
                if(n>=0)elapsed[(size_t)n]=ms;
            }
            std::sort(elapsed.begin(),elapsed.end());
            const double median=(elapsed[14]+elapsed[15])*.5;
            const double p95=elapsed[28];
            const int missed=(int)std::count_if(elapsed.begin(),elapsed.end(),[](double ms){return ms>1000./60.;});
            const size_t bytes=(size_t)instances*width*height*sizeof(WrappedRaster::Pixel);
            if(!std::isfinite(checksum)||checksum<=0.)return 50;
            timings<<instances<<','<<samples<<','<<median<<','<<p95<<','<<elapsed.back()<<','<<missed<<','<<bytes<<','<<checksum<<'\n';
            std::cout<<"SILK60 KERNEL: instances="<<instances<<" median="<<median<<"ms p95="<<p95<<"ms missed="<<missed<<'/'<<samples<<'\n';
        }
    }
    std::cout<<"BLACK BLOOD: bounded local energy admission, silence, 720-step replay, four optical modes, peak mapping, render/state independence PASS\n";
}
