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
    for(const auto& band:factory.bands)if(!band.present){ std::cerr<<"magnetic model assertion 1 failed\n"; return 1; }
    if(!factory.valid()){ std::cerr<<"magnetic model assertion 2 failed\n"; return 2; }
    for(int i=0;i<count-1;++i)
        if(factory.bands[(size_t)i].right!=factory.bands[(size_t)(i+1)].left){ std::cerr<<"magnetic model assertion 15 failed\n"; return 15; }
    auto linkedFactory=Model::linkedFactory();
    if(!linkedFactory.valid()){ std::cerr<<"magnetic model assertion 34 failed\n"; return 34; }
    for(int i=0;i<count-1;++i){
        if(linkedFactory.link(i,Anchor::right).band!=i+1
           ||linkedFactory.link(i+1,Anchor::left).band!=i){ std::cerr<<"magnetic model assertion 35 failed\n"; return 35; }
    }
    if(!linkedFactory.moveAnchor(1,Anchor::right,130.0)
       ||linkedFactory.bands[2].left!=130.0){ std::cerr<<"magnetic model assertion 36 failed\n"; return 36; }
    linkedFactory=Model::linkedFactory();
    if(!linkedFactory.moveGroup(2,.05)||!linkedFactory.valid()
       ||linkedFactory.bands[2].left<=120.0||linkedFactory.bands[2].right<=250.0
       ||linkedFactory.bands[2].left!=linkedFactory.bands[1].right
       ||linkedFactory.link(1,Anchor::right).band!=2){ std::cerr<<"magnetic model assertion 37 failed\n"; return 37; }
    const auto movableFactory=factory;
    if(!factory.moveGroup(2,0.05)||!factory.valid()
       ||factory.bands[2].left<=movableFactory.bands[2].left
       ||factory.bands[1].right!=factory.bands[2].left
       ||factory.bands[2].right!=factory.bands[3].left
       ||factory.bands[1].left!=movableFactory.bands[1].left
       ||factory.bands[3].right!=movableFactory.bands[3].right){ std::cerr<<"magnetic model assertion 16 failed\n"; return 16; }
    factory=movableFactory;

    // Delete is lifecycle-only; the slot can be recreated in the vacated gap.
    factory.remove(2);
    if(factory.bands[2].present||!factory.valid()){ std::cerr<<"magnetic model assertion 3 failed\n"; return 3; }
    if(!factory.restore(2)||!factory.valid()
       ||factory.bands[2].left!=120.0||factory.bands[2].right!=250.0){ std::cerr<<"magnetic model assertion 4 failed\n"; return 4; }

    // Independent boundaries cannot invert or overlap a same-domain neighbor.
    if(factory.moveAnchor(2,Anchor::left,factory.bands[2].right)){ std::cerr<<"magnetic model assertion 5 failed\n"; return 5; }
    if(factory.moveAnchor(2,Anchor::right,600.0)){ std::cerr<<"magnetic model assertion 6 failed\n"; return 6; }

    // Routing never permits intersecting territories, including MID versus SIDE.
    auto cross=factory;
    // This fixture deliberately constructs independent cross-domain bands.
    // restore() now reconnects adjacent anchors; release those identities
    // before directly assigning independent test coordinates/domains.
    cross.unlink(2,Anchor::left);
    cross.unlink(2,Anchor::right);
    cross.bands[2].domain=Domain::mid;
    cross.bands[3].domain=Domain::side;
    cross.bands[2].left=260.0;cross.bands[2].right=480.0;
    cross.bands[3].left=300.0;cross.bands[3].right=450.0;
    if(cross.valid()){ std::cerr<<"magnetic model assertion 7 failed\n"; return 7; }

    // Build an isolated three-band chain with two exact shared anchors.
    Model chain;
    for(int i=0;i<count;++i)chain.remove(i);
    chain.bands[0]={true,100.0,200.0,Domain::stereo,{}};
    chain.bands[1]={true,200.0,400.0,Domain::stereo,{}};
    chain.bands[2]={true,400.0,800.0,Domain::stereo,{}};
    if(!chain.connect(0,Anchor::right,1,Anchor::left)
       ||!chain.connect(1,Anchor::right,2,Anchor::left)
       ||!chain.valid()){ std::cerr<<"magnetic model assertion 8 failed\n"; return 8; }
    const double widths[]{
        std::log2(chain.bands[0].right/chain.bands[0].left),
        std::log2(chain.bands[1].right/chain.bands[1].left),
        std::log2(chain.bands[2].right/chain.bands[2].left)};
    if(!chain.moveGroup(1,1.0)||!close(chain.bands[0].left,200.0)
       ||!close(chain.bands[0].right,chain.bands[1].left)
       ||!close(chain.bands[1].right,chain.bands[2].left)){ std::cerr<<"magnetic model assertion 9 failed\n"; return 9; }
    for(int i=0;i<3;++i)
        if(!close(std::log2(chain.bands[i].right/chain.bands[i].left),widths[i],1e-9))
            { std::cerr<<"magnetic model assertion 10 failed\n"; return 10; }

    // A shared boundary resizes both adjacent regions, then explicit unlink
    // releases both ends without changing either independently assigned band.
    if(!chain.moveAnchor(1,Anchor::right,900.0)
       ||!close(chain.bands[2].left,900.0)){ std::cerr<<"magnetic model assertion 11 failed\n"; return 11; }
    chain.unlink(1,Anchor::right);
    if(chain.link(1,Anchor::right).band>=0
       ||chain.link(2,Anchor::left).band>=0||!chain.valid()){ std::cerr<<"magnetic model assertion 12 failed\n"; return 12; }

    // A connected group retains its width when an unconnected band yields.
    chain.bands[3]={true,3000.0,4000.0,Domain::stereo,{}};
    const double beforeWidth=std::log2(chain.bands[1].right/chain.bands[1].left);
    if(chain.moveGroup(0,10.0)||chain.bands[2].right>chain.bands[3].left||!chain.valid()
       ||!close(std::log2(chain.bands[1].right/chain.bands[1].left),beforeWidth,1e-9))
        { std::cerr<<"magnetic model assertion 13 failed\n"; return 13; }

    // Snapshot copy/restore is deterministic, providing a safe undo/state
    // primitive without mutable GUI ownership in the audio thread.
    const Model snapshot=chain;
    chain.remove(1);
    chain=snapshot;
    if(!chain.valid()||!chain.bands[1].present
       ||chain.link(0,Anchor::right).band!=1){ std::cerr<<"magnetic model assertion 14 failed\n"; return 14; }

    // A sub-step overlap and a mismatched shared coordinate are invalid.
    auto tinyOverlap=movableFactory;
    tinyOverlap.bands[1].left=tinyOverlap.bands[0].right-0.001;
    if(tinyOverlap.valid()){ std::cerr<<"magnetic model assertion 17 failed\n"; return 17; }
    auto brokenLink=snapshot;
    brokenLink.bands[1].left+=0.001;
    if(brokenLink.valid()){ std::cerr<<"magnetic model assertion 18 failed\n"; return 18; }
    if(chain.connect(0,Anchor::right,2,Anchor::left)
       ||chain.link(0,Anchor::right).band!=1){ std::cerr<<"magnetic model assertion 19 failed\n"; return 19; }
    // Large drags yield through multiple bands without gaps or inversions.
    auto sweep=movableFactory;
    sweep.moveGroup(2,8.0);
    if(!sweep.valid()||sweep.bands[2].right<=movableFactory.bands[3].right
       ||!close(sweep.bands[2].right,sweep.bands[3].left)
       ||!close(sweep.bands[2].right/sweep.bands[2].left,
                movableFactory.bands[2].right/movableFactory.bands[2].left,1e-9)){ std::cerr<<"magnetic model assertion 20 failed\n"; return 20; }

    for(int i=0;i<count-1;++i)
        if(sweep.bands[(size_t)i].right!=sweep.bands[(size_t)(i+1)].left){ std::cerr<<"magnetic model assertion 21 failed\n"; return 21; }
    auto left=movableFactory;
    if(!left.moveGroup(4,-0.2)||!left.valid()||left.bands[4].left>=500.0
       ||left.bands[3].right!=left.bands[4].left
       ||left.bands[4].right!=left.bands[5].left){ std::cerr<<"magnetic model assertion 22 failed\n"; return 22; }
    if(!left.moveSeam(0,Anchor::right,70.0)
       ||left.bands[0].right!=70.0||left.bands[1].left!=70.0){ std::cerr<<"magnetic model assertion 23 failed\n"; return 23; }

    auto covered=movableFactory;
    covered.remove(2);
    covered.bands[1].right=250.0;
    if(!covered.valid()||!covered.restore(2)||!covered.valid()
       ||covered.bands[2].left<60.0||covered.bands[2].right>500.0){ std::cerr<<"magnetic model assertion 24 failed\n"; return 24; }
    double totalOctaves=0.0;
    for(const auto& band:covered.bands)totalOctaves+=std::log2(band.right/band.left);
    if(!close(totalOctaves,std::log2(1000.0),1e-9)){ std::cerr<<"magnetic model assertion 25 failed\n"; return 25; }

    // The right-click command and its enablement use the same
    // transactional model edit. Exercise every factory band and route.
    for(int bandOrdinal=0;bandOrdinal<count;++bandOrdinal)for(auto target:{Domain::mid,Domain::side,Domain::stereo}){
        auto layout=movableFactory;
        if(!layout.setDomain(bandOrdinal,target)||!layout.valid()){ std::cerr<<"magnetic model assertion 26 failed\n"; return 26; }
        for(int i=0;i<count;++i){
            const auto& a=layout.bands[(size_t)i];const auto& b=movableFactory.bands[(size_t)i];
            if(a.left!=b.left||a.right!=b.right||a.present!=b.present||
                a.domain!=(i==bandOrdinal?target:Domain::stereo)){ std::cerr<<"magnetic model assertion 27 failed\n"; return 27; }
        }
        if(!layout.setDomain(bandOrdinal,Domain::stereo)){ std::cerr<<"magnetic model assertion 28 failed\n"; return 28; }
    }
    auto linked=movableFactory;
    if(!linked.connect(1,Anchor::right,2,Anchor::left)
        ||!linked.setDomain(2,Domain::mid)||!linked.valid()
        ||linked.bands[2].left!=movableFactory.bands[2].left
        ||linked.link(1,Anchor::right).band!=2||linked.link(2,Anchor::left).band!=1){ std::cerr<<"magnetic model assertion 29 failed\n"; return 29; }
    // An invalid overlapping layout cannot be legitimized by a route edit.
    auto conflict=cross;
    const auto previous=conflict.bands[2];
    if(conflict.setDomain(2,Domain::side)||conflict.bands[2].domain!=previous.domain
       ||conflict.bands[2].left!=previous.left||conflict.bands[2].right!=previous.right){ std::cerr<<"magnetic model assertion 30 failed\n"; return 30; }
    // Fast overshoot must latch at the nearest opposite physical anchor.
    Model magnets;
    for(int i=0;i<count;++i)magnets.remove(i);
    magnets.bands[0]={true,100,150,Domain::stereo,{}};
    magnets.bands[1]={true,200,400,Domain::stereo,{}};
    magnets.bands[2]={true,450,800,Domain::stereo,{}};
    if(!magnets.moveMagnet(0,Anchor::right,700)||!magnets.valid()
        ||magnets.bands[0].right!=200||magnets.link(0,Anchor::right).band!=1){ std::cerr<<"magnetic model assertion 31 failed\n"; return 31; }
    if(!magnets.moveMagnet(0,Anchor::right,220)||magnets.bands[1].left!=220){ std::cerr<<"magnetic model assertion 32 failed\n"; return 32; }
    if(!magnets.moveMagnet(2,Anchor::left,120)||!magnets.valid()
        ||magnets.bands[2].left!=400||magnets.link(2,Anchor::left).band!=1){ std::cerr<<"magnetic model assertion 33 failed\n"; return 33; }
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
        if(!recovered.restore(i)||!allSeams(recovered)){ std::cerr<<"magnetic model assertion 38 failed\n"; return 38; }
        for(auto route:{Domain::mid,Domain::side,Domain::stereo}){
            const auto before=recovered;
            if(!recovered.setDomain(i,route)||!allSeams(recovered))return 39;
            for(int j=0;j<count;++j){
                const auto& a=recovered.bands[(size_t)j];const auto& b=before.bands[(size_t)j];
                if(a.left!=b.left||a.right!=b.right||a.present!=b.present||a.domain!=(j==i?route:b.domain))return 39;
            }
        }
    }
    auto orphan=Model::linkedFactory();
    orphan.unlink(1,Anchor::right);
    if(!orphan.relinkTouching()||!allSeams(orphan)
       ||!orphan.moveMagnet(1,Anchor::right,132.)||orphan.bands[2].left!=132.
       ||!orphan.moveMagnet(2,Anchor::left,108.)||orphan.bands[1].right!=108.){ std::cerr<<"magnetic model assertion 40 failed\n"; return 40; }
    auto separated=Model::linkedFactory();
    separated.unlink(1,Anchor::right);
    if(!separated.moveAnchor(1,Anchor::right,110.)||separated.relinkTouching()
       ||separated.bands[1].right!=110.||separated.bands[2].left!=120.){ std::cerr<<"magnetic model assertion 41 failed\n"; return 41; }
    // Ether: changing route cannot make space for another physical band.
    for(auto domain:{Domain::stereo,Domain::mid,Domain::side}){
        auto occupied=Model::linkedFactory();
        occupied.remove(5);
        if(occupied.addAt(5,100.,domain)>=0||!occupied.valid())return 42;
    }
    // Remove 1-5, move 6/7 into the vacant lower rail, then add into free space.
    auto toy=Model::linkedFactory();
    for(int i=0;i<5;++i)toy.remove(i);
    if(!toy.moveGroup(5,-4.)||!toy.valid()
       ||toy.bands[5].left!=125.||toy.link(5,Anchor::right).band!=6
       ||toy.link(6,Anchor::left).band!=5)return 43;
    if(toy.addAt(0,40.)!=0||!toy.valid()||toy.addAt(1,200.)>=0)return 44;
    // Dragging a free group into a neighbor must latch the new shared seam.
    Model contact;
    for(int i=0;i<count;++i)contact.remove(i);
    contact.bands[0]={true,100.,200.,Domain::stereo,{}};
    contact.bands[5]={true,400.,800.,Domain::stereo,{}};
    if(!contact.moveGroup(0,2.)||!contact.valid()
       ||contact.bands[0].right!=contact.bands[5].left
       ||contact.link(0,Anchor::right).band!=5
       ||contact.link(5,Anchor::left).band!=0)return 45;
    // Repeated aggressive drags retain every persistent reciprocal link.
    auto abuse=Model::linkedFactory();
    for(int step=0;step<1400;++step){
        const auto before=abuse;
        abuse.moveGroup(step%count,(step%2?1.:-1.)*(1.+step%11));
        if(!abuse.valid())return 46;
        for(int band=0;band<count;++band)for(auto anchor:{Anchor::left,Anchor::right}){
            const auto old=before.link(band,anchor),now=abuse.link(band,anchor);
            if(old.band>=0&&(old.band!=now.band||old.anchor!=now.anchor))return 47;
        }
    }
    // Pointer overshoot stops at the nearest legal seam and reverses at once.
    for(int band=0;band<count;++band)for(auto anchor:{Anchor::left,Anchor::right}){
        auto stopped=Model::linkedFactory();
        const double old=stopped.frequency(band,anchor);
        stopped.moveAnchorClamped(band,anchor,anchor==Anchor::left?20000.:20.,true);
        if(!stopped.valid())return 48;
        const double atStop=stopped.frequency(band,anchor);
        const double reverse=atStop+(old-atStop)*.01;
        stopped.moveAnchorClamped(band,anchor,reverse,true);
        if(!stopped.valid()||!close(stopped.frequency(band,anchor),reverse,1.e-9))return 49;
        for(int i=0;i<count-1;++i)
            if(stopped.link(i,Anchor::right).band!=i+1)return 50;
    }
    // Mixed-route seams resize from either side without rerouting neighbors.
    auto mixed=Model::linkedFactory();
    if(!mixed.setDomain(2,Domain::mid)||!mixed.setDomain(3,Domain::side)||!allSeams(mixed)
       ||!mixed.moveMagnet(2,Anchor::right,270.)||!allSeams(mixed)
       ||mixed.bands[3].left!=270.||!mixed.moveMagnet(3,Anchor::left,240.)
       ||mixed.bands[2].right!=240.||mixed.bands[2].domain!=Domain::mid||mixed.bands[3].domain!=Domain::side)return 51;
    // Route-independent new contact, including pointer overshoot.
    Model mixedContact;for(int i=0;i<count;++i)mixedContact.remove(i);
    mixedContact.bands[0]={true,100.,150.,Domain::mid,{}};
    mixedContact.bands[1]={true,200.,400.,Domain::side,{}};
    if(!mixedContact.moveMagnet(0,Anchor::right,350.)||!mixedContact.valid()
       ||mixedContact.link(0,Anchor::right).band!=1||mixedContact.bands[0].right!=200.)return 52;
    // User's exact 5/6/7 reproduction, including a relocated former seam.
    auto reinsertion=Model::linkedFactory();
    reinsertion.remove(5);
    if(!reinsertion.moveMagnet(4,Anchor::right,6000.)||reinsertion.link(4,Anchor::right).band!=6)return 53;
    if(!reinsertion.moveMagnet(4,Anchor::right,8000.))return 54;
    const auto beforeInsert=reinsertion;
    auto menuInsert=reinsertion;
    if(!menuInsert.insertAtSeam(5,4,Anchor::right)||!reinsertion.restore(5)||!allSeams(reinsertion)||!allSeams(menuInsert))return 55;
    if(reinsertion.bands[4].left!=beforeInsert.bands[4].left||reinsertion.bands[6].right!=beforeInsert.bands[6].right
       ||reinsertion.bands[5].left!=menuInsert.bands[5].left||reinsertion.bands[5].right!=menuInsert.bands[5].right)return 56;
    // Explicitly detached magnets remain independent on domain changes,
    // group updates and ordinary drags, then latch on genuine recontact.
    auto release=Model::linkedFactory();
    if(!release.releaseMagnet(4,Anchor::right)||!release.isReleased(4,Anchor::right)
       ||release.touchingNeighbor(4,Anchor::right).band>=0||release.relinkTouching()
       ||!release.setDomain(4,Domain::mid)||release.link(4,Anchor::right).band>=0)return 57;
    auto blocked=release;
    if(blocked.moveMagnet(4,Anchor::right,2100.)||!blocked.isReleased(4,Anchor::right))return 58;
    if(!release.moveMagnet(4,Anchor::right,1800.)||release.isReleased(4,Anchor::right)
       ||release.bands[5].left!=2000.||release.link(4,Anchor::right).band>=0)return 59;
    if(!release.moveMagnet(4,Anchor::right,2100.)||!allSeams(release)
       ||release.bands[4].right!=2000.||release.bands[4].domain!=Domain::mid)return 60;
    // A removed slot with non-factory geometry retains its own ratio/domain.
    auto custom=Model::linkedFactory();
    if(!custom.moveMagnet(4,Anchor::right,2300.)||!custom.moveMagnet(5,Anchor::right,7100.)
       ||!custom.setDomain(5,Domain::side))return 62;
    custom.remove(5);
    if(!custom.moveMagnet(4,Anchor::right,7100.)||!custom.restore(5)||!allSeams(custom)
       ||custom.bands[5].domain!=Domain::side||custom.bands[5].left!=2300.||custom.bands[5].right!=7100.)return 63;
    // Identity order follows former physical neighbors, not slot numbers.
    Model reordered;for(int i=0;i<count;++i)reordered.remove(i);
    reordered.bands[5]={true,100.,200.,Domain::side,{}};
    reordered.bands[1]={true,200.,400.,Domain::mid,{}};
    reordered.bands[3]={true,400.,800.,Domain::stereo,{}};
    reordered.relinkTouching();reordered.remove(1);
    if(!reordered.moveMagnet(5,Anchor::right,400.)||!reordered.restore(1)||!reordered.valid()
       ||reordered.link(5,Anchor::right).band!=1||reordered.link(1,Anchor::right).band!=3
       ||reordered.bands[1].domain!=Domain::mid)return 61;
    // Host recall can represent the same declared 0.01 Hz boundary with
    // adjacent IEEE floats. Canonicalize only at ingress, never relax valid().
    auto hostRecall=Model::linkedFactory();
    hostRecall.remove(5);
    if(!hostRecall.moveMagnet(4,Anchor::right,6000.))return 64;
    const auto upper=std::nextafter(6000.f,20000.f);
    const auto lower=std::nextafter(6000.f,20.f);
    hostRecall.bands[4].right=upper;hostRecall.bands[6].left=lower;
    if(hostRecall.valid())return 65;
    hostRecall.bands[4].right=hostBoundaryHz(upper);
    hostRecall.bands[6].left=hostBoundaryHz(lower);
    if(!hostRecall.valid()||!hostRecall.restore(5)||!allSeams(hostRecall))return 66;
    // A real one-tick overlap is still rejected by strict geometry.
    auto actualOverlap=Model::linkedFactory();
    actualOverlap.bands[4].right=hostBoundaryHz(2000.01f);
    if(actualOverlap.valid())return 67;
    for(float boundary:{20.f,60.f,120.f,250.f,500.f,2000.f,6000.f,20000.f}){
        if(hostBoundaryHz(std::nextafter(boundary,0.f))!=boundary
           ||hostBoundaryHz(std::nextafter(boundary,30000.f))!=boundary)return 68;
    }
    std::cout<<"Scalpel magnetic model: seven-band factory, delete/recreate, "
                "dual anchors, non-intersecting domains, shared resize, group move, "
                "explicit unlink and deterministic restore PASS\n";
    return 0;
}
