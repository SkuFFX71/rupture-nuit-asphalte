#include "RuptureWalkerAnim.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimNodeBase.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Misc/Paths.h"
#include "Animation/AnimTypes.h"

namespace {
const TCHAR* RuptureAnimRoot=TEXT("/Game/Characters/Mannequins/Anims/");
float RuptureLength(const UAnimSequence* S){return S?FMath::Max(.05f,float(S->GetPlayLength())):1.f;}
}

UAnimSequence* URuptureWalkerAnim::Find(const TCHAR* Path){
 const FString Name=FPaths::GetBaseFilename(Path);
 const FString Full=FString::Printf(TEXT("%s%s.%s"),RuptureAnimRoot,Path,*Name);
 UAnimSequence* S=LoadObject<UAnimSequence>(nullptr,*Full);
 if(S)Loaded.Add(S);else UE_LOG(LogTemp,Warning,TEXT("Rupture: animation missing %s"),*Full);
 return S;
}

void URuptureWalkerAnim::NativeInitializeAnimation(){
 Super::NativeInitializeAnimation();
 if(bLoaded)return;
 Idle=Find(TEXT("Unarmed/MM_Idle"));
 WalkF=Find(TEXT("Unarmed/Walk/MF_Unarmed_Walk_Fwd"));
 WalkB=Find(TEXT("Unarmed/Walk/MF_Unarmed_Walk_Bwd"));
 JogF=Find(TEXT("Unarmed/Jog/MF_Unarmed_Jog_Fwd"));
 // 0: pistol, 1: long guns (shotgun and rifle use the rifle set).
 AimIdle[0]=Find(TEXT("Pistol/MF_Pistol_Idle_ADS"));
 AimF[0]=Find(TEXT("Pistol/Walk/MF_Pistol_Walk_Fwd"));AimB[0]=Find(TEXT("Pistol/Walk/MF_Pistol_Walk_Bwd"));
 AimL[0]=Find(TEXT("Pistol/Walk/MF_Pistol_Walk_Left"));AimR[0]=Find(TEXT("Pistol/Walk/MF_Pistol_Walk_Right"));
 Fire[0]=Find(TEXT("Pistol/MM_Pistol_Fire"));
 AimIdle[1]=Find(TEXT("Rifle/MF_Rifle_Idle_ADS"));
 AimF[1]=Find(TEXT("Rifle/Walk/MF_Rifle_Walk_Fwd"));AimB[1]=Find(TEXT("Rifle/Walk/MF_Rifle_Walk_Bwd"));
 AimL[1]=Find(TEXT("Rifle/Walk/MF_Rifle_Walk_Left"));AimR[1]=Find(TEXT("Rifle/Walk/MF_Rifle_Walk_Right"));
 Fire[1]=Find(TEXT("Rifle/MM_Rifle_Fire"));
 Death[0]=Find(TEXT("Death/MM_Death_Front_01"));Death[1]=Find(TEXT("Death/MM_Death_Back_01"));Death[2]=Find(TEXT("Death/MM_Death_Left_01"));
 DeathClip=FMath::RandRange(0,2);
 bLoaded=Idle&&WalkF&&JogF;
 UE_LOG(LogTemp,Display,TEXT("Rupture: mannequin animations %s (%d loaded)"),bLoaded?TEXT("ready"):TEXT("incomplete"),Loaded.Num());
}

