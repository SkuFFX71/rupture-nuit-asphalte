#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/SaveGame.h"
#include "RuptureDrive.generated.h"

// Road segment for the minimap, world position (cm), road category.
struct FRuptureMapSegment { FVector2D A=FVector2D::ZeroVector,B=FVector2D::ZeroVector; uint8 Kind=0; };
class UBoxComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UPoseableMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMesh;
class USkeletalMesh;
class ARuptureRegion;
class ARuptureCareer;
class UMaterialInterface;
class UWorld;
class ARuptureStreet;
class ARuptureWalker;

// Shared helpers (defined in RuptureDrive.cpp).
RUPTUREPC_API void RuptureFitCar(UStaticMeshComponent* Mesh,UStaticMesh* Asset,float Bottom,float YawOffset);
RUPTUREPC_API bool RuptureRoadGround(UWorld* World,FVector& Position,AActor* Ignore);
// Where the player is: the walker when on foot, otherwise the car.
RUPTUREPC_API FVector RupturePlayerFocus(const UWorld* World);
class UMeshComponent;
class UTexture;
class UAudioComponent;
class URuptureSynth;
// Repaints the bodywork and/or rims of a car mesh (null colour keeps the original).
RUPTUREPC_API void RupturePaintMesh(UMeshComponent* Mesh,UTexture* White,const FLinearColor* Body,int32 Finish,const FLinearColor* Rim);

// Real manufacturer figures of a car (Content/RuptureRegion/cars.json), after garage upgrades.
struct FRuptureCarSpec {
 FString Name,Brand,Engine,Drive,Gearbox;
 int32 Year=0,Price=0;
 double Hp=122,TorquePeak=185,MassKg=1400,TopKmh=204,Redline=6500,Final=3.909,TyreRadiusM=.314;
 double FrontShare=0,Grip=1,CdA=.61,Downforce=0,Brake=1,ShiftScale=1,FrontWeight=.51;
 int32 Cylinders=4;
 bool bLimited=false,bTurbo=false;
 TArray<double> Ratios{4.171,2.340,1.521,1.143,.867,.691};
 TArray<FVector2D> Torque{FVector2D(850,88),FVector2D(3000,185),FVector2D(4250,185),FVector2D(6000,143)};
 double TorqueAt(double Rpm)const;
};
// Garage upgrade multipliers for one car.
struct FRuptureTuning {double Torque=1,Mass=1,Grip=1,Brake=1,Final=1,Shift=1;};

USTRUCT(BlueprintType)
struct FRupturePath {
 GENERATED_BODY()
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<FVector> Points;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) float SpeedKmh=40;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) FString RouteId;
};

UCLASS()
class RUPTUREPC_API ARuptureTraffic : public AActor {
 GENERATED_BODY()
public:
 ARuptureTraffic();
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<TObjectPtr<UStaticMesh>> CarModels;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<FString> CarNames;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TMap<FName,TObjectPtr<USkeletalMesh>> AnimatedCarModels;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) float ModelYawOffset=0;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<USkeletalMesh> HumanModel;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<FRupturePath> CarPaths;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<FRupturePath> FootPaths;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) int32 TrafficLimit=24;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) int32 PedestrianLimit=8;
 virtual void BeginPlay() override;
 virtual void Tick(float Dt) override;
 UStaticMesh* GetModel(int32 Index) const;
 USkeletalMesh* GetAnimatedModel(int32 Index) const;
 UFUNCTION(BlueprintCallable,Category="Rupture|Import") static bool ConfigureWorldCollision(UStaticMesh* Mesh);
 // Street gameplay (RuptureStreet.cpp).
 AActor* NearestCar(const FVector& P,float MaxDist,int32& OutModel,bool& bHasDriver)const;
 void TakeCar(AActor* Car,bool bEjectDriver);
 AActor* SpawnRunner(const FVector& From,const FVector& To);
 bool ShootPedestrian(const FVector& Start,const FVector& End,FVector& OutHit);
 void Panic(const FVector& Where,float Radius);
 int32 CountPedestriansNear(const FVector& Where,float Radius)const;
 // Pedestrians: Unreal mannequins (Manny / Quinn, varied build) when available, old rig otherwise.
 USceneComponent* AddHuman(AActor* Actor,USceneComponent* Root);
