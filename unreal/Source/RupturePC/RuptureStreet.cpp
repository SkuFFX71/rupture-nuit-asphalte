// Street gameplay: on foot, cars, weapons, gun shops, bank robberies.
#include "RuptureStreet.h"
#include "RuptureDrive.h"
#include "RuptureCareer.h"
#include "RuptureRegion.h"
#include "RuptureAudio.h"
#include "RuptureWalkerAnim.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/AudioComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/Canvas.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ReferenceSkeleton.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EngineUtils.h"
#include "CoreGlobals.h"

namespace {
FString StreetEuros(int32 V){return FString::Printf(TEXT("%d €"),V);}
constexpr float StreetEnterRadius=450.f;   // cm, distance to a car door
constexpr float StreetSiteRadius=700.f;    // cm, distance to a shop or bank entrance
constexpr int32 StreetMaxParked=6;
bool StreetGround(UWorld* World,FVector& P,const AActor* Ignore,float MaxStepUp){
 FHitResult Hit;FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureFoot),true,Ignore);
 FCollisionObjectQueryParams O;O.AddObjectTypesToQuery(ECC_WorldStatic);
 if(World->LineTraceSingleByObjectType(Hit,P+FVector(0,0,MaxStepUp),P-FVector(0,0,800),O,Q)&&Hit.ImpactNormal.Z>.5f){P.Z=Hit.ImpactPoint.Z;return true;}
 return false;
}
}