void URuptureWalkerAnim::NativeUpdateAnimation(float Dt){
 Super::NativeUpdateAnimation(Dt);
 Layers.Reset();
 if(!bLoaded)return;
 Dt=FMath::Min(Dt,.1f);
 IdleTime+=Dt;
 if(bDead&&Death[DeathClip]){
  DeathTime+=Dt;BendNow=0.f;
  FRuptureAnimLayer L;L.Seq=Death[DeathClip];L.Weight=1.f;L.bLoop=false;L.Time=FMath::Min(DeathTime,RuptureLength(L.Seq)-.01f);Layers.Add(L);
  return;
 }
 const int32 Set=Weapon<=0?0:1;
 const bool bArmed=Weapon>=0&&(bAim||ShotAge<1.2f);
 AimAlpha=FMath::FInterpTo(AimAlpha,bArmed?1.f:0.f,Dt,9.f);
 // Gait: 0 idle, 1 walk (~1.65 m/s in the capture), 2 jog (~4 m/s). Shared normalised phase keeps feet in sync.
 const float Move=FMath::Clamp(Speed/150.f,0.f,1.f);
 const float Jog=FMath::Clamp((Speed-190.f)/200.f,0.f,1.f);
 const float CycleSpeed=FMath::Lerp(165.f,400.f,Jog);
 const float Cycle=FMath::Lerp(RuptureLength(WalkF),RuptureLength(JogF),Jog);
 const float Rate=Speed>5.f?FMath::Clamp(Speed/CycleSpeed,.55f,1.6f):0.f;
 Phase=FMath::Fmod(Phase+Dt*Rate/Cycle,1.f);
 auto Add=[this](UAnimSequence* S,float Weight,float Time,bool bLoop=true){
  if(!S||Weight<.002f)return;
  FRuptureAnimLayer L;L.Seq=S;L.Weight=Weight;L.bLoop=bLoop;
  L.Time=bLoop?FMath::Fmod(Time,RuptureLength(S)):FMath::Min(Time,RuptureLength(S)-.01f);
  Layers.Add(L);
 };
 auto Cyc=[this](const UAnimSequence* S){return Phase*RuptureLength(S);};
 // Firing: the fire animation over the aiming pose. Additive clips (recoil) go on top at full
 // weight; a full-body clip is mixed in briefly instead.
 const bool bFireAdditive=Fire[Set]&&Fire[Set]->IsValidAdditive();
 const float FireLen=RuptureLength(Fire[Set]);
 float FireW=0.f;
 if(Weapon>=0&&Fire[Set]&&ShotAge<FireLen)FireW=bFireAdditive?FMath::Clamp((FireLen-ShotAge)/(FireLen*.3f),0.f,1.f):(ShotAge<.35f?.75f*(1.f-ShotAge/.35f):0.f);
 const float Base=bFireAdditive?1.f:1.f-FireW;
 // Unarmed / weapon lowered: face the movement, walk back when backpedalling.
 const float Free=(1.f-AimAlpha)*Base;
 if(Free>0.f){
  const bool bBack=MoveDir.X<-.5f&&WalkB;
  Add(Idle,Free*(1.f-Move),IdleTime);
  if(bBack)Add(WalkB,Free*Move,Cyc(WalkB));
  else{Add(WalkF,Free*Move*(1.f-Jog),Cyc(WalkF));Add(JogF,Free*Move*Jog,Cyc(JogF));}
 }
 // Aiming: directional walk with the weapon raised.
 const float Aimed=AimAlpha*Base;
 if(Aimed>0.f){
  const FVector2D D=MoveDir.GetSafeNormal();
  float F=FMath::Max(0.f,float(D.X)),B=FMath::Max(0.f,float(-D.X)),R=FMath::Max(0.f,float(D.Y)),L=FMath::Max(0.f,float(-D.Y));
  const float Sum=FMath::Max(.001f,F+B+R+L);F/=Sum;B/=Sum;R/=Sum;L/=Sum;
  Add(AimIdle[Set],Aimed*(1.f-Move),IdleTime);
  Add(AimF[Set],Aimed*Move*F,Cyc(AimF[Set]));Add(AimB[Set],Aimed*Move*B,Cyc(AimB[Set]));
  Add(AimR[Set],Aimed*Move*R,Cyc(AimR[Set]));Add(AimL[Set],Aimed*Move*L,Cyc(AimL[Set]));
 }
 if(FireW>0.f)Add(Fire[Set],FireW,ShotAge,false);
 // Aim up or down: the spine bends towards the target while aiming.
 BendNow=FMath::Clamp(AimPitch,-60.f,60.f)*AimAlpha;
}

void FRuptureWalkerAnimProxy::PreUpdate(UAnimInstance* InAnimInstance,float DeltaSeconds){
 FAnimInstanceProxy::PreUpdate(InAnimInstance,DeltaSeconds);
 if(const URuptureWalkerAnim* A=Cast<URuptureWalkerAnim>(InAnimInstance)){Layers=A->Layers;Bend=A->BendNow;Forward=A->BodyForward;Up=A->BodyUp;}
}