private:
 UPROPERTY() TArray<TObjectPtr<USkeletalMesh>> PedMeshes;
 bool bPedLoaded=false;
 void LoadPedestrians();
 struct FAgent {
  TWeakObjectPtr<AActor> Actor;
  FRupturePath Path;
  int32 Segment=0;
  float Along=0, Speed=0, Wait=0, WalkPhase=0;
  bool bPedestrian=false;
  int32 Model=0;
  bool bFlee=false;  // running away (gunfire, car-jacking)
  bool bDead=false;  // shot: lies on the ground
  bool bCrashed=false; // hit by the player: free physics body, no longer follows its route
 };
 TArray<FAgent> Agents;
 float PopulationClock=0;
 void SpawnAgents(bool bFoot);
 bool Ground(FVector& P,AActor* Ignore) const;
};

UCLASS()
class RUPTUREPC_API URuptureSave : public USaveGame {
 GENERATED_BODY()
public:
 UPROPERTY(SaveGame) int32 Version=1;
 UPROPERTY(SaveGame) FVector Position=FVector::ZeroVector;
 UPROPERTY(SaveGame) float Yaw=0;
 UPROPERTY(SaveGame) int32 CarIndex=0;
 UPROPERTY(SaveGame) int32 DestinationIndex=0;
 // Saved after the map was put the right way round (older saves hold mirrored positions).
 UPROPERTY(SaveGame) bool bTrueAxes=false;
};