// ------------------------------------------------------------------ walker
ARuptureWalker::ARuptureWalker(){
 PrimaryActorTick.bCanEverTick=false;
 Root=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));SetRootComponent(Root);Root->SetMobility(EComponentMobility::Movable);
 Body=CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Body"));Body->SetupAttachment(Root);Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 Manny=CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Manny"));Manny->SetupAttachment(Root);Manny->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 Manny->SetHiddenInGame(true);Manny->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
 Arm=CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));Arm->SetupAttachment(Root);Arm->SetUsingAbsoluteRotation(true);
 Arm->TargetArmLength=330;Arm->TargetOffset=FVector(0,0,150);Arm->bDoCollisionTest=true;Arm->ProbeSize=14;
 Arm->bEnableCameraLag=true;Arm->CameraLagSpeed=14;
 Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));Camera->SetupAttachment(Arm,USpringArmComponent::SocketName);Camera->FieldOfView=78;
 MuzzleFlash=CreateDefaultSubobject<UPointLightComponent>(TEXT("Muzzle"));MuzzleFlash->SetupAttachment(Root);
 MuzzleFlash->SetRelativeLocation(FVector(60,25,140));MuzzleFlash->SetIntensityUnits(ELightUnits::Lumens);MuzzleFlash->SetIntensity(0.f);
 MuzzleFlash->SetAttenuationRadius(900.f);MuzzleFlash->SetLightColor(FLinearColor(1,.75f,.35f));MuzzleFlash->SetCastShadows(false);
}
void ARuptureWalker::Setup(USkeletalMesh* Mesh,float ModelYawOffset){
 Model=Mesh;YawOffset=ModelYawOffset;
 // Unreal mannequin (engine template content copied to Content/Characters); old rig otherwise.
 if(USkeletalMesh* Manikin=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"))){
  Manny->SetSkeletalMeshAsset(Manikin);Manny->SetAnimInstanceClass(URuptureWalkerAnim::StaticClass());
  Manny->SetRelativeRotation(FRotator(0,-90.f,0));Manny->SetHiddenInGame(false);Body->SetHiddenInGame(true);bManny=true;
  UE_LOG(LogTemp,Display,TEXT("Rupture: player on foot uses the Unreal mannequin"));
 }else if(Mesh){Body->SetSkeletalMesh(Mesh);Body->SetRelativeRotation(FRotator(0,YawOffset,0));}
 Yaw=GetActorRotation().Yaw;Arm->SetWorldRotation(FRotator(Pitch,Yaw,0));
}
void ARuptureWalker::Look(float X,float Y,float Dt){
 if(bLying)return;
 LookIdle=FMath::Abs(X)>.01f||FMath::Abs(Y)>.01f?0.f:LookIdle+Dt;
 Yaw=FMath::UnwindDegrees(Yaw+X*110.f*Dt);Pitch=FMath::Clamp(Pitch+Y*70.f*Dt,-65.f,35.f);
 Arm->SetWorldRotation(FRotator(Pitch,Yaw,0));
}
FVector ARuptureWalker::AimDirection()const{return Camera->GetForwardVector();}
FVector ARuptureWalker::MuzzleLocation()const{return GunParts.Num()>0?GunTip:GetActorLocation()+GetActorForwardVector()*55.f+GetActorRightVector()*22.f+FVector(0,0,140);}
void ARuptureWalker::SetDead(bool bDead){
 bLying=bDead;Speed=0;
 Body->SetRelativeRotation(bDead?FRotator(0,YawOffset,90):FRotator(0,YawOffset,0));
 Body->SetRelativeLocation(bDead?FVector(0,0,18):FVector::ZeroVector);
}
float ARuptureWalker::Walk(float Forward,float Right,bool bSprint,bool bAim,float Dt){
 UWorld* World=GetWorld();if(!World||bLying)return 0.f;
 const FVector Fwd=FRotator(0,Yaw,0).Vector(),Side=FRotator(0,Yaw+90.f,0).Vector();
 FVector Wish=Fwd*Forward+Side*Right;const float Input=FMath::Min(1.f,float(Wish.Size2D()));
 Wish=Wish.GetSafeNormal2D();
 // S alone walks backwards, still facing where the camera looks.
 const bool bBackpedal=Forward<-.3f&&FMath::Abs(Right)<.3f;
 bAimInput=bAim;AimHold=FMath::Max(0.f,AimHold-Dt);bAimPose=GunKind>=0&&(bAim||AimHold>0.f);
 // Mannequin speeds match its captured walk (~1.7 m/s) and jog (~4.7 m/s).
 const float Max=bManny?(bAim?150.f:bBackpedal?140.f:bSprint?470.f:175.f):(bAim?190.f:bBackpedal?200.f:bSprint?680.f:310.f);
 Speed=FMath::FInterpConstantTo(Speed,Max*Input,Dt,Input>0?1400.f:2200.f);
 // Face the movement, or the camera while aiming.
 const float WantYaw=(bAimPose||bBackpedal)?Yaw:(Input>.05f?Wish.Rotation().Yaw:GetActorRotation().Yaw);
 SetActorRotation(FMath::RInterpTo(GetActorRotation(),FRotator(0,WantYaw,0),Dt,bAim?20.f:9.f));
 // GTA-style camera: once the mouse is left alone, it swings back behind the walker
 // (not when walking back towards the camera, which would spin the walker round).
 if(!bAim&&!bBackpedal&&Input>.05f&&LookIdle>.25f){
  const float Behind=GetActorRotation().Yaw;
  Yaw=FMath::UnwindDegrees(Yaw+FMath::FindDeltaAngleDegrees(Yaw,Behind)*FMath::Min(1.f,Dt*(bSprint?5.f:4.f)));
  Arm->SetWorldRotation(FRotator(Pitch,Yaw,0));
 }
 Arm->TargetArmLength=FMath::FInterpTo(Arm->TargetArmLength,bAim?170.f:ArmLength,Dt,10.f);
 Arm->SocketOffset=FMath::VInterpTo(Arm->SocketOffset,bAim?FVector(0,60,10):FVector::ZeroVector,Dt,10.f);
 MoveWorld=Wish*Speed*(Input>.05f?1.f:0.f);
 if(Speed>1.f&&Input>.05f){
  const FVector From=GetActorLocation();
  FVector Delta=Wish*Speed*Dt;
  // Walls, cars and buildings stop the walker; slide along them.
  FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureWalk),false,this);
  FCollisionObjectQueryParams O;O.AddObjectTypesToQuery(ECC_WorldStatic);O.AddObjectTypesToQuery(ECC_WorldDynamic);O.AddObjectTypesToQuery(ECC_PhysicsBody);O.AddObjectTypesToQuery(ECC_Vehicle);
  const FVector Chest(0,0,95);
  for(int32 Try=0;Try<2;++Try){
   FHitResult Hit;
   if(!World->SweepSingleByObjectType(Hit,From+Chest,From+Chest+Delta,FQuat::Identity,O,FCollisionShape::MakeSphere(32.f),Q))break;
   if(Try==1){Delta=FVector::ZeroVector;break;}
   const FVector N=FVector(Hit.ImpactNormal.X,Hit.ImpactNormal.Y,0).GetSafeNormal();
   Delta=FVector::VectorPlaneProject(Delta,N)*.9f;
  }
  FVector To=From+Delta;
  if(!Delta.IsNearlyZero()){
   if(StreetGround(World,To,this,70.f))SetActorLocation(To);
   else{FVector Far=To;if(RuptureRoadGround(World,Far,this)&&Far.Z<From.Z+70.f)SetActorLocation(Far);}
  }
 }else{
  FVector P=GetActorLocation();if(StreetGround(World,P,this,70.f))SetActorLocation(P);
 }
 Animate(Dt);
 return SpeedKmh();
}
namespace {
int32 StreetBone(const FReferenceSkeleton& Ref,const TCHAR* Name){
 int32 I=Ref.FindBoneIndex(FName(Name));
 if(I==INDEX_NONE){FString Alt(Name);Alt.ReplaceInline(TEXT("."),TEXT("_"));I=Ref.FindBoneIndex(FName(*Alt));}
 return I;
}
void StreetComponentPose(const FReferenceSkeleton& Ref,const TArray<FTransform>& Local,TArray<FTransform>& Out){
 Out.SetNum(Local.Num());
 for(int32 J=0;J<Local.Num();++J){const int32 P=Ref.GetParentIndex(J);Out[J]=P>=0?Local[J]*Out[P]:Local[J];}
}
// Two-bone arm: points the upper arm and forearm so the wrist reaches Target, elbow bent downwards.
void StreetReach(const FReferenceSkeleton& Ref,const TArray<FTransform>& RefComp,TArray<FTransform>& Local,int32 Upper,int32 Fore,int32 Hand,const FVector& Target,const FVector& Down){
 if(Upper==INDEX_NONE||Fore==INDEX_NONE||Hand==INDEX_NONE)return;
 const FVector S=RefComp[Upper].GetLocation(),E0=RefComp[Fore].GetLocation(),W0=RefComp[Hand].GetLocation();
 const double L1=FVector::Dist(S,E0),L2=FVector::Dist(E0,W0);if(L1<1||L2<1)return;
 FVector ToT=Target-S;double D=FMath::Clamp(ToT.Size(),FMath::Abs(L1-L2)+1.,L1+L2-.5);const FVector Dir=ToT.GetSafeNormal();
 const double CosA=FMath::Clamp((L1*L1+D*D-L2*L2)/(2*L1*D),-1.,1.);const double A=FMath::Acos(CosA);
 FVector Axis=FVector::CrossProduct(Dir,Down).GetSafeNormal();if(Axis.IsNearlyZero())Axis=FVector::CrossProduct(Dir,FVector::RightVector).GetSafeNormal();
 const FVector UpperDir=Dir.RotateAngleAxisRad(A,Axis).GetSafeNormal();
 const FVector Elbow=S+UpperDir*L1;const FVector ForeDir=(S+Dir*D-Elbow).GetSafeNormal();
 const FQuat ParentRot=RefComp[Ref.GetParentIndex(Upper)].GetRotation();
 const FQuat UpperComp=FQuat::FindBetweenNormals((E0-S).GetSafeNormal(),UpperDir)*RefComp[Upper].GetRotation();
 const FQuat ForeComp=FQuat::FindBetweenNormals((W0-E0).GetSafeNormal(),ForeDir)*RefComp[Fore].GetRotation();
 Local[Upper].SetRotation((ParentRot.Inverse()*UpperComp).GetNormalized());
 Local[Fore].SetRotation((UpperComp.Inverse()*ForeComp).GetNormalized());
}
}
void ARuptureWalker::SetWeapon(int32 Kind,UStaticMesh* Cube,UMaterialInterface* Material){
 if(Kind==GunKind&&GunParts.Num()>0)return;
 for(UStaticMeshComponent* C:GunParts)if(C)C->DestroyComponent();
 GunParts.Reset();GunLocal.Reset();GunKind=Kind;
 if(Kind<0||!Cube)return;
 // Real weapons from Unreal's own weapon pack (Content/Weapons), held by the mannequin's HandGrip_R
 // socket they were made for. The shotgun uses the rifle model until a shotgun model is added.
 bRealGun=false;
 if(bManny){
  auto Load=[](const TCHAR* P){return Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(),nullptr,P,nullptr,LOAD_NoWarn|LOAD_Quiet));};
  UStaticMesh* Rifle=Load(TEXT("/Game/Weapons/Rifle/Meshes/SM_Rifle.SM_Rifle"));
  UStaticMesh* Shotgun=Kind==1?Load(TEXT("/Game/Weapons/Shotgun/SM_Shotgun.SM_Shotgun")):nullptr;
  UStaticMesh* Real=Kind==0?Load(TEXT("/Game/Weapons/Pistol/Meshes/SM_Pistol.SM_Pistol")):Shotgun?Shotgun:Rifle;
  if(Real){
   UStaticMeshComponent* C=NewObject<UStaticMeshComponent>(this);C->SetStaticMesh(Real);
   C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetCastShadow(true);
   C->SetupAttachment(Manny,TEXT("HandGrip_R"));C->RegisterComponent();
   if(Shotgun&&Rifle){
    // The pump shotgun is our own model (Tools/make-shotgun.py): turn it into the rifle's frame,
    // found from the bounds (barrel = longest axis towards the muzzle, up = height axis).
    auto Frame=[](const FBox& B,FVector& Fwd,FVector& Up){
     const FVector E=B.GetExtent(),C=B.GetCenter();
     const int32 L=E.X>=E.Y&&E.X>=E.Z?0:E.Y>=E.Z?1:2;
     int32 H=-1;for(int32 A=0;A<3;++A)if(A!=L&&(H<0||E[A]>E[H]))H=A;
     Fwd=FVector::ZeroVector;Fwd[L]=FMath::Abs(B.Max[L])>=FMath::Abs(B.Min[L])?1.:-1.;
     Up=FVector::ZeroVector;Up[H]=C[H]>=0?1.:-1.;
    };
    FVector RF,RU,SF,SU;Frame(Rifle->GetBoundingBox(),RF,RU);Frame(Shotgun->GetBoundingBox(),SF,SU);
    const FMatrix ToRifle=FRotationMatrix::MakeFromXZ(RF,RU),FromShotgun=FRotationMatrix::MakeFromXZ(SF,SU);
    C->SetRelativeRotation((FromShotgun.GetTransposed()*ToRifle).Rotator());
   }else if(Kind==1)C->SetRelativeScale3D(FVector(1.,1.15,1.15));
   GunParts.Add(C);GunLocal.Add(FTransform::Identity);bRealGun=true;
   // Barrel: the longest horizontal axis of the model.
   const FBox B=Real->GetBoundingBox();const FVector E=B.GetExtent();
   GunAxis=E.X>=E.Y&&E.X>=E.Z?FVector::ForwardVector:E.Y>=E.Z?FVector::RightVector:FVector::UpVector;GunReach=FMath::Max3(E.X,E.Y,E.Z)+FMath::Abs(FVector::DotProduct(B.GetCenter(),GunAxis));
   GunLength=GunReach;
   return;
  }
 }
 // Boxes in centimetres: X forward from the grip, Z up. Engine cube is 100 cm.
 auto Part=[&](FVector Centre,FVector Size,FLinearColor Color){
  UStaticMeshComponent* C=NewObject<UStaticMeshComponent>(this);C->SetupAttachment(Root);C->SetStaticMesh(Cube);
  C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetCastShadow(true);C->SetUsingAbsoluteLocation(true);C->SetUsingAbsoluteRotation(true);C->SetUsingAbsoluteScale(true);
  if(Material){UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Material,C);M->SetVectorParameterValue(TEXT("Color"),Color);C->SetMaterial(0,M);}
  C->RegisterComponent();GunParts.Add(C);GunLocal.Add(FTransform(FQuat::Identity,Centre,Size/100.));
 };
 const FLinearColor Steel(.035f,.035f,.04f),Wood(.22f,.11f,.05f),Polymer(.06f,.065f,.06f);
 if(Kind==0){ // 9 mm pistol
  Part(FVector(7,0,4),FVector(19,3,3.6f),Steel);Part(FVector(1,0,-3),FVector(3.4f,2.8f,10),Polymer);Part(FVector(5,0,-1),FVector(4,1,2),Steel);GunLength=17;
 }else if(Kind==1){ // pump shotgun
  Part(FVector(28,0,4),FVector(62,3,3),Steel);Part(FVector(22,0,1),FVector(20,4,4.5f),Wood);Part(FVector(-10,0,0),FVector(16,4,7),Steel);Part(FVector(-30,0,-4),FVector(26,4,10),Wood);GunLength=59;
 }else{ // assault rifle
  Part(FVector(22,0,4),FVector(40,3,3),Steel);Part(FVector(0,0,3),FVector(30,5,8),Polymer);Part(FVector(3,0,-9),FVector(5,3,14),Steel);Part(FVector(-24,0,0),FVector(22,4,10),Polymer);Part(FVector(-6,0,10),FVector(14,2,3),Steel);GunLength=42;
 }
}
void ARuptureWalker::OnShot(){Recoil=1.f;AimHold=1.2f;ShotAge=0.f;}
void ARuptureWalker::PlaceGun(const FVector& Hand,const FVector& Fwd,const FVector& Up){
 const FQuat GunRot=FRotationMatrix::MakeFromXZ(Fwd,Up).ToQuat();
 const FTransform Gun(GunRot,Hand+Fwd*3.f);
 for(int32 I=0;I<GunParts.Num();++I)GunParts[I]->SetWorldTransform(GunLocal[I]*Gun);
 GunTip=Gun.TransformPosition(FVector(GunLength+2.f,0,4));
 MuzzleFlash->SetWorldLocation(GunTip);
}
void ARuptureWalker::PoseArms(const TArray<FTransform>& Base,TArray<FTransform>& Local){
 const FReferenceSkeleton& Ref=Model->GetRefSkeleton();
 const int32 UR=StreetBone(Ref,TEXT("UpperArm.N")),FR=StreetBone(Ref,TEXT("Forearm.N")),HR=StreetBone(Ref,TEXT("Hand.N"));
 const int32 UL=StreetBone(Ref,TEXT("UpperArm.P")),FL=StreetBone(Ref,TEXT("Forearm.P")),HL=StreetBone(Ref,TEXT("Hand.P"));
 if(UR==INDEX_NONE)return;
 TArray<FTransform> RefComp;StreetComponentPose(Ref,Base,RefComp);
 const FTransform& C2W=Body->GetComponentTransform();
 FVector Aim=C2W.InverseTransformVectorNoScale(AimDirection()).GetSafeNormal();
 const FVector Down=C2W.InverseTransformVectorNoScale(FVector::DownVector).GetSafeNormal();
 // Recoil: the barrel kicks up.
 const FVector Side=FVector::CrossProduct(Aim,Down).GetSafeNormal();
 Aim=Aim.RotateAngleAxis(-Recoil*(GunKind==1?14.f:GunKind==2?5.f:9.f),Side).GetSafeNormal();
 const FVector Shoulder=RefComp[UR].GetLocation();
 const double Reach=FVector::Dist(Shoulder,RefComp[FR].GetLocation())+FVector::Dist(RefComp[FR].GetLocation(),RefComp[HR].GetLocation());
 // Pistol: arm stretched towards the target. Long guns: held at the chest, left hand under the barrel.
 const FVector Chest=(Shoulder+RefComp[UL==INDEX_NONE?UR:UL].GetLocation())*.5f;
 FVector RightHand=GunKind==0?Shoulder+Aim*Reach*.93f:Chest+(Shoulder-Chest)*.55f+Aim*Reach*.42f+Down*8.f;
 RightHand-=Aim*Recoil*(GunKind==0?4.f:7.f);
 StreetReach(Ref,RefComp,Local,UR,FR,HR,RightHand,Down);
 if(UL!=INDEX_NONE)StreetReach(Ref,RefComp,Local,UL,FL,HL,GunKind==0?RightHand+Down*2.f:RightHand+Aim*(GunLength*.55f)-Down*2.f,Down);
}
void ARuptureWalker::Animate(float Dt){
 ShotAge+=Dt;Recoil=FMath::Max(0.f,Recoil-Dt*9.f);
 if(bManny){
  if(URuptureWalkerAnim* Anim=Cast<URuptureWalkerAnim>(Manny->GetAnimInstance())){
   Anim->Speed=MoveWorld.Size2D();
   Anim->MoveDir=FVector2D(FVector::DotProduct(MoveWorld.GetSafeNormal2D(),GetActorForwardVector()),FVector::DotProduct(MoveWorld.GetSafeNormal2D(),GetActorRightVector()));
   if(Anim->Speed<1.f)Anim->MoveDir=FVector2D(1,0);
   Anim->Weapon=GunKind;Anim->bAim=bAimInput;Anim->ShotAge=ShotAge;
   // Spine follows the aim: pitch from the chest to what the camera looks at.
   const FTransform& MC=Manny->GetComponentTransform();
   Anim->BodyForward=MC.InverseTransformVectorNoScale(GetActorForwardVector());Anim->BodyUp=MC.InverseTransformVectorNoScale(FVector::UpVector);
   FHitResult Hit;FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureAimPitch),true,this);
   const FVector Eye=Camera->GetComponentLocation();FVector Target=Eye+AimDirection()*8000.f;
   if(GetWorld()->LineTraceSingleByChannel(Hit,Eye+AimDirection()*200.f,Target,ECC_Visibility,Q))Target=Hit.ImpactPoint;
   Anim->AimPitch=(Target-(GetActorLocation()+FVector(0,0,140))).Rotation().Pitch;
  }
  if(bRealGun&&GunParts.Num()>0){
   // The gun follows the hand; the muzzle is the end of the barrel that points where we aim.
   const FTransform& G=GunParts[0]->GetComponentTransform();const FVector Axis=G.TransformVectorNoScale(GunAxis);
   const double Sign=FVector::DotProduct(Axis,bAimPose?AimDirection():GetActorForwardVector())>=0?1.:-1.;
   GunTip=G.GetLocation()+Axis*Sign*GunReach*G.GetScale3D().X;MuzzleFlash->SetWorldLocation(GunTip);
  }else if(GunParts.Num()>0){
   const FVector Hand=Manny->GetSocketLocation(TEXT("hand_r"));
   FVector Fwd;
   if(bAimPose){Fwd=AimDirection();const FVector S=FVector::CrossProduct(Fwd,FVector::UpVector).GetSafeNormal();Fwd=Fwd.RotateAngleAxis(-Recoil*(GunKind==1?12.f:GunKind==2?4.f:8.f),S);}
   else Fwd=(Hand-Manny->GetSocketLocation(TEXT("lowerarm_r"))).GetSafeNormal();
   PlaceGun(Hand,Fwd,bAimPose?FVector::UpVector:GetActorForwardVector());
  }
  return;
 }
 if(!Model||bLying)return;
 const FReferenceSkeleton& Ref=Model->GetRefSkeleton();const TArray<FTransform>& Base=Ref.GetRefBonePose();
 if(Body->BoneSpaceTransforms.Num()!=Base.Num())return;
 // Stride: cadence and amplitude follow the speed smoothly (walk ~1.8 steps/s, sprint ~2.8).
 const float Target=FMath::Clamp(Speed/310.f,0.f,2.2f);
 GaitAmp=FMath::FInterpTo(GaitAmp,Target,Dt,6.f);
 const float Cadence=Speed>1.f?FMath::Lerp(5.6f,8.8f,FMath::Clamp((Speed-150.f)/530.f,0.f,1.f)):0.f;
 WalkPhase=FMath::Fmod(WalkPhase+Dt*Cadence,2.f*PI);
 const float Amp=FMath::Min(GaitAmp,1.f),Run=FMath::Clamp(GaitAmp-1.f,0.f,1.f);
 TArray<FTransform> Local=Base;
 if(GaitAmp>.02f){
  TArray<FTransform> Pose;StreetComponentPose(Ref,Base,Pose);
  const FVector Side=FRotator(0,-YawOffset,0).RotateVector(FVector::RightVector);
  const FVector Up=FVector::UpVector;
  auto Turn=[&](int32 J,const FVector& CompAxis,double Degrees){
   const FVector Axis=Pose[J].GetRotation().UnrotateVector(CompAxis).GetSafeNormal();
   Local[J].SetRotation((Local[J].GetRotation()*FQuat(Axis,FMath::DegreesToRadians(Degrees))).GetNormalized());
  };
  for(int32 J=0;J<Base.Num();++J){
   const FString Name=Ref.GetBoneName(J).ToString();const bool Right=Name.EndsWith(TEXT(".N"))||Name.EndsWith(TEXT("_N"));
   const double P=WalkPhase+(Right?0.:PI);const double Swing=FMath::Sin(P);
   if(Name.StartsWith(TEXT("Thigh")))Turn(J,Side,Swing*(22.*Amp+12.*Run));
   // Knee bends while the leg swings forward, nearly straight under load.
   else if(Name.StartsWith(TEXT("Shin")))Turn(J,Side,FMath::Max(0.,FMath::Sin(P-.6*PI))*(38.*Amp+40.*Run)+4.*Amp);
   else if(Name.StartsWith(TEXT("Foot")))Turn(J,Side,-FMath::Max(0.,-FMath::Sin(P+.3))*12.*Amp);
   else if(Name.StartsWith(TEXT("UpperArm")))Turn(J,Side,-Swing*(16.*Amp+20.*Run));
   else if(Name.StartsWith(TEXT("Forearm")))Turn(J,Side,-(10.*Amp+45.*Run)-FMath::Max(0.,-Swing)*10.*Amp);
   else if(Name==TEXT("Spine")){Turn(J,Up,FMath::Sin(WalkPhase)*4.*Amp);Turn(J,Side,-(3.*Amp+7.*Run));}
   else if(Name==TEXT("Pelvis"))Turn(J,Up,-FMath::Sin(WalkPhase)*5.*Amp);
  }
 }
 // Body bob: lowest when a foot lands (twice per stride).
 Body->SetRelativeLocation(FVector(0,0,-FMath::Abs(FMath::Cos(WalkPhase))*(1.5f*Amp+2.5f*Run)));
 if(bAimPose&&GunKind>=0)PoseArms(Base,Local);
 Body->BoneSpaceTransforms=Local;Body->MarkRefreshTransformDirty();
 // Gun in the right hand, barrel along the aim (raised) or along the forearm (lowered).
 if(GunParts.Num()>0){
  const int32 HR=StreetBone(Ref,TEXT("Hand.N")),FR=StreetBone(Ref,TEXT("Forearm.N"));
  if(HR!=INDEX_NONE&&FR!=INDEX_NONE){
   TArray<FTransform> Comp;StreetComponentPose(Ref,Local,Comp);
   const FTransform& C2W=Body->GetComponentTransform();
   const FVector Hand=C2W.TransformPosition(Comp[HR].GetLocation());
   FVector Fwd=bAimPose?AimDirection():C2W.TransformVectorNoScale(Comp[HR].GetLocation()-Comp[FR].GetLocation()).GetSafeNormal();
   if(bAimPose){const FVector S=FVector::CrossProduct(Fwd,FVector::UpVector).GetSafeNormal();Fwd=Fwd.RotateAngleAxis(-Recoil*(GunKind==1?14.f:GunKind==2?5.f:9.f),S);}
   const FQuat GunRot=FRotationMatrix::MakeFromXZ(Fwd,bAimPose?FVector::UpVector:GetActorForwardVector()).ToQuat();
   const FTransform Gun(GunRot,Hand+Fwd*3.f);
   for(int32 I=0;I<GunParts.Num();++I)GunParts[I]->SetWorldTransform(GunLocal[I]*Gun);
   GunTip=Gun.TransformPosition(FVector(GunLength+2.f,0,4));
   MuzzleFlash->SetWorldLocation(GunTip);
  }
 }
}
// ------------------------------------------------------------------ traffic hooks
AActor* ARuptureTraffic::NearestCar(const FVector& P,float MaxDist,int32& OutModel,bool& bHasDriver)const{
 AActor* Best=nullptr;float BestD=MaxDist;
 for(const FAgent& A:Agents){
  AActor* Actor=A.Actor.Get();if(!Actor||A.bPedestrian)continue;
  const float D=FVector::Dist(Actor->GetActorLocation(),P);
  if(D<BestD){BestD=D;Best=Actor;OutModel=A.Model;bHasDriver=!A.bCrashed;}
 }
 return Best;
}
void ARuptureTraffic::TakeCar(AActor* Car,bool bEjectDriver){
 for(FAgent& A:Agents)if(A.Actor.Get()==Car){
  const FVector Door=Car->GetActorLocation()-Car->GetActorRightVector()*150.f;
  if(bEjectDriver){
   // The driver gets out and runs away from the player.
   const FVector Away=(-Car->GetActorRightVector()+Car->GetActorForwardVector()*.4f).GetSafeNormal2D();
   SpawnRunner(Door,Door+Away*5500.f);
  }
  Car->Destroy();A.Actor=nullptr;break;
 }
}
AActor* ARuptureTraffic::SpawnRunner(const FVector& From,const FVector& To){
 LoadPedestrians();if(!HumanModel&&PedMeshes.IsEmpty())return nullptr;
 FVector P=From;if(!Ground(P,nullptr))return nullptr;
 FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 AActor* A=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),P,FRotator(0,(To-From).Rotation().Yaw,0),Params);if(!A)return nullptr;
 UBoxComponent* Root=NewObject<UBoxComponent>(A);A->SetRootComponent(Root);Root->InitBoxExtent(FVector(20,20,80));Root->SetMobility(EComponentMobility::Movable);Root->SetCollisionProfileName(TEXT("NoCollision"));A->AddInstanceComponent(Root);Root->RegisterComponent();
 A->SetActorLocationAndRotation(P,FRotator(0,(To-From).Rotation().Yaw,0));
 AddHuman(A,Root);
 FAgent Agent;Agent.Actor=A;Agent.bPedestrian=true;Agent.bFlee=true;Agent.Speed=420.f;
 Agent.Path.Points={P,To};Agent.Path.RouteId=FString::Printf(TEXT("runner_%d"),FMath::Rand());
 Agents.Add(MoveTemp(Agent));
 return A;
}
bool ARuptureTraffic::ShootPedestrian(const FVector& Start,const FVector& End,FVector& OutHit){
 int32 Best=INDEX_NONE;float BestT=2.f;
 const FVector Ray=End-Start;const float Len=FMath::Max(1.f,float(Ray.Size()));
 for(int32 I=0;I<Agents.Num();++I){
  const FAgent& A=Agents[I];AActor* Actor=A.Actor.Get();if(!Actor||!A.bPedestrian||A.bDead)continue;
  const FVector Feet=Actor->GetActorLocation(),Head=Feet+FVector(0,0,175);
  FVector OnRay,OnBody;FMath::SegmentDistToSegment(Start,End,Feet,Head,OnRay,OnBody);
  if(FVector::Dist(OnRay,OnBody)>38.f)continue;
  const float T=FVector::Dist(Start,OnRay)/Len;
  if(T<BestT){BestT=T;Best=I;OutHit=OnRay;}
 }
 if(Best==INDEX_NONE)return false;
 FAgent& A=Agents[Best];A.bDead=true;A.Speed=0;A.Wait=0;
 if(AActor* Actor=A.Actor.Get())if(USkeletalMeshComponent* Body=Actor->FindComponentByClass<USkeletalMeshComponent>()){
  if(URuptureWalkerAnim* Anim=Cast<URuptureWalkerAnim>(Body->GetAnimInstance())){Anim->bDead=true;Anim->Speed=0.f;}
 }else if(AActor* Old=A.Actor.Get())if(UPoseableMeshComponent* Human=Old->FindComponentByClass<UPoseableMeshComponent>()){
  Human->SetRelativeRotation(FRotator(0,ModelYawOffset,90));Human->SetRelativeLocation(FVector(0,0,18));
 }
 Panic(OutHit,4500.f);
 return true;
}
void ARuptureTraffic::Panic(const FVector& Where,float Radius){
 for(FAgent& A:Agents){
  AActor* Actor=A.Actor.Get();if(!Actor||!A.bPedestrian||A.bDead||A.bFlee)continue;
  const FVector P=Actor->GetActorLocation();if(FVector::Dist2D(P,Where)>Radius)continue;
  const FVector Away=(P-Where).GetSafeNormal2D();
  A.bFlee=true;A.Path.Points={P,P+(Away.IsNearlyZero()?Actor->GetActorForwardVector():Away)*6000.f};A.Segment=0;A.Along=0;
 }
}
int32 ARuptureTraffic::CountPedestriansNear(const FVector& Where,float Radius)const{
 int32 N=0;for(const FAgent& A:Agents)if(A.Actor.IsValid()&&A.bPedestrian&&!A.bDead&&FVector::Dist2D(A.Actor->GetActorLocation(),Where)<Radius)++N;return N;
}

