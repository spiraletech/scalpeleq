#pragma once
#include <algorithm>
#include <cmath>

// ET-MOTION-016: presentation only. No audio parameters or selection authority.
namespace scalpel::omnis {
inline constexpr double pi=3.14159265358979323846;
// ET-MOTION-017: the 105% material enlargement is applied only here/rotary().
struct RotaryGeometry {
    static constexpr float enlargement=1.05f;
    static constexpr float outer=59.f*enlargement,inner=49.f*enlargement;
    static constexpr float thickness=3.5f*enlargement,pointerInner=39.f*enlargement,
        pointerOuter=60.f*enlargement,pointerThickness=1.5f*enlargement;
    static constexpr int segments=33;
};

inline double unit(double x) noexcept {return std::isfinite(x)?std::clamp(x,0.0,1.0):0.0;}
inline double smooth(double x) noexcept {x=unit(x);return x*x*(3.-2.*x);}
inline double angle(double u) noexcept {return (135.+unit(u)*270.)*pi/180.;}
// Segment zero represents the minimum endpoint. Minimum is unlit; maximum
// includes the 33rd segment. Nearest endpoint rounding is deterministic.
inline int litSegments(double u) noexcept {u=unit(u);return u==0?0:std::clamp(1+(int)std::floor(u*32.+.5),1,33);}
struct Trajectory {
    double from=1,to=1,started=0,duration=260;
    double sample(double now) const noexcept {return from+(to-from)*smooth((now-started)/duration);}
    bool active(double now) const noexcept {return from!=to&&now<started+duration;}
    void target(double v,double now,bool reduced=false) noexcept {
        v=unit(v);if(reduced){from=to=v;started=now;return;}
        if(v==to)return;
        from=sample(now);to=v;started=now;
    }
    void settle() noexcept {from=to;}
};
// WP09D.65A: choose the new duration only after sampling the old trajectory.
struct BlackoutTrajectory : Trajectory {
    void target(double v,double now,bool reduced=false) noexcept {
        v=unit(v);
        if(reduced){from=to=v;started=now;return;}
        if(v==to)return;
        const bool rising=v>to;
        from=sample(now);to=v;started=now;duration=rising?220.:320.;
    }
};
// Message-thread visual motion. Exact critically damped integration of a
// held target, independent of callback rate; no parameter or audio writes.
struct SymbioteAxis {
    double position=0.,velocity=0.;
    void step(double target,double dt) noexcept {
        dt=std::clamp(dt,0.,.10);target=std::clamp(target,-18.,18.);
        constexpr double omega=15.;
        const double y=position-target,k=velocity+omega*y,d=std::exp(-omega*dt);
        position=target+(y+k*dt)*d;velocity=(velocity-omega*k*dt)*d;
    }
};
struct SymbioteMotion {
    SymbioteAxis x,y;
    double priorX=0.,priorY=0.,lastMs=-1.;
    void update(double screenX,double screenY,double now) noexcept {
        if(lastMs<0.||now-lastMs>250.||now<=lastMs){priorX=screenX;priorY=screenY;lastMs=now;x={};y={};return;}
        const double dt=(now-lastMs)*.001;
        x.step(-(screenX-priorX)*.018/dt,dt);
        y.step(-(screenY-priorY)*.018/dt,dt);
        priorX=screenX;priorY=screenY;lastMs=now;
    }
};
inline double juiceTarget(double db) noexcept {return unit((db+72.)/60.);}
struct LiquidEnvelope {
    double level=0.;
    void update(double target,double dt) noexcept {
        target=unit(target);
        const double tau=target>level?.045:.25;
        level=target+(level-target)*std::exp(-std::clamp(dt,0.,.1)/tau);
        if(level<.0001)level=0.;
    }
};
// Cosmetic dial refresh is independent of the 60 Hz analyzer clock.
// JUKE is a stepped ring indicator, not a continuously animated simulation.
inline constexpr int jukeSteps=24;
inline int jukeStep(double level) noexcept {return int(std::floor(unit(level)*jukeSteps+.5));}
inline int jukeTickCount(double level) noexcept {return (jukeStep(level)*61+jukeSteps/2)/jukeSteps;}
struct DialFrameBudget {
    double lastMs=-1.;
    int lastStep=-1;
    bool shouldPaint(double now,bool showing,double level,double,double) noexcept {
        if(!showing){lastMs=-1.;lastStep=-1;return false;}
        const bool first=lastMs<0.||now<lastMs;
        if(!first&&now-lastMs<50.-.25)return false;
        const int step=jukeStep(level);
        if(!first&&step==lastStep)return false;
        lastMs=now;lastStep=step;return true;
    }
};
struct PowerScreenFrame {
    bool brandVisible=false;
    double brandProgress=0.;
    double graphVisibility=1.;
};
// Dedicated, testable UI lifecycle. Intentionally independent of analyzer
// reduced-motion preferences: hardware power must visibly boot and shut down.
struct PowerScreenLifecycle {
    static constexpr double brandDurationMs=1800.,shutdownDurationMs=2600.;
    bool lastPowered=false;
    BlackoutTrajectory trajectory{};
    double bootStartedMs=-1.;
    void reset(bool powered,double now) noexcept {
        lastPowered=powered;
        bootStartedMs=-1.;
        trajectory.target(powered?1.:0.,now,true);
    }
    void beginBoot(double now) noexcept {
        lastPowered=true;
        bootStartedMs=now;
        trajectory.target(0.,now,true);
    }
    PowerScreenFrame update(double now,bool powered) noexcept {
        if(powered&&!lastPowered)beginBoot(now);
        lastPowered=powered;
        if(bootStartedMs>=0.){
            const double elapsed=std::max(0.,now-bootStartedMs);
            if(powered&&elapsed<brandDurationMs)
                return {true,unit(elapsed/brandDurationMs),0.};
            bootStartedMs=-1.;
        }
        const bool startingShutdown=!powered&&trajectory.to!=0.;
        trajectory.target(powered?1.:0.,now,false);
        if(startingShutdown)trajectory.duration=shutdownDurationMs;
        return {false,0.,unit(trajectory.sample(now))};
    }
};
// A short click completes its 45 ms engagement before the 100 ms release.
// No command, parameter, or selection state is owned by this model.
struct ClackMotion {
    static constexpr double engagement=45.,recovery=100.;
    static constexpr float depth=.83f,edge=.79f,finish=.65f;
    double from=0.,started=0.,released=-1000.;
    bool down=false;
    double sample(double now) const noexcept {
        if(!down&&now>=released)return 1.-smooth((now-released)/recovery);
        return from+(1.-from)*smooth((now-started)/engagement);
    }
    void reset(bool v,double now) noexcept {
        down=v;from=v?1.:0.;started=now;released=now-recovery;
    }
    void target(bool v,double now,bool reduced=false) noexcept {
        if(reduced){reset(v,now);return;}
        if(v==down)return;
        if(v){from=sample(now);started=now;down=true;}
        else{down=false;released=std::max(now,started+engagement);}
    }
};
// WP09D.66A: approved presentation profiles, independent of audio state.
struct CelestialMaterial {float finish,edge,illumination,inactiveRetention;};
inline constexpr CelestialMaterial vision{.69f,.54f,.15f,1.f},
    recall{.69f,.54f,.22f,1.f},ignition{.64f,.33f,.38f,1.f},
    trinity{.64f,.24f,.49f,.66f};
inline constexpr float haloDepth=.40f,haloIllumination=.36f,haloPointer=.28f;
struct RecallMotion {
    static constexpr double duration=160.;
    double started=-1000.;
    void trigger(double now,double engagementEnd,bool reduced) noexcept {
        started=reduced?now-duration:std::max(now,engagementEnd);
    }
    void clear(double now) noexcept {started=now-duration;}
    double sample(double now) const noexcept {
        if(now<started)return 0.;
        return 1.-smooth((now-started)/duration);
    }
};
struct CrtExtent {double width,height,phosphor;};
inline CrtExtent crt(double visible) noexcept {
    visible=unit(visible);
    // Reversed shutdown: at 65% elapsed, only the horizontal line remains.
    const double line=smooth(.35); // 65% of elapsed shutdown with smoothstep travel.
    return {visible<line?visible/line:1.,visible<line?.004:smooth((visible-line)/(1.-line)),
            visible>0&&visible<1?.60*(1.-visible):0.};
}
struct Shear {
    double started=-1000; int targetMode=0;
    bool running=false;
    static constexpr double collapse=260,exchange=105,expansion=260,total=625;
    double elapsed(double now) const noexcept {return std::max(0.,now-started);}
    double extent(double now) const noexcept {
        if(!running)return 1.;const auto t=elapsed(now);
        if(t<collapse)return 1.-smooth(t/collapse);
        if(t<collapse+exchange)return 0.;
        return smooth((t-collapse-exchange)/expansion);
    }
    bool incoming(double now) const noexcept {return elapsed(now)>=collapse+exchange;}
    // During interruption the caller freezes the currently presented content;
    // a single trajectory restarts from that image, never a queued callback.
    void request(int mode,double now,bool reduced) noexcept {targetMode=mode;started=now;running=!reduced;}
    void tick(double now,bool reduced) noexcept {if(reduced||elapsed(now)>=total)running=false;}
};
}

