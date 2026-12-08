// Street gameplay (GTA style): walking, getting in and out of cars, stealing cars,
// weapons, gun shops, bank robberies. Driven by ARuptureDrivePawn's input.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RuptureStreet.generated.h"

class USceneComponent;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UBoxComponent;
class UPointLightComponent;
class UAudioComponent;
class USkeletalMesh;
class UStaticMesh;
class UMaterialInterface;
class URuptureSynth;
class ARuptureDrivePawn;
class ARuptureBeacon;
class AHUD;
class UCanvas;

// The player on foot: skeletal body with a procedural walk, third-person camera.
UCLASS()
class RUPTUREPC_API ARuptureWalker : public AActor {
 GENERATED_BODY()
public:
 ARuptureWalker();
 UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UPoseableMeshComponent> Body;
 // Unreal mannequin with motion-captured animations (used when Content/Characters is present).
 UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Manny;
 UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Arm;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> MuzzleFlash;
 void Setup(USkeletalMesh* Mesh,float ModelYawOffset);
 // Moves on the ground; Forward/Right in [-1,1] relative to the camera. Returns the speed in km/h.
 float Walk(float Forward,float Right,bool bSprint,bool bAim,float Dt);
 void Look(float X,float Y,float Dt);
 FVector AimDirection() const;
 FVector MuzzleLocation() const;
 // Weapon held in the right hand: -1 none, 0 pistol, 1 shotgun, 2 rifle (built from cubes).
 void SetWeapon(int32 Kind,UStaticMesh* Cube,UMaterialInterface* Material);
 // Firing: arms up, recoil kick, muzzle flash at the barrel.
 void OnShot();
 float CameraYaw() const {return Yaw;}
 float SpeedKmh() const {return Speed*.036f;}
 void SetDead(bool bDead);
private:
 TObjectPtr<USkeletalMesh> Model;
 float YawOffset=0,Yaw=0,Pitch=-10,Speed=0,WalkPhase=0,ArmLength=330,LookIdle=10;
 bool bLying=false;
 void Animate(float Dt);
 UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> GunParts;
 bool bRealGun=false;FVector GunAxis=FVector::ForwardVector;double GunReach=20;
 TArray<FTransform> GunLocal; // part transforms in the gun frame (X forward, Z up, cm)
 int32 GunKind=-1;float Recoil=0,AimHold=0,GunLength=20,GaitAmp=0;bool bAimPose=false,bAimInput=false;
 FVector GunTip=FVector::ZeroVector;
 bool bManny=false;float ShotAge=10.f;FVector MoveWorld=FVector::ZeroVector;
 void PlaceGun(const FVector& Hand,const FVector& Fwd,const FVector& Up);
 void PoseArms(const TArray<FTransform>& Base,TArray<FTransform>& Local);
};

UCLASS()
class RUPTUREPC_API ARuptureStreet : public AActor {
 GENERATED_BODY()
public:
 ARuptureStreet();
 virtual void BeginPlay() override;
 virtual void Tick(float Dt) override;
 void Init(ARuptureDrivePawn* InPawn);

 // Called by the pawn.
 bool TryExitCar();
 bool TryEnterCar();
 void Fire(bool bPressed);
 void NextWeapon();
 bool Interact();             // E on foot: gun shop, bank
 bool HandleUI(int32 Key);    // 0 up, 1 down, 2 left, 3 right, 4 confirm, 5 back
 bool IsShopOpen() const {return bShopOpen;}
 void ReturnToCar();          // busted / wasted / race start: back behind the wheel
 void DrawHUD(AHUD* HUD,UCanvas* Canvas);
 ARuptureWalker* GetWalker() const {return Walker;}
 bool IsOnFoot() const {return Walker!=nullptr;}

private:
 struct FWeapon {FString Name;int32 Price=0,Damage=0,Pellets=1,Clip=0,AmmoPrice=0,Calibre=0;float Range=0,Spread=0,Interval=0;bool bAuto=false;};
 struct FParked {TWeakObjectPtr<AActor> Actor;int32 Model=0;};
 struct FSite {FString Name,Town;FVector Where=FVector::ZeroVector;bool bBank=false;TWeakObjectPtr<AActor> Beacon;float Cooldown=0;};

 UPROPERTY() TObjectPtr<ARuptureDrivePawn> Pawn;
 UPROPERTY() TObjectPtr<ARuptureWalker> Walker;
 UPROPERTY() TObjectPtr<UStaticMeshComponent> Tracer;
 UPROPERTY() TObjectPtr<UAudioComponent> ShotAudio;
 UPROPERTY() TObjectPtr<URuptureSynth> ShotSynth;
 TArray<FWeapon> Weapons;
 TArray<int32> Owned;          // weapon indices bought (saved in Saved/Rupture/street.json)
 TMap<int32,int32> Ammo;
 int32 Current=-1;
 int32 Money() const;
 bool Spend(int32 Price);
 void Earn(int32 Amount,const FString& Why);
 void LoadWeapons();
 void SaveWeapons() const;
 TArray<FParked> Parked;
 TArray<FSite> Sites;bool bSitesPlaced=false;
 bool bShopOpen=false;int32 ShopRow=0,ShopSite=-1;uint64 ShopOpenedFrame=0;
 // Bank robbery: hold the counter for a few seconds, then run.
 int32 RobSite=-1;float RobClock=0;
 float Health=100,FireCooldown=0,TracerClock=0,HurtClock=0,WastedClock=0,RegenClock=0;
 bool bTrigger=false;
 FString Message;float MessageClock=0;
 FString Prompt;
 void Say(const FString& Text,float Seconds=3.f){Message=Text;MessageClock=Seconds;}
 void PlaceSites();
 int32 NearestSite(float MaxCm) const;
 void Shoot();
 void EquipWalker();
 void Crime(int32 Stars,const FString& Why);
 void SpawnParked(const FTransform& Where,int32 Model);
 AActor* NearestParked(const FVector& P,float MaxCm,int32& OutModel,int32& OutIndex) const;
 void TickRobbery(float Dt);
 void TickDanger(float Dt);
 void Wasted();
};