void ARuptureTraffic::LoadPedestrians(){
 if(bPedLoaded)return;bPedLoaded=true;
 const TCHAR* Paths[]={TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"),TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple")};
 for(const TCHAR* P:Paths)if(USkeletalMesh* M=LoadObject<USkeletalMesh>(nullptr,P))PedMeshes.Add(M);
 UE_LOG(LogTemp,Display,TEXT("Rupture: %d mannequin bodies for pedestrians"),PedMeshes.Num());
}
USceneComponent* ARuptureTraffic::AddHuman(AActor* A,USceneComponent* Root){
 LoadPedestrians();
 if(PedMeshes.Num()>0){
  USkeletalMeshComponent* H=NewObject<USkeletalMeshComponent>(A);H->SetupAttachment(Root);
  H->SetSkeletalMeshAsset(PedMeshes[FMath::RandRange(0,PedMeshes.Num()-1)]);H->SetAnimInstanceClass(URuptureWalkerAnim::StaticClass());
  // Varied build: height 1.60 to 1.95 m, thinner or wider.
  const float Height=FMath::FRandRange(.9f,1.08f),Width=FMath::FRandRange(.92f,1.12f);
  H->SetRelativeRotation(FRotator(0,-90.f,0));H->SetRelativeScale3D(FVector(Width,Width,1.f)*Height);
  H->SetCollisionEnabled(ECollisionEnabled::NoCollision);H->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
  A->AddInstanceComponent(H);H->RegisterComponent();
  return H;
 }
 UPoseableMeshComponent* Human=NewObject<UPoseableMeshComponent>(A);Human->SetupAttachment(Root);Human->SetSkeletalMesh(HumanModel);Human->SetRelativeRotation(FRotator(0,ModelYawOffset,0));Human->SetCollisionEnabled(ECollisionEnabled::NoCollision);A->AddInstanceComponent(Human);Human->RegisterComponent();
 return Human;
}

