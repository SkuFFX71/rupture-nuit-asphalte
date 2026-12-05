#include "RuptureChaosTrial.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "ChaosVehicleMovementComponent.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "ReferenceSkeleton.h"
#include "RuptureChaosInputs.h"
#include "RuptureRegion.h"
#include "UObject/SoftObjectPath.h"
#include "WheeledVehiclePawn.h"

namespace {
bool FindGround(UWorld* World,const AActor* Ignore,const FVector& Position,double Above,double Below,FHitResult& Hit){
 FCollisionQueryParams Query(SCENE_QUERY_STAT(RuptureChaosGround),true,Ignore);
 FCollisionObjectQueryParams Objects(ECC_WorldStatic);
 return World->LineTraceSingleByObjectType(Hit,Position+FVector(0,0,Above),Position-FVector(0,0,Below),Objects,Query)
     && Hit.ImpactNormal.Z>.55;
}
bool HasConfiguredVehicle(const AWheeledVehiclePawn* Vehicle){
 if(!Vehicle||!Vehicle->GetMesh()||!Vehicle->GetMesh()->GetSkeletalMeshAsset()||!Vehicle->GetMesh()->GetPhysicsAsset())return false;
 const auto* Movement=Cast<UChaosWheeledVehicleMovementComponent>(Vehicle->GetVehicleMovementComponent());
 if(!Movement || Movement->WheelSetups.Num()!=4)return false;
 const FReferenceSkeleton& Bones=Vehicle->GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
 TSet<FName> UsedBones;
 for(const FChaosWheelSetup& Wheel:Movement->WheelSetups){
  if(!Wheel.WheelClass||Wheel.BoneName.IsNone()||Bones.FindBoneIndex(Wheel.BoneName)==INDEX_NONE||UsedBones.Contains(Wheel.BoneName))
   return false;
  UsedBones.Add(Wheel.BoneName);
 }
 return true;
}
}

ARuptureChaosTrialGameMode::ARuptureChaosTrialGameMode(){
 DefaultPawnClass=nullptr;
 PlayerControllerClass=ARuptureChaosController::StaticClass();
 HUDClass=ARuptureChaosTrialHUD::StaticClass();
}

void ARuptureChaosTrialGameMode::InitGame(const FString& MapName,const FString& Options,FString& ErrorMessage){
 Super::InitGame(MapName,Options,ErrorMessage);
 const FString Path=UGameplayStatics::ParseOption(Options,TEXT("RuptureVehicle"));
 if(Path.StartsWith(TEXT("/Game/"))&&Path.EndsWith(TEXT("_C"))){
  UClass* Candidate=FSoftClassPath(Path).TryLoadClass<AWheeledVehiclePawn>();
  if(Candidate&&!Candidate->HasAnyClassFlags(CLASS_Abstract)){
   if(HasConfiguredVehicle(Candidate->GetDefaultObject<AWheeledVehiclePawn>()))DefaultPawnClass=Candidate;
  }
 }
 if(!DefaultPawnClass)UE_LOG(LogTemp,Error,TEXT("Rupture Chaos trial: no configured four-wheel pawn. Specify ?RuptureVehicle=/Game/.../BP_Vehicle.BP_Vehicle_C"));
}

ARuptureChaosController::ARuptureChaosController(){
 bAutoManageActiveCameraTarget=false;
}

void ARuptureChaosController::SetupInputComponent(){
 Super::SetupInputComponent();
 InputComponent->BindAxis("RuptureGas",this,&ARuptureChaosController::SetGas);
 InputComponent->BindAxis("RuptureBrake",this,&ARuptureChaosController::SetBrake);
 InputComponent->BindAxis("RuptureSteer",this,&ARuptureChaosController::SetSteer);
 InputComponent->BindAxis("RuptureLookX",this,&ARuptureChaosController::SetLookX);
 InputComponent->BindAxis("RuptureLookY",this,&ARuptureChaosController::SetLookY);
 InputComponent->BindAction("RuptureHandbrake",IE_Pressed,this,&ARuptureChaosController::HandOn);
 InputComponent->BindAction("RuptureHandbrake",IE_Released,this,&ARuptureChaosController::HandOff);
 InputComponent->BindAction("RuptureReset",IE_Pressed,this,&ARuptureChaosController::Recover);
 InputComponent->BindAction("RuptureResetOrQuit",IE_Pressed,this,&ARuptureChaosController::Recover);
 InputComponent->BindAction("RuptureRecenter",IE_Pressed,this,&ARuptureChaosController::Recenter);
 InputComponent->BindAction("RuptureDestination",IE_Pressed,this,&ARuptureChaosController::CycleDestination);
 InputComponent->BindAction("RuptureTravel",IE_Pressed,this,&ARuptureChaosController::TravelToDestination);
}

