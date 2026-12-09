#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace scalpel::bands {

constexpr int count = 7;
// JUCE boundary parameters have a declared 0.01 Hz interval. Decode their
// float representation back onto that exact decimal grid before validation.
// The model itself remains strict: no tolerance for intersecting territories.
inline double hostBoundaryHz(float value) noexcept {
    return std::round(static_cast<double>(value)*100.0)/100.0;
}
enum class Domain : int { stereo = 0, mid = 1, side = 2 };
enum class Anchor : int { left = 0, right = 1 };

struct Link {
    int band = -1;
    Anchor anchor = Anchor::left;
};

struct Band {
    bool present = true;
    double left = 20.0;
    double right = 60.0;
    Domain domain = Domain::stereo;
    std::array<Link, 2> links {};
    // UI-only metadata; never part of DSP routing.
    std::array<int,2> released{-1,-1};
    std::array<int,2> former{-1,-1};
};

// Fixed-size band layout shared by the editor and the audio processor.
struct Model {
    static constexpr double minimumRatio = 1.001;
    static constexpr std::array<double, 14> factoryBoundaries {
        20.0, 60.0, 60.0, 120.0, 120.0, 250.0, 250.0,
        500.0, 500.0, 2000.0, 2000.0, 6000.0, 6000.0, 20000.0
    };

    std::array<Band, count> bands {};

    Model() noexcept {
        for (int i = 0; i < count; ++i) {
            bands[(size_t)i].left = factoryBoundaries[(size_t)(i * 2)];
            bands[(size_t)i].right = factoryBoundaries[(size_t)(i * 2 + 1)];
        }
    }

    // Model() is also the unlinked scratch layout used by DSP snapshots.
    // The native factory preset explicitly uses reciprocal seam identities.
    static constexpr int factoryLinkCode(int band,Anchor anchor) noexcept {
        return anchor==Anchor::left?(band==0?-1:2*band-1):
                                    (band==count-1?-1:2*(band+1));
    }
    static Model linkedFactory() noexcept {
        Model result;
        for(int band=0;band<count-1;++band){
            result.link(band,Anchor::right)={band+1,Anchor::left};
            result.link(band+1,Anchor::left)={band,Anchor::right};
        }
        return result;
    }

    static double clampHz(double value) noexcept {
        return std::clamp(value, 20.0, 20000.0);
    }

    double& frequency(int band, Anchor anchor) noexcept {
        return anchor == Anchor::left ? bands[(size_t)band].left
                                      : bands[(size_t)band].right;
    }
    double frequency(int band, Anchor anchor) const noexcept {
        return anchor == Anchor::left ? bands[(size_t)band].left
                                      : bands[(size_t)band].right;
    }
    Link& link(int band, Anchor anchor) noexcept {
        return bands[(size_t)band].links[(size_t)anchor];
    }
    Link link(int band, Anchor anchor) const noexcept {
        return bands[(size_t)band].links[(size_t)anchor];
    }

    bool validLink(int band, Anchor anchor) const noexcept {
        const auto connection = link(band, anchor);
        if (connection.band < 0) return true;
        if (connection.band >= count || connection.band == band
            || !bands[(size_t)connection.band].present
            || connection.anchor == anchor)
            return false;
        const auto reverse = link(connection.band, connection.anchor);
        return reverse.band == band && reverse.anchor == anchor
            && frequency(band, anchor)
                == frequency(connection.band, connection.anchor);
    }

    bool valid() const noexcept {
        for (int i = 0; i < count; ++i) {
            const auto& band = bands[(size_t)i];
            if (!band.present) {
                if (band.links[0].band >= 0 || band.links[1].band >= 0) return false;
                continue;
            }
            if (!std::isfinite(band.left) || !std::isfinite(band.right)
                || band.left < 20.0 || band.right > 20000.0
                || band.right < band.left * minimumRatio
                || !validLink(i, Anchor::left) || !validLink(i, Anchor::right))
                return false;
            for (int j = i + 1; j < count; ++j) {
                const auto& other = bands[(size_t)j];
                if (!other.present) continue;
                if (std::max(band.left, other.left)
                    < std::min(band.right, other.right))
                    return false;
            }
        }
        return true;
    }