// ------------------------------------------------------------------ street
ARuptureStreet::ARuptureStreet(){
 PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickGroup=TG_PostPhysics;
 SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
 Tracer=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tracer"));Tracer->SetupAttachment(GetRootComponent());
 Tracer->SetCollisionEnabled(ECollisionEnabled::NoCollision);Tracer->SetCastShadow(false);Tracer->SetHiddenInGame(true);Tracer->SetUsingAbsoluteLocation(true);Tracer->SetUsingAbsoluteRotation(true);Tracer->SetUsingAbsoluteScale(true);
 // Weapons sold in the gun shops. Damage against 100 health; ammo packs are bought separately.
 auto Add=[this](const TCHAR* Name,int32 Price,int32 Damage,int32 Pellets,int32 Clip,int32 AmmoPrice,int32 Calibre,float Range,float Spread,float Interval,bool bAuto){
  FWeapon W;W.Name=Name;W.Price=Price;W.Damage=Damage;W.Pellets=Pellets;W.Clip=Clip;W.AmmoPrice=AmmoPrice;W.Calibre=Calibre;W.Range=Range;W.Spread=Spread;W.Interval=Interval;W.bAuto=bAuto;Weapons.Add(W);
 };
 Add(TEXT("Pistolet 9 mm"),1500,40,1,15,150,0,6000.f,.8f,.28f,false);
 Add(TEXT("Fusil à pompe"),4500,22,8,8,300,1,2600.f,5.f,.9f,false);
 Add(TEXT("Fusil d'assaut"),12000,30,1,30,500,2,9000.f,1.6f,.11f,true);
}
void ARuptureStreet::BeginPlay(){
 Super::BeginPlay();
 URuptureSynth* Synth=nullptr;ShotAudio=RuptureMakeSynthSound(this,URuptureSynth::Gunshot,false,Synth);ShotSynth=Synth;
 if(ShotSynth)ShotSynth->Volume=.85f;
 LoadWeapons();
}
void ARuptureStreet::Init(ARuptureDrivePawn* InPawn){
 Pawn=InPawn;
 if(Pawn&&Pawn->GetCubeMesh())Tracer->SetStaticMesh(Pawn->GetCubeMesh());
 if(Pawn&&Pawn->GetBeaconMaterial()){
  UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Pawn->GetBeaconMaterial(),this);
  M->SetVectorParameterValue(TEXT("Color"),FLinearColor(1.f,.85f,.4f));Tracer->SetMaterial(0,M);
 }
}
int32 ARuptureStreet::Money()const{const ARuptureCareer* C=Pawn?Pawn->GetCareer():nullptr;return C?C->GetMoney():0;}
bool ARuptureStreet::Spend(int32 Price){
 ARuptureCareer* C=Pawn?Pawn->GetCareer():nullptr;if(!C||C->GetMoney()<Price)return false;
 C->AddMoney(-Price);return true;
}
void ARuptureStreet::Earn(int32 Amount,const FString& Why){
 if(ARuptureCareer* C=Pawn?Pawn->GetCareer():nullptr){C->AddMoney(Amount);Say(FString::Printf(TEXT("%s  +%s"),*Why,*StreetEuros(Amount)),2.5f);}
}
void ARuptureStreet::Crime(int32 Stars,const FString& Why){if(ARuptureCareer* C=Pawn?Pawn->GetCareer():nullptr)C->ReportCrime(Stars,Why);}

