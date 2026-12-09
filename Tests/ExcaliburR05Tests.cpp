#include "../Source/ScalpelBandModel.h"
#include "../Source/ExcaliburDynamicsControl.h"
#include <iostream>
#include <cmath>
using namespace scalpel::bands;
int main(){
    unsigned checks=0;
    auto check=[&](bool ok){++checks;if(!ok){std::cerr<<"Failed "<<checks<<"\n";return false;}return true;};
    for(int i=-90;i<=90;++i){
        const double v=i*.1;
        if(!check(std::abs(excalibur::dynamics::legacyFromDisplay(excalibur::dynamics::displayFromLegacy(v))-v)<1e-10))return 1;
    }
    for(int i=0;i<=100;++i)for(int db=-40;db<=12;++db){
        const double g=std::pow(10.,db/20.),wet=i/100.;
        const double actual=excalibur::dynamics::appliedGainDb(g,wet);
        if(!check(std::abs(std::pow(10.,actual/20.)-(1.+wet*(g-1.)))<1e-12))return 1;
    }
    for(int slot=0;slot<count;++slot){
        auto model=Model::linkedFactory();model.remove(slot);const auto before=model;
        if(!check(model.restoreInFreeGap(slot)&&model.valid()))return 1;
        for(int i=0;i<count;++i)if(i!=slot)
            if(!check(before.bands[i].left==model.bands[i].left&&before.bands[i].right==model.bands[i].right))return 1;
    }
    auto model=Model::linkedFactory();model.remove(2);
    // Occupy the old gap with a neighbor, open a new gap elsewhere.
    if(!check(model.moveAnchor(1,Anchor::right,250.)))return 1;
    if(!check(model.moveAnchor(6,Anchor::right,15000.)))return 1;
    const auto before=model;
    if(!check(model.restoreInFreeGap(2)&&model.valid()&&model.bands[2].left>=15000.))return 1;
    for(int i=0;i<count;++i)if(i!=2)
        if(!check(before.bands[i].left==model.bands[i].left&&before.bands[i].right==model.bands[i].right))return 1;
    auto linked=Model::linkedFactory();
    if(!check(linked.releaseMagnet(2,Anchor::right)))return 1;
    const double peer=linked.bands[3].left;
    for(double hz:{249.99,245.,249.99,250.,260.}){
        linked.moveAnchorClamped(2,Anchor::right,hz,false);
        if(!check(linked.valid()&&linked.bands[3].left==peer&&linked.link(2,Anchor::right).band<0))return 1;
    }
    std::cout<<checks<<" checks passed\n";return 0;
}
