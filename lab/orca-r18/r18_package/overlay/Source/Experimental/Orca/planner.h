#pragma once
#include "kernels.h"
#include <limits>
namespace orca::planning {
struct Spec {double root, target, lo, hi;};
struct Candidate {double depth=0,q=0,contrast=0,loss=0,phase=0,bound=1,tau=0,edge=0;};
inline double db(double a){return 20*std::log10(std::max(a,1e-300));}
inline std::complex<double> response(double sr,double hz,double q,double cut,double f){double r=std::tan(pi*f/sr)/std::tan(pi*hz/sr),k=1/q,d=1-std::pow(10.,-cut/20);return std::complex<double>(1-r*r,(1-d)*k*r)/std::complex<double>(1-r*r,k*r);}
// Tail bound from the underdamped digital pole pair, using h[1],h[2].
// Floating-point estimate with a small numerical margin; not formal interval arithmetic.
inline double bound(double sr,double hz,double q,double cut,int domain){reflex_kernel::Filter f;f.k=1/q;f.d=1-std::pow(10.,-cut/20);f.init(sr,hz,q,cut);double h0=1+f.delta(1),h1=f.delta(0),h2=f.delta(0);double sum=std::abs(h1)+std::abs(h2);auto a=std::complex<double>(-1/(2*q),std::sqrt(1-1/(4*q*q)))*f.g;auto p=(1.+a)/(1.-a);double rad=std::abs(p);double cr=h1/2,ci=(cr*p.real()-h2/2)/p.imag();double c=std::hypot(cr,ci);int N=int(.8*sr);for(int n=3;n<N;n++)sum+=std::abs(f.delta(0));sum+=2*c*std::pow(rad,N-1)/(1-rad);return (domain==0?std::abs(h0):std::max(1.,std::abs(h0)))+sum+1e-9;}
inline Candidate plan(double sr,int domain,Spec s,double inputDb){Candidate best; if(s.target<=s.lo+5||s.target>=s.hi-5)return best;for(double q:{5.,8.,12.,16.,20.}){auto a=std::complex<double>(-1/(2*q),std::sqrt(1-1/(4*q*q)))*std::tan(pi*s.target/sr);double tau=-1/(sr*std::log(std::abs((1.+a)/(1.-a))));if(tau>.10)continue;for(double cut:{.5,1.,1.5,2.,2.5,3.}){double loss=0,phase=0;for(double f:{s.root,2*s.root,3*s.root}){auto h=response(sr,s.target,q,cut,f);loss=std::max(loss,-db(std::abs(h)));phase=std::max(phase,std::abs(std::arg(h))*180/pi);}double edge=std::max(-db(std::abs(response(sr,s.target,q,cut,s.lo))),-db(std::abs(response(sr,s.target,q,cut,s.hi))));if(loss>.15||phase>3||edge>.10)continue;double b=bound(sr,s.target,q,cut,domain);if(inputDb+db(b)>-1)continue;double contrast=cut+db(std::abs(response(sr,s.target,q,cut,2*s.root)));if(contrast>best.contrast){best={cut,q,contrast,loss,phase,b,tau,edge};}}}return best;}

}