// Owned weapons and ammunition: Saved/Rupture/street.txt, "w=0,2" and "a=0:45,2:120".
void ARuptureStreet::LoadWeapons(){
 FString Text;if(!FFileHelper::LoadFileToString(Text,*(FPaths::ProjectSavedDir()/TEXT("Rupture/street.txt"))))return;
 TArray<FString> Lines;Text.ParseIntoArrayLines(Lines);
 for(const FString& L:Lines){
  FString Key,Value;if(!L.Split(TEXT("="),&Key,&Value))continue;
  TArray<FString> Items;Value.ParseIntoArray(Items,TEXT(","));
  for(const FString& It:Items){
   if(Key==TEXT("w")){const int32 W=FCString::Atoi(*It);if(Weapons.IsValidIndex(W))Owned.AddUnique(W);}
   else if(Key==TEXT("a")){FString A,B;if(It.Split(TEXT(":"),&A,&B))Ammo.Add(FCString::Atoi(*A),FCString::Atoi(*B));}
  }
 }
 if(Owned.Num()>0)Current=Owned[0];
}
void ARuptureStreet::SaveWeapons()const{
 FString W,A;
 for(int32 I:Owned)W+=FString::Printf(TEXT("%s%d"),W.IsEmpty()?TEXT(""):TEXT(","),I);
 for(const auto& P:Ammo)A+=FString::Printf(TEXT("%s%d:%d"),A.IsEmpty()?TEXT(""):TEXT(","),P.Key,P.Value);
 FFileHelper::SaveStringToFile(FString::Printf(TEXT("w=%s\na=%s\n"),*W,*A),*(FPaths::ProjectSavedDir()/TEXT("Rupture/street.txt")));
}

// One bank per town of the region, a gun shop in every third town.
void ARuptureStreet::PlaceSites(){
 ARuptureRegion* Region=Pawn?Pawn->GetRegion():nullptr;
 if(bSitesPlaced||!Region||Region->GetDestinations().Num()==0)return;
 const TArray<FRuptureDestination>& Towns=Region->GetDestinations();
 for(int32 I=0;I<Towns.Num();++I){
  const FRuptureDestination& T=Towns[I];
  const FVector Right=FRotator(0,T.Yaw+90.f,0).Vector();
  FSite Bank;Bank.bBank=true;Bank.Town=T.Name;Bank.Name=FString::Printf(TEXT("Banque - %s"),*T.Name);Bank.Where=T.Position+Right*1600.f;Sites.Add(Bank);
  if(I%3==0){FSite Gun;Gun.Town=T.Name;Gun.Name=FString::Printf(TEXT("Armurerie - %s"),*T.Name);Gun.Where=T.Position-Right*1600.f+FRotator(0,T.Yaw,0).Vector()*2500.f;Sites.Add(Gun);}
 }
 bSitesPlaced=true;
 UE_LOG(LogTemp,Display,TEXT("Rupture: street placed %d banks and gun shops"),Sites.Num());
}
int32 ARuptureStreet::NearestSite(float MaxCm)const{
 if(!Walker)return INDEX_NONE;
 int32 Best=INDEX_NONE;float BestD=MaxCm;
 for(int32 I=0;I<Sites.Num();++I){const float D=FVector::Dist2D(Sites[I].Where,Walker->GetActorLocation());if(D<BestD){BestD=D;Best=I;}}
 return Best;
}