void ARuptureChaosController::OnPossess(APawn* InPawn){
 Super::OnPossess(InPawn);
 auto* Vehicle=Cast<AWheeledVehiclePawn>(InPawn);
 bSetupFailed=!HasConfiguredVehicle(Vehicle);
 if(bSetupFailed)return;
 // The trial controller supplies inputs; do not stack the template pawn's bindings on top.
 Vehicle->DisableInput(this);
 SafeAnchor=Vehicle->GetActorTransform();
 Recover();
 if(IsLocalController()){
  ChaseCamera=GetWorld()->SpawnActor<ACameraActor>();
  if(ChaseCamera){
   ChaseCamera->GetCameraComponent()->SetFieldOfView(80.f);
   UpdateCamera(0.f);
   SetViewTarget(ChaseCamera);
  }else SetViewTarget(Vehicle);
 }
}

void ARuptureChaosController::OnUnPossess(){
 if(ChaseCamera){ChaseCamera->Destroy();ChaseCamera=nullptr;}
 Super::OnUnPossess();
}

void ARuptureChaosController::Recover(){StageAt(SafeAnchor);}

void ARuptureChaosController::StageAt(const FTransform& Target){
 auto* Vehicle=Cast<AWheeledVehiclePawn>(GetPawn());
 if(!Vehicle||bSetupFailed)return;
 auto* Movement=Vehicle->GetVehicleMovementComponent();
 Movement->SetThrottleInput(0.f);
 Movement->SetBrakeInput(1.f);
 Movement->SetHandbrakeInput(false);
 Movement->SetSteeringInput(0.f);
 Movement->SetParked(true);
 auto* Mesh=Vehicle->GetMesh();
 if(Mesh->IsSimulatingPhysics()){
  Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
  Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
 }
 Mesh->SetEnableGravity(false);
 Mesh->SetSimulatePhysics(false);
 Vehicle->SetActorLocationAndRotation(Target.GetLocation(),FRotator(0,Target.Rotator().Yaw,0),false,nullptr,ETeleportType::TeleportPhysics);
 bReady=bGuard=bHandbrake=false;
 ReadyTime=LoadTime=SafeTimer=0.f;
 Gas=Brake=Steer=0.f;
 if(Region)Region->RetryFailedSectors();
 Recenter();
}

float ARuptureChaosController::TrialSpeedKmh()const{
 const auto* Vehicle=Cast<AWheeledVehiclePawn>(GetPawn());
 return Vehicle?Vehicle->GetMesh()->GetPhysicsLinearVelocity().Size2D()*.036f:0.f;
}

void ARuptureChaosController::CycleDestination(){
 if(Region&&Region->GetDestinations().Num())DestinationIndex=(DestinationIndex+1)%Region->GetDestinations().Num();
}

void ARuptureChaosController::TravelToDestination(){
 if(!bReady||!Region||TrialSpeedKmh()>3.f||!Region->GetDestinations().IsValidIndex(DestinationIndex))return;
 const auto& Destination=Region->GetDestinations()[DestinationIndex];
 if(Region->IsTravelPositionAvailable(Destination.Position))
  StageAt(FTransform(FRotator(0,Destination.Yaw,0),Destination.Position));
}

FString ARuptureChaosController::TrialDestination() const{
 if(!bReady||!Region||!GetPawn()||!Region->GetDestinations().IsValidIndex(DestinationIndex))return FString();
 const auto& Destination=Region->GetDestinations()[DestinationIndex];
 return FString::Printf(TEXT("%s | %.1f km | G / T"),*Destination.Name,
  FVector::Dist2D(GetPawn()->GetActorLocation(),Destination.Position)/100000.);
}

FString ARuptureChaosController::TrialStatus() const{
 if(!Cast<AWheeledVehiclePawn>(GetPawn())||bSetupFailed)return TEXT("Voiture Chaos non configuree");
 if(bGuard)return TEXT("Secteur suivant en chargement | freinage");
 if(bReady)return FString::Printf(TEXT("Mode essai Chaos | %d km/h"),FMath::RoundToInt(TrialSpeedKmh()));
 if(LoadTime>=RuptureChaosInputs::LoadTimeoutSeconds)return TEXT("Chargement incomplet | R / Y pour reessayer");
 return Region?Region->LoadingStatus():TEXT("Recherche de la carte regionale");
}