    void unlink(int band, Anchor anchor) noexcept {
        if (band < 0 || band >= count) return;
        const auto old = link(band, anchor);
        link(band, anchor) = {};
        if (old.band >= 0 && old.band < count) {
            const auto reverse = link(old.band, old.anchor);
            if (reverse.band == band && reverse.anchor == anchor)
                link(old.band, old.anchor) = {};
        }
    }

    // Explicit release is different from internal unlink/repair. Keep the
    // endpoints detached while coincident, until they physically separate.
    bool releaseMagnet(int band,Anchor anchor) noexcept {
        if(band<0||band>=count||!bands[(size_t)band].present)return false;
        const auto peer=touchingNeighbor(band,anchor);
        if(peer.band<0)return false;
        unlink(band,anchor);
        bands[(size_t)band].released[(size_t)anchor]=peer.band;
        bands[(size_t)peer.band].released[(size_t)peer.anchor]=band;
        return valid();
    }
    bool clearSeparatedReleases() noexcept {
        bool changed=false;
        for(int i=0;i<count;++i)for(auto a:{Anchor::left,Anchor::right}){
            auto& release=bands[(size_t)i].released[(size_t)a];
            if(release>=0&&physicalNeighbor(i,a).band!=release){release=-1;changed=true;}
        }
        return changed;
    }
    bool isReleased(int band,Anchor a) const noexcept {
        const auto peer=physicalNeighbor(band,a);
        return peer.band>=0&&(bands[(size_t)band].released[(size_t)a]==peer.band
            ||bands[(size_t)peer.band].released[(size_t)peer.anchor]==band);
    }

    bool connect(int first, Anchor firstAnchor,
                 int second, Anchor secondAnchor) noexcept {
        if (first < 0 || first >= count || second < 0 || second >= count
            || first == second || firstAnchor == secondAnchor
            || link(first, firstAnchor).band >= 0 || link(second, secondAnchor).band >= 0
            || !bands[(size_t)first].present || !bands[(size_t)second].present)
            return false;
        auto candidate = *this;
        const double shared = candidate.frequency(second, secondAnchor);
        if (!candidate.moveAnchor(first, firstAnchor, shared)) return false;
        candidate.bands[(size_t)first].released[(size_t)firstAnchor]=-1;
        candidate.bands[(size_t)second].released[(size_t)secondAnchor]=-1;
        candidate.link(first, firstAnchor) = { second, secondAnchor };
        candidate.link(second, secondAnchor) = { first, firstAnchor };
        if (!candidate.valid()) return false;
        *this = candidate;
        return true;
    }

    // Recover only coincident, unclaimed, opposite physical anchors.
    // Routing is independent; no snapping distance or frequency movement.
    bool relinkTouching(int slot=-1) noexcept {
        if(!valid())return false;
        clearSeparatedReleases();
        bool changed=false;
        for(int i=0;i<count;++i){
            if(!bands[(size_t)i].present||(slot>=0&&i!=slot))continue;
            for(auto anchor:{Anchor::left,Anchor::right}){
                if(link(i,anchor).band>=0)continue;
                const auto peer=touchingNeighbor(i,anchor);
                if(peer.band<0||link(peer.band,peer.anchor).band>=0)continue;
                if(connect(i,anchor,peer.band,peer.anchor))changed=true;
            }
        }
        return changed;
    }

    // Domain selection is a transactional EQ routing edit, never a
    // geometry edit. All bands share one non-intersecting physical rail.
    // Reciprocal seam identities and coordinates survive every route.
    bool setDomain(int band,Domain target) noexcept {
        if(band<0||band>=count||!bands[(size_t)band].present
           ||(int)target<0||(int)target>2)return false;
        if(bands[(size_t)band].domain==target)return valid();
        auto candidate=*this;
        candidate.bands[(size_t)band].domain=target;
        if(!candidate.valid())return false;
        candidate.relinkTouching(band);
        *this=candidate;
        return true;
    }

