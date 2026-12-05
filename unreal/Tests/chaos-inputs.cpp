#include "../Source/RupturePC/RuptureChaosInputs.h"
using namespace RuptureChaosInputs;

constexpr auto Driving=Resolve(.75f,0.f,.5f,true,true,false);
static_assert(Driving.Gas==.75f && Driving.Brake==0.f && Driving.Steering==.5f && Driving.Handbrake);
constexpr auto Braking=Resolve(.9f,.4f,-.2f,false,true,false);
static_assert(Braking.Gas==0.f && Braking.Brake==.4f && Braking.Steering==-.2f);
constexpr auto InvalidAxis=Resolve(4.f,-.5f,-3.f,false,true,false);
static_assert(InvalidAxis.Gas==1.f && InvalidAxis.Brake==0.f && InvalidAxis.Steering==-1.f);
constexpr auto Loading=Resolve(1.f,0.f,1.f,true,false,false);
static_assert(Loading.Gas==0.f && Loading.Brake==1.f && Loading.Steering==0.f && !Loading.Handbrake);
constexpr auto Guard=Resolve(1.f,0.f,1.f,true,true,true);
static_assert(Guard.Gas==0.f && Guard.Brake==1.f && Guard.Steering==0.f && !Guard.Handbrake);
static_assert(LookAheadCm(0.)==350. && LookAheadCm(1000.)==2000. && LookAheadCm(20000.)==16000.);

int main(){}
