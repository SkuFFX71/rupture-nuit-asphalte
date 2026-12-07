#include "RuptureAudio.h"
#include "Components/AudioComponent.h"
#include "GameFramework/Actor.h"

namespace {constexpr int32 SampleRate=32000;}

URuptureSynth::URuptureSynth(const FObjectInitializer& Init):Super(Init){
 SetSampleRate(SampleRate);NumChannels=1;Duration=INDEFINITELY_LOOPING_DURATION;bLooping=false;SoundGroup=SOUNDGROUP_Default;
}
void URuptureSynth::Setup(int32 Mode){SynthMode=Mode;}

int32 URuptureSynth::OnGeneratePCMAudio(TArray<uint8>& OutAudio,int32 NumSamples){
 OutAudio.SetNumUninitialized(NumSamples*sizeof(int16));
 int16* Out=reinterpret_cast<int16*>(OutAudio.GetData());
 const float TargetRpm=Rpm.load(),TargetLoad=Load.load(),TargetVolume=Volume.load(),TurboAmount=Turbo.load();
 const float Cyl=FMath::Max(1.f,Cylinders.load());const int32 Mode=SynthMode.load();
 const double Dt=1./SampleRate;
 for(int32 I=0;I<NumSamples;++I){
  SmoothVolume+=(TargetVolume-SmoothVolume)*.0015f;
  double Sample=0;
  if(Mode==Gunshot){
   // Crack (white noise, fast decay) and a low thump, restarted on every new shot.
   if(I==0){const int32 Want=Shots.load();if(Want!=ShotsPlayed){ShotsPlayed=Want;ShotEnvelope=1.;ShotPhase=0;}}
   const int32 Cal=Calibre.load();
   Noise=Noise*1664525u+1013904223u;
   const double White=((Noise>>9)&0xFFFF)/32768.-1.;
   ShotLow+=(White-ShotLow)*(Cal==1?.06:.12);
   ShotPhase+=Dt;
   const double Thump=FMath::Sin(2*PI*(Cal==1?55.:75.)*ShotPhase)*FMath::Exp(-ShotPhase*(Cal==1?14.:22.));
   Sample=(White*.55+ShotLow*1.6)*ShotEnvelope+Thump*.8*(ShotEnvelope>0.?1.:0.);
   ShotEnvelope*=Cal==1?.99955:Cal==2?.9993:.9991;
   if(ShotEnvelope<.002)ShotEnvelope=0;
   Out[I]=int16(FMath::Clamp(Sample*TargetVolume,-1.,1.)*30000.);
   continue;
  }
  if(Mode==Siren){
   // French two-tone: 435 Hz / 580 Hz, half a second each, square-ish with soft edges.
   SirenClock+=Dt;
   const double Freq=FMath::Fmod(SirenClock,1.2)<.6?435.:580.;
   SirenPhase=FMath::Fmod(SirenPhase+Freq*Dt,1.);
   const double S=FMath::Sin(2*PI*SirenPhase);
   Sample=FMath::Clamp(S*2.2,-1.,1.)*.7+FMath::Sin(4*PI*SirenPhase)*.15;
  }else{
   SmoothRpm+=(TargetRpm-SmoothRpm)*.002f;SmoothLoad+=(TargetLoad-SmoothLoad)*.002f;
   // Firing frequency of a four-stroke engine: rpm/60 * cylinders/2.
   const double Firing=SmoothRpm/60.*Cyl*.5;
   Phase=FMath::Fmod(Phase+Firing*Dt,1.);
   const double P=2*PI*Phase;
   double Tone=FMath::Sin(P)+.55*FMath::Sin(2*P+.3)+.32*FMath::Sin(3*P+.9)+.18*FMath::Sin(.5*P);
   // Combustion pulses: rougher and louder under load.
   Noise=Noise*1664525u+1013904223u;
   const double White=((Noise>>9)&0xFFFF)/32768.-1.;
   const double Pulse=FMath::Pow(FMath::Max(0.,FMath::Sin(P)),6.);
   Tone=Tone*(.45+.35*SmoothLoad)+White*Pulse*(.25+.5*SmoothLoad);
   // Low-pass to soften the synthetic edge.
   Smoothed+=(Tone-Smoothed)*FMath::Clamp(.18+SmoothRpm/24000.,.18,.5);
   Sample=Smoothed*.55;
   if(TurboAmount>0.f){
    TurboPhase=FMath::Fmod(TurboPhase+(1800.+SmoothRpm*.9)*Dt,1.);
    Sample+=FMath::Sin(2*PI*TurboPhase)*.06*TurboAmount*SmoothLoad*FMath::Clamp((SmoothRpm-2000.)/3000.,0.,1.);
   }
  }
  Out[I]=int16(FMath::Clamp(Sample*SmoothVolume,-1.,1.)*30000.);
 }
 return NumSamples;
}

UAudioComponent* RuptureMakeSynthSound(AActor* Owner,int32 Mode,bool bSpatial,URuptureSynth*& OutSynth){
 OutSynth=nullptr;
 if(!Owner)return nullptr;
 URuptureSynth* Synth=NewObject<URuptureSynth>(Owner);
 Synth->Setup(Mode);
 UAudioComponent* Audio=NewObject<UAudioComponent>(Owner);
 Audio->SetupAttachment(Owner->GetRootComponent());
 Audio->bAutoActivate=false;Audio->bAllowSpatialization=bSpatial;
 if(bSpatial){
  Audio->bOverrideAttenuation=true;
  Audio->AttenuationOverrides.bAttenuate=true;Audio->AttenuationOverrides.bSpatialize=true;
  Audio->AttenuationOverrides.AttenuationShapeExtents=FVector(800.f);
  Audio->AttenuationOverrides.FalloffDistance=25000.f;
 }
 Audio->SetSound(Synth);
 Audio->RegisterComponent();
 Audio->Play();
 OutSynth=Synth;
 return Audio;
}