void ARuptureChaosController::PlayerTick(float DeltaSeconds){
 Super::PlayerTick(DeltaSeconds);
 auto* Vehicle=Cast<AWheeledVehiclePawn>(GetPawn());
 if(!Vehicle||bSetupFailed)return;
 if(!Region)for(TActorIterator<ARuptureRegion> It(GetWorld());It;++It){Region=*It;break;}
 const FVector Position=Vehicle->GetActorLocation();
 auto* Movement=Vehicle->GetVehicleMovementComponent();
 if(!bReady){
  const float Dt=FMath::Clamp(DeltaSeconds,0.f,.2f);
  LoadTime+=Dt;
  FHitResult Ground;
  if(Region&&Region->IsAreaReady(Position)&&FindGround(GetWorld(),Vehicle,Position,5000,5000,Ground)){
   ReadyTime+=Dt;
   if(ReadyTime>=RuptureChaosInputs::HoldSeconds){
    Vehicle->SetActorLocation(Ground.ImpactPoint+FVector(0,0,100),false,nullptr,ETeleportType::TeleportPhysics);
    Vehicle->GetMesh()->SetSimulatePhysics(true);
    Vehicle->GetMesh()->SetEnableGravity(true);
    Movement->ResetVehicle();
    Movement->SetParked(false);
    SafeAnchor=Vehicle->GetActorTransform();
    bReady=true;
   }
  }else ReadyTime=0.f;
  UpdateCamera(DeltaSeconds);
  return;
 }
 if(Region&&!Region->IsPositionStreamed(Position)){Recover();UpdateCamera(DeltaSeconds);return;}
 const FVector Velocity=Vehicle->GetMesh()->GetPhysicsLinearVelocity();
 bGuard=Region&&Velocity.Size2D()>60.&&!Region->IsPositionStreamed(Position+Velocity.GetSafeNormal2D()*RuptureChaosInputs::LookAheadCm(Velocity.Size2D()));
 const auto Input=RuptureChaosInputs::Resolve(Gas,Brake,Steer,bHandbrake,bReady,bGuard);
 Movement->SetThrottleInput(Input.Gas);
 Movement->SetBrakeInput(Input.Brake);
 Movement->SetSteeringInput(Input.Steering);
 Movement->SetHandbrakeInput(Input.Handbrake);
 SafeTimer+=DeltaSeconds;
 if(SafeTimer>=.5f){
  SafeTimer=0.f;
  FHitResult Ground;
  if(Region&&Region->IsPositionStreamed(Position)&&Vehicle->GetActorUpVector().Z>.65&&FindGround(GetWorld(),Vehicle,Position,25,220,Ground))
   SafeAnchor=Vehicle->GetActorTransform();
 }
 if(Position.Z<SafeAnchor.GetLocation().Z-2500.)Recover();
 UpdateCamera(DeltaSeconds);
}

void ARuptureChaosController::UpdateCamera(float DeltaSeconds){
 if(!GetPawn()||!ChaseCamera)return;
 const float Dt=FMath::Clamp(DeltaSeconds,0.f,.05f);
 Orbit=FMath::UnwindDegrees(Orbit+LookX*100.f*Dt);
 Pitch=FMath::Clamp(Pitch+LookY*65.f*Dt,-55.f,5.f);
 const FRotator Rotation(Pitch,GetPawn()->GetActorRotation().Yaw+Orbit,0);
 const FVector Pivot=GetPawn()->GetActorLocation()+FVector(0,0,125);
 FVector Target=Pivot-Rotation.Vector()*620.;
 FHitResult Hit;
 const FCollisionQueryParams Query(SCENE_QUERY_STAT(RuptureChaosCamera),false,GetPawn());
 if(GetWorld()->SweepSingleByChannel(Hit,Pivot,Target,FQuat::Identity,ECC_Camera,FCollisionShape::MakeSphere(14.f),Query)&&!Hit.bStartPenetrating)
  Target=Hit.Location;
 ChaseCamera->SetActorLocationAndRotation(Target,Rotation);
}

void ARuptureChaosTrialHUD::DrawHUD(){
 Super::DrawHUD();
 auto* PC=Cast<ARuptureChaosController>(GetOwningPlayerController());
 if(!PC||!GEngine)return;
 DrawText(PC->TrialStatus(),FLinearColor::White,30.f,30.f,GEngine->GetLargeFont());
 DrawText(TEXT("RT/LT ou clavier | stick droit : camera | Y/R : retour au sol"),FLinearColor::White,30.f,64.f,GEngine->GetSmallFont());
 DrawText(PC->TrialDestination(),FLinearColor::White,30.f,88.f,GEngine->GetSmallFont());
}