    void remove(int band) noexcept {
        if (band < 0 || band >= count || !bands[(size_t)band].present) return;
        auto& removed=bands[(size_t)band];
        removed.former={-1,-1};
        double nearestLeft=0.,nearestRight=20001.;
        for(int i=0;i<count;++i){
            if(i==band||!bands[(size_t)i].present)continue;
            const auto& other=bands[(size_t)i];
            if(other.right<=removed.left&&other.right>nearestLeft){nearestLeft=other.right;removed.former[0]=i;}
            if(other.left>=removed.right&&other.left<nearestRight){nearestRight=other.left;removed.former[1]=i;}
        }
        unlink(band, Anchor::left);
        unlink(band, Anchor::right);
        removed.present = false;
        clearSeparatedReleases();
    }

    int addAt(int slot, double center, Domain domain = Domain::stereo) noexcept {
        if (slot < 0 || slot >= count || bands[(size_t)slot].present) return -1;
        center = clampHz(center);
        double low = clampHz(center / std::sqrt(2.0));
        double high = clampHz(center * std::sqrt(2.0));
        for (const auto& band : bands) {
            if (!band.present) continue;
            if (center > band.left && center < band.right) return -1;
            if (center <= band.left) high = std::min(high, band.left);
            if (center >= band.right) low = std::max(low, band.right);
        }
        if (high < low * minimumRatio) return -1;
        bands[(size_t)slot] = { true, low, high, domain, {} };
        relinkTouching(slot);
        return slot;
    }

    int add(double center, Domain domain = Domain::stereo) noexcept {
        for (int slot = 0; slot < count; ++slot)
            if (!bands[(size_t)slot].present)
                return addAt(slot, center, domain);
        return -1;
    }

    // Restore within the two remembered physical neighbors, never renumber.
    // If the gap has closed, borrow only their inside edges. Outer edges,
    // other bands, domain and every unrelated link remain unchanged.
    bool restoreBetween(int slot,int left,int right) noexcept {
        if(slot<0||slot>=count||left<0||left>=count||right<0||right>=count
           ||slot==left||slot==right||left==right||bands[(size_t)slot].present
           ||!bands[(size_t)left].present||!bands[(size_t)right].present||!valid())return false;
        const auto previous=bands[(size_t)slot];
        const auto& a=bands[(size_t)left];const auto& b=bands[(size_t)right];
        if(a.right>b.left)return false;
        for(int i=0;i<count;++i)if(i!=left&&i!=right&&bands[(size_t)i].present
            &&bands[(size_t)i].left>=a.right&&bands[(size_t)i].right<=b.left)return false;
        const double low=a.left*minimumRatio,high=b.right/minimumRatio;
        if(high<low*minimumRatio)return false;
        if(!std::isfinite(previous.left)||!std::isfinite(previous.right)
           ||previous.left<20.||previous.right>20000.||previous.right<previous.left*minimumRatio)return false;
        const double desired=std::max(minimumRatio,previous.right/previous.left);
        const double gap=b.left/a.right;
        auto candidate=*this;
        double lo=0.,hi=0.;
        if(gap>=minimumRatio){
            const double ratio=std::min(desired,gap);
            if(gap<=desired){lo=a.right;hi=b.left;}
            else {lo=std::clamp(previous.left,a.right,b.left/ratio);hi=lo*ratio;}
        }else{
            const double ratio=std::min(desired,high/low);
            const double minStart=std::max(low,b.left/ratio);
            const double maxStart=std::min(a.right,high/ratio);
            if(minStart>maxStart)return false;
            lo=std::clamp(previous.left,minStart,maxStart);hi=lo*ratio;
            if(hi<b.left)hi=b.left;
            if(lo>a.right)lo=a.right;
            // Preserve untouched outer seams; only dismantle the seam we split.
            candidate.unlink(left,Anchor::right);candidate.unlink(right,Anchor::left);
            candidate.bands[(size_t)left].released[1]=-1;
            candidate.bands[(size_t)right].released[0]=-1;
            candidate.bands[(size_t)left].right=lo;
            candidate.bands[(size_t)right].left=hi;
        }
        candidate.bands[(size_t)slot]={true,lo,hi,previous.domain,{}};
        candidate.clearSeparatedReleases();
        if(!candidate.valid())return false;
        candidate.relinkTouching(slot);
        if(!candidate.valid())return false;
        *this=candidate;return true;
    }