void ARuptureStreet::SpawnParked(const FTransform& Where,int32 Model){
 ARuptureTraffic* Traffic=Pawn?Pawn->GetTraffic():nullptr;if(!Traffic||!Traffic->GetModel(Model))return;
 FVector P=Where.GetLocation();if(!RuptureRoadGround(GetWorld(),P,Pawn))return;P.Z+=70.f;
 FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 AActor* A=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),P,FRotator(0,Where.Rotator().Yaw,0),Params);if(!A)return;
 UBoxComponent* Box=NewObject<UBoxComponent>(A);A->SetRootComponent(Box);Box->InitBoxExtent(FVector(202,85,28));Box->SetMobility(EComponentMobility::Movable);Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));A->AddInstanceComponent(Box);Box->RegisterComponent();
 A->SetActorLocationAndRotation(P,FRotator(0,Where.Rotator().Yaw,0));
 UStaticMeshComponent* Car=NewObject<UStaticMeshComponent>(A);Car->SetupAttachment(Box);A->AddInstanceComponent(Car);Car->RegisterComponent();
 RuptureFitCar(Car,Traffic->GetModel(Model),-70,Traffic->ModelYawOffset);
 FParked Entry;Entry.Actor=A;Entry.Model=Model;Parked.Add(Entry);
 Parked.RemoveAll([](const FParked& E){return !E.Actor.IsValid();});
 while(Parked.Num()>StreetMaxParked){if(AActor* Old=Parked[0].Actor.Get())Old->Destroy();Parked.RemoveAt(0);}
}
AActor* ARuptureStreet::NearestParked(const FVector& P,float MaxCm,int32& OutModel,int32& OutIndex)const{
 AActor* Best=nullptr;float BestD=MaxCm;
 for(int32 I=0;I<Parked.Num();++I){AActor* A=Parked[I].Actor.Get();if(!A)continue;const float D=FVector::Dist(A->GetActorLocation(),P);if(D<BestD){BestD=D;Best=A;OutModel=Parked[I].Model;OutIndex=I;}}
 return Best;
}

bool ARuptureStreet::TryExitCar(){
 if(!Pawn||Walker)return false;
 ARuptureCareer* Career=Pawn->GetCareer();ARuptureTraffic* Traffic=Pawn->GetTraffic();
 if(Pawn->IsLoading()||Pawn->IsInShowroom()||Pawn->IsDrowning()||Pawn->IsMenuOpen())return false;
 if(Career&&(Career->LocksPlayer()||Career->IsCinematic()||Career->IsRacing()||Career->IsInGarage())){Say(TEXT("Impossible de descendre pendant une course"));return false;}
 if(Pawn->SpeedKmh()>10.f){Say(TEXT("Arrête-toi pour descendre"),1.5f);return false;}
 if(!Traffic||!Traffic->HumanModel){Say(TEXT("Modèle de personnage introuvable"));return false;}
 // Driver's door: left side of the car.
 FVector Door=Pawn->GetActorLocation()-Pawn->GetActorRightVector()*190.f;
 if(!StreetGround(GetWorld(),Door,Pawn,250.f)&&!RuptureRoadGround(GetWorld(),Door,Pawn)){Say(TEXT("Pas de place pour descendre ici"));return false;}
 FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 Walker=GetWorld()->SpawnActor<ARuptureWalker>(ARuptureWalker::StaticClass(),Door,FRotator(0,Pawn->GetActorRotation().Yaw,0),Params);
 if(!Walker)return false;
 Walker->Setup(Traffic->HumanModel,Traffic->ModelYawOffset);
 EquipWalker();
 if(APlayerController* PC=GetWorld()->GetFirstPlayerController())PC->SetViewTargetWithBlend(Walker,.45f,VTBlend_Cubic);
 UE_LOG(LogTemp,Display,TEXT("Rupture: player on foot at %s"),*Door.ToCompactString());
 return true;
}
void ARuptureStreet::ReturnToCar(){
 if(!Walker)return;
 bShopOpen=false;RobSite=-1;bTrigger=false;SaveWeapons();
 Walker->Destroy();Walker=nullptr;
 if(APlayerController* PC=GetWorld()->GetFirstPlayerController())if(Pawn&&PC->GetViewTarget()!=Pawn)PC->SetViewTargetWithBlend(Pawn,.4f,VTBlend_Cubic);
}
bool ARuptureStreet::TryEnterCar(){
 if(!Pawn||!Walker||bShopOpen)return false;
 const FVector P=Walker->GetActorLocation();
 // Own car first.
 if(FVector::Dist(P,Pawn->GetActorLocation())<StreetEnterRadius){ReturnToCar();return true;}
 ARuptureTraffic* Traffic=Pawn->GetTraffic();
 int32 Model=0,ParkedIndex=INDEX_NONE;bool bDriver=false;
 AActor* Car=Traffic?Traffic->NearestCar(P,StreetEnterRadius,Model,bDriver):nullptr;
 bool bParkedCar=false;
 if(!Car){Car=NearestParked(P,StreetEnterRadius,Model,ParkedIndex);bParkedCar=Car!=nullptr;}
 if(!Car){Say(TEXT("Aucune voiture à portée"),1.5f);return false;}
 const FTransform Target(FRotator(0,Car->GetActorRotation().Yaw,0),Car->GetActorLocation());
 // The car the player leaves stays parked where it is.
 SpawnParked(Pawn->GetActorTransform(),Pawn->GetCarIndex());
 const FString Name=Traffic&&Traffic->CarNames.IsValidIndex(Model)?Traffic->CarNames[Model]:FString();
 if(bParkedCar){Car->Destroy();if(Parked.IsValidIndex(ParkedIndex))Parked.RemoveAt(ParkedIndex);}
 else Traffic->TakeCar(Car,bDriver);
 Pawn->SwapIntoCar(Target,Model);
 ReturnToCar();
 // Witnesses: a driver thrown out calls the police more often than a broken window.
 ARuptureCareer* Career=Pawn->GetCareer();
 const bool bCopsNear=Career&&Career->NearestCopCm(P)<15000.f;
 const int32 Witnesses=Traffic?Traffic->CountPedestriansNear(P,3000.f):0;
 if(!bParkedCar&&bDriver){
  Say(TEXT("Voiture volée - le conducteur s'enfuit"));
  if(bCopsNear||FMath::FRand()<.35f+.1f*Witnesses)Crime(1,TEXT("Vol de voiture signalé"));
 }else if(bParkedCar){
  Say(TEXT("Tu reprends la voiture garée"),2.f);
 }else{
  Say(TEXT("Voiture accidentée récupérée"),2.f);
  if(bCopsNear)Crime(1,TEXT("Vol de voiture"));
 }
 UE_LOG(LogTemp,Display,TEXT("Rupture: player took car %d (%s)"),Model,*Name);
 return true;
}

