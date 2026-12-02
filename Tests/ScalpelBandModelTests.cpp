#include "../Source/ScalpelBandModel.h"

#include <cmath>
#include <iostream>

using namespace scalpel::bands;

static bool close(double a,double b,double tolerance=0.01){
    return std::abs(a-b)<=tolerance;
}

int main(){
    // Factory/legacy invariant: every approved BAND 1-7 region exists.
    Model factory;
    for(const auto& band:factory.bands)if(!band.present)return 1;
    if(!factory.valid())return 2;
    for(int i=0;i<count-1;++i)
        if(factory.bands[(size_t)i].right!=factory.bands[(size_t)(i+1)].left)return 15;
    auto linkedFactory=Model::linkedFactory();
    if(!linkedFactory.valid())return 34;
    for(int i=0;i<count-1;++i){
        if(linkedFactory.link(i,Anchor::right).band!=i+1
           ||linkedFactory.link(i+1,Anchor::left).band!=i)return 35;
    }
    if(!linkedFactory.moveAnchor(1,Anchor::right,130.0)
       ||linkedFactory.bands[2].left!=130.0)return 36;
    linkedFactory=Model::linkedFactory();
    if(!linkedFactory.moveGroup(2,.05)||!linkedFactory.valid()
       ||linkedFactory.bands[2].left<=120.0||linkedFactory.bands[2].right<=250.0
       ||linkedFactory.bands[2].left!=linkedFactory.bands[1].right
       ||linkedFactory.link(1,Anchor::right).band!=2)return 37;
    const auto movableFactory=factory;
    if(!factory.moveGroup(2,0.05)||!factory.valid()
       ||factory.bands[2].left<=movableFactory.bands[2].left
       ||factory.bands[1].right!=factory.bands[2].left
       ||factory.bands[2].right!=factory.bands[3].left
       ||factory.bands[1].left!=movableFactory.bands[1].left
       ||factory.bands[3].right!=movableFactory.bands[3].right)return 16;
    factory=movableFactory;

    // Delete is lifecycle-only; the slot can be recreated in the vacated gap.
    factory.remove(2);
    if(factory.bands[2].present||!factory.valid())return 3;
    if(!factory.restore(2)||!factory.valid()
       ||factory.bands[2].left!=120.0||factory.bands[2].right!=250.0)return 4;

    // Independent boundaries cannot invert or overlap a same-domain neighbor.
    if(factory.moveAnchor(2,Anchor::left,factory.bands[2].right))return 5;
    if(factory.moveAnchor(2,Anchor::right,600.0))return 6;

    // Cross-domain overlap is intentional and legal.
    auto cross=factory;
    cross.bands[2].domain=Domain::mid;
    cross.bands[3].domain=Domain::side;
    cross.bands[2].left=260.0;cross.bands[2].right=480.0;
    cross.bands[3].left=300.0;cross.bands[3].right=450.0;
    if(!cross.valid())return 7;

    // Build an isolated three-band chain with two exact shared anchors.
    Model chain;
    for(int i=0;i<count;++i)chain.remove(i);
    chain.bands[0]={true,100.0,200.0,Domain::stereo,{}};
    chain.bands[1]={true,200.0,400.0,Domain::stereo,{}};
    chain.bands[2]={true,400.0,800.0,Domain::stereo,{}};
    if(!chain.connect(0,Anchor::right,1,Anchor::left)
       ||!chain.connect(1,Anchor::right,2,Anchor::left)
       ||!chain.valid())return 8;
    const double widths[]{
        std::log2(chain.bands[0].right/chain.bands[0].left),
        std::log2(chain.bands[1].right/chain.bands[1].left),
        std::log2(chain.bands[2].right/chain.bands[2].left)};
    if(!chain.moveGroup(1,1.0)||!close(chain.bands[0].left,200.0)
       ||!close(chain.bands[0].right,chain.bands[1].left)
       ||!close(chain.bands[1].right,chain.bands[2].left))return 9;
    for(int i=0;i<3;++i)
        if(!close(std::log2(chain.bands[i].right/chain.bands[i].left),widths[i],1e-9))
            return 10;

    // A shared boundary resizes both adjacent regions, then explicit unlink
    // releases both ends without changing either independently assigned band.
    if(!chain.moveAnchor(1,Anchor::right,900.0)
       ||!close(chain.bands[2].left,900.0))return 11;
    chain.unlink(1,Anchor::right);
    if(chain.link(1,Anchor::right).band>=0
       ||chain.link(2,Anchor::left).band>=0||!chain.valid())return 12;

    // A connected group retains its width when an unconnected band yields.
    chain.bands[3]={true,3000.0,4000.0,Domain::stereo,{}};
    const double beforeWidth=std::log2(chain.bands[1].right/chain.bands[1].left);
    if(chain.moveGroup(0,10.0)||chain.bands[2].right>chain.bands[3].left||!chain.valid()
       ||!close(std::log2(chain.bands[1].right/chain.bands[1].left),beforeWidth,1e-9))
        return 13;

    // Snapshot copy/restore is deterministic, providing a safe undo/state
    // primitive without mutable GUI ownership in the audio thread.
    const Model snapshot=chain;
    chain.remove(1);
    chain=snapshot;
    if(!chain.valid()||!chain.bands[1].present
       ||chain.link(0,Anchor::right).band!=1)return 14;

    // A sub-step overlap and a mismatched shared coordinate are invalid.
    auto tinyOverlap=movableFactory;
    tinyOverlap.bands[1].left=tinyOverlap.bands[0].right-0.001;
    if(tinyOverlap.valid())return 17;
    auto brokenLink=snapshot;
    brokenLink.bands[1].left+=0.001;
    if(brokenLink.valid())return 18;
    if(chain.connect(0,Anchor::right,2,Anchor::left)
       ||chain.link(0,Anchor::right).band!=1)return 19;
    // Large drags yield through multiple bands without gaps or inversions.
    auto sweep=movableFactory;
    sweep.moveGroup(2,8.0);
    if(!sweep.valid()||sweep.bands[2].right<=movableFactory.bands[3].right
       ||!close(sweep.bands[2].right,sweep.bands[3].left)
       ||!close(sweep.bands[2].right/sweep.bands[2].left,
                movableFactory.bands[2].right/movableFactory.bands[2].left,1e-9))return 20;

    for(int i=0;i<count-1;++i)
        if(sweep.bands[(size_t)i].right!=sweep.bands[(size_t)(i+1)].left)return 21;
    auto left=movableFactory;
    if(!left.moveGroup(4,-0.2)||!left.valid()||left.bands[4].left>=500.0
       ||left.bands[3].right!=left.bands[4].left
       ||left.bands[4].right!=left.bands[5].left)return 22;
    if(!left.moveSeam(0,Anchor::right,70.0)
       ||left.bands[0].right!=70.0||left.bands[1].left!=70.0)return 23;

    auto covered=movableFactory;
    covered.remove(2);
    covered.bands[1].right=250.0;
    if(!covered.valid()||!covered.restore(2)||!covered.valid()
       ||covered.bands[2].left<60.0||covered.bands[2].right>500.0)return 24;
    double totalOctaves=0.0;
    for(const auto& band:covered.bands)totalOctaves+=std::log2(band.right/band.left);
    if(!close(totalOctaves,std::log2(1000.0),1e-9))return 25;

    // The right-click command and its enablement use the same
    // transactional model edit. Exercise every factory band and route.
    for(int bandOrdinal=0;bandOrdinal<count;++bandOrdinal)for(auto target:{Domain::mid,Domain::side,Domain::stereo}){
        auto layout=movableFactory;
        if(!layout.setDomain(bandOrdinal,target)||!layout.valid())return 26;
        for(int i=0;i<count;++i){
            const auto& a=layout.bands[(size_t)i];const auto& b=movableFactory.bands[(size_t)i];
            if(a.left!=b.left||a.right!=b.right||a.present!=b.present||
                a.domain!=(i==bandOrdinal?target:Domain::stereo))return 27;
        }
        if(!layout.setDomain(bandOrdinal,Domain::stereo))return 28;
    }
    auto linked=movableFactory;
    if(!linked.connect(1,Anchor::right,2,Anchor::left)
        ||!linked.setDomain(2,Domain::mid)||!linked.valid()
        ||linked.bands[2].left!=movableFactory.bands[2].left
        ||linked.link(1,Anchor::right).band>=0)return 29;
    auto conflict=cross;
    const auto previous=conflict.bands[2];
    if(conflict.setDomain(2,Domain::side)||conflict.bands[2].domain!=previous.domain
       ||conflict.bands[2].left!=previous.left||conflict.bands[2].right!=previous.right)return 30;
    // Fast overshoot must latch at the nearest opposite same-domain anchor.
    Model magnets;
    for(int i=0;i<count;++i)magnets.remove(i);
    magnets.bands[0]={true,100,150,Domain::stereo,{}};
    magnets.bands[1]={true,200,400,Domain::stereo,{}};
    magnets.bands[2]={true,450,800,Domain::stereo,{}};
    if(!magnets.moveMagnet(0,Anchor::right,700)||!magnets.valid()
        ||magnets.bands[0].right!=200||magnets.link(0,Anchor::right).band!=1)return 31;
    if(!magnets.moveMagnet(0,Anchor::right,220)||magnets.bands[1].left!=220)return 32;
    if(!magnets.moveMagnet(2,Anchor::left,120)||!magnets.valid()
        ||magnets.bands[2].left!=400||magnets.link(2,Anchor::left).band!=1)return 33;
    // Every factory seam survives delete/recreate and domain round trips.
    const auto allSeams=[](const Model& m){
        if(!m.valid())return false;
        for(int i=0;i<count-1;++i)
            if(m.link(i,Anchor::right).band!=i+1||m.link(i+1,Anchor::left).band!=i
               ||m.bands[(size_t)i].right!=m.bands[(size_t)i+1].left)return false;
        return true;
    };
    for(int i=0;i<count;++i){
        auto recovered=Model::linkedFactory();
        recovered.remove(i);
        if(!recovered.restore(i)||!allSeams(recovered))return 38;
        if(!recovered.setDomain(i,Domain::mid)||!recovered.valid()
           ||recovered.link(i,Anchor::left).band>=0||recovered.link(i,Anchor::right).band>=0
           ||!recovered.setDomain(i,Domain::stereo)||!allSeams(recovered))return 39;
    }
    auto orphan=Model::linkedFactory();
    orphan.unlink(1,Anchor::right);
    if(!orphan.relinkTouching()||!allSeams(orphan)
       ||!orphan.moveMagnet(1,Anchor::right,132.)||orphan.bands[2].left!=132.
       ||!orphan.moveMagnet(2,Anchor::left,108.)||orphan.bands[1].right!=108.)return 40;
    auto separated=Model::linkedFactory();
    separated.unlink(1,Anchor::right);
    if(!separated.moveAnchor(1,Anchor::right,110.)||separated.relinkTouching()
       ||separated.bands[1].right!=110.||separated.bands[2].left!=120.)return 41;
    std::cout<<"Scalpel magnetic model: seven-band factory, delete/recreate, "
                "dual anchors, cross-domain overlap, shared resize, group move, "
                "explicit unlink and deterministic restore PASS\n";
    return 0;
}