    bool insertAtSeam(int slot,int band,Anchor anchor) noexcept {
        if(slot<0||slot>=count||band<0||band>=count||bands[(size_t)slot].present)return false;
        const auto peer=link(band,anchor);
        if(peer.band<0)return false;
        const int left=anchor==Anchor::right?band:peer.band;
        const int right=anchor==Anchor::right?peer.band:band;
        const auto& old=bands[(size_t)slot];
        if(old.former[0]>=0||old.former[1]>=0){
            if(old.former[0]!=left||old.former[1]!=right)return false;
        }else{
            const double seam=frequency(band,anchor);
            if(seam<old.left||seam>old.right)return false;
        }
        return restoreBetween(slot,left,right);
    }

    // ADD BAND is non-destructive: use the remembered interval if possible,
    // otherwise the nearest legal free interval. Explicit INSERT BAND retains
    // the old seam-splitting behavior. Never stretch another band's magnets.
    bool restoreInFreeGap(int slot) noexcept {
        if(slot<0||slot>=count||bands[(size_t)slot].present||!valid())return false;
        const auto old=bands[(size_t)slot];
        if(!std::isfinite(old.left)||!std::isfinite(old.right)||old.left<20.||
           old.right>20000.||old.right<old.left*minimumRatio)return false;
        auto attempt=[&](double lo,double hi,Model& result){
            lo=std::ceil(lo*100.-1.e-8)/100.;hi=std::floor(hi*100.+1.e-8)/100.;
            if(hi<lo*minimumRatio)return false;
            result=*this;result.bands[(size_t)slot]={true,lo,hi,old.domain,{}};
            if(!result.valid())return false;
            result.relinkTouching(slot);return result.valid();
        };
        Model candidate;
        if(attempt(old.left,old.right,candidate)){*this=candidate;return true;}
        std::array<int,count> order{};int n=0;
        for(int i=0;i<count;++i)if(bands[(size_t)i].present)order[(size_t)n++]=i;
        // Bounded insertion sort on seven slots.
        for(int i=1;i<n;++i){int v=order[(size_t)i],j=i;
            while(j>0&&bands[(size_t)order[(size_t)(j-1)]].left>bands[(size_t)v].left){
                order[(size_t)j]=order[(size_t)(j-1)];--j;
            }order[(size_t)j]=v;
        }
        const double oldCenter=std::sqrt(old.left*old.right),desired=old.right/old.left;
        double distance=1.e100,lower=20.;Model best;bool found=false;
        for(int i=0;i<=n;++i){
            const double upper=i<n?bands[(size_t)order[(size_t)i]].left:20000.;
            const double gl=std::ceil(lower*100.-1.e-8)/100.,gh=std::floor(upper*100.+1.e-8)/100.;
            if(gh>=gl*minimumRatio){
                const double ratio=std::min(desired,gh/gl);
                const double start=std::clamp(oldCenter/std::sqrt(ratio),gl,std::max(gl,gh/ratio));
                bool ok=attempt(start,std::min(gh,start*ratio),candidate);
                if(!ok)ok=attempt(gl,gh,candidate);
                if(ok){
                    const auto& added=candidate.bands[(size_t)slot];
                    const double d=std::abs(std::log(std::sqrt(added.left*added.right)/oldCenter));
                    if(d<distance){distance=d;best=candidate;found=true;}
                }
            }
            if(i<n)lower=bands[(size_t)order[(size_t)i]].right;
        }
        if(!found)return false;*this=best;return true;
    }