UCLASS()
class RUPTUREPC_API ARuptureDrivePawn : public APawn {
 GENERATED_BODY()
public:
 ARuptureDrivePawn();
 virtual void BeginPlay() override;
 virtual void Tick(float Dt) override;
 virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
 float SpeedKmh() const;
 FString GearLabel() const;
 // On foot (RuptureStreet.cpp): walker position and speed when out of the car.
 bool IsOnFoot() const;
 bool IsInsideObstacle() const;
 bool NearestRoad(FTransform& Out) const;
 FVector PlayerLocation() const;
 float PlayerKmh() const;
 ARuptureStreet* GetStreet() const {return Street;}
 void GetFootInput(float& Fwd,float& Right,float& LX,float& LY,bool& bOutSprint,bool& bOutAim)const{Fwd=MoveForward;Right=SteerInput;LX=LookX;LY=LookY;bOutSprint=bSprint;bOutAim=bAim;}
 // Takes over another car: teleports the chassis there with that model.
 void SwapIntoCar(const FTransform& Where,int32 Model);
 // Map put back the right way round at startup: move the car and its respawn points with it.
 void ReflectPlacement(const FMatrix& M){
  // Position and heading only: a reflected transform would give the car a negative scale.
  auto Place=[&M](const FTransform& T){return FTransform(FRotationMatrix::MakeFromXZ(M.TransformVector(T.GetRotation().GetForwardVector()),FVector::UpVector).Rotator(),M.TransformPosition(T.GetLocation()),T.GetScale3D());};
  SetActorTransform(Place(GetActorTransform()),false,nullptr,ETeleportType::TeleportPhysics);SpawnAnchor=M.TransformPosition(SpawnAnchor);Respawn=Place(Respawn);
 }
 float GetEngineRpm() const { return EngineRpm; }
 FString VehicleName() const;
 bool IsDrifting() const {return bHand;}
 bool IsDrowning() const {return bDrowning;}
 bool IsParked() const {return bParked;}
 FVector DestinationPosition() const;
 bool IsLoading() const {return !bDriveReady;}
 bool HasLoadingError() const {return bLoadingError;}
 bool IsStreamGuardActive() const {return bStreamGuard;}
 bool IsMenuOpen() const {return bMenuOpen;}
 FString QualityLabel() const;
 // Graphics settings shown in the pause menu: label/value rows and the selected row.
 void GetGraphicsRows(TArray<FString>& Labels,TArray<FString>& Values)const;
 int32 GetMenuRow()const{return MenuRow;}
 FString GetMenuStatus() const {return MenuStatus;}
 FString GetFlashMessage() const {return FlashSeconds>0?FlashMessage:FString();}
 FString DestinationLabel() const;
 float DestinationDistanceKm() const;
 float DestinationBearing() const;
 float LoadingProgress() const;
 FString LoadingMessage() const;
 // Career (Blacklist) access.
 ARuptureRegion* GetRegion() const;
 ARuptureTraffic* GetTraffic() const;
 ARuptureCareer* GetCareer() const;
 UStaticMesh* GetBeaconMesh() const;
 UMaterialInterface* GetBeaconMaterial() const;
 int32 GetCarIndex() const {return CarIndex;}
 void SetCarIndex(int32 Index);
 bool BeginTransfer(const FVector& Where,float Yaw);
 void SetRaceLock(bool bLock);
 // Real performance and garage upgrades.
 const TMap<FString,FRuptureCarSpec>& GetCarCatalog() const {return CarCatalog;}
 const FRuptureCarSpec& GetSpec() const {return Spec;}
 bool GetBaseSpec(const FString& Car,FRuptureCarSpec& Out) const;
 static FRuptureCarSpec ApplyTuningTo(const FRuptureCarSpec& Base,const FRuptureTuning& T);
 void SetTuning(const FString& Car,const FRuptureTuning& Tuning);
 // Garage showroom: car parked on a turntable, no physics.
 void EnterShowroom(const FTransform& Where);
 void ExitShowroom(const FVector& Road,float Yaw);
 bool IsInShowroom() const {return bShowroom;}
 void SetShowroomYaw(float Yaw);
 UStaticMesh* GetCubeMesh() const;
 // Paint and rims: bPaint/bRim false keeps the factory finish. Finish: 0 gloss, 1 metallic, 2 matte.
 void SetPaint(bool bPaint,const FLinearColor& Body,int32 Finish,bool bRim,const FLinearColor& Rim);
 UTexture* GetWhiteTexture() const;
 // Police spike strip.
 void SetFlatTyres(bool bFlat);
 bool HasFlatTyres() const {return bFlatTyres;}
private:
 UPROPERTY() TObjectPtr<UTexture> WhiteTexture;
 UPROPERTY() TObjectPtr<UAudioComponent> EngineAudio;
 UPROPERTY() TObjectPtr<URuptureSynth> EngineSynth;
 bool bPaint=false,bRimPaint=false,bFlatTyres=false;int32 PaintFinish=0;
 FLinearColor PaintColor=FLinearColor::White,RimColor=FLinearColor::Black;
 void ApplyPaint();
 UPROPERTY() TObjectPtr<ARuptureCareer> Career;
 UPROPERTY() TObjectPtr<ARuptureStreet> Street;
 float MoveForward=0,SteerInput=0;bool bSprint=false,bAim=false,bWasOnFoot=false;
 void MoveAxis(float V){MoveForward=FMath::Clamp(V,-1.f,1.f);}
 void EnterExit();
 void EnterExitPad();
 void FirePressed();
 void FireReleased();
 void AimOn(){bAim=true;}
 void AimOff(){bAim=false;}
 void SprintOn(){bSprint=true;}
 void SprintOff(){bSprint=false;}
 void WeaponNext();
 UPROPERTY() TObjectPtr<UStaticMesh> BeaconMesh;
 UPROPERTY() TObjectPtr<UMaterialInterface> BeaconMaterial;
 bool bRaceLock=false,bShowroom=false;
 UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
 TMap<FString,FRuptureCarSpec> CarCatalog;
 TMap<FString,FRuptureTuning> Tunings;
 FRuptureCarSpec Spec;
 void LoadCarCatalog();
 void RefreshSpec();
 void CareerEvent();
 void CareerBoard();
 void UIUp();
 void UIDown();
 void UILeft();
 void UIRight();
 void UIConfirm();
 void UIBack();
 UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Chassis;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Visual;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> AnimatedVisual;
 UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Arm;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
 // Driver's view: a simple cabin (dashboard, wheel, seats, panels) built around the car's size.
 UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> CockpitCamera;
 UPROPERTY() TObjectPtr<USceneComponent> Cockpit;
 UPROPERTY() TObjectPtr<USceneComponent> WheelPivot;
 UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CockpitParts;
 UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> BrakeLights;
 void UpdateBrakeLights();
 // Real lights on every car, whatever its model: two headlight beams, two red rear lamps (tail / brake)
 // and a white reversing lamp, placed from the visible model's bounds.
 UPROPERTY() TArray<TObjectPtr<class USpotLightComponent>> HeadBeams;
 UPROPERTY() TArray<TObjectPtr<class UPointLightComponent>> RearLamps;
 bool bHeadlights=false;
 void ToggleHeadlights();
 void PlaceCarLights();
 bool bCockpitView=false;float CockpitYaw=0,CockpitPitch=0;FVector EyeRest=FVector::ZeroVector;
 void ToggleView();
 void BuildCockpit();
 UStaticMeshComponent* CockpitPart(USceneComponent* Parent,UStaticMesh* Shape,const FVector& Where,const FVector& SizeCm,const FRotator& Rot,const FLinearColor& Color);
 UPROPERTY() TObjectPtr<ARuptureTraffic> Traffic;
 UPROPERTY() TObjectPtr<ARuptureRegion> Region;
 bool bDriveReady=false,bLoadingError=false,bStreamGuard=false;
 bool bMenuOpen=false,bRestoreChecked=false;
 float SaveClock=0;
 FString MenuStatus;
 void ToggleMenu();
 void QualityLow();
 void QualityMedium();
 void QualityHigh();
 void ApplyQuality(int32 Level);
 void CycleQuality();
 int32 MenuRow=0;
 void MenuInput(int32 Row,int32 Delta);
 void AutoDetectGraphics();
 void SaveProgress();
 void RestoreProgress();
 void QuitGame();
 void Photo4K();
 void Photo8K();
 void TakePhoto(int32 Width,int32 Height,const TCHAR* Label);
 void VehicleOrSave();
 void ResetOrQuit();
 bool bSmokeTest=false,bSmokeFinished=false;
 bool bSmokeWheels=false;
 bool bSmokeGears=false;
 double SmokeStart=0,SmokeDriveStart=0;
 FVector SmokeOrigin=FVector::ZeroVector;
 FString SmokeSaveSlot;
 double SmokeMinClearance=TNumericLimits<double>::Max();
 float SmokeMaxSpeed=0;
 double SmokeFrontSteerMin=0.,SmokeFrontSteerMax=0.,SmokeMaxTyreGap=0.;
 double SmokeForwardRoll[4]={},SmokeReverseRoll[4]={};
 bool bSmokeWheelPoseMismatch=false;
 double SmokeWheelElapsed=0.;
 FVector SmokeWallPoint=FVector::ZeroVector,SmokeWallNormal=FVector::ZeroVector;
 double SmokeWallClosest=700.;
 void SmokeTick();
 void SmokeWheelInputs(double Elapsed);
 void SmokeTransmission();
 float SmokeTransmissionTime=0.f,SmokeHundredTime=0.f;
 int32 SmokeHighestGear=1;
 void FinishSmoke(bool bPassed,const FString& Reason);
 FTransform LastSafeTransform;
 float SafeClock=0,MissingGroundSeconds=0;
 // Driven into a pond: the car sinks, then comes back at the last safe spot.
 bool bDrowning=false,bOverWater=false;float DrownTime=0;FVector VisualRest=FVector::ZeroVector,AnimatedRest=FVector::ZeroVector;FRotator AnimatedRestRot=FRotator::ZeroRotator;
 // Last position driven on a road: where the car comes back after falling into water.
 FTransform LastRoadTransform;bool bHasRoadTransform=false;
 float StuckSeconds=0.f;
 FString FlashMessage;float FlashSeconds=0;
 bool bHasSafeTransform=false;
 float LoadingSeconds=0,GroundStableSeconds=0;
 FVector SpawnAnchor=FVector::ZeroVector;
 void CheckStartup(float Dt);
 int32 DestinationIndex=0;
 void CycleDestination();
 void TravelToDestination();
 bool bTravelPending=false;
 FTransform BeforeTravel;
 float Throttle=0,Reverse=0,Steering=0,LookX=0,LookY=0,Orbit=0,Pitch=-13,SteerAngle=0,CameraIdle=0;
 bool bHand=false;
 int32 CarIndex=0;
 FTransform Respawn;
 void Gas(float V){Throttle=FMath::Clamp(V,0.f,1.f);}
 void Brake(float V){Reverse=FMath::Clamp(V,0.f,1.f);}
 void Steer(float V){Steering=FMath::Clamp(V,-1.f,1.f);SteerInput=Steering;}
 void OrbitX(float V){LookX=V;}
 void OrbitY(float V){LookY=V;}
 void HandOn(){bHand=true;}
 void HandOff(){bHand=false;}
 void Reset();
 void NextCar();
 void Recenter(){Orbit=0;Pitch=-13;CockpitYaw=0;CockpitPitch=0;}
 void ApplyModel();
 int32 ApplySuspension(float Dt,bool bAllowDrive);
 double DriveForce(float Dt,double ForwardSpeed,bool bAllowDrive,bool bBraking);
 int32 ForwardGear=1;
 // Stopped with no pedal: neutral and handbrake on all four wheels, released by either pedal.
 bool bParked=false;float StillSeconds=0;
 float SteerInput=0.f; // smoothed steering stick
 float EngineRpm=850.f,ShiftTime=0.f;
 bool bReverseGear=false;
 struct FVisualWheel {
  FTransform Rest;
  double Radius=0.,Roll=0.,AngularSpeed=0.;
 };
 FVisualWheel VisualWheels[4];
 bool bHasWheelRig=false;
 void UpdateWheelVisuals(float Dt);
};

UCLASS()
class RUPTUREPC_API ARuptureHUD : public AHUD {
 GENERATED_BODY()
public: virtual void DrawHUD() override;
private:
 void DrawMinimap(const class ARuptureDrivePawn* Car);
 TArray<FRuptureMapSegment> MapCache;FVector MapCacheAt=FVector(1e12);float MapCacheTime=-100.f;
};

UCLASS()
class RUPTUREPC_API ARuptureGameMode : public AGameModeBase {
 GENERATED_BODY()
public: ARuptureGameMode();
};