bool FRuptureWalkerAnimProxy::Evaluate(FPoseContext& Output){
 float Total=0.f;bool bAny=false;
 for(const FRuptureAnimLayer& L:Layers){
  if(!L.Seq||L.Weight<=0.f||L.Seq->IsValidAdditive())continue;
  FPoseContext Sample(Output);
  FAnimationPoseData SampleData(Sample);
  L.Seq->GetAnimationPose(SampleData,FAnimExtractContext(double(L.Time),false,FDeltaTimeRecord(),L.bLoop));
  if(!bAny){
   Output.Pose.CopyBonesFrom(Sample.Pose);Output.Curve.CopyFrom(Sample.Curve);
   Total=L.Weight;bAny=true;continue;
  }
  Total+=L.Weight;
  FPoseContext Blended(Output);
  FAnimationPoseData BlendedData(Blended),OutputData(Output);
  FAnimationRuntime::BlendTwoPosesTogether(SampleData,OutputData,L.Weight/Total,BlendedData);
  Output.Pose.CopyBonesFrom(Blended.Pose);Output.Curve.CopyFrom(Blended.Curve);
 }
 if(!bAny)Output.ResetToRefPose();
 // Additive clips (recoil, aim offsets) on top of the blended pose.
 for(const FRuptureAnimLayer& L:Layers){
  if(!L.Seq||L.Weight<=0.f||!L.Seq->IsValidAdditive())continue;
  FPoseContext Delta(Output,true);
  FAnimationPoseData DeltaData(Delta),OutputData(Output);
  L.Seq->GetAnimationPose(DeltaData,FAnimExtractContext(double(L.Time),false,FDeltaTimeRecord(),L.bLoop));
  FAnimationRuntime::AccumulateAdditivePose(OutputData,DeltaData,L.Weight,L.Seq->GetAdditiveAnimType());
  Output.Pose.NormalizeRotations();
 }
 // Aim pitch shared over the spine (component-space rotation turned into local deltas).
 if(FMath::Abs(Bend)>.5f){
  const FBoneContainer& Bones=Output.Pose.GetBoneContainer();
  FCSPose<FCompactPose> CS;CS.InitPose(Output.Pose);
  const FVector F=Forward.GetSafeNormal(),U=Up.GetSafeNormal();
  const float Rad=FMath::DegreesToRadians(Bend);
  const FQuat Full=FQuat::FindBetweenNormals(F,(F*FMath::Cos(Rad)+U*FMath::Sin(Rad)).GetSafeNormal());
  const TCHAR* Spine[3]={TEXT("spine_01"),TEXT("spine_03"),TEXT("spine_05")};const float Share[3]={.25f,.35f,.4f};
  FQuat Parts[3];FCompactPoseBoneIndex Index[3]={FCompactPoseBoneIndex(INDEX_NONE),FCompactPoseBoneIndex(INDEX_NONE),FCompactPoseBoneIndex(INDEX_NONE)};
  for(int32 I=0;I<3;++I)Parts[I]=FQuat::Identity;
  for(int32 I=0;I<3;++I){
   const int32 Mesh=Bones.GetPoseBoneIndexForBoneName(FName(Spine[I]));
   if(Mesh==INDEX_NONE)continue;
   Index[I]=Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
   if(!Index[I].IsValid())continue;
   const FQuat C=CS.GetComponentSpaceTransform(Index[I]).GetRotation();
   Parts[I]=C.Inverse()*FQuat::Slerp(FQuat::Identity,Full,Share[I])*C;
  }
  for(int32 I=0;I<3;++I)if(Index[I].IsValid())Output.Pose[Index[I]].SetRotation((Output.Pose[Index[I]].GetRotation()*Parts[I]).GetNormalized());
 }
 // In place: the walker actor does the moving, not the root bone.
 const FCompactPoseBoneIndex Root(0);
 if(Output.Pose.IsValidIndex(Root))Output.Pose[Root].SetTranslation(FVector::ZeroVector);
 return true;
}
