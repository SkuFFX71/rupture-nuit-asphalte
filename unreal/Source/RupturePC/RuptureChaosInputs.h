#pragma once

// Keep the experiment's input policy independent of Unreal for native unit tests.
namespace RuptureChaosInputs {
struct FCommands {
 float Gas, Brake, Steering;
 bool Handbrake;
};
constexpr float Clamp(float X, float Min, float Max){return X < Min ? Min : X > Max ? Max : X;}
constexpr FCommands Resolve(float Gas,float Brake,float Steering,bool Handbrake,bool Ready,bool Guard){
 if(!Ready || Guard)return {0.f,1.f,0.f,false};
 const float B=Clamp(Brake,0.f,1.f);
 return {B>.05f?0.f:Clamp(Gas,0.f,1.f),B,Clamp(Steering,-1.f,1.f),Handbrake};
}
constexpr float HoldSeconds=0.5f;
constexpr float LoadTimeoutSeconds=120.f;
constexpr double LookAheadCm(double SpeedCmS){
 return Clamp(static_cast<float>(SpeedCmS*2.0),350.f,16000.f);
}
}