    bool restore(int slot) noexcept {
        if(slot<0||slot>=count||bands[(size_t)slot].present||!valid())return false;
        const auto previous=bands[(size_t)slot];
        const int left=previous.former[0],right=previous.former[1];
        // Both surviving remembered neighbors are authoritative. Never fall
        // through to an unrelated free interval if the local insert fails.
        if(left>=0&&left<count&&right>=0&&right<count
           &&bands[(size_t)left].present&&bands[(size_t)right].present)
            return restoreBetween(slot,left,right);
        auto candidate=*this;
        candidate.bands[(size_t)slot]={true,previous.left,previous.right,previous.domain,{}};
        if(candidate.valid()){
            candidate.relinkTouching(slot);*this=candidate;return true;
        }
        // Legacy states without provenance: only recover a seam inside
        // the former territory. Never silently teleport to a distant gap.
        int bestLeft=-1,bestRight=-1;double distance=1.e9;
        const double center=std::sqrt(previous.left*previous.right);
        for(int i=0;i<count;++i)if(bands[(size_t)i].present){
            const auto peer=physicalNeighbor(i,Anchor::right);
            if(peer.band<0)continue;
            const double seam=bands[(size_t)i].right;
            if(seam<previous.left||seam>previous.right)continue;
            if(left>=0&&bands[(size_t)left].present&&i!=left)continue;
            if(right>=0&&bands[(size_t)right].present&&peer.band!=right)continue;
            auto trial=*this;
            if(!trial.restoreBetween(slot,i,peer.band))continue;
            const double d=std::abs(std::log(seam/center));
            if(d<distance){distance=d;bestLeft=i;bestRight=peer.band;}
        }
        if(bestLeft>=0)return restoreBetween(slot,bestLeft,bestRight);
        // One surviving neighbor (including either end of the rail).
        // Give back only the original interval if that neighbor covered it.
        for(int i=0;i<count;++i)if(bands[(size_t)i].present){
            const auto& other=bands[(size_t)i];
            for(auto a:{Anchor::left,Anchor::right}){
                if(link(i,a).band>=0)continue;
                if(a==Anchor::right&&right>=0&&bands[(size_t)right].present)continue;
                if(a==Anchor::left&&left>=0&&bands[(size_t)left].present)continue;
                if(a==Anchor::right&&left>=0&&bands[(size_t)left].present&&i!=left)continue;
                if(a==Anchor::left&&right>=0&&bands[(size_t)right].present&&i!=right)continue;
                if(a==Anchor::right&&!(other.left<previous.left&&other.right>=previous.right))continue;
                if(a==Anchor::left&&!(other.right>previous.right&&other.left<=previous.left))continue;
                auto trial=*this;
                trial.frequency(i,a)=a==Anchor::right?previous.left:previous.right;
                trial.bands[(size_t)slot]={true,previous.left,previous.right,previous.domain,{}};
                trial.clearSeparatedReleases();
                if(trial.valid()){trial.relinkTouching(slot);*this=trial;return true;}
            }
        }
        return false; // explicit graph placement remains available
    }

    Link physicalNeighbor(int band, Anchor anchor) const noexcept {
        if(band<0||band>=count||!bands[(size_t)band].present)return {};
        const auto opposite=anchor==Anchor::left?Anchor::right:Anchor::left;
        for (int i=0;i<count;++i)
            if (i!=band && bands[(size_t)i].present
                && frequency(i,opposite)==frequency(band,anchor))
                return {i,opposite};
        return {};
    }
    Link touchingNeighbor(int band, Anchor anchor) const noexcept {
        return isReleased(band,anchor)?Link{}:physicalNeighbor(band,anchor);
    }

    bool moveSeam(int band, Anchor anchor, double hz) noexcept {
        const auto neighbor=touchingNeighbor(band,anchor);
        if (neighbor.band<0 || link(band,anchor).band>=0) return moveAnchor(band,anchor,hz);
        auto candidate=*this;
        candidate.frequency(band,anchor)=candidate.frequency(neighbor.band,neighbor.anchor)=clampHz(hz);
        candidate.clearSeparatedReleases();
        if (!candidate.valid()) return false;
        *this=candidate;
        return true;
    }

