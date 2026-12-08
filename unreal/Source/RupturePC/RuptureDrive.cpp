#include "RuptureDrive.h"
#include "RHI.h"
#include "Misc/ConfigCacheIni.h"
#include "RuptureRegion.h"
#include "RuptureChaosTrial.h"
#include "RuptureCareer.h"
#include "RuptureAudio.h"
#include "RuptureStreet.h"
#include "RuptureWalkerAnim.h"
#include "Components/SpotLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/InputComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "MaterialShared.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "Components/SceneComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Engine/World.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "EngineUtils.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace {
// Defaults (FRuptureCarSpec) are the E87 116i automatic, BMW's September 2010 technical data.
constexpr double ReverseRatio=3.403,DrivetrainEfficiency=.88;
constexpr double ShiftDuration=.21;
constexpr double WheelMountZ=-5.,SpringRestCm=84.,SpringRayCm=100.,SpringRate=21500.;
constexpr double RigRideHeightCm=73.;
const FName WheelBones[]={TEXT("Wheel_FL"),TEXT("Wheel_FR"),TEXT("Wheel_RL"),TEXT("Wheel_RR")};
FVector WheelMount(const FTransform& Pose,int32 Wheel){
 return Pose.TransformPosition(FVector(Wheel<2?137:-137,(Wheel%2)?74:-74,WheelMountZ));
}
void FitCar(UStaticMeshComponent* Mesh,UStaticMesh* Asset,float Bottom,float YawOffset){
 if(!Asset)return;
 bool bHasTransparentMaterial=false;
 for(const FStaticMaterial& Slot:Asset->GetStaticMaterials()){
  if(Slot.MaterialInterface&&IsTranslucentBlendMode(Slot.MaterialInterface->GetBlendMode())){
   bHasTransparentMaterial=true;break;
  }
 }
 Mesh->SetForceDisableNanite(bHasTransparentMaterial);
 Mesh->SetStaticMesh(Asset);Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 const FBox Box=Asset->GetBoundingBox();const FVector Extent=Box.GetSize();
 // The existing BMW/VW library faces -X. The traffic models face +Z in the source glTF.
 const FRotator Rotation(0,Extent.X>Extent.Y?180.f:YawOffset,0);
 const double Length=FMath::Max(Extent.X,Extent.Y);
 if(Length<1)return;
 const double Scale=FMath::Clamp(445.0/Length,.01,100.0);
 Mesh->SetRelativeRotation(Rotation);Mesh->SetRelativeScale3D(FVector(Scale));
 const FVector Center=Rotation.RotateVector(FVector(Box.GetCenter().X,Box.GetCenter().Y,Box.Min.Z)*Scale);
 Mesh->SetRelativeLocation(FVector(-Center.X,-Center.Y,Bottom-Center.Z));
}
bool RoadGround(UWorld* World,FVector& Position,AActor* Ignore){
 FHitResult Hit;FCollisionQueryParams Params(SCENE_QUERY_STAT(RuptureGround),true,Ignore);
 FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_WorldStatic);
 const FVector A(Position.X,Position.Y,Position.Z+180000),B(Position.X,Position.Y,Position.Z-180000);
 if(!World->LineTraceSingleByObjectType(Hit,A,B,Objects,Params)||Hit.ImpactNormal.Z<.55)return false;
 Position.Z=Hit.ImpactPoint.Z;return true;
}
}
void RuptureFitCar(UStaticMeshComponent* Mesh,UStaticMesh* Asset,float Bottom,float YawOffset){FitCar(Mesh,Asset,Bottom,YawOffset);}
bool RuptureRoadGround(UWorld* World,FVector& Position,AActor* Ignore){return World&&RoadGround(World,Position,Ignore);}
FVector RupturePlayerFocus(const UWorld* World){
 const APlayerController* PC=World?World->GetFirstPlayerController():nullptr;const APawn* P=PC?PC->GetPawn():nullptr;
 if(const ARuptureDrivePawn* Car=Cast<ARuptureDrivePawn>(P))return Car->PlayerLocation();
 return P?P->GetActorLocation():FVector::ZeroVector;
}
// Inside a building: a wall through the car body, or a roof overhead with walls all around
// (a bridge has a deck above but open sides).
bool ARuptureDrivePawn::IsInsideObstacle()const{
 FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureInside),true,this);
 FCollisionObjectQueryParams O;O.AddObjectTypesToQuery(ECC_WorldStatic);
 const FVector P=GetActorLocation(),Centre=P+GetActorUpVector()*60.;
 if(GetWorld()->OverlapAnyTestByObjectType(Centre,GetActorQuat(),O,FCollisionShape::MakeBox(FVector(170,65,20)),Q))return true;
 FHitResult Hit;
 if(!GetWorld()->LineTraceSingleByObjectType(Hit,P+FVector(0,0,120),P+FVector(0,0,3000),O,Q))return false;
 int32 Walls=0;
 for(int32 I=0;I<8;++I){
  const FVector Dir=FRotator(0,I*45.f,0).Vector();
  if(GetWorld()->LineTraceSingleByObjectType(Hit,P+FVector(0,0,120),P+FVector(0,0,120)+Dir*4000.,O,Q))++Walls;
 }
 return Walls>=7;
}
// Nearest open road with traffic (nothing overhead), used to get out of a building.
bool ARuptureDrivePawn::NearestRoad(FTransform& Out)const{
 if(!Region)return false;
 TArray<FRupturePath> Paths;Region->GetNearbyTrafficPaths(GetActorLocation(),false,Paths);
 const FVector P=GetActorLocation();
 struct FCandidate{FVector Where;float Yaw;double D;};
 TArray<FCandidate> Candidates;
 for(const FRupturePath& Path:Paths)for(int32 I=0;I+1<Path.Points.Num();++I){
  const FVector A=Path.Points[I],B=Path.Points[I+1];const float Yaw=(B-A).Rotation().Yaw;
  const FVector C=FMath::ClosestPointOnSegment(P,A,B);
  Candidates.Add({C,Yaw,FVector::DistSquared2D(C,P)});
  Candidates.Add({A,Yaw,FVector::DistSquared2D(A,P)});
 }
 Candidates.Sort([](const FCandidate& X,const FCandidate& Y){return X.D<Y.D;});
 int32 Tested=0;
 for(const FCandidate& C:Candidates){
  if(C.D<FMath::Square(1500.))continue; // at least 15 m away from where the car is stuck
  if(++Tested>60)break;
  // The first surface seen from the sky must be the road itself: no roof, no building.
  FHitResult Hit;
  if(!Region->TraceDriveSurface(Hit,C.Where+FVector(0,0,30000),C.Where-FVector(0,0,30000),this))continue;
  if(!ARuptureRegion::IsRoadSurface(Hit.GetComponent()))continue;
  Out=FTransform(FRotator(0,C.Yaw,0),Hit.ImpactPoint+FVector(0,0,80));
  return true;
 }
 return false;
}
bool ARuptureDrivePawn::IsOnFoot()const{return Street&&Street->IsOnFoot();}
FVector ARuptureDrivePawn::PlayerLocation()const{return IsOnFoot()?Street->GetWalker()->GetActorLocation():GetActorLocation();}
float ARuptureDrivePawn::PlayerKmh()const{return IsOnFoot()?Street->GetWalker()->SpeedKmh():SpeedKmh();}
void ARuptureDrivePawn::SwapIntoCar(const FTransform& Where,int32 Model){
 FVector P=Where.GetLocation();if(RoadGround(GetWorld(),P,this))P.Z+=80.;else P.Z+=10.;
 SetActorLocationAndRotation(P,FRotator(0,Where.Rotator().Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 if(Chassis->IsSimulatingPhysics()){Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);}
 if(Traffic&&Traffic->CarModels.IsValidIndex(Model)&&Model!=CarIndex){CarIndex=Model;ApplyModel();}
 bHand=false;bParked=false;Recenter();
 LastSafeTransform=GetActorTransform();bHasSafeTransform=true;
}
void ARuptureDrivePawn::EnterExit(){
 if(bMenuOpen||!Street||!bDriveReady)return;
 if(IsOnFoot())Street->TryEnterCar();else Street->TryExitCar();
}
// Xbox D-pad down: get out / in. Ignored while a menu, the Blacklist board or a shop uses the D-pad.
void ARuptureDrivePawn::EnterExitPad(){
 if(bMenuOpen||(Career&&(Career->IsBoardOpen()||Career->IsInGarage()))||(Street&&Street->IsShopOpen()))return;
 EnterExit();
}
void ARuptureDrivePawn::FirePressed(){if(!bMenuOpen&&Street&&IsOnFoot())Street->Fire(true);}
void ARuptureDrivePawn::FireReleased(){if(Street)Street->Fire(false);}
void ARuptureDrivePawn::WeaponNext(){if(!bMenuOpen&&Street&&IsOnFoot())Street->NextWeapon();}
ARuptureDrivePawn::ARuptureDrivePawn(){
 PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickGroup=TG_PrePhysics;
 Chassis=CreateDefaultSubobject<UBoxComponent>(TEXT("Chassis"));SetRootComponent(Chassis);
 Chassis->InitBoxExtent(FVector(205,85,29));Chassis->SetCollisionProfileName(TEXT("PhysicsActor"));
 Chassis->SetLinearDamping(0.f);Chassis->SetAngularDamping(1.2f);Chassis->SetEnableGravity(false);
 // Continuous collision: at 200 km/h the car moves 1 m per frame and went through thin building walls.
 Chassis->SetUseCCD(true);
 Visual=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CarVisual"));Visual->SetupAttachment(Chassis);Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 AnimatedVisual=CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("AnimatedCarVisual"));
 AnimatedVisual->SetupAttachment(Chassis);AnimatedVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 AnimatedVisual->SetHiddenInGame(true);
 static ConstructorHelpers::FObjectFinder<UStaticMesh> Fallback(TEXT("/Engine/BasicShapes/Cube.Cube"));
 if(Fallback.Succeeded()){CubeMesh=Fallback.Object;Visual->SetStaticMesh(Fallback.Object);Visual->SetRelativeScale3D(FVector(4.1,1.75,.65));}
 // Career markers (event starts, checkpoints). Referenced here so they are cooked with the game.
 static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
 static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
 if(Cylinder.Succeeded())BeaconMesh=Cylinder.Object;
 static ConstructorHelpers::FObjectFinder<UTexture> White(TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
 if(White.Succeeded())WhiteTexture=White.Object;
 if(ShapeMaterial.Succeeded())BeaconMaterial=ShapeMaterial.Object;
 Arm=CreateDefaultSubobject<USpringArmComponent>(TEXT("Orbit"));Arm->SetupAttachment(Chassis);Arm->SetUsingAbsoluteRotation(true);
 Arm->TargetArmLength=620;Arm->TargetOffset=FVector(0,0,90);Arm->bDoCollisionTest=true;Arm->bEnableCameraLag=true;Arm->CameraLagSpeed=12;Arm->bEnableCameraRotationLag=true;Arm->CameraRotationLagSpeed=10;
 Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));Camera->SetupAttachment(Arm,USpringArmComponent::SocketName);Camera->FieldOfView=80;
 Cockpit=CreateDefaultSubobject<USceneComponent>(TEXT("Cockpit"));Cockpit->SetupAttachment(Chassis);
 WheelPivot=CreateDefaultSubobject<USceneComponent>(TEXT("SteeringWheel"));WheelPivot->SetupAttachment(Cockpit);
 CockpitCamera=CreateDefaultSubobject<UCameraComponent>(TEXT("CockpitCamera"));CockpitCamera->SetupAttachment(Chassis);
 CockpitCamera->FieldOfView=78;CockpitCamera->SetAutoActivate(false);
}
void ARuptureDrivePawn::BeginPlay(){
 Super::BeginPlay();
 AutoDetectGraphics();
 for(TActorIterator<ARuptureTraffic> It(GetWorld());It;++It){Traffic=*It;break;}
 for(TActorIterator<ARuptureRegion> It(GetWorld());It;++It){Region=*It;break;}
 SpawnAnchor=GetActorLocation();Respawn=GetActorTransform();
 bSmokeTest=FParse::Param(FCommandLine::Get(),TEXT("RuptureSmokeTest"));SmokeStart=FPlatformTime::Seconds();
 bSmokeWheels=bSmokeTest&&FParse::Param(FCommandLine::Get(),TEXT("RuptureSmokeWheels"));
 bSmokeGears=bSmokeTest&&FParse::Param(FCommandLine::Get(),TEXT("RuptureSmokeGears"));
 if(bSmokeTest)FParse::Value(FCommandLine::Get(),TEXT("RuptureSmokeSaveSlot="),SmokeSaveSlot);
 // No falling, accelerating or entering an unfinished map during initial streaming.
 Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
 Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 ApplyModel();Arm->SetWorldRotation(FRotator(Pitch,GetActorRotation().Yaw,0));
 UE_LOG(LogTemp,Display,TEXT("Rupture: waiting for startup ground, vehicles and region"));
 // Blacklist career; kept out of the automated driving test.
 if(!bSmokeTest){
  LoadCarCatalog();RefreshSpec();
  {URuptureSynth* Synth=nullptr;EngineAudio=RuptureMakeSynthSound(this,URuptureSynth::Engine,false,Synth);EngineSynth=Synth;}
  FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  Career=GetWorld()->SpawnActor<ARuptureCareer>(ARuptureCareer::StaticClass(),FTransform::Identity,P);
  // Street gameplay: on foot, stolen cars, weapons, banks.
  Street=GetWorld()->SpawnActor<ARuptureStreet>(ARuptureStreet::StaticClass(),FTransform::Identity,P);
  if(Street)Street->Init(this);
 }

}
void ARuptureDrivePawn::SetupPlayerInputComponent(UInputComponent* I){
 Super::SetupPlayerInputComponent(I);
 I->BindAxis("RuptureGas",this,&ARuptureDrivePawn::Gas);I->BindAxis("RuptureBrake",this,&ARuptureDrivePawn::Brake);I->BindAxis("RuptureSteer",this,&ARuptureDrivePawn::Steer);
 I->BindAxis("RuptureLookX",this,&ARuptureDrivePawn::OrbitX);I->BindAxis("RuptureLookY",this,&ARuptureDrivePawn::OrbitY);
 I->BindAction("RuptureHandbrake",IE_Pressed,this,&ARuptureDrivePawn::HandOn);I->BindAction("RuptureHandbrake",IE_Released,this,&ARuptureDrivePawn::HandOff);
 I->BindAction("RuptureReset",IE_Pressed,this,&ARuptureDrivePawn::Reset);I->BindAction("RuptureNextCar",IE_Pressed,this,&ARuptureDrivePawn::NextCar);I->BindAction("RuptureRecenter",IE_Pressed,this,&ARuptureDrivePawn::Recenter);I->BindAction("RuptureCameraView",IE_Pressed,this,&ARuptureDrivePawn::ToggleView);
 I->BindAction("RuptureDestination",IE_Pressed,this,&ARuptureDrivePawn::CycleDestination);
 I->BindAction("RuptureLights",IE_Pressed,this,&ARuptureDrivePawn::ToggleHeadlights);
 I->BindAction("RuptureTravel",IE_Pressed,this,&ARuptureDrivePawn::TravelToDestination);
 I->BindAction("RuptureEvent",IE_Pressed,this,&ARuptureDrivePawn::CareerEvent);
 I->BindAction("RuptureBlacklist",IE_Pressed,this,&ARuptureDrivePawn::CareerBoard);
 I->BindAction("RuptureUIUp",IE_Pressed,this,&ARuptureDrivePawn::UIUp).bExecuteWhenPaused=true;
 I->BindAction("RuptureUIDown",IE_Pressed,this,&ARuptureDrivePawn::UIDown).bExecuteWhenPaused=true;
 I->BindAction("RuptureUILeft",IE_Pressed,this,&ARuptureDrivePawn::UILeft).bExecuteWhenPaused=true;
 I->BindAction("RuptureUIRight",IE_Pressed,this,&ARuptureDrivePawn::UIRight).bExecuteWhenPaused=true;
 I->BindAction("RuptureUIConfirm",IE_Pressed,this,&ARuptureDrivePawn::UIConfirm);
 I->BindAction("RuptureUIBack",IE_Pressed,this,&ARuptureDrivePawn::UIBack);
 I->BindAction("RuptureMenu",IE_Pressed,this,&ARuptureDrivePawn::ToggleMenu).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityLow",IE_Pressed,this,&ARuptureDrivePawn::QualityLow).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityMedium",IE_Pressed,this,&ARuptureDrivePawn::QualityMedium).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityHigh",IE_Pressed,this,&ARuptureDrivePawn::QualityHigh).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityCycle",IE_Pressed,this,&ARuptureDrivePawn::CycleQuality).bExecuteWhenPaused=true;
 I->BindAction("RuptureSave",IE_Pressed,this,&ARuptureDrivePawn::SaveProgress).bExecuteWhenPaused=true;
 I->BindAction("RupturePhoto4K",IE_Pressed,this,&ARuptureDrivePawn::Photo4K).bExecuteWhenPaused=true;
 I->BindAction("RupturePhoto8K",IE_Pressed,this,&ARuptureDrivePawn::Photo8K).bExecuteWhenPaused=true;
 I->BindAction("RuptureQuit",IE_Pressed,this,&ARuptureDrivePawn::QuitGame).bExecuteWhenPaused=true;
 I->BindAction("RuptureVehicleOrSave",IE_Pressed,this,&ARuptureDrivePawn::VehicleOrSave).bExecuteWhenPaused=true;
 I->BindAction("RuptureResetOrQuit",IE_Pressed,this,&ARuptureDrivePawn::ResetOrQuit).bExecuteWhenPaused=true;
 // On foot.
 I->BindAxis("RuptureMoveForward",this,&ARuptureDrivePawn::MoveAxis);
 I->BindAction("RuptureEnterExit",IE_Pressed,this,&ARuptureDrivePawn::EnterExit);
 I->BindAction("RuptureEnterExitPad",IE_Pressed,this,&ARuptureDrivePawn::EnterExitPad).bExecuteWhenPaused=true;
 I->BindAction("RuptureFire",IE_Pressed,this,&ARuptureDrivePawn::FirePressed);
 I->BindAction("RuptureFire",IE_Released,this,&ARuptureDrivePawn::FireReleased);
 I->BindAction("RuptureAim",IE_Pressed,this,&ARuptureDrivePawn::AimOn);
 I->BindAction("RuptureAim",IE_Released,this,&ARuptureDrivePawn::AimOff);
 I->BindAction("RuptureSprint",IE_Pressed,this,&ARuptureDrivePawn::SprintOn);
 I->BindAction("RuptureSprint",IE_Released,this,&ARuptureDrivePawn::SprintOff);
 I->BindAction("RuptureWeapon",IE_Pressed,this,&ARuptureDrivePawn::WeaponNext);
}
float ARuptureDrivePawn::SpeedKmh()const{return Chassis->GetPhysicsLinearVelocity().Size2D()*.036f;}
FString ARuptureDrivePawn::GearLabel()const{return bReverseGear?TEXT("R"):bParked?TEXT("N"):FString::FromInt(ForwardGear);}
FVector ARuptureDrivePawn::DestinationPosition()const{
 return Region&&Region->GetDestinations().IsValidIndex(DestinationIndex)?Region->GetDestinations()[DestinationIndex].Position:FVector::ZeroVector;
}
FString ARuptureDrivePawn::VehicleName()const{return Traffic&&Traffic->CarNames.IsValidIndex(CarIndex)?Traffic->CarNames[CarIndex]:TEXT("Prototype");}
void ARuptureDrivePawn::ApplyModel(){
 if(!Traffic)return;
 USkeletalMesh* Mesh=Traffic->GetAnimatedModel(CarIndex);
 bHasWheelRig=false;
 if(Mesh){
  const FReferenceSkeleton& Skeleton=Mesh->GetRefSkeleton();
  const TArray<FTransform>& ReferencePose=Skeleton.GetRefBonePose();
  int32 ValidWheels=0;
  for(int32 I=0;I<4;++I){
   const int32 Index=Skeleton.FindBoneIndex(WheelBones[I]);
   if(Index==INDEX_NONE)continue;
   FTransform Rest=ReferencePose[Index];
   for(int32 Parent=Skeleton.GetParentIndex(Index);Parent!=INDEX_NONE;Parent=Skeleton.GetParentIndex(Parent))
    Rest*=ReferencePose[Parent];
   const double Radius=Rest.GetTranslation().Z+RigRideHeightCm;
   if(Radius<20.||Radius>50.||(Rest.GetTranslation().X>0.)!=(I<2))continue;
   VisualWheels[I]={Rest,Radius,0.,0.};
   ++ValidWheels;
  }
  bHasWheelRig=ValidWheels==4;
  if(!bHasWheelRig)UE_LOG(LogTemp,Warning,TEXT("Rupture: invalid wheel rig for %s (%d valid wheels)"),*VehicleName(),ValidWheels);
 }
 Visual->EmptyOverrideMaterials();AnimatedVisual->EmptyOverrideMaterials();
 AnimatedVisual->SetSkinnedAssetAndUpdate(bHasWheelRig?Mesh:nullptr);
 AnimatedVisual->SetHiddenInGame(!bHasWheelRig);
 Visual->SetHiddenInGame(bHasWheelRig);
 if(!bHasWheelRig)FitCar(Visual,Traffic->GetModel(CarIndex),-73,Traffic->ModelYawOffset);
 if(!bSmokeTest){RefreshSpec();ApplyPaint();}
 BuildCockpit();
 for(UMeshComponent* Body:{static_cast<UMeshComponent*>(Visual.Get()),static_cast<UMeshComponent*>(AnimatedVisual.Get())})
  if(Body)Body->SetOwnerNoSee(bCockpitView&&Body->GetMaterialIndex(TEXT("Glass"))==INDEX_NONE);
 PlaceCarLights();
}
void ARuptureDrivePawn::ToggleHeadlights(){
 if(IsOnFoot())return;
 bHeadlights=!bHeadlights;
 FlashMessage=bHeadlights?TEXT("Phares allumes"):TEXT("Phares eteints");FlashSeconds=1.5f;
}
void ARuptureDrivePawn::PlaceCarLights(){
 USceneComponent* Body=bHasWheelRig?static_cast<USceneComponent*>(AnimatedVisual.Get()):static_cast<USceneComponent*>(Visual.Get());
 if(!Body)return;
 // Bounds of the visible car in the pawn's frame.
 const FBox B=Body->CalcBounds(Body->GetRelativeTransform()).GetBox();
 if(!B.IsValid||B.GetSize().X<150.)return;
 const FVector S=B.GetSize();
 while(HeadBeams.Num()<2){
  USpotLightComponent* L=NewObject<USpotLightComponent>(this);L->SetupAttachment(GetRootComponent());
  L->SetIntensityUnits(ELightUnits::Lumens);L->SetLightColor(FLinearColor(1.f,.95f,.86f));L->SetAttenuationRadius(5500.f);
  L->SetInnerConeAngle(16.f);L->SetOuterConeAngle(34.f);L->SetCastShadows(false);L->SetSourceRadius(6.f);
  AddInstanceComponent(L);L->RegisterComponent();HeadBeams.Add(L);
 }
 while(RearLamps.Num()<3){
  UPointLightComponent* L=NewObject<UPointLightComponent>(this);L->SetupAttachment(GetRootComponent());
  L->SetIntensityUnits(ELightUnits::Lumens);L->SetAttenuationRadius(260.f);L->SetCastShadows(false);L->SetSourceRadius(4.f);
  AddInstanceComponent(L);L->RegisterComponent();RearLamps.Add(L);
 }
 const double Z=B.Min.Z+S.Z*.42,Side=S.Y*.5-28.;
 for(int32 I=0;I<2;++I){
  HeadBeams[I]->SetRelativeLocation(FVector(B.Max.X-8.,I?Side:-Side,Z));HeadBeams[I]->SetRelativeRotation(FRotator(-4.f,0,0));
  RearLamps[I]->SetRelativeLocation(FVector(B.Min.X-6.,I?Side:-Side,Z+4.));
 }
 RearLamps[2]->SetRelativeLocation(FVector(B.Min.X-6.,0,Z));
}
UStaticMeshComponent* ARuptureDrivePawn::CockpitPart(USceneComponent* Parent,UStaticMesh* Shape,const FVector& Where,const FVector& SizeCm,const FRotator& Rot,const FLinearColor& Color){
 UStaticMeshComponent* P=NewObject<UStaticMeshComponent>(this);P->SetupAttachment(Parent);P->SetStaticMesh(Shape);
 P->SetCollisionEnabled(ECollisionEnabled::NoCollision);P->SetCastShadow(false);
 P->SetRelativeLocation(Where);P->SetRelativeRotation(Rot);P->SetRelativeScale3D(SizeCm/100.);
 if(BeaconMaterial){UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(BeaconMaterial,P);M->SetVectorParameterValue(TEXT("Color"),Color);P->SetMaterial(0,M);}
 AddInstanceComponent(P);P->RegisterComponent();CockpitParts.Add(P);return P;
}
void ARuptureDrivePawn::BuildCockpit(){
 for(UStaticMeshComponent* P:CockpitParts)if(P)P->DestroyComponent();
 CockpitParts.Reset();
 if(!CubeMesh)return;
 // Cabin size from the visible car (chassis space: +X forward, +Y right, +Z up).
 // Measured on the static model (tight bounds); the skinned car's bounds are padded and put
 // the headliner above the real roof. The static mesh stays hidden when the wheel rig is shown.
 if(Traffic&&Traffic->GetModel(CarIndex))FitCar(Visual,Traffic->GetModel(CarIndex),-73,Traffic->ModelYawOffset);
 FBox B=Visual->GetStaticMesh()&&Visual->GetStaticMesh()!=CubeMesh?Visual->CalcBounds(Visual->GetRelativeTransform()).GetBox():FBox(ForceInit);
 if(!B.IsValid||B.GetSize().X<200.)B=FBox(FVector(-222,-92,-73),FVector(222,92,60));
 const FVector S=B.GetSize(),C=B.GetCenter();
 const double Half=S.Y*.5,Floor=B.Min.Z+S.Z*.22,Belt=B.Min.Z+S.Z*.62,Roof=B.Max.Z-6.;
 // Bounds include the mirrors: the cabin itself is narrower.
 const double Dash=C.X+S.X*.1,SeatX=Dash-26.-52.,DriverY=-Half*.38,Door=Half*.7;
 UStaticMesh* Cube=CubeMesh;UStaticMesh* Cyl=BeaconMesh?BeaconMesh.Get():CubeMesh.Get();
 const FLinearColor Dark(.025f,.025f,.028f),Trim(.06f,.06f,.065f),Leather(.045f,.03f,.025f),Metal(.35f,.35f,.37f);
 Cockpit->SetRelativeLocation(FVector::ZeroVector);
 // Dashboard, instrument binnacle and centre console.
 CockpitPart(Cockpit,Cube,FVector(Dash+10,0,Belt-8),FVector(40,Door*2,20),FRotator(-8,0,0),Dark);
 CockpitPart(Cockpit,Cube,FVector(Dash+2,DriverY,Belt+6),FVector(18,40,10),FRotator(-15,0,0),Trim);
 CockpitPart(Cockpit,Cube,FVector((Dash+SeatX)*.5,0,Floor+18),FVector(Dash-SeatX,22,26),FRotator::ZeroRotator,Trim);
 // Two front seats: cushion, backrest, headrest.
 for(const double Y:{DriverY,-DriverY}){
  CockpitPart(Cockpit,Cube,FVector(SeatX,Y,Floor+16),FVector(52,48,14),FRotator(4,0,0),Leather);
  CockpitPart(Cockpit,Cube,FVector(SeatX-30,Y,Floor+50),FVector(12,48,62),FRotator(-14,0,0),Leather);
  CockpitPart(Cockpit,Cube,FVector(SeatX-40,Y,Floor+92),FVector(10,26,18),FRotator(-10,0,0),Leather);
 }
 // Inner door panels, floor, headliner and firewall: the car shell is seen from inside.
 for(const double Y:{-Door,Door})CockpitPart(Cockpit,Cube,FVector(SeatX+15,Y,(Floor+Belt-8)*.5),FVector(S.X*.3,5,Belt-8-Floor),FRotator::ZeroRotator,Trim);
 CockpitPart(Cockpit,Cube,FVector(SeatX+15,0,Floor),FVector(S.X*.35,Door*2,4),FRotator::ZeroRotator,Dark);
 CockpitPart(Cockpit,Cube,FVector(SeatX-8,0,Roof-6),FVector(60,Door*1.6,2),FRotator::ZeroRotator,FLinearColor(.12f,.12f,.12f));
 CockpitPart(Cockpit,Cube,FVector(Dash+30,0,(Floor+Belt-10)*.5),FVector(4,Door*2,Belt-10-Floor),FRotator::ZeroRotator,Dark);
 // Steering wheel: rim made of segments around a hub, tilted towards the driver.
 const FVector WheelAt(Dash-26,DriverY,Belt-3);
 WheelPivot->SetRelativeLocation(WheelAt);WheelPivot->SetRelativeRotation(FRotator(-22,0,0));
 const double R=17.;
 // Short, nearly cubic segments: a closed ring whatever the rotation convention.
 for(int32 K=0;K<32;++K){
  const double A=K*2.*PI/32.;
  CockpitPart(WheelPivot,Cube,FVector(0,R*FMath::Cos(A),R*FMath::Sin(A)),FVector(3.,3.8,3.),FRotator(0,0,FMath::RadiansToDegrees(A)+90.),Leather);
 }
 CockpitPart(WheelPivot,Cyl,FVector(0,0,0),FVector(11,11,4),FRotator(90,0,0),Dark);
 for(const double A:{0.,180.,270.})CockpitPart(WheelPivot,Cube,FVector(0,R*.5*FMath::Cos(FMath::DegreesToRadians(A)),R*.5*FMath::Sin(FMath::DegreesToRadians(A))),FVector(2,R,2.5),FRotator(0,0,A),Metal);
 CockpitPart(Cockpit,Cyl,WheelAt+FVector(12,0,-4),FVector(5,5,26),FRotator(-70,0,0),Dark);
 // Gear lever.
 CockpitPart(Cockpit,Cyl,FVector(SeatX+30,0,Floor+38),FVector(3,3,18),FRotator::ZeroRotator,Metal);
 // Driver's eyes: behind the wheel, under the roof.
 EyeRest=FVector(SeatX-14,DriverY,FMath::Min(Roof-18.,Belt+27.));
 CockpitCamera->SetRelativeLocation(EyeRest);
}
void ARuptureDrivePawn::UpdateBrakeLights(){
 UMeshComponent* Mesh=bHasWheelRig?static_cast<UMeshComponent*>(AnimatedVisual.Get()):static_cast<UMeshComponent*>(Visual.Get());
 const int32 Slot=Mesh?Mesh->GetMaterialIndex(TEXT("TailLight")):INDEX_NONE;
 if(Slot==INDEX_NONE)BrakeLights=nullptr;
 else if(!BrakeLights||Mesh->GetMaterial(Slot)!=BrakeLights)BrakeLights=Mesh->CreateDynamicMaterialInstance(Slot);
 // Brake pedal (or reversing) lights them up properly.
 const bool bBrake=Reverse>.02f&&!bReverseGear,bBack=bReverseGear;
 if(BrakeLights)BrakeLights->SetScalarParameterValue(TEXT("Glow"),bBrake?40.f:bHeadlights?6.f:.8f);
 const bool bShow=!IsOnFoot();
 for(USpotLightComponent* L:HeadBeams)if(L){L->SetVisibility(bShow&&bHeadlights);L->SetIntensity(bHeadlights?2600.f:0.f);}
 for(int32 I=0;I<RearLamps.Num()&&I<2;++I)if(UPointLightComponent* L=RearLamps[I]){
  // Tail lamps with the headlights, much brighter on the brake.
  const float Lm=bBrake?180.f:bHeadlights?22.f:0.f;
  L->SetLightColor(FLinearColor(1.f,.02f,.01f));L->SetIntensity(Lm);L->SetVisibility(bShow&&Lm>0);
 }
 if(RearLamps.IsValidIndex(2))if(UPointLightComponent* L=RearLamps[2]){L->SetLightColor(FLinearColor::White);L->SetIntensity(bBack?150.f:0.f);L->SetVisibility(bShow&&bBack);}
}
void ARuptureDrivePawn::ToggleView(){
 if(IsOnFoot()||bMenuOpen||bShowroom)return;
 bCockpitView=!bCockpitView;CockpitYaw=CockpitPitch=0;
 // Cars without a see-through glass slot (older models): hide the shell from the driver's eyes,
 // so the dashboard, the wheel and the road stay visible.
 for(UMeshComponent* Body:{static_cast<UMeshComponent*>(Visual.Get()),static_cast<UMeshComponent*>(AnimatedVisual.Get())})
  if(Body)Body->SetOwnerNoSee(bCockpitView&&Body->GetMaterialIndex(TEXT("Glass"))==INDEX_NONE);
 CockpitCamera->SetActive(bCockpitView);Camera->SetActive(!bCockpitView);
 if(APlayerController* PC=Cast<APlayerController>(GetController()))PC->SetViewTarget(this);
}
void ARuptureDrivePawn::NextCar(){if(IsOnFoot()||(Career&&Career->IsBusy()))return;if(!bMenuOpen&&bDriveReady&&Traffic&&Traffic->CarModels.Num()>0&&SpeedKmh()<5){CarIndex=(CarIndex+1)%Traffic->CarModels.Num();ApplyModel();}}
void ARuptureDrivePawn::Reset(){
 if(bShowroom||IsOnFoot())return;
 if(bMenuOpen)return;
 // Cancel a pending trip first; otherwise recover at the latest validated ground position.
 // Back on the last road driven (within 500 m), otherwise the last safe spot: never inside a building.
 const bool bRoad=bHasRoadTransform&&FVector::Dist2D(LastRoadTransform.GetLocation(),GetActorLocation())<50000.;
 FTransform Target=bTravelPending?BeforeTravel:bRoad?LastRoadTransform:(bHasSafeTransform?LastSafeTransform:Respawn);
 // Back onto a real traffic lane, facing the right way, when there is one within 300 m.
 {FTransform Road;if(!bTravelPending&&NearestRoad(Road)&&FVector::Dist2D(Road.GetLocation(),GetActorLocation())<30000.)Target=Road;}
 bTravelPending=false;
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 SetActorLocationAndRotation(Target.GetLocation(),FRotator(0,Target.Rotator().Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 SpawnAnchor=GetActorLocation();bDriveReady=false;bLoadingError=false;bStreamGuard=false;
 LoadingSeconds=GroundStableSeconds=MissingGroundSeconds=SafeClock=0;
 if(Region)Region->RetryFailedSectors();
 Recenter();
}
void ARuptureDrivePawn::VehicleOrSave(){
 if(bMenuOpen)SaveProgress();else NextCar();
}
void ARuptureDrivePawn::ResetOrQuit(){
 if(bMenuOpen)QuitGame();else Reset();
}
void ARuptureDrivePawn::ToggleMenu(){
 if(bSmokeTest)return;
 bMenuOpen=!bMenuOpen;
 Throttle=Reverse=Steering=LookX=LookY=0;bHand=false;
 if(APlayerController* PC=Cast<APlayerController>(GetController()))PC->SetPause(bMenuOpen);
}
FString ARuptureDrivePawn::QualityLabel()const{
 const UGameUserSettings* S=GEngine?GEngine->GetGameUserSettings():nullptr;
 if(!S)return TEXT("Non disponible");
 const int32 L=S->GetOverallScalabilityLevel();
 static const TCHAR* Names[]={TEXT("Bas"),TEXT("Moyen"),TEXT("Eleve"),TEXT("Epique"),TEXT("Cinematique")};
 return L>=0&&L<5?Names[L]:TEXT("Personnalise");
}
void ARuptureDrivePawn::ApplyQuality(int32 L){
 if(bSmokeTest||!GEngine)return;
 UGameUserSettings* S=GEngine->GetGameUserSettings();if(!S)return;
 L=FMath::Clamp(L,0,4);
 S->SetOverallScalabilityLevel(L);
 // Keep source textures intact; change rendering resolution and quality at runtime.
 S->SetResolutionScaleValueEx(L==0?67.f:L==1?85.f:100.f);
 S->ApplySettings(false);S->SaveSettings();
 MenuStatus=TEXT("Profil graphique enregistre : ")+QualityLabel();
}
namespace{
const FIntPoint GResolutions[]={{1280,720},{1600,900},{1920,1080},{2560,1440},{3840,2160},{7680,4320}};
const float GScales[]={50.f,67.f,75.f,85.f,100.f,150.f,200.f,400.f};
const float GFps[]={30.f,60.f,120.f,144.f,0.f};
const TCHAR* GLevels[]={TEXT("Bas"),TEXT("Moyen"),TEXT("Eleve"),TEXT("Epique"),TEXT("Cinematique")};
const TCHAR* GTextures[]={TEXT("Basse (512)"),TEXT("Moyenne (1K)"),TEXT("Haute (2K)"),TEXT("Tres haute (4K)"),TEXT("Maximale (8K / source)")};
constexpr int32 GRows=11;
FString Level(int32 L){return L>=0&&L<5?GLevels[L]:TEXT("Personnalise");}
float ScaleValue(const UGameUserSettings* S){
 float N=1,V=100,Lo=0,Hi=100;S->GetResolutionScaleInformationEx(N,V,Lo,Hi);
 if(const IConsoleVariable* C=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))if(C->GetFloat()>100.5f)return C->GetFloat();
 return V;
}
void SetCVar(const TCHAR* Name,int32 V){if(IConsoleVariable* C=IConsoleManager::Get().FindConsoleVariable(Name))C->Set(V,ECVF_SetByGameSetting);}
}
void ARuptureDrivePawn::GetGraphicsRows(TArray<FString>& L,TArray<FString>& V)const{
 const UGameUserSettings* S=GEngine?GEngine->GetGameUserSettings():nullptr;if(!S)return;
 const FIntPoint R=S->GetScreenResolution();const EWindowMode::Type M=S->GetFullscreenMode();const float Fps=S->GetFrameRateLimit();
 L={TEXT("Preset"),TEXT("Resolution"),TEXT("Affichage"),TEXT("Echelle de rendu"),TEXT("Textures"),TEXT("Ombres"),TEXT("Distance d'affichage"),TEXT("Vegetation"),TEXT("Effets et post-traitement"),TEXT("Anticrenelage"),TEXT("Synchro verticale / limite d'images")};
 V={Level(S->GetOverallScalabilityLevel()),
  FString::Printf(TEXT("%d x %d%s"),R.X,R.Y,R.Y>=4320?TEXT("  (8K)"):R.Y>=2160?TEXT("  (4K)"):R.Y>=1440?TEXT("  (1440p)"):R.Y>=1080?TEXT("  (1080p)"):TEXT("")),
  M==EWindowMode::Fullscreen?TEXT("Plein ecran"):M==EWindowMode::WindowedFullscreen?TEXT("Plein ecran fenetre"):TEXT("Fenetre"),
  FString::Printf(TEXT("%.0f %%%s"),ScaleValue(S),ScaleValue(S)>=399.f?TEXT("  (rendu 8K, tres lent)"):ScaleValue(S)>=199.f?TEXT("  (rendu 4K)"):TEXT("")),
  S->GetTextureQuality()>=0&&S->GetTextureQuality()<5?FString(GTextures[S->GetTextureQuality()]):TEXT("Personnalise"),
  Level(S->GetShadowQuality()),Level(S->GetViewDistanceQuality()),Level(S->GetFoliageQuality()),Level(S->GetVisualEffectQuality()),Level(S->GetAntiAliasingQuality()),
  FString::Printf(TEXT("%s / %s"),S->IsVSyncEnabled()?TEXT("oui"):TEXT("non"),Fps<=0?TEXT("illimitee"):*FString::Printf(TEXT("%.0f i/s"),Fps))};
}
void ARuptureDrivePawn::MenuInput(int32 Row,int32 D){
 if(!bMenuOpen||!GEngine)return;
 UGameUserSettings* S=GEngine->GetGameUserSettings();if(!S)return;
 if(Row){MenuRow=(MenuRow+Row+GRows)%GRows;return;}
 auto Step=[D](int32 V,int32 N){return FMath::Clamp((V<0?2:V)+D,0,N-1);};
 switch(MenuRow){
 case 0:S->SetOverallScalabilityLevel(Step(S->GetOverallScalabilityLevel(),5));break;
 case 1:{
  const FIntPoint R=S->GetScreenResolution();int32 I=0;for(int32 K=0;K<6;++K)if(GResolutions[K].Y<=R.Y)I=K;
  S->SetScreenResolution(GResolutions[FMath::Clamp(I+D,0,5)]);break;}
 case 2:{
  const int32 M=int32(S->GetFullscreenMode());S->SetFullscreenMode(EWindowMode::Type(FMath::Clamp(M-D,0,2)));break;}
 case 3:{
  const float Cur=ScaleValue(S);int32 I=0;for(int32 K=0;K<8;++K)if(GScales[K]<=Cur+.5f)I=K;
  const float New=GScales[FMath::Clamp(I+D,0,7)];
  S->SetResolutionScaleValueEx(FMath::Min(New,100.f));
  if(IConsoleVariable* C=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))C->Set(New,ECVF_SetByConsole);
  break;}
 case 4:S->SetTextureQuality(Step(S->GetTextureQuality(),5));GConfig->SetBool(TEXT("Rupture"),TEXT("bTexturesChosen"),true,GGameUserSettingsIni);break;
 case 5:S->SetShadowQuality(Step(S->GetShadowQuality(),5));break;
 case 6:S->SetViewDistanceQuality(Step(S->GetViewDistanceQuality(),5));break;
 case 7:S->SetFoliageQuality(Step(S->GetFoliageQuality(),5));break;
 case 8:{const int32 V=Step(S->GetVisualEffectQuality(),5);S->SetVisualEffectQuality(V);S->SetPostProcessingQuality(V);break;}
 case 9:S->SetAntiAliasingQuality(Step(S->GetAntiAliasingQuality(),5));break;
 case 10:{
  // Steps: vsync off with a limit of 30/60/120/144/unlimited, then vsync on.
  const float Fps=S->GetFrameRateLimit();int32 I=4;for(int32 K=0;K<5;++K)if(GFps[K]==Fps)I=K;if(S->IsVSyncEnabled())I=5;
  I=FMath::Clamp(I+D,0,5);S->SetVSyncEnabled(I==5);S->SetFrameRateLimit(I==5?0.f:GFps[I]);break;}
 }
 S->ApplySettings(false);S->SaveSettings();
 // Virtual shadow maps only on high shadow settings (costly on small graphics cards).
 SetCVar(TEXT("r.Shadow.Virtual.Enable"),S->GetShadowQuality()>=3?1:0);
 MenuStatus=TEXT("Reglage applique et enregistre");
}
void ARuptureDrivePawn::AutoDetectGraphics(){
 // First launch on this machine: measure CPU/GPU, pick matching settings, use the screen's resolution.
 if(bSmokeTest||!GEngine)return;
 UGameUserSettings* S=GEngine->GetGameUserSettings();if(!S)return;
 if(S->GetLastGPUBenchmarkResult()<0.f){
  S->RunHardwareBenchmark();S->ApplyHardwareBenchmarkResults();
  S->SetScreenResolution(S->GetDesktopResolution());S->SetFullscreenMode(EWindowMode::WindowedFullscreen);
  S->ApplySettings(false);S->SaveSettings();
  UE_LOG(LogTemp,Display,TEXT("Rupture: graphics detected, preset %d, %dx%d"),S->GetOverallScalabilityLevel(),S->GetScreenResolution().X,S->GetScreenResolution().Y);
 }
 // Small graphics cards (4 GB, like a GTX 1050): 4K textures exhaust video memory, so 2K unless the player chose.
 {
  FTextureMemoryStats Mem;RHIGetTextureMemoryStats(Mem);
  bool bChosen=false;GConfig->GetBool(TEXT("Rupture"),TEXT("bTexturesChosen"),bChosen,GGameUserSettingsIni);
  if(!bChosen&&Mem.DedicatedVideoMemory>0&&Mem.DedicatedVideoMemory<int64(6)*1024*1024*1024&&S->GetTextureQuality()>2){
   S->SetTextureQuality(2);S->ApplySettings(false);S->SaveSettings();
   UE_LOG(LogTemp,Display,TEXT("Rupture: %lld MB of video memory, textures set to 2K"),Mem.DedicatedVideoMemory/(1024*1024));
  }
 }
 SetCVar(TEXT("r.Shadow.Virtual.Enable"),S->GetShadowQuality()>=3?1:0);
}
void ARuptureDrivePawn::QualityLow(){ApplyQuality(0);}
void ARuptureDrivePawn::QualityMedium(){ApplyQuality(1);}
void ARuptureDrivePawn::QualityHigh(){ApplyQuality(3);}
void ARuptureDrivePawn::CycleQuality(){
 if(!bMenuOpen||!GEngine)return;
 UGameUserSettings* S=GEngine->GetGameUserSettings();if(!S)return;
 const int32 L=S->GetOverallScalabilityLevel();ApplyQuality(L<0||L>=2?0:L==0?1:3);
}
void ARuptureDrivePawn::SaveProgress(){
 if(bSmokeTest||!bDriveReady||!Region||!bHasSafeTransform){if(bMenuOpen)MenuStatus=TEXT("Sauvegarde indisponible pendant le chargement");return;}
 if(!Region->IsTravelPositionAvailable(LastSafeTransform.GetLocation()))return;
 URuptureSave* S=Cast<URuptureSave>(UGameplayStatics::CreateSaveGameObject(URuptureSave::StaticClass()));if(!S)return;
 S->Position=LastSafeTransform.GetLocation();S->Yaw=LastSafeTransform.Rotator().Yaw;S->bTrueAxes=true;S->CarIndex=CarIndex;S->DestinationIndex=DestinationIndex;
 const bool OK=UGameplayStatics::SaveGameToSlot(S,TEXT("RuptureFreeDrive"),0);
 if(bMenuOpen)MenuStatus=OK?TEXT("Position et vehicule sauvegardes"):TEXT("Impossible de sauvegarder");
}
void ARuptureDrivePawn::RestoreProgress(){
 if(bRestoreChecked||!Region||!Region->IsIndexReady()||!Traffic)return;
 bRestoreChecked=true;
 if(bSmokeTest&&SmokeSaveSlot.IsEmpty())return;
 const FString Slot=bSmokeTest?SmokeSaveSlot:TEXT("RuptureFreeDrive");
 if(!UGameplayStatics::DoesSaveGameExist(Slot,0)){
  if(bSmokeTest)FinishSmoke(false,TEXT("regression save missing"));
  return;
 }
 URuptureSave* S=Cast<URuptureSave>(UGameplayStatics::LoadGameFromSlot(Slot,0));
 if(S&&!S->bTrueAxes){Region->FixLegacyPlacement(S->Position,S->Yaw);S->bTrueAxes=true;}
 if(!S||S->Version!=1||S->Position.ContainsNaN()||!FMath::IsFinite(S->Yaw)||!Region->IsTravelPositionAvailable(S->Position)){
  if(bSmokeTest)FinishSmoke(false,TEXT("regression save is invalid"));
  return;
 }
 if(Traffic->CarModels.IsValidIndex(S->CarIndex)){CarIndex=S->CarIndex;ApplyModel();}
 if(Region->GetDestinations().IsValidIndex(S->DestinationIndex))DestinationIndex=S->DestinationIndex;
 BeforeTravel=GetActorTransform();bTravelPending=true;
 SetActorLocationAndRotation(S->Position,FRotator(0,S->Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 SpawnAnchor=GetActorLocation();Respawn=GetActorTransform();LoadingSeconds=GroundStableSeconds=0;Recenter();
}
void ARuptureDrivePawn::Photo4K(){TakePhoto(3840,2160,TEXT("4K"));}
void ARuptureDrivePawn::Photo8K(){TakePhoto(7680,4320,TEXT("8K"));}
void ARuptureDrivePawn::TakePhoto(int32 Width,int32 Height,const TCHAR* Label){
 // Real 4K / 8K render of the current view, whatever the screen: saved in Saved/Screenshots.
 APlayerController* PC=Cast<APlayerController>(GetController());if(!PC)return;
 PC->ConsoleCommand(FString::Printf(TEXT("HighResShot %dx%d"),Width,Height),true);
 FlashMessage=FString::Printf(TEXT("Photo %s enregistree : RupturePC\\Saved\\Screenshots"),Label);FlashSeconds=5.f;
}
void ARuptureDrivePawn::QuitGame(){
 if(!bMenuOpen||bSmokeTest)return;
 SaveProgress();
 UKismetSystemLibrary::QuitGame(this,Cast<APlayerController>(GetController()),EQuitPreference::Quit,false);
}
void ARuptureDrivePawn::CycleDestination(){
 if(Career&&Career->IsBoardOpen()){Career->OnSelectKey();return;}
 if(Region&&Region->GetDestinations().Num()>0)DestinationIndex=(DestinationIndex+1)%Region->GetDestinations().Num();
}
FString ARuptureDrivePawn::DestinationLabel()const{
 return Region&&Region->GetDestinations().IsValidIndex(DestinationIndex)?Region->GetDestinations()[DestinationIndex].Name:TEXT("");
}
float ARuptureDrivePawn::DestinationDistanceKm()const{
 return Region&&Region->GetDestinations().IsValidIndex(DestinationIndex)?FVector::Dist2D(Region->GetDestinations()[DestinationIndex].Position,GetActorLocation())/100000.:0.f;
}
float ARuptureDrivePawn::DestinationBearing()const{
 if(!Region||!Region->GetDestinations().IsValidIndex(DestinationIndex))return 0;
 return FMath::UnwindDegrees((Region->GetDestinations()[DestinationIndex].Position-GetActorLocation()).Rotation().Yaw-GetActorRotation().Yaw);
}
void ARuptureDrivePawn::TravelToDestination(){
 if(IsOnFoot()||(Career&&Career->IsBusy()))return;
 if(!bDriveReady||!Region||SpeedKmh()>3.f||!Region->GetDestinations().IsValidIndex(DestinationIndex))return;
 const auto& D=Region->GetDestinations()[DestinationIndex];if(!Region->IsTravelPositionAvailable(D.Position))return;
 BeforeTravel=GetActorTransform();bTravelPending=true;
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 SetActorLocationAndRotation(D.Position,FRotator(0,D.Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 SpawnAnchor=D.Position;Respawn=GetActorTransform();bDriveReady=false;bLoadingError=false;bStreamGuard=false;LoadingSeconds=GroundStableSeconds=0;Recenter();
}
float ARuptureDrivePawn::LoadingProgress()const{
 if(bDriveReady)return 1.f;
 if(!Region)return .08f;
 return FMath::Clamp(Region->LoadingProgress()+FMath::Min(.08f,GroundStableSeconds*.16f),0.f,.99f);
}
FString ARuptureDrivePawn::LoadingMessage()const{
 if(bLoadingError)return TEXT("Chargement incomplet. Verifier le journal et l'import de la carte.");
 if(!Region)return TEXT("Recherche du niveau regional");
 if(!Traffic||!Traffic->GetModel(CarIndex))return TEXT("Verification de la bibliotheque automobile");
 if(GroundStableSeconds>0)return TEXT("Stabilisation des collisions et position du vehicule");
 return Region->LoadingStatus();
}
void ARuptureDrivePawn::CheckStartup(float Dt){
 LoadingSeconds+=FMath::Min(Dt,.2f);
 if(!Region)for(TActorIterator<ARuptureRegion> It(GetWorld());It;++It){Region=*It;break;}
 if(!Traffic)for(TActorIterator<ARuptureTraffic> It(GetWorld());It;++It){Traffic=*It;ApplyModel();break;}
 RestoreProgress();
 FHitResult Ground;
 if(Region&&Traffic&&Traffic->GetModel(CarIndex)&&Region->IsAreaReady(SpawnAnchor)&&
    Region->TraceDriveSurface(Ground,SpawnAnchor+FVector(0,0,500),SpawnAnchor-FVector(0,0,2500),this)){
  const FVector Heading=FRotator(0,GetActorRotation().Yaw,0).Vector();
  const FQuat Rotation=FRotationMatrix::MakeFromXZ(Heading,Ground.ImpactNormal).ToQuat();
  const double RideHeight=SpringRestCm-WheelMountZ-Spec.MassKg*(-GetWorld()->GetGravityZ())/(4.*SpringRate*Spec.MassKg/1400.);
  const FTransform Pose(Rotation,Ground.ImpactPoint+FVector(0,0,RideHeight));
  int32 Supports=0;
  for(int32 I=0;I<4;++I){
   const FVector Mount=WheelMount(Pose,I);
   FHitResult Wheel;
   Supports+=Region->TraceDriveSurface(Wheel,Mount,Mount-Pose.GetUnitAxis(EAxis::Z)*SpringRayCm,this)?1:0;
  }
  GroundStableSeconds=Supports>=3?GroundStableSeconds+FMath::Min(Dt,.2f):0.f;
  if(GroundStableSeconds>=.5f){
   SetActorTransform(Pose,false,nullptr,ETeleportType::TeleportPhysics);
   Chassis->SetSimulatePhysics(true);Chassis->SetMassOverrideInKg(NAME_None,Spec.MassKg,true);
   Chassis->SetUseCCD(true);Chassis->SetEnableGravity(true);
   // Real weight distribution: wheelbase 274 cm, centre of mass moved towards the heavier axle.
   Chassis->SetCenterOfMass(FVector(bSmokeTest?0.:(Spec.FrontWeight-.51)*274.,0,-12));
   Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
   ForwardGear=1;EngineRpm=850.f;ShiftTime=0.f;bReverseGear=false;
   Respawn=GetActorTransform();LastSafeTransform=Respawn;bHasSafeTransform=true;bDriveReady=true;bLoadingError=false;bTravelPending=false;
   UE_LOG(LogTemp,Display,TEXT("Rupture: startup ready; position=%s clearance=%.1f cm wheels=%d surface=%s"),
    *GetActorLocation().ToCompactString(),RideHeight,Supports,*GetNameSafe(Ground.GetActor()));
  }
 }else GroundStableSeconds=0;
 if(!bDriveReady&&bTravelPending&&LoadingSeconds>12.f&&Region&&Region->IsPositionStreamed(SpawnAnchor)){
  if(bSmokeTest){FinishSmoke(false,TEXT("saved position has no usable wheel support"));return;}
  UE_LOG(LogTemp,Warning,TEXT("Rupture: start has no wheel support, returning to the previous position"));
  Reset();return;
 }
 if(!bDriveReady&&((Region&&Region->IsIndexFailed())||LoadingSeconds>120.f)){
  if(!bLoadingError)UE_LOG(LogTemp,Error,TEXT("Rupture: startup incomplete; no usable regional ground or car"));
  bLoadingError=true;
 }
}
void ARuptureDrivePawn::FinishSmoke(bool Passed,const FString& Reason){
 if(bSmokeFinished)return;bSmokeFinished=true;
 FString Result=FString::Printf(TEXT("RUPTURE_SMOKE_%s %s speed=%.2f distance_cm=%.2f min_clearance_cm=%.2f start=%s end=%s"),
  Passed?TEXT("PASS"):TEXT("FAIL"),*Reason,SmokeMaxSpeed,FVector::Dist2D(GetActorLocation(),SmokeOrigin),
  SmokeDriveStart>0?SmokeMinClearance:0.,*SmokeOrigin.ToCompactString(),*GetActorLocation().ToCompactString());
 if(bSmokeWheels)Result+=FString::Printf(TEXT(" steer_deg=[%.1f,%.1f] max_tyre_gap_cm=%.2f forward_roll_deg=[%.0f,%.0f,%.0f,%.0f] reverse_roll_deg=[%.0f,%.0f,%.0f,%.0f]"),
  SmokeFrontSteerMin,SmokeFrontSteerMax,SmokeMaxTyreGap,
  SmokeForwardRoll[0],SmokeForwardRoll[1],SmokeForwardRoll[2],SmokeForwardRoll[3],
  SmokeReverseRoll[0],SmokeReverseRoll[1],SmokeReverseRoll[2],SmokeReverseRoll[3]);
 if(!SmokeWallNormal.IsNearlyZero())Result+=FString::Printf(TEXT(" wall_closest_cm=%.2f"),SmokeWallClosest);
 if(bSmokeGears)Result+=FString::Printf(TEXT(" highest_gear=%d seconds_to_100=%.2f final_speed=%.2f"),SmokeHighestGear,SmokeHundredTime,SpeedKmh());
 UE_LOG(LogTemp,Display,TEXT("%s"),*Result);
 FString ReportPath=FPaths::ProjectSavedDir()/TEXT("RuptureSmokeResult.txt");
 FParse::Value(FCommandLine::Get(),TEXT("RuptureSmokeReport="),ReportPath);
 FFileHelper::SaveStringToFile(Result,*ReportPath);
 FPlatformMisc::RequestExitWithStatus(false,Passed?0:1);
}
void ARuptureDrivePawn::SmokeTick(){
 if(!bSmokeTest||bSmokeFinished)return;
 const double Now=FPlatformTime::Seconds();
 if(Now-SmokeStart>240){FinishSmoke(false,TEXT("timeout"));return;}
 if(!bDriveReady){if(bLoadingError)FinishSmoke(false,TEXT("startup failed"));return;}
 if(bSmokeGears){SmokeTransmission();return;}
 if(SmokeDriveStart==0){SmokeDriveStart=Now;SmokeOrigin=GetActorLocation();}
 const FVector Position=GetActorLocation();
 FHitResult Ground;
 if(!Region->TraceDriveSurface(Ground,Position+FVector(0,0,500),Position-FVector(0,0,1200),this)){
  FinishSmoke(false,TEXT("lost terrain collision"));return;
 }
 SmokeMinClearance=FMath::Min(SmokeMinClearance,Position.Z-Ground.ImpactPoint.Z);
 if(SmokeMinClearance<20.){FinishSmoke(false,TEXT("chassis sank below its minimum clearance"));return;}
 const double Elapsed=Now-SmokeDriveStart;
 SmokeMaxSpeed=FMath::Max(SmokeMaxSpeed,SpeedKmh());
 if(bSmokeWheels){SmokeWheelInputs(SmokeWheelElapsed);return;}
 const double AccelerationTime=SmokeSaveSlot.IsEmpty()?4.:8.;
 Throttle=Elapsed<AccelerationTime?.65f:0.f;
 Reverse=Elapsed>=AccelerationTime&&SpeedKmh()>3.?1.f:0.f;
 Steering=0;bHand=false;
 if(Elapsed>=AccelerationTime+4.){
  const bool Passed=SmokeMaxSpeed>8.f&&FVector::Dist2D(Position,SmokeOrigin)>(SmokeSaveSlot.IsEmpty()?400.:1500.)&&SpeedKmh()<SmokeMaxSpeed&&GetActorUpVector().Z>.4;
  FinishSmoke(Passed,Passed?TEXT("startup, ground clearance, acceleration and braking"):TEXT("vehicle motion validation failed"));
 }
}
void ARuptureDrivePawn::SmokeTransmission(){
 if(SmokeDriveStart==0){
  SmokeDriveStart=FPlatformTime::Seconds();
  const FRotator Heading(0,GetActorRotation().Yaw,0);
  const FVector RoadOrigin=GetActorLocation()+FVector(0,0,5000);
  AActor* Deck=GetWorld()->SpawnActor<AActor>();
  if(!Deck){FinishSmoke(false,TEXT("transmission test deck unavailable"));return;}
  UBoxComponent* Surface=NewObject<UBoxComponent>(Deck);
  Deck->SetRootComponent(Surface);
  Deck->AddInstanceComponent(Surface);
  Surface->InitBoxExtent(FVector(50000,1500,100));
  Surface->SetCollisionProfileName(TEXT("BlockAll"));
  Surface->ComponentTags.Add(TEXT("RuptureDriveSurface"));
  Surface->RegisterComponent();
  Deck->SetActorLocationAndRotation(RoadOrigin+Heading.Vector()*45000.-FVector(0,0,100),Heading);
  SmokeOrigin=RoadOrigin+FVector(0,0,RigRideHeightCm);
  SetActorLocationAndRotation(SmokeOrigin,Heading,false,nullptr,ETeleportType::TeleportPhysics);
  Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
  Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
 }
 const float Speed=SpeedKmh();
 SmokeMaxSpeed=FMath::Max(SmokeMaxSpeed,Speed);
 SmokeHighestGear=FMath::Max(SmokeHighestGear,ForwardGear);
 if(Speed>=100.f&&SmokeHundredTime==0.f)SmokeHundredTime=SmokeTransmissionTime;
 const bool bBrake=SmokeMaxSpeed>=108.f;
 Throttle=bBrake?0.f:1.f;
 Reverse=bBrake&&Speed>3.f?1.f:0.f;
 Steering=0.f;bHand=false;
 if(bBrake&&Speed<4.f&&ForwardGear==1){
  FinishSmoke(SmokeHighestGear>=3,TEXT("automatic upshifts, over 100 km/h, braking and downshift"));
 }else if(SmokeTransmissionTime>30.f){
  FinishSmoke(false,TEXT("transmission test timed out"));
 }
}
void ARuptureDrivePawn::SmokeWheelInputs(double Elapsed){
 if(!bHasWheelRig){FinishSmoke(false,TEXT("player wheel rig is missing"));return;}
 Orbit=70.f;
 Steering=Elapsed<.85?-1.f:Elapsed<1.7?1.f:0.f;
 Throttle=Elapsed>=2.&&Elapsed<4.9?.52f:0.f;
 const double ForwardSpeed=FVector::DotProduct(Chassis->GetPhysicsLinearVelocity(),GetActorForwardVector());
 Reverse=Elapsed>=7.5&&Elapsed<11.5?.75f:Elapsed>=4.9&&Elapsed<7.5&&ForwardSpeed>70.?1.f:0.f;
 bHand=Elapsed>=11.5;
 if(Elapsed<12.)return;
 bool bRollPassed=true;
 for(int32 I=0;I<4;++I)bRollPassed&=SmokeForwardRoll[I]>360.&&SmokeReverseRoll[I]>30.;
 if(SmokeWallNormal.IsNearlyZero()){
  const bool bWheelsPassed=bRollPassed&&!bSmokeWheelPoseMismatch&&SmokeFrontSteerMin< -20.&&
                          SmokeFrontSteerMax>20.&&SmokeMaxTyreGap<3.&&SmokeMaxSpeed>8.f;
  if(!bWheelsPassed){FinishSmoke(false,TEXT("wheel motion validation failed"));return;}
  if(SmokeSaveSlot.IsEmpty()){FinishSmoke(true,TEXT("wheel contact, left and right steering, forward and reverse roll"));return;}
  FCollisionObjectQueryParams Objects(ECC_WorldStatic);
  FCollisionQueryParams Query(SCENE_QUERY_STAT(RuptureSmokeWall),true,this);
  FHitResult Wall, Ground;
  if(!GetWorld()->LineTraceSingleByObjectType(Wall,SmokeOrigin,SmokeOrigin-FVector(1000,0,0),Objects,Query)||FMath::Abs(Wall.ImpactNormal.Z)>.35){
   FinishSmoke(false,TEXT("building wall collision not found"));return;
  }
  SmokeWallPoint=Wall.ImpactPoint;
  SmokeWallNormal=Wall.ImpactNormal.GetSafeNormal2D();
  const FVector Start=SmokeWallPoint+SmokeWallNormal*700.;
  if(!Region->TraceDriveSurface(Ground,Start+FVector(0,0,300),Start-FVector(0,0,500),this)){
   FinishSmoke(false,TEXT("ground missing for building wall test"));return;
  }
  SetActorLocationAndRotation(Ground.ImpactPoint+FVector(0,0,RigRideHeightCm),(-SmokeWallNormal).Rotation(),false,nullptr,ETeleportType::TeleportPhysics);
  Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
  Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
 }
 Throttle=.65f;Reverse=0.;Steering=0.;bHand=false;
 const double WallDistance=FVector::DotProduct(GetActorLocation()-SmokeWallPoint,SmokeWallNormal);
 SmokeWallClosest=FMath::Min(SmokeWallClosest,WallDistance);
 if(WallDistance<70.){FinishSmoke(false,TEXT("vehicle penetrated the building collision"));return;}
 if(Elapsed>=17.){
  const bool bStopped=SmokeWallClosest<260.&&SpeedKmh()<5.;
  FinishSmoke(bStopped,bStopped?TEXT("wheel contact, steering, roll and solid building wall"):
                           TEXT("vehicle was not stopped by the wall"));
 }
}
void ARuptureDrivePawn::Tick(float Dt){
 Super::Tick(Dt);if(Dt<=0)return;
 if(EngineSynth){
  // Engine note follows the gearbox model; quiet idle in the garage, silent while loading.
  EngineSynth->Rpm=bShowroom?FMath::Max(850.f,EngineRpm):EngineRpm;EngineSynth->Load=bShowroom?0.f:Throttle;
  EngineSynth->Cylinders=float(Spec.Cylinders);EngineSynth->Turbo=Spec.bTurbo?1.f:0.f;
  EngineSynth->Volume=(!bDriveReady&&!bShowroom)?0.f:bShowroom?.18f:.42f;
 }
 if(bShowroom)return;
 if(!bDriveReady){CheckStartup(Dt);SmokeTick();return;}
 if(!Chassis->IsSimulatingPhysics())return;
 if(bSmokeWheels)SmokeWheelElapsed+=FMath::Min(Dt,.1f);
 if(bSmokeGears)SmokeTransmissionTime+=FMath::Min(Dt,.1f);
 SmokeTick();
 if(bSmokeFinished)return;
 const FVector Position=GetActorLocation();
 const FVector Velocity=Chassis->GetPhysicsLinearVelocity();
 FHitResult Ground;
 const bool bHasGround=Region&&Region->TraceDriveSurface(Ground,Position+FVector(0,0,300),Position-FVector(0,0,1200),this);
 MissingGroundSeconds=bHasGround?0.f:MissingGroundSeconds+Dt;
 const bool bBelowSurface=bHasGround&&Position.Z<Ground.ImpactPoint.Z-45.;
 const bool bFallingIntoGap=MissingGroundSeconds>.3f&&Velocity.Z<0.&&
   Position.Z<LastSafeTransform.GetLocation().Z-90.;
 if(bHasSafeTransform&&(bBelowSurface||bFallingIntoGap)){
  UE_LOG(LogTemp,Warning,TEXT("Rupture: recovered after loss of ground at %s"),*Position.ToCompactString());
  if(bSmokeTest)FinishSmoke(false,TEXT("ground recovery was needed"));else Reset();
  return;
 }
 // Ponds and rivers (imported water meshes, overlap only): the car sinks and is brought back.
 bOverWater=false;
 {
  TArray<FHitResult> Hits;FCollisionQueryParams WQ(SCENE_QUERY_STAT(RuptureWater),true,this);
  GetWorld()->LineTraceMultiByChannel(Hits,Position+FVector(0,0,250),Position-FVector(0,0,250),ECC_WorldStatic,WQ);
  for(const FHitResult& H:Hits){const auto* SM=Cast<UStaticMeshComponent>(H.GetComponent());const UStaticMesh* M=SM?SM->GetStaticMesh():nullptr;
   if(M&&M->GetName().StartsWith(TEXT("water_"))){bOverWater=true;break;}}
 }
 if(bOverWater&&!bDrowning&&bDriveReady&&!bShowroom&&!bRaceLock){
  bDrowning=true;DrownTime=0;VisualRest=Visual->GetRelativeLocation();AnimatedRest=AnimatedVisual->GetRelativeLocation();AnimatedRestRot=AnimatedVisual->GetRelativeRotation();
 }
 if(bDrowning){
  DrownTime+=Dt;Throttle=0;Reverse=0;
  Chassis->SetPhysicsLinearVelocity(Velocity*FMath::Max(0.,1.-2.*Dt));
  // Both car meshes (static and wheel-rigged) go under the surface, nose first.
  const float Sink=FMath::InterpEaseIn(0.f,1.f,FMath::Min(1.f,DrownTime/2.4f),1.6f);
  const FRotator Nose=AnimatedRestRot+FRotator(-14.f*Sink,0,0);
  Visual->SetRelativeLocation(VisualRest-FVector(0,0,Sink*180.f));AnimatedVisual->SetRelativeLocation(AnimatedRest-FVector(0,0,Sink*180.f));
  AnimatedVisual->SetRelativeRotation(Nose);
  if(DrownTime>3.f){
   bDrowning=false;Visual->SetRelativeLocation(VisualRest);AnimatedVisual->SetRelativeLocation(AnimatedRest);AnimatedVisual->SetRelativeRotation(AnimatedRestRot);
   // Back on the last road driven, not on the bank of the pond.
   if(bHasRoadTransform&&FVector::Dist2D(LastRoadTransform.GetLocation(),Position)<500000.){LastSafeTransform=LastRoadTransform;bHasSafeTransform=true;}
   Reset();return;
  }
 }
 // Out of the car: no driver, handbrake on.
 if(IsOnFoot()){Throttle=0;Reverse=0;Steering=0;bHand=true;bWasOnFoot=true;}
 else if(bWasOnFoot){bWasOnFoot=false;bHand=false;}
 const FVector Predicted=Position+Velocity.GetSafeNormal2D()*FMath::Max(350.,Velocity.Size2D()*1.25);
 bStreamGuard=Region&&Velocity.Size2D()>60.&&!Region->IsPositionStreamed(Predicted);
 SetRaceLock(Career&&Career->LocksPlayer());
 if(bRaceLock){
  // Cinematic, countdown or results: no input, brake to a stop without reversing.
  Throttle=0;Steering=0;const double Fwd=FVector::DotProduct(Velocity,GetActorForwardVector());
  Reverse=Fwd>70.?.7f:0.f;bHand=Fwd<=70.;
 }
 if(bStreamGuard){
  Chassis->AddForce(FVector(-Velocity.X,-Velocity.Y,0.)*Spec.MassKg*3.0);
 }
 // Walls: sweep the body ahead of the car and cancel the speed going into a building,
 // so it bounces off instead of passing through the thin wall and getting stuck inside.
 {
  const double Step=Velocity.Size()*Dt*1.6;
  if(Step>25.){
   FHitResult Wall;FCollisionQueryParams WQ(SCENE_QUERY_STAT(RuptureWall),true,this);
   FCollisionObjectQueryParams WO;WO.AddObjectTypesToQuery(ECC_WorldStatic);
   const FVector C=Position+GetActorUpVector()*60.;
   if(GetWorld()->SweepSingleByObjectType(Wall,C,C+Velocity.GetSafeNormal()*Step,GetActorQuat(),WO,FCollisionShape::MakeBox(FVector(185,75,20)),WQ)&&!Wall.bStartPenetrating){
    const FVector N=FVector(Wall.ImpactNormal.X,Wall.ImpactNormal.Y,0.).GetSafeNormal();
    const double Into=FVector::DotProduct(Velocity,N);
    if(!N.IsNearlyZero()&&Into<-50.){Chassis->SetPhysicsLinearVelocity(Velocity-N*Into*1.35);}
   }
  }
 }
 const int32 Supports=ApplySuspension(FMath::Min(Dt,.05f),!bStreamGuard);
 UpdateWheelVisuals(Dt);
 UpdateBrakeLights();
 // About 14:1 steering ratio, like a road car.
 WheelPivot->SetRelativeRotation(FRotator(-22,0,0));WheelPivot->AddLocalRotation(FRotator(0,0,-SteerAngle*14.f));
 SaveClock+=Dt;if(SaveClock>60.f){SaveClock=0;SaveProgress();}
 FlashSeconds=FMath::Max(0.f,FlashSeconds-Dt);
 SafeClock+=Dt;
 if(SafeClock>.25f){
  SafeClock=0;
  const double Clearance=Position.Z-Ground.ImpactPoint.Z;
  const bool bInside=IsInsideObstacle();
  // Stuck inside a building (or a wall): back to the last road after a moment.
  StuckSeconds=bInside&&SpeedKmh()<35.f?StuckSeconds+.25f:0.f;
  if(StuckSeconds>=1.f&&!bRaceLock){
   StuckSeconds=0.f;
   FTransform Road;
   if(bHasRoadTransform){LastSafeTransform=LastRoadTransform;bHasSafeTransform=true;}
   else if(NearestRoad(Road)){LastSafeTransform=Road;bHasSafeTransform=true;LastRoadTransform=Road;bHasRoadTransform=true;}
   FlashMessage=TEXT("Voiture coincée - retour sur la route");FlashSeconds=3.f;
   UE_LOG(LogTemp,Warning,TEXT("Rupture: car stuck in a building at %s, back to the road"),*Position.ToCompactString());
   Reset();return;
  }
  if(!bInside&&bHasGround&&!bOverWater&&!bDrowning&&Supports>=3&&Clearance>35.&&Clearance<105.&&GetActorUpVector().Z>.65){
   LastSafeTransform=GetActorTransform();bHasSafeTransform=true;
   if(ARuptureRegion::IsRoadSurface(Ground.GetComponent())){LastRoadTransform=LastSafeTransform;bHasRoadTransform=true;}
  }
 }
 if(!IsOnFoot()){
  if(bCockpitView){
   // Head turns with the stick/mouse and comes back to the road ahead; leans into corners a little.
   CockpitYaw=FMath::Abs(LookX)>.05f?FMath::Clamp(CockpitYaw+LookX*140*Dt,-120.f,120.f):FMath::FInterpTo(CockpitYaw,SteerAngle*.6f,Dt,3.f);
   CockpitPitch=FMath::Abs(LookY)>.05f?FMath::Clamp(CockpitPitch+LookY*80*Dt,-40.f,25.f):FMath::FInterpTo(CockpitPitch,0.f,Dt,3.f);
   const FVector Local=GetActorTransform().InverseTransformVectorNoScale(Chassis->GetPhysicsLinearVelocity());
   CockpitCamera->SetRelativeLocation(EyeRest+FVector(0,FMath::Clamp(-Local.Y*.004,-4.,4.),0));
   CockpitCamera->SetRelativeRotation(FRotator(CockpitPitch-2.f,CockpitYaw,0));
  }else{
   Orbit=FMath::UnwindDegrees(Orbit+LookX*100*Dt);Pitch=FMath::Clamp(Pitch+LookY*65*Dt,-55.f,5.f);
   // Hands off the camera for a moment while driving: it swings back behind the car.
   CameraIdle=FMath::Abs(LookX)+FMath::Abs(LookY)>.02f?0.f:CameraIdle+Dt;
   if(CameraIdle>1.5f&&Chassis->GetPhysicsLinearVelocity().Size2D()>300.){Orbit=FMath::FInterpTo(Orbit,0.f,Dt,2.2f);Pitch=FMath::FInterpTo(Pitch,-13.f,Dt,1.5f);}
  }
 }
 const float Yaw=GetActorRotation().Yaw;Arm->SetWorldRotation(FRotator(Pitch,Yaw+Orbit,0));
}
void ARuptureDrivePawn::UpdateWheelVisuals(float Dt){
 if(!bHasWheelRig||!Region)return;
 const FTransform Pose=GetActorTransform();
 const FVector Up=GetActorUpVector();
 const FVector Forward=GetActorForwardVector();
 const double Step=FMath::Min(Dt,.1f);
 FTransform Expected[4];
 double RollDegrees[4]={};
 double Gaps[4]={};
 for(int32 I=0;I<4;++I){
  FVisualWheel& Wheel=VisualWheels[I];
  const FVector Rest=Wheel.Rest.GetTranslation();
  const FVector Center=Pose.TransformPosition(Rest);
  const double Steer=I<2?SteerAngle:0.;
  const FQuat Turn(FVector::UpVector,FMath::DegreesToRadians(Steer));
  const FVector Axle=Pose.TransformVectorNoScale(Turn.RotateVector(FVector::RightVector));
  FVector Location=Rest;
  FHitResult Ground;
  if(Region->TraceDriveSurface(Ground,Center+Up*38.,Center-Up*(Wheel.Radius+27.),this)){
   const FVector Normal=Ground.ImpactNormal;
   const FVector WheelForward=FVector::VectorPlaneProject(Forward.RotateAngleAxis(Steer,Up),Normal).GetSafeNormal();
   const double Speed=FVector::DotProduct(Chassis->GetPhysicsLinearVelocityAtPoint(Ground.ImpactPoint),WheelForward);
   Wheel.AngularSpeed=Speed/Wheel.Radius;
   const double AxisAlongNormal=FVector::DotProduct(Axle,Normal);
   const double ContactRadius=Wheel.Radius*FMath::Sqrt(FMath::Max(0.,1.-AxisAlongNormal*AxisAlongNormal));
   const double UpAlongNormal=FMath::Max(.45,FVector::DotProduct(Up,Normal));
   const double GroundZ=Pose.InverseTransformPosition(Ground.ImpactPoint).Z;
   Location.Z=FMath::Clamp(GroundZ+(ContactRadius+.4)/UpAlongNormal,Rest.Z-26.,Rest.Z+29.);
   Gaps[I]=FMath::Abs((Location.Z-GroundZ)*UpAlongNormal-ContactRadius);
  }else{
   Wheel.AngularSpeed=FMath::FInterpTo(Wheel.AngularSpeed,0.,Step,.9);
   Location.Z-=18.;
  }
  const double RollStep=Wheel.AngularSpeed*Step;
  Wheel.Roll=FMath::UnwindRadians(Wheel.Roll+RollStep);
  RollDegrees[I]=FMath::RadiansToDegrees(RollStep);
  const FQuat Spin(FVector::RightVector,Wheel.Roll);
  Expected[I]=FTransform(Turn*Spin*Wheel.Rest.GetRotation(),Location,Wheel.Rest.GetScale3D());
  AnimatedVisual->SetBoneTransformByName(WheelBones[I],Expected[I],EBoneSpaces::ComponentSpace);
 }
 if(!bSmokeWheels)return;
 AnimatedVisual->RefreshBoneTransforms();
 for(int32 I=0;I<4;++I){
  const FTransform Rendered=AnimatedVisual->GetBoneTransformByName(WheelBones[I],EBoneSpaces::ComponentSpace);
  if(!Rendered.Equals(Expected[I],.05)){bSmokeWheelPoseMismatch=true;continue;}
  SmokeMaxTyreGap=FMath::Max(SmokeMaxTyreGap,Gaps[I]);
  SmokeForwardRoll[I]+=FMath::Max(0.,RollDegrees[I]);
  SmokeReverseRoll[I]+=FMath::Max(0.,-RollDegrees[I]);
  if(I<2){
   const FQuat WheelRotation=Rendered.GetRotation()*VisualWheels[I].Rest.GetRotation().Inverse();
   const FVector Axle=WheelRotation.RotateVector(FVector::RightVector);
   const double Degrees=FMath::RadiansToDegrees(FMath::Atan2(-Axle.X,Axle.Y));
   SmokeFrontSteerMin=FMath::Min(SmokeFrontSteerMin,Degrees);
   SmokeFrontSteerMax=FMath::Max(SmokeFrontSteerMax,Degrees);
  }
 }
}
double ARuptureDrivePawn::DriveForce(float Dt,double ForwardSpeed,bool bAllowDrive,bool bBraking){
 bReverseGear=Reverse>.02f&&!bBraking&&Throttle<.02f;
 ShiftTime=FMath::Max(0.f,ShiftTime-Dt);
 const int32 Gears=FMath::Max(1,Spec.Ratios.Num());
 ForwardGear=FMath::Clamp(ForwardGear,1,Gears);
 const double Shift=ShiftDuration*Spec.ShiftScale;
 const double WheelRpm=FMath::Abs(ForwardSpeed)*60./(2.*PI*Spec.TyreRadiusM*100.);
 const double Ratio=bReverseGear?ReverseRatio:Spec.Ratios[ForwardGear-1];
 const double CoupledRpm=WheelRpm*Ratio*Spec.Final;
 const double Red=Spec.Redline;
 if(bReverseGear){
  ForwardGear=1;ShiftTime=0.f;
 }else if(ShiftTime<=0.f){
  const double UpshiftRpm=FMath::Lerp(Red*.39,Red-440.,(double)Throttle);
  const double DownshiftRpm=FMath::Lerp(Red*.215,Red*.446,(double)Throttle);
  if(Throttle>.06f&&!bBraking&&CoupledRpm>=UpshiftRpm&&ForwardGear<Gears){
   ++ForwardGear;ShiftTime=float(Shift);
  }else if(ForwardGear>1&&CoupledRpm<DownshiftRpm&&WheelRpm*Spec.Ratios[ForwardGear-2]*Spec.Final<UpshiftRpm-300.){
   --ForwardGear;ShiftTime=float(Shift);
  }
 }
 const double ActiveRatio=bReverseGear?ReverseRatio:Spec.Ratios[ForwardGear-1];
 const double Pedal=bReverseGear?Reverse:Throttle;
 const double WheelCoupledRpm=WheelRpm*ActiveRatio*Spec.Final;
 const double Rpm=FMath::Clamp(WheelCoupledRpm,FMath::Lerp(850.,1750.,Pedal),Red+300.);
 EngineRpm=FMath::FInterpTo(EngineRpm,float(Rpm),Dt,12.f);
 if(!bAllowDrive||bBraking)return 0.;
 const double Coupling=1.-.88*ShiftTime/FMath::Max(.01,Shift);
 if(!bReverseGear&&Pedal<.02&&ForwardSpeed>30.){
  // Engine braking off the throttle: engine friction through the engaged gear (stronger in low gears
  // and at high revs), gone once the clutch opens near idle.
  const double Friction=Spec.TorquePeak*(.15+.25*FMath::Clamp((WheelCoupledRpm-850.)/FMath::Max(1000.,Red-850.),0.,1.));
  const double Clutch=FMath::Clamp((WheelCoupledRpm-900.)/400.,0.,1.);
  return -Friction*ActiveRatio*Spec.Final*100./(2.*Spec.TyreRadiusM)*Clutch*Coupling;
 }
 const double Torque=Spec.TorqueAt(Rpm);
 double Limiter=bReverseGear?FMath::Clamp(1.-(FMath::Abs(ForwardSpeed)*.036-20.)/7.,0.,1.):FMath::Clamp((Red+200.-Rpm)/400.,0.,1.);
 // Electronically limited cars (250 km/h and similar).
 if(Spec.bLimited&&!bReverseGear)Limiter*=FMath::Clamp((Spec.TopKmh+3.-FMath::Abs(ForwardSpeed)*.036)/3.,0.,1.);
 return (bReverseGear?-.50:1.)*Pedal*Torque*ActiveRatio*Spec.Final*DrivetrainEfficiency*100./(2.*Spec.TyreRadiusM)*Limiter*Coupling;
}
int32 ARuptureDrivePawn::ApplySuspension(float Dt,bool bAllowDrive){
 if(!Region)return 0;
 const FVector Up=GetActorUpVector(),Fwd=GetActorForwardVector(),Right=GetActorRightVector();
 const FVector Velocity=Chassis->GetPhysicsLinearVelocity();const double ForwardSpeed=FVector::DotProduct(Velocity,Fwd);
 const float Speed=FMath::Abs(ForwardSpeed)*.036f;
 // Lock reduces progressively with speed (keyboard and pad), the tyres do the rest.
 // Lock reduces with speed, but a sliding car always gets enough lock to counter-steer.
 const FVector LocalVel=GetActorTransform().InverseTransformVectorNoScale(Velocity);
 const float BodySlip=Speed>15.f?FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(LocalVel.Y),FMath::Max(FMath::Abs(LocalVel.X),1.))):0.f;
 // Smoothed stick: about 0.25 s to full lock, quicker back to centre (keyboard and pad feel the same).
 const float SteerRate=(FMath::Abs(Steering)>FMath::Abs(SteerInput)&&Steering*SteerInput>=0.f)?4.f:7.f;
 SteerInput=FMath::FInterpConstantTo(SteerInput,Steering,Dt,SteerRate);
 const float MaxSteer=FMath::Max(FMath::Max(4.f,33.f/(1.f+Speed/42.f)),FMath::Min(33.f,BodySlip+8.f));
 SteerAngle=FMath::FInterpTo(SteerAngle,SteerInput*MaxSteer,Dt,10.f);
 const bool Braking=Reverse>.02f&&ForwardSpeed>70;
 const double RearDrive=DriveForce(Dt,ForwardSpeed,bAllowDrive,Braking);
 if(Throttle>.02f||Reverse>.02f){bParked=false;StillSeconds=0;}
 else if(FMath::Abs(ForwardSpeed)<45.){StillSeconds+=Dt;if(StillSeconds>.6f)bParked=true;}
 else StillSeconds=0;
 int32 Supports=0;
 const FTransform Pose=GetActorTransform();
 for(int32 I=0;I<4;++I){
  const bool Front=I<2;const FVector Mount=WheelMount(Pose,I);
  FHitResult Hit;if(!Region->TraceDriveSurface(Hit,Mount,Mount-Up*SpringRayCm,this))continue;
  const FVector Normal=Hit.ImpactNormal;const FVector PointV=Chassis->GetPhysicsLinearVelocityAtPoint(Mount);
  const double MassScale=Spec.MassKg/1400.;
  const double Spring=FMath::Clamp((SpringRestCm-Hit.Distance)*SpringRate*MassScale-FVector::DotProduct(PointV,Normal)*2100.*MassScale,0.,950000.*MassScale);
  if(Spring>0.)++Supports;
  Chassis->AddForceAtLocation(Normal*Spring,Mount);
  const FVector WheelF=FVector::VectorPlaneProject(Fwd.RotateAngleAxis(Front?SteerAngle:0,Up),Normal).GetSafeNormal();
  const FVector WheelR=FVector::CrossProduct(Normal,WheelF).GetSafeNormal();
  const FVector CV=Chassis->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint);
  const double Long=FVector::DotProduct(CV,WheelF),Lat=FVector::DotProduct(CV,WheelR);
  if(bParked){
   // Handbrake on every wheel: hold the car still, slope included.
   const double Hold=Spring*1.1;
   const double Px=FMath::Clamp(-Long*3000.+Spring*WheelF.Z,-Hold,Hold),Py=FMath::Clamp(-Lat*3000.+Spring*WheelR.Z,-Hold,Hold);
   Chassis->AddForceAtLocation(WheelF*Px+WheelR*Py,Hit.ImpactPoint);
   continue;
  }
  // Drive split: 0 rear-wheel drive, 1 front-wheel drive, in between all-wheel drive.
  double Fx=RearDrive*(Front?Spec.FrontShare:1.-Spec.FrontShare);
  Fx-=Spring*.015*FMath::Clamp(Long/90.,-1.,1.);
  if(Braking||(!Front&&bHand)){const double BrakeLimit=Braking?Reverse*Spring*.98*Spec.Brake:Spring*.9;Fx-=FMath::Clamp(Long*750.*Spec.Brake,-BrakeLimit,BrakeLimit);}
  const double Aero=1.+Spec.Downforce*FMath::Min(1.,FMath::Square(Speed/250.));
  const double Grip=Spring*((!Front&&bHand)?.62:1.)*Spec.Grip*Aero*(bFlatTyres?.55:1.);const bool bSlide=bHand&&!Front;
  // Friction circle: what the tyre spends on driving or braking is lost for cornering
  // (wheelspin out of a corner pushes the rear out on a rear-wheel-drive car).
  // Traction control: the wheel never takes more than 85% of its grip for driving or braking,
  // and the rest still holds the car sideways (only a stab of throttle or the handbrake breaks it loose).
  Fx=FMath::Clamp(Fx,-Grip*.85,Grip*.85);
  // Road-car balance: the rear holds a little more than the front (gentle understeer, no snap oversteer).
  const double LatLimit=Grip*(Front?.95:1.1)*FMath::Sqrt(FMath::Max(.5,1.-.6*FMath::Square(Fx/FMath::Max(Grip,1.))));
  // Slip-angle curve (Pacejka magic formula): grip builds up to about 9 degrees of slip, then fades a little.
  const double SlipAngle=FMath::Atan2(Lat,FMath::Max(FMath::Abs(Long),150.));
  const double Bx=(bSlide?5.:8.)*SlipAngle;
  // Rear tyres keep their peak grip past the limit, so a slide can be caught.
  const double Curve=1.6*FMath::Atan(Bx-.5*(Bx-FMath::Atan(Bx)));
  const double FyTyre=-LatLimit*FMath::Sin((!Front&&!bSlide)?FMath::Clamp(Curve,-HALF_PI,HALF_PI):Curve);
  // Walking pace: plain damping stops the car creeping sideways; the side pull of a slope is cancelled.
  const double FyLow=FMath::Clamp(-Lat*(bSlide?210.:3000.),-LatLimit,LatLimit);
  const double Blend=FMath::Clamp((FMath::Sqrt(Long*Long+Lat*Lat)-150.)/350.,0.,1.);
  const double Fy=FMath::Lerp(FyLow,FyTyre,Blend)+(bSlide?0.:FMath::Clamp(Spring*WheelR.Z,-LatLimit,LatLimit));
  FVector Force=WheelF*Fx+WheelR*Fy;Force=Force.GetClampedToMaxSize(Grip*1.02);
  // Suspension geometry: tyre forces act at the roll centre, not at the road, so the body leans
  // in corners without the car tipping over.
  const FVector RollCentre=Hit.ImpactPoint+Up*FVector::DotProduct(Chassis->GetCenterOfMass()-Hit.ImpactPoint,Up)*.7;
  Chassis->AddForceAtLocation(Force,RollCentre);
 }
 // Arcade handling (NFS style): the stick sets how fast the car turns, at any speed, and the car
 // follows its nose instead of sliding wide. The handbrake loosens the grip for drifts.
 if(Supports>=2&&!bParked){
  const double Dir=ForwardSpeed>=0.?1.:-1.;
  const float Ramp=FMath::Clamp(Speed/25.f,0.f,1.f);
  const double WantDeg=SteerInput*95.f/(1.f+Speed/190.f)*Ramp*(bHand?1.4f:1.f);
  const double Yaw=FVector::DotProduct(Chassis->GetPhysicsAngularVelocityInRadians(),Up);
  Chassis->AddTorqueInRadians(Up*(FMath::DegreesToRadians(WantDeg)*Dir-Yaw)*(bHand?3.:8.),NAME_None,true);
  const double LatV=FVector::DotProduct(Velocity,Right);
  if(Speed>12.f){
   const double K=bHand?.5:5.;
   // Sideways speed is turned back into forward speed (the car keeps its momentum through the corner).
   Chassis->AddForce((-Right*LatV*K+Fwd*Dir*FMath::Abs(LatV)*K*(bHand?.2:.55))*Ramp,NAME_None,true);
  }
 }
 const FVector Horizontal(Velocity.X,Velocity.Y,0.);
 // Air drag: 0.5 * rho * CdA * v^2, in Unreal units (cm, kg).
 Chassis->AddForce(-Horizontal*Horizontal.Size()*.006125*Spec.CdA);
 return Supports;
}
ARuptureTraffic::ARuptureTraffic(){PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.05f;SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));}
bool ARuptureTraffic::ConfigureWorldCollision(UStaticMesh* Mesh){
#if WITH_EDITOR
 if(!Mesh||!Mesh->GetBodySetup())return false;
 UBodySetup* Body=Mesh->GetBodySetup();Body->CollisionTraceFlag=CTF_UseComplexAsSimple;Body->bDoubleSidedGeometry=true;Body->InvalidatePhysicsData();Body->CreatePhysicsMeshes();Mesh->MarkPackageDirty();return true;
#else
 return false;
#endif
}
UStaticMesh* ARuptureTraffic::GetModel(int32 I)const{return CarModels.IsValidIndex(I)?CarModels[I].Get():nullptr;}
USkeletalMesh* ARuptureTraffic::GetAnimatedModel(int32 I)const{
 if(!CarNames.IsValidIndex(I))return nullptr;
 return AnimatedCarModels.FindRef(FName(*CarNames[I]));
}
bool ARuptureTraffic::Ground(FVector& P,AActor* Ignore)const{return RoadGround(GetWorld(),P,Ignore);}
void ARuptureTraffic::BeginPlay(){Super::BeginPlay();SpawnAgents(false);SpawnAgents(true);}
void ARuptureTraffic::SpawnAgents(bool bFoot){
 if(bFoot)LoadPedestrians();
 if((bFoot&&!HumanModel&&PedMeshes.IsEmpty())||(!bFoot&&CarModels.IsEmpty()))return;
 APlayerController* PC=GetWorld()->GetFirstPlayerController();
 const APawn* Player=PC?PC->GetPawn():nullptr;
 if(!Player)return;
 if(const auto* Legacy=Cast<ARuptureDrivePawn>(Player)){if(Legacy->IsLoading())return;}
 else if(const auto* Trial=Cast<ARuptureChaosController>(PC)){if(!Trial->IsTrialReady())return;}
 else return;
 const FVector Position=RupturePlayerFocus(GetWorld());
 TArray<FRupturePath> Paths=bFoot?FootPaths:CarPaths;
 for(int32 I=0;I<Paths.Num();++I)if(Paths[I].RouteId.IsEmpty())Paths[I].RouteId=FString::Printf(TEXT("pilot_%d_%d"),bFoot?1:0,I);
 for(TActorIterator<ARuptureRegion> It(GetWorld());It;++It){
  // Imported pilot routes get the same keep-right correction as the regional ones.
  if(!bFoot)for(FRupturePath& P:Paths)It->AdjustTrafficPath(P);
  It->GetNearbyTrafficPaths(Position,bFoot,Paths);break;
 }
 Paths.RemoveAll([](const FRupturePath& P){return P.Points.Num()<2;});
 Paths.Sort([&](const FRupturePath& A,const FRupturePath& B){return FVector::DistSquared2D(A.Points[0],Position)<FVector::DistSquared2D(B.Points[0],Position);});
 const int32 Limit=bFoot?PedestrianLimit:TrafficLimit;
 int32 Count=0;for(const FAgent& A:Agents)if(A.Actor.IsValid()&&A.bPedestrian==bFoot)++Count;
 for(int32 I=0;I<Paths.Num()&&Count<Limit;++I){
  const FRupturePath& Path=Paths[I];
  if(FVector::Dist2D(Path.Points[0],Position)>120000)continue;
  if(Agents.ContainsByPredicate([&Path,bFoot](const FAgent& A){return A.Actor.IsValid()&&A.Path.RouteId==Path.RouteId&&A.bPedestrian==bFoot;}))continue;
  FVector P=Path.Points[0];if(!Ground(P,nullptr))continue;P.Z+=bFoot?0:70;
  const FRotator Rot=(Path.Points[1]-Path.Points[0]).Rotation();
  if(FVector::Dist2D(P,Position)<4500)continue;
  if(Agents.ContainsByPredicate([&P](const FAgent& A){return A.Actor.IsValid()&&FVector::Dist2D(P,A.Actor->GetActorLocation())<650;}))continue;
  FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  AActor* A=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),P,FRotator(0,Rot.Yaw,0),Params);if(!A)continue;
  UBoxComponent* Root=NewObject<UBoxComponent>(A);A->SetRootComponent(Root);Root->InitBoxExtent(bFoot?FVector(20,20,80):FVector(202,85,28));Root->SetMobility(EComponentMobility::Movable);Root->SetCollisionProfileName(bFoot?TEXT("NoCollision"):TEXT("BlockAllDynamic"));A->AddInstanceComponent(Root);Root->RegisterComponent();
  A->SetActorLocationAndRotation(P,FRotator(0,Rot.Yaw,0));
  if(bFoot){
   AddHuman(A,Root);
  }else{
   UStaticMeshComponent* Car=NewObject<UStaticMeshComponent>(A);Car->SetupAttachment(Root);A->AddInstanceComponent(Car);Car->RegisterComponent();
   FitCar(Car,GetModel(I%CarModels.Num()),-70,ModelYawOffset);
  }
  FAgent Agent;Agent.Actor=A;Agent.Path=Path;Agent.bPedestrian=bFoot;Agent.Model=bFoot?0:I%CarModels.Num();Agents.Add(MoveTemp(Agent));++Count;
 }
}
void ARuptureTraffic::Tick(float Dt){
 Super::Tick(Dt);Dt=FMath::Min(Dt,.12f);
 for(FAgent& A:Agents){
  AActor* Actor=A.Actor.Get();if(!Actor)continue;
  APlayerController* PC=GetWorld()->GetFirstPlayerController();APawn* Pawn=PC?PC->GetPawn():nullptr;
  const FVector Focus=RupturePlayerFocus(GetWorld());
  if(Pawn&&FVector::Dist2D(Actor->GetActorLocation(),Focus)>180000){Actor->Destroy();continue;}
  if(A.bDead){
   // Shot pedestrian: stays on the ground, removed once the player has left.
   A.Wait+=Dt;if(A.Wait>45.f&&FVector::Dist2D(Actor->GetActorLocation(),Focus)>6000.)Actor->Destroy();
   continue;
  }
  if(A.bCrashed){
   // Knocked car: left to physics, removed once out of sight.
   A.Wait+=Dt;if(A.Wait>40.f&&(!Pawn||FVector::Dist2D(Actor->GetActorLocation(),Pawn->GetActorLocation())>9000.))Actor->Destroy();
   continue;
  }
  const auto& Route=A.Path;const auto& Points=Route.Points;
  if(A.Segment+1>=Points.Num()){Actor->Destroy();continue;}
  const FVector Start=Points[A.Segment],End=Points[A.Segment+1],Delta=End-Start;
  const double Length=Delta.Size2D();if(Length<1){A.Segment++;A.Along=0;continue;}
  const FVector Dir=Delta.GetSafeNormal2D();double Target=A.bPedestrian?(A.bFlee?440.:135.):Route.SpeedKmh/0.036;
  // Contact with the player's car: the traffic car becomes a physics body and takes the hit.
  if(!A.bPedestrian&&Pawn){
   const UPrimitiveComponent* PB=Cast<UPrimitiveComponent>(Pawn->GetRootComponent());
   const FVector Rel=Pawn->GetActorLocation()-Actor->GetActorLocation();
   if(PB&&PB->IsSimulatingPhysics()&&Rel.SizeSquared2D()<FMath::Square(560.)&&FMath::Abs(Rel.Z)<220.){
    // Separating axes on the two car footprints, 40 cm early so physics resolves the impact.
    const FVector2D Ca(Actor->GetActorLocation()),Cb(Pawn->GetActorLocation());
    const FVector2D Ax[4]={FVector2D(Actor->GetActorForwardVector()).GetSafeNormal(),FVector2D(Actor->GetActorRightVector()).GetSafeNormal(),FVector2D(Pawn->GetActorForwardVector()).GetSafeNormal(),FVector2D(Pawn->GetActorRightVector()).GetSafeNormal()};
    const double Ea[2]={202.,85.},Eb[2]={205.,85.};bool bTouch=true;
    for(int32 K=0;K<4&&bTouch;++K){
     const double Ra=Ea[0]*FMath::Abs(FVector2D::DotProduct(Ax[0],Ax[K]))+Ea[1]*FMath::Abs(FVector2D::DotProduct(Ax[1],Ax[K]));
     const double Rb=Eb[0]*FMath::Abs(FVector2D::DotProduct(Ax[2],Ax[K]))+Eb[1]*FMath::Abs(FVector2D::DotProduct(Ax[3],Ax[K]));
     if(FMath::Abs(FVector2D::DotProduct(Cb-Ca,Ax[K]))>Ra+Rb+40.)bTouch=false;
    }
    const FVector OwnV=Dir*A.Speed;
    if(bTouch&&(PB->GetPhysicsLinearVelocity()-OwnV).Size2D()>150.){
     if(UBoxComponent* Box=Cast<UBoxComponent>(Actor->GetRootComponent())){
      Box->SetCollisionProfileName(TEXT("PhysicsActor"));Box->SetSimulatePhysics(true);
      Box->SetMassOverrideInKg(NAME_None,1250.f,true);Box->SetLinearDamping(.3f);Box->SetAngularDamping(.9f);
      Box->SetPhysicsLinearVelocity(OwnV);
      A.bCrashed=true;A.Wait=0;
      UE_LOG(LogTemp,Display,TEXT("Rupture: traffic car hit at %.0f km/h"),(PB->GetPhysicsLinearVelocity()-OwnV).Size2D()*.036);
      continue;
     }
    }
   }
  }
  // Brake before obstacles, including the player's physical chassis and other traffic.
  if(!A.bPedestrian){
   FHitResult Obstacle;FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureTraffic),false,Actor);
   const FVector Pos=Actor->GetActorLocation(),Ahead=Pos+Dir*FMath::Max(330.,A.Speed*1.25);
   if(GetWorld()->SweepSingleByChannel(Obstacle,Pos,Ahead,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(55),Q))Target=0;
   // The player on foot in front of the car.
   if(const auto* Car=Cast<ARuptureDrivePawn>(Pawn))if(Car->IsOnFoot()&&FMath::PointDistToSegment(Focus,Pos,Ahead+Dir*200.)<260.)Target=0;
  }
  A.Speed=FMath::FInterpConstantTo(A.Speed,float(Target),Dt,Target<A.Speed?650.f:220.f);
  const float Next=FMath::Min(float(Length),A.Along+A.Speed*Dt);
  FVector P=FMath::Lerp(Start,End,Next/Length);if(!Ground(P,Actor)){A.Speed=0;continue;}
  P.Z+=A.bPedestrian?0:70;FHitResult Hit;
  const FRotator Want(0,Dir.Rotation().Yaw,0);
  Actor->SetActorLocationAndRotation(P,FMath::RInterpTo(Actor->GetActorRotation(),Want,Dt,7),!A.bPedestrian,&Hit);
  if(Hit.bBlockingHit){A.Speed=0;continue;}
  A.Along=Next;
  if(A.bPedestrian)if(USkeletalMeshComponent* Body=Actor->FindComponentByClass<USkeletalMeshComponent>())if(URuptureWalkerAnim* Anim=Cast<URuptureWalkerAnim>(Body->GetAnimInstance())){Anim->Speed=A.Speed;Anim->MoveDir=FVector2D(1,0);}
  if(A.bPedestrian&&HumanModel){
   if(UPoseableMeshComponent* Human=Actor->FindComponentByClass<UPoseableMeshComponent>()){
    const FReferenceSkeleton& Ref=HumanModel->GetRefSkeleton();const auto& Base=Ref.GetRefBonePose();
    if(Human->BoneSpaceTransforms.Num()==Base.Num()){
     A.WalkPhase+=Dt*A.Speed*.047f;Human->BoneSpaceTransforms=Base;
     // Derive local hinge axes from the imported reference pose, not bone Euler assumptions.
     TArray<FTransform> ComponentPose;ComponentPose.SetNum(Base.Num());
     for(int32 J=0;J<Base.Num();++J){int32 Parent=Ref.GetParentIndex(J);ComponentPose[J]=Parent>=0?Base[J]*ComponentPose[Parent]:Base[J];}
     const FVector Side=FRotator(0,-ModelYawOffset,0).RotateVector(FVector::RightVector);
     for(int32 J=0;J<Base.Num();++J){const FString Name=Ref.GetBoneName(J).ToString();const bool Negative=Name.EndsWith(TEXT(".N"))||Name.EndsWith(TEXT("_N"));const double Wave=FMath::Sin(A.WalkPhase+(Negative?0:PI));double Angle=0;
      if(Name.StartsWith(TEXT("Thigh")))Angle=Wave*20;else if(Name.StartsWith(TEXT("Shin")))Angle=FMath::Max(0.,-Wave)*28;else if(Name.StartsWith(TEXT("UpperArm")))Angle=-Wave*15;else continue;
      const FVector Axis=ComponentPose[J].GetRotation().UnrotateVector(Side).GetSafeNormal();
      Human->BoneSpaceTransforms[J].SetRotation((Base[J].GetRotation()*FQuat(Axis,FMath::DegreesToRadians(Angle))).GetNormalized());
     }
     Human->MarkRefreshTransformDirty();
    }
   }
  }
  if(A.Along>=Length-.1){A.Segment++;A.Along=0;}
 }
 Agents.RemoveAll([](const FAgent& A){return !A.Actor.IsValid();});
 PopulationClock+=Dt;if(PopulationClock>4){PopulationClock=0;SpawnAgents(false);SpawnAgents(true);}
 // Replenish completed routes away from the player; never teleport an active car.
}
ARuptureRegion* ARuptureDrivePawn::GetRegion()const{return Region;}
ARuptureTraffic* ARuptureDrivePawn::GetTraffic()const{return Traffic;}
ARuptureCareer* ARuptureDrivePawn::GetCareer()const{return Career;}
UStaticMesh* ARuptureDrivePawn::GetBeaconMesh()const{return BeaconMesh;}
UMaterialInterface* ARuptureDrivePawn::GetBeaconMaterial()const{return BeaconMaterial;}
void ARuptureDrivePawn::SetCarIndex(int32 Index){if(Traffic&&Traffic->CarModels.IsValidIndex(Index)&&Index!=CarIndex){CarIndex=Index;ApplyModel();}}
void ARuptureDrivePawn::SetRaceLock(bool bLock){if(bRaceLock&&!bLock){bHand=false;Reverse=0;}bRaceLock=bLock;}
bool ARuptureDrivePawn::BeginTransfer(const FVector& Where,float Yaw){
 if(!Region||!Region->IsTravelPositionAvailable(Where))return false;
 BeforeTravel=GetActorTransform();bTravelPending=true;
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 SetActorLocationAndRotation(Where,FRotator(0,Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 SpawnAnchor=Where;Respawn=GetActorTransform();bDriveReady=false;bLoadingError=false;bStreamGuard=false;LoadingSeconds=GroundStableSeconds=0;Recenter();
 return true;
}
void ARuptureDrivePawn::CareerEvent(){if(bMenuOpen)return;if(IsOnFoot()){if(Street)Street->Interact();return;}if(Career)Career->OnEventKey();}
void ARuptureDrivePawn::UIUp(){if(bMenuOpen){MenuInput(-1,0);return;}if(Street&&Street->HandleUI(0))return;if(Career)Career->OnUIKey(0);}
void ARuptureDrivePawn::UIDown(){if(bMenuOpen){MenuInput(1,0);return;}if(Street&&Street->HandleUI(1))return;if(Career)Career->OnUIKey(1);}
void ARuptureDrivePawn::UILeft(){if(bMenuOpen){MenuInput(0,-1);return;}if(Career)Career->OnUIKey(2);}
void ARuptureDrivePawn::UIRight(){if(bMenuOpen){MenuInput(0,1);return;}if(Career)Career->OnUIKey(3);}
void ARuptureDrivePawn::UIConfirm(){if(bMenuOpen)return;if(Street&&Street->HandleUI(4))return;if(IsOnFoot())return;if(Career)Career->OnUIKey(4);}
void ARuptureDrivePawn::UIBack(){if(bMenuOpen)return;if(Street&&Street->HandleUI(5))return;if(Career)Career->OnUIKey(5);}
void ARuptureDrivePawn::CareerBoard(){if(!bMenuOpen&&Career&&bDriveReady)Career->OnBoardKey();}
double FRuptureCarSpec::TorqueAt(double Rpm)const{
 if(Torque.IsEmpty())return 0.;
 if(Rpm<=Torque[0].X)return Torque[0].Y;
 for(int32 I=1;I<Torque.Num();++I)if(Rpm<=Torque[I].X){
  const double T=(Rpm-Torque[I-1].X)/FMath::Max(1.,Torque[I].X-Torque[I-1].X);
  return FMath::Lerp(Torque[I-1].Y,Torque[I].Y,T);
 }
 return Torque.Last().Y;
}
void ARuptureDrivePawn::LoadCarCatalog(){
 FString Json;
 if(!FFileHelper::LoadFileToString(Json,*(FPaths::ProjectContentDir()/TEXT("RuptureRegion")/TEXT("cars.json")))){UE_LOG(LogTemp,Warning,TEXT("Rupture: cars.json missing, every car uses default figures"));return;}
 TSharedPtr<FJsonObject> Root;auto Reader=TJsonReaderFactory<>::Create(Json);
 const TSharedPtr<FJsonObject>* Cars=nullptr;
 if(!FJsonSerializer::Deserialize(Reader,Root)||!Root.IsValid()||!Root->TryGetObjectField(TEXT("cars"),Cars)||!Cars)return;
 for(const auto& Pair:(*Cars)->Values){
  const TSharedPtr<FJsonObject> O=Pair.Value.IsValid()?Pair.Value->AsObject():nullptr;if(!O.IsValid())continue;
  FRuptureCarSpec C;
  O->TryGetStringField(TEXT("name"),C.Name);O->TryGetStringField(TEXT("brand"),C.Brand);O->TryGetStringField(TEXT("engine"),C.Engine);
  O->TryGetStringField(TEXT("drive"),C.Drive);O->TryGetStringField(TEXT("gearbox"),C.Gearbox);
  O->TryGetNumberField(TEXT("year"),C.Year);O->TryGetNumberField(TEXT("price"),C.Price);
  O->TryGetNumberField(TEXT("hp"),C.Hp);O->TryGetNumberField(TEXT("torque"),C.TorquePeak);O->TryGetNumberField(TEXT("mass"),C.MassKg);
  O->TryGetNumberField(TEXT("top"),C.TopKmh);O->TryGetBoolField(TEXT("limited"),C.bLimited);O->TryGetNumberField(TEXT("redline"),C.Redline);
  O->TryGetNumberField(TEXT("final"),C.Final);O->TryGetNumberField(TEXT("tyreRadius"),C.TyreRadiusM);O->TryGetNumberField(TEXT("frontDrive"),C.FrontShare);
  O->TryGetNumberField(TEXT("grip"),C.Grip);O->TryGetNumberField(TEXT("dragArea"),C.CdA);O->TryGetNumberField(TEXT("downforce"),C.Downforce);O->TryGetNumberField(TEXT("frontWeight"),C.FrontWeight);O->TryGetNumberField(TEXT("cylinders"),C.Cylinders);O->TryGetBoolField(TEXT("turbo"),C.bTurbo);
  const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
  if(O->TryGetArrayField(TEXT("ratios"),Rows)&&Rows&&Rows->Num()>0){C.Ratios.Reset();for(const auto& V:*Rows)C.Ratios.Add(V->AsNumber());}
  if(O->TryGetArrayField(TEXT("torqueCurve"),Rows)&&Rows&&Rows->Num()>1){
   C.Torque.Reset();
   for(const auto& V:*Rows){const TArray<TSharedPtr<FJsonValue>>* P=nullptr;if(V->TryGetArray(P)&&P&&P->Num()==2)C.Torque.Add(FVector2D((*P)[0]->AsNumber(),(*P)[1]->AsNumber()));}
  }
  if(C.MassKg<500||C.Ratios.IsEmpty()||C.Torque.Num()<2||C.TyreRadiusM<.2)continue;
  CarCatalog.Add(FString(Pair.Key),MoveTemp(C));
 }
 UE_LOG(LogTemp,Display,TEXT("Rupture: %d cars with manufacturer performance figures"),CarCatalog.Num());
}
bool ARuptureDrivePawn::GetBaseSpec(const FString& Car,FRuptureCarSpec& Out)const{
 if(const FRuptureCarSpec* C=CarCatalog.Find(Car)){Out=*C;return true;}
 Out=FRuptureCarSpec();return false;
}
FRuptureCarSpec ARuptureDrivePawn::ApplyTuningTo(const FRuptureCarSpec& Base,const FRuptureTuning& T){
 FRuptureCarSpec C=Base;
 for(FVector2D& P:C.Torque)P.Y*=T.Torque;
 C.Hp*=T.Torque;C.TorquePeak*=T.Torque;C.MassKg*=T.Mass;C.Grip*=T.Grip;C.Brake*=T.Brake;C.Final*=T.Final;C.ShiftScale*=T.Shift;
 return C;
}
void ARuptureDrivePawn::RefreshSpec(){
 FRuptureCarSpec Base;GetBaseSpec(VehicleName(),Base);
 const FRuptureTuning* T=Tunings.Find(VehicleName());
 Spec=T?ApplyTuningTo(Base,*T):Base;
 if(bDriveReady&&Chassis->IsSimulatingPhysics())Chassis->SetMassOverrideInKg(NAME_None,float(Spec.MassKg),true);
}
void ARuptureDrivePawn::SetTuning(const FString& Car,const FRuptureTuning& T){Tunings.Add(Car,T);if(Car==VehicleName())RefreshSpec();}
UStaticMesh* ARuptureDrivePawn::GetCubeMesh()const{return CubeMesh;}
void ARuptureDrivePawn::EnterShowroom(const FTransform& Where){
 if(bCockpitView){bCockpitView=false;CockpitCamera->SetActive(false);Camera->SetActive(true);if(Visual)Visual->SetOwnerNoSee(false);if(AnimatedVisual)AnimatedVisual->SetOwnerNoSee(false);}
 bShowroom=true;Throttle=Reverse=Steering=0;bHand=false;
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 SetActorTransform(Where,false,nullptr,ETeleportType::TeleportPhysics);
 EngineRpm=850.f;ForwardGear=1;
}
void ARuptureDrivePawn::SetShowroomYaw(float Yaw){if(bShowroom)SetActorRotation(FRotator(0,Yaw,0),ETeleportType::TeleportPhysics);}
void ARuptureDrivePawn::ExitShowroom(const FVector& Road,float Yaw){
 if(!bShowroom)return;
 bShowroom=false;
 if(!BeginTransfer(Road,Yaw)){
  // Sector unavailable: fall back to the last validated road position.
  SetActorTransform(LastSafeTransform,false,nullptr,ETeleportType::TeleportPhysics);
  SpawnAnchor=GetActorLocation();bDriveReady=false;LoadingSeconds=GroundStableSeconds=0;
 }
}
namespace {
bool NameHas(const FString& Name,std::initializer_list<const TCHAR*> Words){
 for(const TCHAR* W:Words)if(Name.Contains(W,ESearchCase::IgnoreCase))return true;
 return false;
}
void Recolor(UMaterialInstanceDynamic* M,UTexture* White,const FLinearColor& Color,double Metallic,double Roughness){
 TArray<FMaterialParameterInfo> Infos;TArray<FGuid> Ids;
 M->GetAllVectorParameterInfo(Infos,Ids);
 for(const FMaterialParameterInfo& P:Infos){
  const FString N=P.Name.ToString();
  if(NameHas(N,{TEXT("basecolor"),TEXT("base color"),TEXT("albedo"),TEXT("diffuse"),TEXT("tint")})||N.Equals(TEXT("Color"),ESearchCase::IgnoreCase))
   M->SetVectorParameterValue(P.Name,Color);
 }
 Infos.Reset();Ids.Reset();M->GetAllTextureParameterInfo(Infos,Ids);
 for(const FMaterialParameterInfo& P:Infos){
  const FString N=P.Name.ToString();
  if(White&&NameHas(N,{TEXT("basecolor"),TEXT("base color"),TEXT("albedo"),TEXT("diffuse")}))M->SetTextureParameterValue(P.Name,White);
 }
 Infos.Reset();Ids.Reset();M->GetAllScalarParameterInfo(Infos,Ids);
 for(const FMaterialParameterInfo& P:Infos){
  const FString N=P.Name.ToString();
  if(NameHas(N,{TEXT("metallic"),TEXT("metalness")}))M->SetScalarParameterValue(P.Name,float(Metallic));
  else if(NameHas(N,{TEXT("roughness")}))M->SetScalarParameterValue(P.Name,float(Roughness));
 }
}
}
void RupturePaintMesh(UMeshComponent* Mesh,UTexture* White,const FLinearColor* Body,int32 Finish,const FLinearColor* Rim){
 if(!Mesh)return;
 const TArray<FName> Slots=Mesh->GetMaterialSlotNames();
 for(int32 I=0;I<Mesh->GetNumMaterials();++I){
  UMaterialInterface* Base=Mesh->GetMaterial(I);if(!Base)continue;
  // The slot name decides ('Paint' / 'Details' after the paint split); material name only without slots.
 const FString Slot=Slots.IsValidIndex(I)&&!Slots[I].IsNone()?Slots[I].ToString():FString();
 const FString Name=Slot.IsEmpty()?Base->GetName():Slot;
  const bool bBody=NameHas(Name,{TEXT("bodywork"),TEXT("paint"),TEXT("carross"),TEXT("body")})&&!NameHas(Name,{TEXT("under"),TEXT("glass")});
  const bool bRimSlot=NameHas(Name,{TEXT("alloy"),TEXT("rim"),TEXT("wheel"),TEXT("jante")});
  if(bBody&&Body){
   UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Base,Mesh);
   Recolor(M,White,*Body,Finish==1?.75:Finish==2?0.:.2,Finish==1?.28:Finish==2?.72:.18);
   Mesh->SetMaterial(I,M);
  }else if(bRimSlot&&Rim){
   UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Base,Mesh);
   Recolor(M,White,*Rim,.85,.22);
   Mesh->SetMaterial(I,M);
  }
 }
}
UTexture* ARuptureDrivePawn::GetWhiteTexture()const{return WhiteTexture;}
void ARuptureDrivePawn::SetPaint(bool bNewPaint,const FLinearColor& Body,int32 Finish,bool bNewRim,const FLinearColor& Rim){
 bPaint=bNewPaint;PaintColor=Body;PaintFinish=Finish;bRimPaint=bNewRim;RimColor=Rim;
 Visual->EmptyOverrideMaterials();AnimatedVisual->EmptyOverrideMaterials();
 ApplyPaint();
}
void ARuptureDrivePawn::ApplyPaint(){
 const FLinearColor* Body=bPaint?&PaintColor:nullptr;const FLinearColor* Rim=bRimPaint?&RimColor:nullptr;
 if(!Body&&!Rim)return;
 RupturePaintMesh(Visual,WhiteTexture,Body,PaintFinish,Rim);
 RupturePaintMesh(AnimatedVisual,WhiteTexture,Body,PaintFinish,Rim);
}
void ARuptureDrivePawn::SetFlatTyres(bool bFlat){bFlatTyres=bFlat;}
ARuptureGameMode::ARuptureGameMode(){DefaultPawnClass=ARuptureDrivePawn::StaticClass();HUDClass=ARuptureHUD::StaticClass();}
void ARuptureHUD::DrawMinimap(const ARuptureDrivePawn* Car){
 ARuptureRegion* Region=Car?Car->GetRegion():nullptr;if(!Region||!Canvas)return;
 const float S=FMath::Clamp(Canvas->ClipY*.3f,180.f,320.f),X0=30.f,Y0=Canvas->ClipY-S-80.f,CX=X0+S*.5f,CY=Y0+S*.5f;
 const double Scale=S/70000.; // 700 m across
 const FVector Pos=Car->PlayerLocation();
 const float Now=GetWorld()->GetTimeSeconds();
 if(FVector::DistSquared2D(Pos,MapCacheAt)>FMath::Square(4000.)||Now-MapCacheTime>2.f){
  MapCache.Reset();Region->GetMapSegments(Pos,S*.75/Scale,MapCache);MapCacheAt=Pos;MapCacheTime=Now;
 }
 DrawRect(FLinearColor(.02f,.035f,.03f,.72f),X0,Y0,S,S);
 const FVector Fwd=Car->GetActorForwardVector().GetSafeNormal2D(),Right=FVector::CrossProduct(FVector::UpVector,Fwd);
 auto ToMap=[&](const FVector2D& W){const FVector D(W.X-Pos.X,W.Y-Pos.Y,0);return FVector2D(CX+FVector::DotProduct(D,Right)*Scale,CY-FVector::DotProduct(D,Fwd)*Scale);};
 auto Clip=[&](FVector2D& A,FVector2D& B){
  // Liang-Barsky against the map square.
  double T0=0,T1=1;const FVector2D D=B-A;
  const double P[4]={-D.X,D.X,-D.Y,D.Y},Q[4]={A.X-X0,X0+S-A.X,A.Y-Y0,Y0+S-A.Y};
  for(int32 K=0;K<4;++K){
   if(FMath::Abs(P[K])<1e-9){if(Q[K]<0)return false;continue;}
   const double T=Q[K]/P[K];if(P[K]<0){if(T>T1)return false;T0=FMath::Max(T0,T);}else{if(T<T0)return false;T1=FMath::Min(T1,T);}
  }
  const FVector2D A0=A;A=A0+D*T0;B=A0+D*T1;return true;
 };
 // Small roads first, main roads drawn over them.
 for(int32 Pass=0;Pass<3;++Pass)for(const FRuptureMapSegment& G:MapCache){
  const int32 Level=G.Kind<=2?2:G.Kind<=6?1:0;if(Level!=Pass)continue;
  FVector2D A=ToMap(G.A),B=ToMap(G.B);if(!Clip(A,B))continue;
  const FLinearColor Col=Level==2?FLinearColor(1.f,.78f,.3f,1):G.Kind==8?FLinearColor(.55f,.47f,.34f,.9f):G.Kind==7?FLinearColor(.7f,.7f,.7f,.95f):FLinearColor(.93f,.93f,.9f,1);
  DrawLine(A.X,A.Y,B.X,B.Y,Col,Level==2?3.5f:Level==1?2.5f:1.2f);
 }
 // Destination: marker on the map, or on its edge when farther away.
 const FVector Dest=Car->DestinationPosition();
 if(!Dest.IsZero()){
  FVector2D M=ToMap(FVector2D(Dest.X,Dest.Y));const FVector2D C(CX,CY);const FVector2D D=M-C;
  const double Half=S*.5-8.,K=FMath::Max(FMath::Abs(D.X),FMath::Abs(D.Y));if(K>Half)M=C+D*(Half/K);
  DrawRect(FLinearColor(.3f,.85f,1.f,1),M.X-5,M.Y-5,10,10);
 }
 // Player arrow.
 DrawLine(CX,CY-11,CX-7,CY+8,FLinearColor(1,.25f,.2f,1),3.f);DrawLine(CX,CY-11,CX+7,CY+8,FLinearColor(1,.25f,.2f,1),3.f);DrawLine(CX-7,CY+8,CX+7,CY+8,FLinearColor(1,.25f,.2f,1),3.f);
 // Frame.
 const FLinearColor Edge(.8f,.85f,.9f,.8f);
 DrawLine(X0,Y0,X0+S,Y0,Edge,2);DrawLine(X0+S,Y0,X0+S,Y0+S,Edge,2);DrawLine(X0+S,Y0+S,X0,Y0+S,Edge,2);DrawLine(X0,Y0+S,X0,Y0,Edge,2);
}
void ARuptureHUD::DrawHUD(){
 Super::DrawHUD();if(!Canvas||!GEngine)return;
 APlayerController* PC=GetOwningPlayerController();const ARuptureDrivePawn* Car=PC?Cast<ARuptureDrivePawn>(PC->GetPawn()):nullptr;
 if(!Car)return;
 if(Car->IsMenuOpen()){
  const float W=Canvas->ClipX,H=Canvas->ClipY,X=W*.12f,Y=H*.16f;
  DrawRect(FLinearColor(.015f,.025f,.04f,.96f),0,0,W,H);
  DrawText(TEXT("RUPTURE / PAUSE"),FLinearColor::White,X,Y,GEngine->GetLargeFont(),1.7f);
  DrawText(TEXT("GRAPHISMES"),FLinearColor(.7f,.85f,1,1),X,Y+56,GEngine->GetLargeFont(),1.1f);
  DrawText(TEXT("Fleches haut/bas : choisir    gauche/droite : modifier    (applique tout de suite)"),FLinearColor(.65f,.7f,.78f,1),X,Y+86,GEngine->GetSmallFont(),1.f);
  TArray<FString> Labels,Values;Car->GetGraphicsRows(Labels,Values);
  for(int32 I=0;I<Labels.Num()&&I<Values.Num();++I){
   const float RY=Y+116+I*30.f;const bool Sel=I==Car->GetMenuRow();
   if(Sel)DrawRect(FLinearColor(.25f,.5f,.9f,.35f),X-10,RY-4,W*.62f,28);
   DrawText(Labels[I],Sel?FLinearColor::White:FLinearColor(.75f,.8f,.88f,1),X,RY,GEngine->GetSmallFont(),1.2f);
   DrawText(FString::Printf(TEXT("<  %s  >"),*Values[I]),Sel?FLinearColor(1,.8f,.35f,1):FLinearColor::White,X+W*.28f,RY,GEngine->GetSmallFont(),1.2f);
  }
  const float BY=Y+116+Labels.Num()*30.f+20;
  DrawText(TEXT("F12 : photo 4K   F9 : photo 8K     F5 / X : sauvegarder la position     Echap / Start : reprendre     F10 / Y : sauvegarder et quitter"),FLinearColor::White,X,BY,GEngine->GetSmallFont(),1.1f);
  DrawText(Car->GetMenuStatus(),FLinearColor(.7f,.9f,.75f,1),X,BY+32,GEngine->GetSmallFont(),1.1f);
  return;
 }
 if(Car->IsLoading()){
  const float W=Canvas->ClipX,H=Canvas->ClipY;
  DrawRect(FLinearColor(.018f,.024f,.035f,1),0,0,W,H);
  const float BarW=FMath::Min(640.f,W*.72f),X=(W-BarW)*.5f,Y=H*.59f;
  DrawText(TEXT("RUPTURE"),FLinearColor::White,X,H*.34f,GEngine->GetLargeFont(),2.0f);
  DrawText(TEXT("BOURGOGNE - FRANCHE-COMTE"),FLinearColor(.72f,.78f,.85f,1),X,H*.43f,GEngine->GetSmallFont(),1.15f);
  DrawText(Car->LoadingMessage(),Car->HasLoadingError()?FLinearColor(1,.48f,.38f,1):FLinearColor::White,X,Y-40,GEngine->GetSmallFont(),1.2f);
  DrawRect(FLinearColor(.10f,.13f,.18f,1),X,Y,BarW,8);
  DrawRect(FLinearColor(.40f,.68f,.9f,1),X,Y,BarW*Car->LoadingProgress(),8);
  DrawText(FString::Printf(TEXT("%d %% - Relief / routes / details / collisions"),FMath::RoundToInt(Car->LoadingProgress()*100)),FLinearColor(.72f,.78f,.85f,1),X,Y+20,GEngine->GetSmallFont(),1);
  if(Car->HasLoadingError())DrawText(TEXT("R : reessayer. Ne pas conduire sur une carte incomplete."),FLinearColor::White,X,Y+50,GEngine->GetSmallFont(),1);
  return;
 }
 ARuptureCareer* Career=Car->GetCareer();
 if(Career&&(Career->IsCinematic()||Career->IsInGarage())){Career->DrawCareerHUD(this,Canvas);return;}
 ARuptureStreet* Street=Car->GetStreet();
 if(Car->IsOnFoot()){
  DrawText(TEXT("A PIED"),FLinearColor::White,30,30,GEngine->GetLargeFont(),1);
  DrawMinimap(Car);
  if(Career)Career->DrawCareerHUD(this,Canvas);
  if(Street)Street->DrawHUD(this,Canvas);
  return;
 }
 DrawText(FString::Printf(TEXT("%s%s"),*Car->VehicleName(),Car->IsDrifting()?TEXT("   DRIFT"):TEXT("")),FLinearColor::White,30,30,GEngine->GetLargeFont(),1);
 {
  // Round speedometer, bottom right: graduated ring, speed arc, needle, digital speed in the middle.
  const double Top=FMath::Max(140.,FMath::CeilToDouble(Car->GetSpec().TopKmh/20.)*20.);
  const float R=FMath::Clamp(Canvas->ClipY*.15f,85.f,135.f),CX=Canvas->ClipX-R-40.f,CY=Canvas->ClipY-R-115.f;
  const float Kmh=FMath::Max(0.f,Car->SpeedKmh()),Fill=FMath::Clamp(float(Kmh/Top),0.f,1.f);
  const float A0=135.f,Sweep=270.f;
  auto At=[&](float Deg,float Rad){const float T=FMath::DegreesToRadians(Deg);return FVector2D(CX+FMath::Cos(T)*Rad,CY+FMath::Sin(T)*Rad);};
  auto Arc=[&](float From,float To,float Rad,FLinearColor C,float Thick){
   const int32 N=FMath::Max(2,FMath::CeilToInt((To-From)/4.f));
   for(int32 I=0;I<N;++I){const FVector2D P0=At(From+(To-From)*I/N,Rad),P1=At(From+(To-From)*(I+1)/N,Rad);DrawLine(P0.X,P0.Y,P1.X,P1.Y,C,Thick);}
  };
  Canvas->K2_DrawPolygon(nullptr,FVector2D(CX,CY),FVector2D(R+10,R+10),48,FLinearColor(.01f,.015f,.025f,.72f));
  Arc(A0,A0+Sweep,R,FLinearColor(.75f,.8f,.88f,1),3.f);
  Arc(A0+Sweep*.85f,A0+Sweep,R-7,FLinearColor(.9f,.18f,.15f,1),5.f);
  if(Fill>0)Arc(A0,A0+Sweep*Fill,R-7,Fill>.85f?FLinearColor(1,.25f,.2f,1):FLinearColor(.25f,.75f,1,1),5.f);
  for(int32 V=0;V<=int32(Top);V+=10){
   const float D=A0+Sweep*V/float(Top);const bool Major=V%20==0;
   const FVector2D P0=At(D,R-(Major?18:12)),P1=At(D,R-2);DrawLine(P0.X,P0.Y,P1.X,P1.Y,FLinearColor(.85f,.88f,.95f,1),Major?2.f:1.f);
   if(V%(Top>260?40:20)==0){
    const FString L=FString::FromInt(V);float TW=0,TH=0;GetTextSize(L,TW,TH,GEngine->GetSmallFont(),.9f);
    const FVector2D T=At(D,R-32);DrawText(L,FLinearColor(.8f,.84f,.9f,1),T.X-TW*.5f,T.Y-TH*.5f,GEngine->GetSmallFont(),.9f);
   }
  }
  const FVector2D Tip=At(A0+Sweep*Fill,R-14),Tail=At(A0+Sweep*Fill+180.f,14);
  DrawLine(Tail.X,Tail.Y,Tip.X,Tip.Y,FLinearColor(1,.3f,.15f,1),3.f);
  Canvas->K2_DrawPolygon(nullptr,FVector2D(CX,CY),FVector2D(7,7),16,FLinearColor(.9f,.9f,.95f,1));
  const FString Speed=FString::FromInt(FMath::RoundToInt(Kmh));float TW=0,TH=0;
  GetTextSize(Speed,TW,TH,GEngine->GetLargeFont(),2.4f);DrawText(Speed,FLinearColor::White,CX-TW*.5f,CY+R*.18f,GEngine->GetLargeFont(),2.4f);
  GetTextSize(TEXT("km/h"),TW,TH,GEngine->GetSmallFont(),1.f);DrawText(TEXT("km/h"),FLinearColor(.7f,.75f,.82f,1),CX-TW*.5f,CY+R*.18f+46,GEngine->GetSmallFont(),1.f);
  const FString Gear=Car->GearLabel();GetTextSize(Gear,TW,TH,GEngine->GetLargeFont(),1.3f);
  DrawText(Gear,FLinearColor(1,.75f,.25f,1),CX-TW*.5f,CY-R*.48f,GEngine->GetLargeFont(),1.3f);
  if(Car->IsParked()){GetTextSize(TEXT("(P) FREIN A MAIN"),TW,TH,GEngine->GetSmallFont(),.9f);DrawText(TEXT("(P) FREIN A MAIN"),FLinearColor(1,.3f,.25f,1),CX-TW*.5f,CY-R*.48f+30,GEngine->GetSmallFont(),.9f);}
  // Rev bar under the dial.
  const float Rpm=Car->GetEngineRpm(),Red=float(Car->GetSpec().Redline),BW=R*1.4f,BX=CX-BW*.5f,BY=CY+R+14.f;
  DrawRect(FLinearColor(.08f,.1f,.14f,.85f),BX,BY,BW,7);
  const float RF=FMath::Clamp(Rpm/FMath::Max(1000.f,Red),0.f,1.f);
  DrawRect(RF>.9f?FLinearColor(1,.25f,.2f,1):FLinearColor(1,.7f,.25f,1),BX,BY,BW*RF,7);
  DrawText(FString::Printf(TEXT("%d tr/min"),FMath::RoundToInt(Rpm)),FLinearColor(.7f,.75f,.82f,1),BX,BY+10,GEngine->GetSmallFont(),.9f);
 }
 const FString Destination=Car->DestinationLabel();
 if(!Destination.IsEmpty()&&!(Career&&(Career->IsBusy()||Career->IsBoardOpen()))){
  const float X=FMath::Max(30.f,Canvas->ClipX-365.f),Y=28.f;
  DrawRect(FLinearColor(.015f,.025f,.04f,.86f),X,Y,335,92);
  DrawText(Destination,FLinearColor::White,X+12,Y+10,GEngine->GetLargeFont(),1);
  DrawText(FString::Printf(TEXT("%.1f km a vol d'oiseau | G : changer"),Car->DestinationDistanceKm()),FLinearColor(.8f,.9f,1,1),X+12,Y+38,GEngine->GetSmallFont(),1);
  DrawText(TEXT("T : rejoindre a l'arret"),FLinearColor::White,X+12,Y+62,GEngine->GetSmallFont(),1);
  const float Angle=FMath::DegreesToRadians(Car->DestinationBearing()-90.f),CX=X+300,CY=Y+27;
  DrawLine(CX,CY,CX+FMath::Cos(Angle)*18,CY+FMath::Sin(Angle)*18,FLinearColor(.4f,.8f,1,1),3);
 }
 if(!Car->GetFlashMessage().IsEmpty())DrawText(Car->GetFlashMessage(),FLinearColor(1,.9f,.3f,1),30,190,GEngine->GetSmallFont(),1.3f);
 if(Car->IsDrowning()){
  const FString T=TEXT("VOITURE A L'EAU");float TW=0,TH=0;GetTextSize(T,TW,TH,GEngine->GetLargeFont(),2.5f);
  DrawText(T,FLinearColor(.45f,.75f,1,1),(Canvas->ClipX-TW)*.5f,Canvas->ClipY*.32f,GEngine->GetLargeFont(),2.5f);
 }
 if(Car->IsStreamGuardActive())DrawText(TEXT("Chargement du secteur suivant - ralentissement de securite"),FLinearColor(1,.75f,.2f,1),30,160,GEngine->GetSmallFont(),1);
 DrawText(TEXT("Z/W: gaz | S: frein/recul | Q/A,D: volant | Espace: frein a main | F: descendre | R: reset | C: camera | V/LB: vue volant | E: course | Tab: Blacklist"),FLinearColor::White,30,Canvas->ClipY-50,GEngine->GetSmallFont(),1);
 DrawMinimap(Car);
 if(Career)Career->DrawCareerHUD(this,Canvas);
 if(Street)Street->DrawHUD(this,Canvas);
}
