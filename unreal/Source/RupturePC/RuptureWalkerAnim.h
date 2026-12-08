// Animation of the player on foot with the Unreal mannequin (Manny) and the motion-captured
// animations shipped with the engine templates (Content/Characters/Mannequins/Anims).
// No anim graph: poses are sampled and blended in C++ (idle / walk / jog, aiming per weapon, firing).
#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "RuptureWalkerAnim.generated.h"

class UAnimSequence;

struct FRuptureAnimLayer {
 UAnimSequence* Seq=nullptr;
 float Time=0.f,Weight=0.f;
 bool bLoop=true;
};

USTRUCT()
struct FRuptureWalkerAnimProxy : public FAnimInstanceProxy {
 GENERATED_BODY()
 float Bend=0.f;FVector Forward=FVector(0,1,0),Up=FVector(0,0,1);
 FRuptureWalkerAnimProxy():FAnimInstanceProxy(){}
 FRuptureWalkerAnimProxy(UAnimInstance* Instance):FAnimInstanceProxy(Instance){}
 virtual void PreUpdate(UAnimInstance* InAnimInstance,float DeltaSeconds) override;
 virtual bool Evaluate(FPoseContext& Output) override;
 TArray<FRuptureAnimLayer> Layers;
};

UCLASS(Transient,NotBlueprintable)
class RUPTUREPC_API URuptureWalkerAnim : public UAnimInstance {
 GENERATED_BODY()
public:
 // Inputs written by the walker every frame.
 float Speed=0.f;                       // cm/s
 FVector2D MoveDir=FVector2D(1,0);      // movement relative to the body: X forward, Y right
 int32 Weapon=-1;                       // -1 none, 0 pistol, 1 shotgun, 2 rifle
 bool bAim=false;
 float ShotAge=10.f;                    // seconds since the last shot
 bool bDead=false;                      // plays a death clip once and holds the last frame
 float AimPitch=0.f;                    // degrees, aim above (+) or below (-) the horizon
 FVector BodyForward=FVector(0,1,0),BodyUp=FVector(0,0,1); // in mesh component space
 bool bReady() const {return bLoaded;}
 // Animation layers for this frame (read by the proxy on the worker thread).
 TArray<FRuptureAnimLayer> Layers;
 virtual void NativeInitializeAnimation() override;
 virtual void NativeUpdateAnimation(float Dt) override;
protected:
 virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override {return new FRuptureWalkerAnimProxy(this);}
 virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) override {delete Proxy;}
private:
 UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Loaded;
 UAnimSequence* Find(const TCHAR* Path);
 UAnimSequence *Idle=nullptr,*WalkF=nullptr,*WalkB=nullptr,*JogF=nullptr;
 UAnimSequence *AimIdle[2]={},*AimF[2]={},*AimB[2]={},*AimL[2]={},*AimR[2]={},*Fire[2]={},*Death[3]={};
 float DeathTime=0.f;int32 DeathClip=0;
public:
 float BendNow=0.f;
private:
 bool bLoaded=false;
 float Phase=0.f,IdleTime=0.f,AimAlpha=0.f;
};