    // Sweep the entire requested motion, not only its final pointer position.
    // First physical contact becomes an exact reciprocal persistent link.
    // Existing touching seams latch on ordinary magnet contact as well.
    bool moveMagnet(int band,Anchor anchor,double hz) noexcept {
        if(band<0||band>=count||!bands[(size_t)band].present||!std::isfinite(hz))return false;
        hz=clampHz(hz);
        if(link(band,anchor).band>=0)return moveAnchor(band,anchor,hz);
        if(const auto neighbor=touchingNeighbor(band,anchor);neighbor.band>=0){
            auto candidate=*this;
            if(!candidate.connect(band,anchor,neighbor.band,neighbor.anchor)
                ||!candidate.moveAnchor(band,anchor,hz))return false;
            *this=candidate;return true;
        }
        const double start=frequency(band,anchor);
        if(hz==start)return true;
        const bool towardNeighbor=anchor==Anchor::right?hz>start:hz<start;
        if(towardNeighbor){
            const auto opposite=anchor==Anchor::right?Anchor::left:Anchor::right;
            int nearest=-1;double seam=hz;
            for(int i=0;i<count;++i){
                if(i==band||!bands[(size_t)i].present)continue;
                const double edge=frequency(i,opposite);
                if(anchor==Anchor::right?edge>start&&edge<=seam:edge<start&&edge>=seam){
                    nearest=i;seam=edge;
                }
            }
            if(nearest>=0)return connect(band,anchor,nearest,opposite);
        }
        return moveAnchor(band,anchor,hz);
    }

    std::array<bool, count> group(int seed) const noexcept {
        std::array<bool, count> members {};
        if (seed < 0 || seed >= count || !bands[(size_t)seed].present) return members;
        members[(size_t)seed] = true;
        bool changed = true;
        while (changed) {
            changed = false;
            for (int i = 0; i < count; ++i) {
                if (!members[(size_t)i]) continue;
                for (const auto anchor : { Anchor::left, Anchor::right }) {
                    const auto connected = link(i, anchor);
                    if (connected.band >= 0 && !members[(size_t)connected.band]) {
                        members[(size_t)connected.band] = true;
                        changed = true;
                    }
                }
            }
        }
        return members;
    }

    // The selected group translates at fixed width. A touching band behind it
    // stretches to keep the seam closed. Bands ahead yield only as needed.
    bool moveGroup(int seed, double octaves) noexcept {
        if (seed<0 || seed>=count || !bands[(size_t)seed].present
            || !std::isfinite(octaves) || !valid()) return false;
        if (octaves==0.0) return true;
        const auto members=group(seed);
        // A linked chain covering the complete 20 Hz–20 kHz rail cannot
        // translate rigidly. Preserve the established local territory drag:
        // resize yielding neighbors, then restore every reciprocal seam.
        double groupLow=20000.0,groupHigh=20.0;
        int groupSize=0;
        for(int i=0;i<count;++i)if(members[(size_t)i]){
            ++groupSize;
            groupLow=std::min(groupLow,bands[(size_t)i].left);
            groupHigh=std::max(groupHigh,bands[(size_t)i].right);
        }
        if(groupSize>1&&groupLow==20.0&&groupHigh==20000.0){
            auto candidate=*this;
            for(int i=0;i<count;++i)if(members[(size_t)i])
                for(auto a:{Anchor::left,Anchor::right})candidate.unlink(i,a);
            const bool complete=candidate.moveGroup(seed,octaves);
            for(int i=0;i<count;++i)if(members[(size_t)i])
                candidate.bands[(size_t)i].links=bands[(size_t)i].links;
            if(!candidate.valid())return false;
            *this=candidate;
            return complete;
        }
        const bool rightward=octaves>0.0;
        const auto entry=rightward?Anchor::left:Anchor::right;
        const auto exit=rightward?Anchor::right:Anchor::left;
        const auto ahead=[rightward](double a,double b){return rightward?a>b:a<b;};
        std::array<int,count> order {};
        int size=0;
        int first=seed,last=seed;
        for (int i=0; i<count; ++i) {
            if (!bands[(size_t)i].present)
                continue;
            if (members[(size_t)i]) {
                if (ahead(frequency(first,entry),frequency(i,entry))) first=i;
                if (ahead(frequency(i,exit),frequency(last,exit))) last=i;
            } else {
                order[(size_t)size++]=i;
            }
        }
        std::sort(order.begin(),order.begin()+size,[&](int a,int b){
            return ahead(frequency(b,entry),frequency(a,entry));
        });
        const auto behind=touchingNeighbor(first,entry);
        const auto translated=[&](double fraction) {
            auto candidate=*this;
            const double shift=std::exp2(octaves*fraction);
            for (int i=0; i<count; ++i) {
                if (!members[(size_t)i]) continue;
                candidate.bands[(size_t)i].left*=shift;
                candidate.bands[(size_t)i].right*=shift;
            }
            if (behind.band>=0)
                candidate.frequency(behind.band,behind.anchor)=candidate.frequency(first,entry);

            double seam=candidate.frequency(last,exit);
            int previous=last;
            for (int index=0; index<size; ++index) {
                const int i=order[(size_t)index];
                if (ahead(frequency(last,exit),frequency(i,entry))) continue;
                if (!ahead(seam,frequency(i,entry))
                    && link(previous,exit).band!=i) break;
                candidate.frequency(i,entry)=seam;
                // Leave a usable strip when a drag runs against the graph edge.
                // Respect a narrower territory that was already user-defined.
                const auto& originalBand=bands[(size_t)i];
                const double dragRatio=std::clamp(
                    originalBand.right/originalBand.left,minimumRatio+0.001,1.12);
                const double minExit=rightward?seam*dragRatio:seam/dragRatio;
                if (ahead(minExit,frequency(i,exit))) candidate.frequency(i,exit)=minExit;
                seam=candidate.frequency(i,exit);
                previous=i;
            }
            return candidate;
        };
        auto candidate=translated(1.0);
        if (candidate.valid()) {
            candidate.relinkTouching();
            *this=candidate;
            return true;
        }
        double low=0.0,high=1.0;
        for (int i=0; i<36; ++i) {
            const double middle=(low+high)*0.5;
            candidate=translated(middle);
            if (candidate.valid()) low=middle;
            else high=middle;
        }
        if (low>0.0) {
            auto accepted=translated(low);
            accepted.relinkTouching();
            *this=accepted;
        }
        return false;
    }

