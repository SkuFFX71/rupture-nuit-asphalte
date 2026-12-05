#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "RuptureChaosTrial.generated.h"

class ACameraActor;
class ARuptureRegion;

UCLASS()
class RUPTUREPC_API ARuptureChaosController : public APlayerController {
 GENERATED_BODY()
public:
 ARuptureChaosController();
 void PlayerTick(float DeltaSeconds) override;
 FString TrialStatus() const;
 float TrialSpeedKmh() const;
 bool IsTrialReady() const { return bReady; }
 FString TrialDestination() const;
protected:
 void SetupInputComponent() override;
 void OnPossess(APawn* InPawn) override;
 void OnUnPossess() override;
private:
 UPROPERTY(Transient) TObjectPtr<ARuptureRegion> Region;
 UPROPERTY(Transient) TObjectPtr<ACameraActor> ChaseCamera;
 FTransform SafeAnchor;
 int32 DestinationIndex=0;
 float ReadyTime=0.f,LoadTime=0.f,SafeTimer=0.f;
 float Gas=0.f,Brake=0.f,Steer=0.f,LookX=0.f,LookY=0.f,Orbit=0.f,Pitch=-13.f;
 bool bHandbrake=false,bReady=false,bGuard=false,bSetupFailed=false;
 void SetGas(float Value){Gas=Value;}
 void SetBrake(float Value){Brake=Value;}
 void SetSteer(float Value){Steer=Value;}
 void SetLookX(float Value){LookX=Value;}
 void SetLookY(float Value){LookY=Value;}
 void HandOn(){bHandbrake=true;}
 void HandOff(){bHandbrake=false;}
 void Recenter(){Orbit=0.f;Pitch=-13.f;}
 void Recover();
 void StageAt(const FTransform& Target);
 void CycleDestination();
 void TravelToDestination();
 void UpdateCamera(float DeltaSeconds);
};

UCLASS()
class RUPTUREPC_API ARuptureChaosTrialHUD : public AHUD {
 GENERATED_BODY()
public:
 void DrawHUD() override;
};

UCLASS()
class RUPTUREPC_API ARuptureChaosTrialGameMode : public AGameModeBase {
 GENERATED_BODY()
public:
 ARuptureChaosTrialGameMode();
 void InitGame(const FString& MapName,const FString& Options,FString& ErrorMessage) override;
};