void ARuptureStreet::EquipWalker(){
 if(Walker&&Pawn)Walker->SetWeapon(Weapons.IsValidIndex(Current)?Weapons[Current].Calibre:-1,Pawn->GetCubeMesh(),Pawn->GetBeaconMaterial());
}
void ARuptureStreet::NextWeapon(){
 if(!Walker||Owned.Num()==0)return;
 const int32 I=Owned.Find(Current);Current=Owned[(I+1)%Owned.Num()];
 EquipWalker();Say(Weapons[Current].Name,1.2f);
}
void ARuptureStreet::Fire(bool bPressed){
 bTrigger=bPressed&&Walker!=nullptr;
 if(!bPressed||!Walker||bShopOpen)return;
 if(Current<0){Say(TEXT("Pas d'arme - achète-en une à l'armurerie"),2.f);return;}
 if(FireCooldown<=0)Shoot();
}
void ARuptureStreet::Shoot(){
 if(!Walker||!Weapons.IsValidIndex(Current))return;
 const FWeapon& W=Weapons[Current];
 int32& Left=Ammo.FindOrAdd(Current);
 if(Left<=0){Say(TEXT("Plus de munitions - passe à l'armurerie"),1.5f);bTrigger=false;return;}
 --Left;FireCooldown=W.Interval;if(Left%10==0)SaveWeapons();
 if(ShotSynth){ShotSynth->Calibre=W.Calibre;ShotSynth->Shots.fetch_add(1);}
 Walker->OnShot();Walker->MuzzleFlash->SetIntensity(60000.f);TracerClock=.06f;
 const FVector Eye=Walker->Camera->GetComponentLocation(),Dir=Walker->AimDirection(),Muzzle=Walker->MuzzleLocation();
 ARuptureTraffic* Traffic=Pawn->GetTraffic();ARuptureCareer* Career=Pawn->GetCareer();
 FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureShot),true,Walker);Q.AddIgnoredActor(Pawn);
 int32 Kills=0;bool bCop=false;FVector Impact=Eye+Dir*W.Range;
 for(int32 Pellet=0;Pellet<W.Pellets;++Pellet){
  const FVector Ray=FMath::VRandCone(Dir,FMath::DegreesToRadians(W.Spread));
  FVector End=Eye+Ray*W.Range;FHitResult Hit;
  if(GetWorld()->LineTraceSingleByChannel(Hit,Eye,End,ECC_Visibility,Q))End=Hit.ImpactPoint;
  FVector Body;
  if(Traffic&&Traffic->ShootPedestrian(Eye,End,Body)){++Kills;End=Body;}
  else if(Career&&Career->ShootCop(Eye,End,W.Damage,Body)){bCop=true;End=Body;}
  if(Pellet==0)Impact=End;
 }
 // Tracer from the muzzle to the first impact.
 const FVector Span=Impact-Muzzle;const float Len=Span.Size();
 if(Len>10.f){Tracer->SetWorldLocationAndRotation(Muzzle+Span*.5f,Span.Rotation());Tracer->SetWorldScale3D(FVector(Len/100.f,.015f,.015f));Tracer->SetHiddenInGame(false);}
 // Gunfire in town brings the police.
 const FVector P=Walker->GetActorLocation();
 if(Traffic)Traffic->Panic(P,5000.f);
 if(Kills>0){
  for(int32 K=0;K<Kills;++K)Earn(FMath::RandRange(20,180),TEXT("Portefeuille"));
  Crime(2,TEXT("Agression d'un passant"));
 }else if(bCop){
  Crime(3,TEXT("Tir sur la police"));
 }else if((Traffic&&Traffic->CountPedestriansNear(P,5000.f)>0)||(Career&&Career->NearestCopCm(P)<10000.f)){
  Crime(1,TEXT("Coups de feu signalés"));
 }
}

bool ARuptureStreet::Interact(){
 if(!Walker)return false;
 if(bShopOpen)return true;
 PlaceSites();
 const int32 S=NearestSite(StreetSiteRadius);if(S==INDEX_NONE)return false;
 FSite& Site=Sites[S];
 if(!Site.bBank){bShopOpen=true;ShopRow=0;ShopSite=S;ShopOpenedFrame=GFrameCounter;return true;}
 if(RobSite!=INDEX_NONE)return true;
 if(Current<0){Say(TEXT("Il te faut une arme pour braquer la banque"));return true;}
 if(Site.Cooldown>0){Say(TEXT("Cette banque vient d'être braquée, reviens plus tard"));return true;}
 RobSite=S;RobClock=0;
 Say(TEXT("BRAQUAGE ! Reste au comptoir pendant que le coffre s'ouvre"),4.f);
 Crime(2,TEXT("Braquage de banque en cours"));
 return true;
}
bool ARuptureStreet::HandleUI(int32 Key){
 if(!bShopOpen)return false;
 const int32 Rows=Weapons.Num()+1;
 if(Key==0)ShopRow=(ShopRow+Rows-1)%Rows;
 else if(Key==1)ShopRow=(ShopRow+1)%Rows;
 else if(Key==5)bShopOpen=false;
 else if(Key==4){
  if(GFrameCounter==ShopOpenedFrame)return true;
  if(ShopRow>=Weapons.Num()){bShopOpen=false;return true;}
  const FWeapon& W=Weapons[ShopRow];
  if(!Owned.Contains(ShopRow)){
   if(!Spend(W.Price)){Say(TEXT("Pas assez d'argent"),1.5f);return true;}
   Owned.Add(ShopRow);Ammo.FindOrAdd(ShopRow)+=W.Clip*3;Current=ShopRow;EquipWalker();
   Say(FString::Printf(TEXT("%s acheté"),*W.Name));
  }else{
   if(!Spend(W.AmmoPrice)){Say(TEXT("Pas assez d'argent"),1.5f);return true;}
   Ammo.FindOrAdd(ShopRow)+=W.Clip*4;Say(TEXT("Munitions achetées"),1.5f);
  }
  SaveWeapons();
 }
 return true;
}
void ARuptureStreet::TickRobbery(float Dt){
 if(RobSite==INDEX_NONE||!Walker)return;
 FSite& Site=Sites[RobSite];
 if(FVector::Dist2D(Site.Where,Walker->GetActorLocation())>1400.f){RobSite=-1;Say(TEXT("Braquage raté - tu as quitté la banque"));return;}
 RobClock+=Dt;
 if(RobClock>=12.f){
  const int32 Loot=FMath::RandRange(6000,15000);
  Earn(Loot,TEXT("BRAQUAGE RÉUSSI"));
  Crime(4,TEXT("Braquage de banque"));
  Site.Cooldown=600.f;RobSite=-1;
  if(Pawn&&Pawn->GetTraffic())Pawn->GetTraffic()->Panic(Site.Where,6000.f);
 }
}
void ARuptureStreet::TickDanger(float Dt){
 ARuptureCareer* Career=Pawn?Pawn->GetCareer():nullptr;
 if(!Walker||!Career)return;
 HurtClock=FMath::Max(0.f,HurtClock-Dt);
 // From three stars, officers shoot at a player on foot within 25 m.
 if(Career->GetHeat()>=3&&Career->NearestCopCm(Walker->GetActorLocation())<2500.f){
  RegenClock=0;
  if(FMath::FRand()<Dt*1.4f){Health-=FMath::RandRange(6,12);HurtClock=.35f;if(ShotSynth){ShotSynth->Calibre=0;ShotSynth->Shots.fetch_add(1);}}
 }else{
  RegenClock+=Dt;if(RegenClock>6.f)Health=FMath::Min(100.f,Health+Dt*5.f);
 }
 if(Health<=0)Wasted();
}
void ARuptureStreet::Wasted(){
 ARuptureCareer* Career=Pawn?Pawn->GetCareer():nullptr;
 const int32 Bill=FMath::Min(Money(),1000);
 if(Career){Career->AddMoney(-Bill);Career->Surrender();}
 Health=100;
 Say(FString::Printf(TEXT("HOSPITALISÉ - frais médicaux %s"),*StreetEuros(Bill)),5.f);
 ReturnToCar();
}