    // Pointer-only stop behavior. The ordinary transactional edit remains
    // available for exact automation/reset validation. Shared seams never split.
    bool moveAnchorClamped(int band,Anchor anchor,double hz,bool moveTouching=false) noexcept {
        if(band<0||band>=count||!bands[(size_t)band].present||!std::isfinite(hz)||!valid())return false;
        auto peer=link(band,anchor);
        if(peer.band<0&&moveTouching)peer=touchingNeighbor(band,anchor);
        double low=20.0,high=20000.0;
        const auto constrain=[&](int index,Anchor edge){
            const auto& source=bands[(size_t)index];
            if(edge==Anchor::left)high=std::min(high,source.right/minimumRatio);
            else low=std::max(low,source.left*minimumRatio);
            for(int i=0;i<count;++i){
                if(i==band||i==peer.band||!bands[(size_t)i].present)continue;
                const auto& other=bands[(size_t)i];
                if(edge==Anchor::left&&other.right<=source.left)low=std::max(low,other.right);
                if(edge==Anchor::right&&other.left>=source.right)high=std::min(high,other.left);
            }
        };
        constrain(band,anchor);
        if(peer.band>=0)constrain(peer.band,peer.anchor);
        if(high<low)return false;
        auto candidate=*this;
        const double next=std::clamp(hz,low,high);
        candidate.frequency(band,anchor)=next;
        if(peer.band>=0)candidate.frequency(peer.band,peer.anchor)=next;
        candidate.clearSeparatedReleases();
        if(!candidate.valid())return false;
        *this=candidate;
        return next==hz;
    }

    bool moveAnchor(int band, Anchor anchor, double hz) noexcept {
        if (band < 0 || band >= count || !bands[(size_t)band].present) return false;
        auto candidate = *this;
        hz = clampHz(hz);
        candidate.frequency(band, anchor) = hz;
        const auto connected = candidate.link(band, anchor);
        if (connected.band >= 0)
            candidate.frequency(connected.band, connected.anchor) = hz;
        candidate.clearSeparatedReleases();
        if (!candidate.valid()) return false;
        *this = candidate;
        return true;
    }
};

} // namespace scalpel::bands
