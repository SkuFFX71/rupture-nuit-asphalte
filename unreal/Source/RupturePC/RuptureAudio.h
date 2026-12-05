#pragma once
#include "CoreMinimal.h"
#include "Sound/SoundWaveProcedural.h"
#include <atomic>
#include "RuptureAudio.generated.h"

class UAudioComponent;

// Procedural sound generated on the audio thread: engine note (cylinders, rpm, load, turbo)
// or French two-tone police siren. Parameters are atomics written from the game thread.
UCLASS()
class RUPTUREPC_API URuptureSynth : public USoundWaveProcedural {
 GENERATED_BODY()
public:
 enum EMode : int32 {Engine=0,Siren=1};
 URuptureSynth(const FObjectInitializer& Init);
 void Setup(int32 Mode);
 std::atomic<float> Rpm{900.f},Load{0.f},Volume{0.f},Turbo{0.f},Cylinders{4.f};
 std::atomic<int32> SynthMode{Engine};
protected:
 virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio,int32 NumSamples) override;
private:
 double Phase=0,TurboPhase=0,SirenPhase=0,SirenClock=0,Smoothed=0;
 float SmoothRpm=900.f,SmoothLoad=0.f,SmoothVolume=0.f;
 uint32 Noise=22222;
};

// Creates a playing audio component driven by a synth. Spatial sounds fade with distance.
RUPTUREPC_API UAudioComponent* RuptureMakeSynthSound(AActor* Owner,int32 Mode,bool bSpatial,URuptureSynth*& OutSynth);
