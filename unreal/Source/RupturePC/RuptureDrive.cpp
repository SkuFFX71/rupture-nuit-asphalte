#include "RuptureDrive.h"
#include "RuptureRegion.h"
#include "RuptureChaosTrial.h"
#include "RuptureCareer.h"
#include "Materials/MaterialInterface.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/InputComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "Components/SceneComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Engine/World.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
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

namespace {
void FitCar(UStaticMeshComponent* Mesh,UStaticMesh* Asset,float Bottom,float YawOffset){
 if(!Asset)return;
 Mesh->SetStaticMesh(Asset);Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 const FBox Box=Asset->GetBoundingBox();const FVector Extent=Box.GetSize();
 // glTF models are normalized nose +Z; Unreal importer typically aligns longest axis to X.
 const FRotator Rotation(0,YawOffset,0);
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
ARuptureDrivePawn::ARuptureDrivePawn(){
 PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickGroup=TG_PrePhysics;
 Chassis=CreateDefaultSubobject<UBoxComponent>(TEXT("Chassis"));SetRootComponent(Chassis);
 Chassis->InitBoxExtent(FVector(205,85,29));Chassis->SetCollisionProfileName(TEXT("PhysicsActor"));
 Chassis->SetSimulatePhysics(true);Chassis->SetMassOverrideInKg(NAME_None,1400,true);
 Chassis->SetLinearDamping(.08f);Chassis->SetAngularDamping(1.8f);Chassis->SetEnableGravity(true);
 Visual=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CarVisual"));Visual->SetupAttachment(Chassis);Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 static ConstructorHelpers::FObjectFinder<UStaticMesh> Fallback(TEXT("/Engine/BasicShapes/Cube.Cube"));
 if(Fallback.Succeeded()){Visual->SetStaticMesh(Fallback.Object);Visual->SetRelativeScale3D(FVector(4.1,1.75,.65));}
 // Career markers (event starts, checkpoints). Referenced here so they are cooked with the game.
 static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
 static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
 if(Cylinder.Succeeded())BeaconMesh=Cylinder.Object;
 if(ShapeMaterial.Succeeded())BeaconMaterial=ShapeMaterial.Object;
 Arm=CreateDefaultSubobject<USpringArmComponent>(TEXT("Orbit"));Arm->SetupAttachment(Chassis);Arm->SetUsingAbsoluteRotation(true);
 Arm->TargetArmLength=620;Arm->TargetOffset=FVector(0,0,90);Arm->bDoCollisionTest=true;Arm->bEnableCameraLag=true;Arm->CameraLagSpeed=12;Arm->bEnableCameraRotationLag=true;Arm->CameraRotationLagSpeed=10;
 Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));Camera->SetupAttachment(Arm,USpringArmComponent::SocketName);Camera->FieldOfView=80;
}
void ARuptureDrivePawn::BeginPlay(){
 Super::BeginPlay();
 for(TActorIterator<ARuptureTraffic> It(GetWorld());It;++It){Traffic=*It;break;}
 for(TActorIterator<ARuptureRegion> It(GetWorld());It;++It){Region=*It;break;}
 SpawnAnchor=GetActorLocation();Respawn=GetActorTransform();
 bSmokeTest=FParse::Param(FCommandLine::Get(),TEXT("RuptureSmokeTest"));SmokeStart=FPlatformTime::Seconds();
 // No falling, accelerating or entering an unfinished map during initial streaming.
 Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
 Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 ApplyModel();Arm->SetWorldRotation(FRotator(Pitch,GetActorRotation().Yaw,0));
 UE_LOG(LogTemp,Display,TEXT("Rupture: waiting for startup ground, vehicles and region"));
 // Blacklist career; kept out of the automated driving test.
 if(!bSmokeTest){
  FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  Career=GetWorld()->SpawnActor<ARuptureCareer>(ARuptureCareer::StaticClass(),FTransform::Identity,P);
 }

}
void ARuptureDrivePawn::SetupPlayerInputComponent(UInputComponent* I){
 Super::SetupPlayerInputComponent(I);
 I->BindAxis("RuptureGas",this,&ARuptureDrivePawn::Gas);I->BindAxis("RuptureBrake",this,&ARuptureDrivePawn::Brake);I->BindAxis("RuptureSteer",this,&ARuptureDrivePawn::Steer);
 I->BindAxis("RuptureLookX",this,&ARuptureDrivePawn::OrbitX);I->BindAxis("RuptureLookY",this,&ARuptureDrivePawn::OrbitY);
 I->BindAction("RuptureHandbrake",IE_Pressed,this,&ARuptureDrivePawn::HandOn);I->BindAction("RuptureHandbrake",IE_Released,this,&ARuptureDrivePawn::HandOff);
 I->BindAction("RuptureReset",IE_Pressed,this,&ARuptureDrivePawn::Reset);I->BindAction("RuptureNextCar",IE_Pressed,this,&ARuptureDrivePawn::NextCar);I->BindAction("RuptureRecenter",IE_Pressed,this,&ARuptureDrivePawn::Recenter);
 I->BindAction("RuptureDestination",IE_Pressed,this,&ARuptureDrivePawn::CycleDestination);
 I->BindAction("RuptureTravel",IE_Pressed,this,&ARuptureDrivePawn::TravelToDestination);
 I->BindAction("RuptureEvent",IE_Pressed,this,&ARuptureDrivePawn::CareerEvent);
 I->BindAction("RuptureBlacklist",IE_Pressed,this,&ARuptureDrivePawn::CareerBoard);
 I->BindAction("RuptureMenu",IE_Pressed,this,&ARuptureDrivePawn::ToggleMenu).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityLow",IE_Pressed,this,&ARuptureDrivePawn::QualityLow).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityMedium",IE_Pressed,this,&ARuptureDrivePawn::QualityMedium).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityHigh",IE_Pressed,this,&ARuptureDrivePawn::QualityHigh).bExecuteWhenPaused=true;
 I->BindAction("RuptureQualityCycle",IE_Pressed,this,&ARuptureDrivePawn::CycleQuality).bExecuteWhenPaused=true;
 I->BindAction("RuptureSave",IE_Pressed,this,&ARuptureDrivePawn::SaveProgress).bExecuteWhenPaused=true;
 I->BindAction("RuptureQuit",IE_Pressed,this,&ARuptureDrivePawn::QuitGame).bExecuteWhenPaused=true;
 I->BindAction("RuptureVehicleOrSave",IE_Pressed,this,&ARuptureDrivePawn::VehicleOrSave).bExecuteWhenPaused=true;
 I->BindAction("RuptureResetOrQuit",IE_Pressed,this,&ARuptureDrivePawn::ResetOrQuit).bExecuteWhenPaused=true;
}
float ARuptureDrivePawn::SpeedKmh()const{return Chassis->GetPhysicsLinearVelocity().Size2D()*.036f;}
FString ARuptureDrivePawn::VehicleName()const{return Traffic&&Traffic->CarNames.IsValidIndex(CarIndex)?Traffic->CarNames[CarIndex]:TEXT("Prototype");}
void ARuptureDrivePawn::ApplyModel(){if(Traffic)FitCar(Visual,Traffic->GetModel(CarIndex),-70,Traffic->ModelYawOffset);}
void ARuptureDrivePawn::NextCar(){if(Career&&Career->IsBusy())return;if(!bMenuOpen&&bDriveReady&&Traffic&&Traffic->CarModels.Num()>0&&SpeedKmh()<5){CarIndex=(CarIndex+1)%Traffic->CarModels.Num();ApplyModel();}}
void ARuptureDrivePawn::Reset(){
 if(bMenuOpen)return;
 // Cancel a pending trip first; otherwise recover at the latest validated ground position.
 const FTransform Target=bTravelPending?BeforeTravel:(bHasSafeTransform?LastSafeTransform:Respawn);
 bTravelPending=false;
 Chassis->SetSimulatePhysics(false);Chassis->SetEnableGravity(false);
 SetActorTransform(Target,false,nullptr,ETeleportType::TeleportPhysics);
 SpawnAnchor=GetActorLocation();bDriveReady=false;bLoadingError=false;bStreamGuard=false;
 LoadingSeconds=GroundStableSeconds=0;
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
 return L==0?TEXT("Performance"):L==1?TEXT("Equilibre"):L>=2?TEXT("Qualite"):TEXT("Personnalise");
}
void ARuptureDrivePawn::ApplyQuality(int32 L){
 if(bSmokeTest||!GEngine)return;
 UGameUserSettings* S=GEngine->GetGameUserSettings();if(!S)return;
 L=FMath::Clamp(L,0,3);
 S->SetOverallScalabilityLevel(L);
 // Keep source textures intact; change rendering resolution and quality at runtime.
 S->SetResolutionScaleValueEx(L==0?65.f:L==1?80.f:100.f);
 S->ApplySettings(false);S->SaveSettings();
 MenuStatus=TEXT("Profil graphique enregistre : ")+QualityLabel();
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
 S->Position=LastSafeTransform.GetLocation();S->Yaw=LastSafeTransform.Rotator().Yaw;S->CarIndex=CarIndex;S->DestinationIndex=DestinationIndex;
 const bool OK=UGameplayStatics::SaveGameToSlot(S,TEXT("RuptureFreeDrive"),0);
 if(bMenuOpen)MenuStatus=OK?TEXT("Position et vehicule sauvegardes"):TEXT("Impossible de sauvegarder");
}
void ARuptureDrivePawn::RestoreProgress(){
 if(bRestoreChecked||!Region||!Region->IsIndexReady()||!Traffic)return;
 bRestoreChecked=true;
 if(bSmokeTest||!UGameplayStatics::DoesSaveGameExist(TEXT("RuptureFreeDrive"),0))return;
 const URuptureSave* S=Cast<URuptureSave>(UGameplayStatics::LoadGameFromSlot(TEXT("RuptureFreeDrive"),0));
 if(!S||S->Version!=1||S->Position.ContainsNaN()||!FMath::IsFinite(S->Yaw)||!Region->IsTravelPositionAvailable(S->Position))return;
 if(Traffic->CarModels.IsValidIndex(S->CarIndex)){CarIndex=S->CarIndex;ApplyModel();}
 if(Region->GetDestinations().IsValidIndex(S->DestinationIndex))DestinationIndex=S->DestinationIndex;
 BeforeTravel=GetActorTransform();bTravelPending=true;
 SetActorLocationAndRotation(S->Position,FRotator(0,S->Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 SpawnAnchor=GetActorLocation();Respawn=GetActorTransform();LoadingSeconds=GroundStableSeconds=0;Recenter();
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
 if(Career&&Career->IsBusy())return;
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
 FVector Ground=SpawnAnchor;
 // Completion is event/condition driven, not a cosmetic timer.
 if(Region&&Region->IsIndexReady()&&Traffic&&Traffic->GetModel(CarIndex)&&Region->IsAreaReady(SpawnAnchor)&&RoadGround(GetWorld(),Ground,this)){
  GroundStableSeconds+=FMath::Min(Dt,.2f);
  if(GroundStableSeconds>=.5f){
   Ground.Z+=86;SetActorLocation(Ground,false,nullptr,ETeleportType::TeleportPhysics);
   Chassis->SetSimulatePhysics(true);Chassis->SetEnableGravity(true);Chassis->SetCenterOfMass(FVector(0,0,-12));
   Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
   Respawn=GetActorTransform();LastSafeTransform=Respawn;bHasSafeTransform=true;bDriveReady=true;bLoadingError=false;bTravelPending=false;
   UE_LOG(LogTemp,Display,TEXT("Rupture: startup ready; terrain collision and vehicle validated"));
  }
 }else GroundStableSeconds=0;
 if(!bDriveReady&&((Region&&Region->IsIndexFailed())||LoadingSeconds>120.f)){
  if(!bLoadingError)UE_LOG(LogTemp,Error,TEXT("Rupture: startup incomplete; no usable regional ground or car"));
  bLoadingError=true;
 }
}
void ARuptureDrivePawn::FinishSmoke(bool Passed,const FString& Reason){
 if(bSmokeFinished)return;bSmokeFinished=true;
 const FString Result=FString::Printf(TEXT("RUPTURE_SMOKE_%s %s speed=%.2f distance_cm=%.2f"),Passed?TEXT("PASS"):TEXT("FAIL"),*Reason,SmokeMaxSpeed,FVector::Dist2D(GetActorLocation(),SmokeOrigin));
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
 if(SmokeDriveStart==0){SmokeDriveStart=Now;SmokeOrigin=GetActorLocation();}
 const double Elapsed=Now-SmokeDriveStart;
 Throttle=Elapsed<4.0?.65f:0.f;Reverse=Elapsed>=4.0?1.f:0.f;Steering=0;bHand=false;
 SmokeMaxSpeed=FMath::Max(SmokeMaxSpeed,SpeedKmh());
 if(Elapsed>=7.0){
  const bool Passed=SmokeMaxSpeed>8.f&&FVector::Dist2D(GetActorLocation(),SmokeOrigin)>400.&&SpeedKmh()<SmokeMaxSpeed&&GetActorUpVector().Z>.4;
  FinishSmoke(Passed,Passed?TEXT("startup, acceleration and braking"):TEXT("vehicle motion validation failed"));
 }
}
void ARuptureDrivePawn::Tick(float Dt){
 Super::Tick(Dt);if(Dt<=0)return;
 if(!bDriveReady){CheckStartup(Dt);SmokeTick();return;}
 if(!Chassis->IsSimulatingPhysics())return;
 SmokeTick();
 const FVector Velocity=Chassis->GetPhysicsLinearVelocity();
 const FVector Predicted=GetActorLocation()+Velocity.GetSafeNormal2D()*FMath::Max(350.,Velocity.Size2D()*2.0);
 // A missing next sector is a temporary road closure, not an invitation to fall into the void.
 bStreamGuard=Region&&Velocity.Size2D()>60.&&!Region->IsPositionStreamed(Predicted);
 SetRaceLock(Career&&Career->LocksPlayer());
 if(bRaceLock){
  // Cinematic, countdown or results: no input, brake to a stop without reversing.
  Throttle=0;Steering=0;const double Fwd=FVector::DotProduct(Velocity,GetActorForwardVector());
  Reverse=Fwd>70.?.7f:0.f;bHand=Fwd<=70.;
 }
 if(bStreamGuard){
  Chassis->AddForce(-Velocity*1400.*3.0);
 }else ApplySuspension(FMath::Min(Dt,.05f));
 SaveClock+=Dt;if(SaveClock>60.f){SaveClock=0;SaveProgress();}
 SafeClock+=Dt;
 if(SafeClock>.5f){
  SafeClock=0;FVector P=GetActorLocation();
  if(Region&&Region->IsPositionStreamed(P)&&GetActorUpVector().Z>.65&&RoadGround(GetWorld(),P,this)&&FMath::Abs(GetActorLocation().Z-P.Z)<220.){
   LastSafeTransform=GetActorTransform();bHasSafeTransform=true;
  }
 }
 Orbit=FMath::UnwindDegrees(Orbit+LookX*100*Dt);Pitch=FMath::Clamp(Pitch+LookY*65*Dt,-55.f,5.f);
 const float Yaw=GetActorRotation().Yaw;Arm->SetWorldRotation(FRotator(Pitch,Yaw+Orbit,0));
 if(bHasSafeTransform&&GetActorLocation().Z<LastSafeTransform.GetLocation().Z-2500)Reset();
}
void ARuptureDrivePawn::ApplySuspension(float Dt){
 const FVector Up=GetActorUpVector(),Fwd=GetActorForwardVector(),Right=GetActorRightVector();
 const FVector Velocity=Chassis->GetPhysicsLinearVelocity();const double ForwardSpeed=FVector::DotProduct(Velocity,Fwd);
 const float Speed=FMath::Abs(ForwardSpeed)*.036f;
 const float MaxSteer=FMath::Lerp(33.f,7.f,FMath::Clamp(Speed/125.f,0.f,1.f));
 SteerAngle=FMath::FInterpTo(SteerAngle,Steering*MaxSteer,Dt,7.f);
 const bool Braking=Reverse>.02f&&ForwardSpeed>70;
 const float Demand=Throttle-(Braking?0:Reverse*.48f);
 FCollisionQueryParams Params(SCENE_QUERY_STAT(RuptureWheel),true,this);FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_WorldStatic);
 for(int32 I=0;I<4;++I){
  const bool Front=I<2;const FVector Mount=GetActorTransform().TransformPosition(FVector(Front?137:-137,(I%2)?74:-74,-5));
  FHitResult Hit;if(!GetWorld()->LineTraceSingleByObjectType(Hit,Mount,Mount-Up*100,Objects,Params))continue;
  if(Hit.ImpactNormal.Z<.45)continue;
  const FVector Normal=Hit.ImpactNormal;const FVector PointV=Chassis->GetPhysicsLinearVelocityAtPoint(Mount);
  const double Spring=FMath::Clamp((84.-Hit.Distance)*21500.-FVector::DotProduct(PointV,Normal)*2100.,0.,950000.);
  Chassis->AddForceAtLocation(Normal*Spring,Mount);
  const FVector WheelF=FVector::VectorPlaneProject(Fwd.RotateAngleAxis(Front?SteerAngle:0,Up),Normal).GetSafeNormal();
  const FVector WheelR=FVector::CrossProduct(Normal,WheelF).GetSafeNormal();
  const FVector CV=Chassis->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint);
  const double Long=FVector::DotProduct(CV,WheelF),Lat=FVector::DotProduct(CV,WheelR);
  double Fx=(Front?0:Demand*340000.)*FMath::Clamp(1.-Speed/220.,0.,1.);
  Fx-=Long*28.;
  if(Braking||(!Front&&bHand)){const double BrakeLimit=Braking?Reverse*Spring*.98:Spring*.9;Fx-=FMath::Clamp(Long*750.,-BrakeLimit,BrakeLimit);}
  const double Grip=Spring*((!Front&&bHand)?.32:.98);const double Fy=FMath::Clamp(-Lat*(bHand&&!Front?210.:1000.),-Grip,Grip);
  FVector Force=WheelF*Fx+WheelR*Fy;Force=Force.GetClampedToMaxSize(Grip);
  Chassis->AddForceAtLocation(Force,Hit.ImpactPoint);
 }
 Chassis->AddForce(-Velocity*Velocity.Size()*.017);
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
bool ARuptureTraffic::Ground(FVector& P,AActor* Ignore)const{return RoadGround(GetWorld(),P,Ignore);}
void ARuptureTraffic::BeginPlay(){Super::BeginPlay();SpawnAgents(false);SpawnAgents(true);}
void ARuptureTraffic::SpawnAgents(bool bFoot){
 if((bFoot&&!HumanModel)||(!bFoot&&CarModels.IsEmpty()))return;
 APlayerController* PC=GetWorld()->GetFirstPlayerController();
 const APawn* Player=PC?PC->GetPawn():nullptr;
 if(!Player)return;
 if(const auto* Legacy=Cast<ARuptureDrivePawn>(Player)){if(Legacy->IsLoading())return;}
 else if(const auto* Trial=Cast<ARuptureChaosController>(PC)){if(!Trial->IsTrialReady())return;}
 else return;
 const FVector Position=Player->GetActorLocation();
 TArray<FRupturePath> Paths=bFoot?FootPaths:CarPaths;
 for(int32 I=0;I<Paths.Num();++I)if(Paths[I].RouteId.IsEmpty())Paths[I].RouteId=FString::Printf(TEXT("pilot_%d_%d"),bFoot?1:0,I);
 for(TActorIterator<ARuptureRegion> It(GetWorld());It;++It){It->GetNearbyTrafficPaths(Position,bFoot,Paths);break;}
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
   UPoseableMeshComponent* Human=NewObject<UPoseableMeshComponent>(A);Human->SetupAttachment(Root);Human->SetSkeletalMesh(HumanModel);Human->SetRelativeRotation(FRotator(0,ModelYawOffset,0));Human->SetCollisionEnabled(ECollisionEnabled::NoCollision);A->AddInstanceComponent(Human);Human->RegisterComponent();
  }else{
   UStaticMeshComponent* Car=NewObject<UStaticMeshComponent>(A);Car->SetupAttachment(Root);A->AddInstanceComponent(Car);Car->RegisterComponent();
   FitCar(Car,GetModel(I%CarModels.Num()),-70,ModelYawOffset);
  }
  FAgent Agent;Agent.Actor=A;Agent.Path=Path;Agent.bPedestrian=bFoot;Agents.Add(MoveTemp(Agent));++Count;
 }
}
void ARuptureTraffic::Tick(float Dt){
 Super::Tick(Dt);Dt=FMath::Min(Dt,.12f);
 for(FAgent& A:Agents){
  AActor* Actor=A.Actor.Get();if(!Actor)continue;
  APlayerController* PC=GetWorld()->GetFirstPlayerController();APawn* Pawn=PC?PC->GetPawn():nullptr;
  if(Pawn&&FVector::Dist2D(Actor->GetActorLocation(),Pawn->GetActorLocation())>180000){Actor->Destroy();continue;}
  const auto& Route=A.Path;const auto& Points=Route.Points;
  if(A.Segment+1>=Points.Num()){Actor->Destroy();continue;}
  const FVector Start=Points[A.Segment],End=Points[A.Segment+1],Delta=End-Start;
  const double Length=Delta.Size2D();if(Length<1){A.Segment++;A.Along=0;continue;}
  const FVector Dir=Delta.GetSafeNormal2D();double Target=A.bPedestrian?135.:Route.SpeedKmh/0.036;
  // Brake before obstacles, including the player's physical chassis and other traffic.
  if(!A.bPedestrian){
   FHitResult Obstacle;FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureTraffic),false,Actor);
   const FVector Pos=Actor->GetActorLocation(),Ahead=Pos+Dir*FMath::Max(330.,A.Speed*1.25);
   if(GetWorld()->SweepSingleByChannel(Obstacle,Pos,Ahead,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(55),Q))Target=0;
  }
  A.Speed=FMath::FInterpConstantTo(A.Speed,float(Target),Dt,Target<A.Speed?650.f:220.f);
  const float Next=FMath::Min(float(Length),A.Along+A.Speed*Dt);
  FVector P=FMath::Lerp(Start,End,Next/Length);if(!Ground(P,Actor)){A.Speed=0;continue;}
  P.Z+=A.bPedestrian?0:70;FHitResult Hit;
  const FRotator Want(0,Dir.Rotation().Yaw,0);
  Actor->SetActorLocationAndRotation(P,FMath::RInterpTo(Actor->GetActorRotation(),Want,Dt,7),!A.bPedestrian,&Hit);
  if(Hit.bBlockingHit){A.Speed=0;continue;}
  A.Along=Next;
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
void ARuptureDrivePawn::CareerEvent(){if(!bMenuOpen&&Career)Career->OnEventKey();}
void ARuptureDrivePawn::CareerBoard(){if(!bMenuOpen&&Career&&bDriveReady)Career->OnBoardKey();}
ARuptureGameMode::ARuptureGameMode(){DefaultPawnClass=ARuptureDrivePawn::StaticClass();HUDClass=ARuptureHUD::StaticClass();}
void ARuptureHUD::DrawHUD(){
 Super::DrawHUD();if(!Canvas||!GEngine)return;
 APlayerController* PC=GetOwningPlayerController();const ARuptureDrivePawn* Car=PC?Cast<ARuptureDrivePawn>(PC->GetPawn()):nullptr;
 if(!Car)return;
 if(Car->IsMenuOpen()){
  const float W=Canvas->ClipX,H=Canvas->ClipY,X=W*.12f,Y=H*.16f;
  DrawRect(FLinearColor(.015f,.025f,.04f,.96f),0,0,W,H);
  DrawText(TEXT("RUPTURE / PAUSE"),FLinearColor::White,X,Y,GEngine->GetLargeFont(),1.7f);
  DrawText(TEXT("Profil graphique : ")+Car->QualityLabel(),FLinearColor(.7f,.85f,1,1),X,Y+64,GEngine->GetLargeFont(),1);
  DrawText(TEXT("F1 Performance   F2 Equilibre   F3 Qualite"),FLinearColor::White,X,Y+100,GEngine->GetSmallFont(),1.25f);
  DrawText(TEXT("Croix bas : changer de profil"),FLinearColor::White,X,Y+132,GEngine->GetSmallFont(),1.2f);
  DrawText(TEXT("F5 / X : sauvegarder la position"),FLinearColor::White,X,Y+166,GEngine->GetSmallFont(),1.2f);
  DrawText(TEXT("Echap / Start : reprendre"),FLinearColor::White,X,Y+200,GEngine->GetSmallFont(),1.2f);
  DrawText(TEXT("F10 / Y : sauvegarder et quitter"),FLinearColor::White,X,Y+234,GEngine->GetSmallFont(),1.2f);
  DrawText(Car->GetMenuStatus(),FLinearColor(.7f,.9f,.75f,1),X,Y+280,GEngine->GetSmallFont(),1.1f);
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
 if(Career&&Career->IsCinematic()){Career->DrawCareerHUD(this,Canvas);return;}
 DrawText(FString::Printf(TEXT("%s   %d km/h%s"),*Car->VehicleName(),FMath::RoundToInt(Car->SpeedKmh()),Car->IsDrifting()?TEXT("   DRIFT"):TEXT("")),FLinearColor::White,30,30,GEngine->GetLargeFont(),1);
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
 if(Car->IsStreamGuardActive())DrawText(TEXT("Chargement du secteur suivant - ralentissement de securite"),FLinearColor(1,.75f,.2f,1),30,160,GEngine->GetSmallFont(),1);
 DrawText(TEXT("Z/W: gaz | S: frein/recul | Q/A,D: volant | Espace: frein a main | F: voiture | R: reset | C: camera | E: course | Tab: Blacklist"),FLinearColor::White,30,Canvas->ClipY-50,GEngine->GetSmallFont(),1);
 if(Career)Career->DrawCareerHUD(this,Canvas);
}
