#include "../Source/ScalpelOmnisModel.h"
#include <cstdlib>
#include <iostream>

int main(){
    using namespace scalpel::omnis;
    const auto check=[](bool b){if(!b){std::cerr<<"OMNIS model regression\n";std::exit(1);}};
    check(std::abs(RotaryGeometry::outer-61.95f)<.0001f&&std::abs(RotaryGeometry::inner-51.45f)<.0001f);
    check(std::abs(RotaryGeometry::pointerOuter-63.f)<.0001f&&RotaryGeometry::segments==33);
    check(litSegments(0)==0&&litSegments(.5)==17&&litSegments(1)==33);
    check(std::abs(std::cos(angle(0))+std::sqrt(.5))<1e-12);
    check(std::abs(std::sin(angle(.5))+1)<1e-12);
    check(std::abs(std::sin(angle(1))-std::sqrt(.5))<1e-12);
    for(int i=1;i<=32;++i)check(litSegments(i/32.)==i+1);
    Trajectory power;power.target(0,100);
    check(power.sample(100)==1&&power.sample(360)==0);
    for(int i=0;i<5000;++i){const double now=100+i*3.1;const double before=power.sample(now);
        power.target(i%2,now);check(std::abs(power.sample(now)-before)<1e-12);check(power.sample(now)>=0&&power.sample(now)<=1);}
    power.target(1,20000,true);check(!power.active(20000)&&power.sample(20000)==1);
    check(crt(0).width==0&&crt(1).width==1&&crt(1).height==1);
    check(crt(smooth(.35)).width==1&&crt(smooth(.35)).height==0);
    BlackoutTrajectory blackout;
    blackout.target(0,100);check(blackout.duration==320&&blackout.sample(100)==1&&blackout.sample(420)==0);
    blackout.target(1,420);check(blackout.duration==220&&blackout.sample(640)==1);
    blackout.target(0,640);const double mid=blackout.sample(720);
    blackout.target(1,720);check(blackout.sample(720)==mid&&blackout.duration==220);
    blackout.target(1,750);check(blackout.started==720&&blackout.sample(940)==1);
    blackout.target(0,950,true);check(blackout.sample(950)==0&&!blackout.active(950));
    BlackoutTrajectory immediate;immediate.target(0,0);immediate.target(1,0);
    check(immediate.duration==220&&immediate.sample(0)==1&&!immediate.active(0));
    // GENESIS: startup and both power directions are mandatory, regardless of
    // the analyzer's separate reduced-motion preference (not an input here).
    PowerScreenLifecycle screen;screen.reset(true,0);screen.beginBoot(100);
    auto frame=screen.update(100,true);
    check(frame.brandVisible&&frame.brandProgress==0.&&frame.graphVisibility==0.);
    constexpr double duration=PowerScreenLifecycle::brandDurationMs;
    static_assert(duration>=1500.&&duration<=2200.);
    const double end=100.+duration;
    frame=screen.update(100.+duration*.5,true);
    check(frame.brandVisible&&std::abs(frame.brandProgress-.5)<1e-12&&frame.graphVisibility==0.);
    frame=screen.update(end,true);
    check(!frame.brandVisible&&frame.graphVisibility==0.&&screen.trajectory.duration==220.);
    frame=screen.update(end+110,true);
    check(frame.graphVisibility>0.&&frame.graphVisibility<1.);
    frame=screen.update(end+220,true);
    check(!frame.brandVisible&&frame.graphVisibility==1.);
    frame=screen.update(end+240,false);
    check(frame.graphVisibility==1.&&screen.trajectory.duration==PowerScreenLifecycle::shutdownDurationMs);
    frame=screen.update(end+240+PowerScreenLifecycle::shutdownDurationMs*.5,false);
    check(frame.graphVisibility>0.&&frame.graphVisibility<1.);
    check(screen.update(end+240+PowerScreenLifecycle::shutdownDurationMs,false).graphVisibility==0.);
    for(double start:{end+2910,end+2950,end+3000}){
        frame=screen.update(start,true);
        check(frame.brandVisible&&frame.brandProgress==0.&&frame.graphVisibility==0.);
        check(screen.update(start+10,true).brandProgress>0.);
        check(!screen.update(start+20,false).brandVisible);
    }
    screen.reset(false,5000);
    check(!screen.update(5100,false).brandVisible);
    check(screen.update(5200,true).brandVisible);
    check(!screen.update(5200+duration,true).brandVisible);
    check(screen.update(5420+duration,true).graphVisibility==1.);
    check(!screen.update(6000+duration,true).brandVisible);
    SymbioteMotion motion;
    motion.update(100,100,0);
    motion.update(120,80,16);
    check(motion.x.position<0&&motion.y.position>0);
    for(int i=2;i<100;++i)motion.update(120,80,i*16.);
    check(std::abs(motion.x.position)<.001&&std::abs(motion.y.position)<.001);
    motion.update(100,100,1600.);
    check(motion.x.position>0&&motion.y.position<0);
    motion.update(100,100,2000.);
    check(motion.x.position==0&&motion.y.position==0);
    LiquidEnvelope liquid;
    for(int i=0;i<30;++i)liquid.update(juiceTarget(-12),1./60.);
    check(liquid.level>.99&&liquid.level<=1.);
    for(int i=0;i<180;++i)liquid.update(juiceTarget(-144),1./60.);
    check(liquid.level<.001&&liquid.level>=0.);
    check(jukeTickCount(0)==0&&jukeTickCount(1)==61&&jukeTickCount(.5)==31);
    DialFrameBudget dialFrames;
    check(dialFrames.shouldPaint(0,true,0,0,0));
    for(int i=1;i<=60;++i)check(!dialFrames.shouldPaint(i*1000./60.,true,0,0,0));
    int painted=0;
    for(int i=61;i<=120;++i)painted+=dialFrames.shouldPaint(i*1000./60.,true,.7,0,0);
    check(painted==1); // held audio energy has no animation/repaint cost
    check(!dialFrames.shouldPaint(2050,false,.7,9,-9));
    check(dialFrames.shouldPaint(2060,true,0,0,0));
    check(!dialFrames.shouldPaint(2100,true,0,.02,-.02));
    check(!dialFrames.shouldPaint(2150,true,0,1,-1)); // motion never animates a dial
    check(dialFrames.shouldPaint(2185,true,1,0,0));
    check(!dialFrames.shouldPaint(2200,true,0,0,0)); // rate cap
    check(dialFrames.shouldPaint(2240,true,0,0,0));
    check(!dialFrames.shouldPaint(2300,true,0,0,0));
    ClackMotion clack;
    check(clack.sample(0)==0);clack.target(true,100);
    check(clack.sample(100)==0&&clack.sample(145)==1);
    clack.target(false,110);check(clack.sample(145)==1&&clack.sample(195)==.5&&clack.sample(245)==0);
    clack.target(true,195);check(clack.sample(195)==.5&&clack.sample(240)==1);
    clack.target(false,250);check(clack.sample(250)==1&&clack.sample(350)==0);
    clack.target(true,360,true);check(clack.sample(360)==1);
    clack.target(false,361,true);check(clack.sample(361)==0);
    static_assert(haloDepth==.40f&&haloIllumination==.36f&&haloPointer==.28f);
    static_assert(vision.finish==.69f&&vision.edge==.54f&&vision.illumination==.15f);
    static_assert(recall.finish==.69f&&recall.edge==.54f&&recall.illumination==.22f);
    static_assert(ignition.finish==.64f&&ignition.edge==.33f&&ignition.illumination==.38f);
    static_assert(trinity.finish==.64f&&trinity.edge==.24f&&trinity.illumination==.49f&&trinity.inactiveRetention==.66f);
    RecallMotion confirmation;
    check(confirmation.sample(0)==0);
    confirmation.trigger(110,145,false);
    check(confirmation.sample(144)==0&&confirmation.sample(145)==1&&confirmation.sample(225)==.5&&confirmation.sample(305)==0);
    confirmation.trigger(250,245,false);check(confirmation.sample(250)==1&&confirmation.sample(410)==0);
    confirmation.trigger(420,465,true);check(confirmation.sample(420)==0);
    confirmation.trigger(500,545,false);confirmation.clear(510);check(confirmation.sample(545)==0);
    Shear s;s.request(1,0,false);
    check(s.extent(0)==1&&s.extent(260)==0&&s.extent(365)==0&&s.extent(625)==1);
    for(int i=0;i<5000;++i){s.request(i%3,i*2.,false);s.tick(i*2.+1,false);check(s.targetMode==i%3);}
    s.tick(11000,false);check(!s.running&&s.extent(11000)==1);
    s.request(3,12000,true);check(!s.running&&s.targetMode==3);
    std::cout<<"PASS 33 segment endpoints, clockwise geometry, 5000 CRT reversals, GENESIS boot/wake/shutdown, 5000 latest-mode requests, reduced motion\n";
}