void ARuptureStreet::Tick(float Dt){
 Super::Tick(Dt);Dt=FMath::Min(Dt,.1f);
 if(!Pawn)return;
 MessageClock=FMath::Max(0.f,MessageClock-Dt);
 FireCooldown=FMath::Max(0.f,FireCooldown-Dt);
 for(FSite& S:Sites)S.Cooldown=FMath::Max(0.f,S.Cooldown-Dt);
 if(TracerClock>0){TracerClock-=Dt;if(TracerClock<=0){Tracer->SetHiddenInGame(true);if(Walker)Walker->MuzzleFlash->SetIntensity(0.f);}}
 if(!Pawn->IsLoading())PlaceSites();
 // Markers around the player (shops and banks), within 2.5 km.
 const FVector Focus=Pawn->PlayerLocation();
 ARuptureRegion* Region=Pawn->GetRegion();
 for(FSite& S:Sites){
  const float D=FVector::Dist2D(S.Where,Focus);
  if(D<250000.f&&!S.Beacon.IsValid()&&Region&&Region->IsPositionStreamed(S.Where)){
   FVector P=S.Where;
   if(RuptureRoadGround(GetWorld(),P,Pawn)){
    S.Where=P;
    FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if(ARuptureBeacon* B=GetWorld()->SpawnActor<ARuptureBeacon>(ARuptureBeacon::StaticClass(),P,FRotator::ZeroRotator,Params)){
     B->Setup(Pawn->GetBeaconMesh(),Pawn->GetBeaconMaterial(),S.bBank?FLinearColor(1,.78f,.1f):FLinearColor(1,.25f,.1f),3.f,1.2f);
     S.Beacon=B;
    }
   }
  }else if(D>300000.f&&S.Beacon.IsValid()){S.Beacon->Destroy();S.Beacon=nullptr;}
 }
 Prompt.Reset();
 if(!Walker){
  if(!Pawn->IsLoading()&&!Pawn->IsInShowroom()&&Pawn->SpeedKmh()<10.f)Prompt=TEXT("F / manette bas : descendre de la voiture");
  return;
 }
 // Back behind the wheel for races, cinematics and the garage.
 if(ARuptureCareer* Career=Pawn->GetCareer())if(Career->LocksPlayer()||Career->IsCinematic()||Career->IsInGarage()){ReturnToCar();return;}
 float Fwd=0,Right=0,LX=0,LY=0;bool bSprint=false,bAim=false;
 Pawn->GetFootInput(Fwd,Right,LX,LY,bSprint,bAim);
 if(bShopOpen){Fwd=Right=0;}
 Walker->Look(LX,LY,Dt);
 Walker->Walk(Fwd,Right,bSprint,bAim,Dt);
 if(bTrigger&&Weapons.IsValidIndex(Current)&&Weapons[Current].bAuto&&FireCooldown<=0)Shoot();
 TickRobbery(Dt);
 TickDanger(Dt);
 if(!Walker)return;
 // Contextual prompt.
 const FVector P=Walker->GetActorLocation();
 const int32 S=NearestSite(StreetSiteRadius);
 if(S!=INDEX_NONE)Prompt=Sites[S].bBank?FString::Printf(TEXT("E : braquer la %s"),*Sites[S].Name.ToLower()):FString::Printf(TEXT("E : entrer - %s"),*Sites[S].Name);
 else if(FVector::Dist(P,Pawn->GetActorLocation())<StreetEnterRadius)Prompt=TEXT("F / manette bas : monter dans ta voiture");
 else{
  int32 Model=0,Index=0;bool bDriver=false;
  if(Pawn->GetTraffic()&&Pawn->GetTraffic()->NearestCar(P,StreetEnterRadius,Model,bDriver))Prompt=bDriver?TEXT("F : voler la voiture (éjecter le conducteur)"):TEXT("F : prendre la voiture");
  else if(NearestParked(P,StreetEnterRadius,Model,Index))Prompt=TEXT("F : prendre la voiture garée");
 }
}

void ARuptureStreet::DrawHUD(AHUD* HUD,UCanvas* Canvas){
 if(!HUD||!Canvas||!GEngine)return;
 UFont* Big=GEngine->GetLargeFont();UFont* Small=GEngine->GetSmallFont();
 const float W=Canvas->ClipX,H=Canvas->ClipY;
 float TW=0,TH=0;
 if(!Prompt.IsEmpty()&&!bShopOpen){
  HUD->GetTextSize(Prompt,TW,TH,Big,1.15f);
  HUD->DrawRect(FLinearColor(0,0,0,.55f),(W-TW)*.5f-14,H*.62f-8,TW+28,TH+16);
  HUD->DrawText(Prompt,FLinearColor(.4f,1,.6f,1),(W-TW)*.5f,H*.62f,Big,1.15f);
 }
 if(MessageClock>0&&!Message.IsEmpty()){
  HUD->GetTextSize(Message,TW,TH,Big,1.3f);
  HUD->DrawText(Message,FLinearColor(1,.85f,.3f,1),(W-TW)*.5f,H*.22f,Big,1.3f);
 }
 if(!Walker)return;
 // Health, money, weapon: top right.
 const float X=W-330.f,Y=140.f;
 HUD->DrawRect(FLinearColor(0,0,0,.6f),X,Y,300,96);
 HUD->DrawText(TEXT("SANTÉ"),FLinearColor::White,X+12,Y+10,Small,1.f);
 HUD->DrawRect(FLinearColor(.25f,.05f,.05f,1),X+80,Y+14,205,10);
 HUD->DrawRect(Health>35?FLinearColor(.3f,.95f,.4f,1):FLinearColor(1,.25f,.2f,1),X+80,Y+14,205*FMath::Clamp(Health/100.f,0.f,1.f),10);
 HUD->DrawText(StreetEuros(Money()),FLinearColor(.45f,1,.55f,1),X+12,Y+34,Big,1.f);
 const FString Gun=Weapons.IsValidIndex(Current)?FString::Printf(TEXT("%s   %d"),*Weapons[Current].Name,Ammo.FindRef(Current)):TEXT("Mains nues");
 HUD->DrawText(Gun,FLinearColor::White,X+12,Y+68,Small,1.1f);
 if(HurtClock>0)HUD->DrawRect(FLinearColor(.8f,0,0,.25f*HurtClock/.35f),0,0,W,H);
 // Crosshair.
 if(Weapons.IsValidIndex(Current)){
  const float CX=W*.5f,CY=H*.5f;const FLinearColor C(1,1,1,.9f);
  HUD->DrawLine(CX-14,CY,CX-5,CY,C,2);HUD->DrawLine(CX+5,CY,CX+14,CY,C,2);HUD->DrawLine(CX,CY-14,CX,CY-5,C,2);HUD->DrawLine(CX,CY+5,CX,CY+14,C,2);
 }
 // Robbery progress.
 if(RobSite!=INDEX_NONE){
  const float BW=420,BX=(W-BW)*.5f,BY=H*.3f;
  HUD->DrawRect(FLinearColor(0,0,0,.7f),BX-12,BY-36,BW+24,64);
  HUD->DrawText(TEXT("OUVERTURE DU COFFRE"),FLinearColor(1,.8f,.2f,1),BX,BY-30,Small,1.2f);
  HUD->DrawRect(FLinearColor(.2f,.15f,.05f,1),BX,BY,BW,12);HUD->DrawRect(FLinearColor(1,.8f,.2f,1),BX,BY,BW*FMath::Min(1.f,RobClock/12.f),12);
 }
 // Gun shop.
 if(bShopOpen){
  const float PW=560,PX=(W-PW)*.5f,PY=H*.22f;
  HUD->DrawRect(FLinearColor(.02f,.025f,.035f,.94f),PX,PY,PW,120+Weapons.Num()*44.f);
  HUD->DrawText(Sites.IsValidIndex(ShopSite)?Sites[ShopSite].Name.ToUpper():FString(TEXT("ARMURERIE")),FLinearColor::White,PX+20,PY+16,Big,1.2f);
  HUD->DrawText(FString::Printf(TEXT("Ton argent : %s"),*StreetEuros(Money())),FLinearColor(.45f,1,.55f,1),PX+20,PY+50,Small,1.1f);
  for(int32 I=0;I<=Weapons.Num();++I){
   const float RY=PY+84+I*44.f;const bool bSel=I==ShopRow;
   if(bSel)HUD->DrawRect(FLinearColor(.9f,.3f,.1f,.35f),PX+10,RY-6,PW-20,36);
   if(I==Weapons.Num()){HUD->DrawText(TEXT("Quitter"),FLinearColor::White,PX+24,RY,Small,1.2f);continue;}
   const FWeapon& Wp=Weapons[I];const bool bOwned=Owned.Contains(I);
   HUD->DrawText(Wp.Name,FLinearColor::White,PX+24,RY,Small,1.2f);
   HUD->DrawText(bOwned?FString::Printf(TEXT("Munitions +%d : %s   (possédé, %d)"),Wp.Clip*4,*StreetEuros(Wp.AmmoPrice),Ammo.FindRef(I)):FString::Printf(TEXT("Acheter : %s"),*StreetEuros(Wp.Price)),
    bOwned?FLinearColor(.7f,.85f,1,1):FLinearColor(1,.8f,.35f,1),PX+250,RY,Small,1.1f);
  }
  HUD->DrawText(TEXT("Z/S : choisir    Entrée / E : acheter    Retour arrière : sortir"),FLinearColor(.7f,.75f,.8f,1),PX+20,PY+92+Weapons.Num()*44.f+30,Small,1.f);
 }
 HUD->DrawText(TEXT("Z/S/Q/D : marcher | Maj : courir | souris : regarder | clic droit : viser | clic gauche : tirer | molette : arme | F : voiture | E : interagir"),FLinearColor::White,30,H-50,Small,1);
}
