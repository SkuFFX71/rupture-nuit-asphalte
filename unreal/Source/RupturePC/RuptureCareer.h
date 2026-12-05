#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SaveGame.h"
#include "RuptureCareer.generated.h"

class AHUD;
class UCanvas;
class UBoxComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class ACameraActor;
class ARuptureDrivePawn;
class ARuptureRegion;
class ARuptureTraffic;

// Career progress (Blacklist, NFS Most Wanted style). Separate slot from the free-drive position.
UCLASS()
class RUPTUREPC_API URuptureCareerSave : public USaveGame {
 GENERATED_BODY()
public:
 UPROPERTY(SaveGame) int32 Version=1;
 UPROPERTY(SaveGame) bool bIntroSeen=false;
 UPROPERTY(SaveGame) bool bNoticed=false;
 UPROPERTY(SaveGame) bool bFinished=false;
 UPROPERTY(SaveGame) int32 Money=0;
 UPROPERTY(SaveGame) int32 Reputation=0;
 UPROPERTY(SaveGame) int32 RivalsBeaten=0;
 UPROPERTY(SaveGame) TArray<FString> WonEvents;
 UPROPERTY(SaveGame) TArray<FString> OwnedCars;
};

// A racing opponent: kinematic car following the race line, solid for the player.
UCLASS()
class RUPTUREPC_API ARuptureRivalCar : public AActor {
 GENERATED_BODY()
public:
 ARuptureRivalCar();
 UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Body;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Visual;
 void SetModel(UStaticMesh* Mesh,float YawOffset);
};

// Beacon marking an event start or the next checkpoint.
UCLASS()
class RUPTUREPC_API ARuptureBeacon : public AActor {
 GENERATED_BODY()
public:
 ARuptureBeacon();
 UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Pillar;
 UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Material;
 void Setup(UStaticMesh* Mesh,UMaterialInterface* Base,const FLinearColor& Color,float HeightMetres,float RadiusMetres);
};

UCLASS()
class RUPTUREPC_API ARuptureCareer : public AActor {
 GENERATED_BODY()
public:
 ARuptureCareer();
 virtual void BeginPlay() override;
 virtual void Tick(float Dt) override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;

 // Input forwarded by the pawn.
 void OnEventKey();
 void OnBoardKey();
 void OnSelectKey();
 // State queried by the pawn and the HUD.
 bool IsBoardOpen() const {return bBoardOpen;}
 bool IsBusy() const {return Phase!=EPhase::Idle;}
 bool LocksPlayer() const;
 bool IsCinematic() const;
 void DrawCareerHUD(AHUD* HUD,UCanvas* Canvas);

private:
 enum class EPhase : uint8 {Loading,Idle,Story,Transfer,Intro,Countdown,Racing,Finish,Reveal};
 struct FLine {FString Speaker,Text;};
 struct FRival {int32 Rank=0;FString Name,Car,Duel,Bio;int32 Wins=0,Reputation=0;float Skill=1;TMap<FString,TArray<FString>> Lines;};
 struct FRacer {FString Name,Car;float Skill=.85f;};
 struct FEvent {
  FString Id,Name,City,Kind;int32 Purse=0,Rival=0;float Pace=60,Length=0;
  TArray<FVector> Points; // world, cm
  TArray<float> Dist;     // cumulative cm
  TArray<float> Profile;  // reachable speed at skill 1, cm/s
 };
 struct FOpponent {
  TWeakObjectPtr<ARuptureRivalCar> Actor;
  FString Name,Car;int32 Rank=0;float Skill=.85f;
  float S=0,Speed=0,Lateral=0,TargetLateral=0,Z=0;
  float FinishTime=-1;bool bAheadOfPlayer=true;
 };
 struct FShot {FVector Center=FVector::ZeroVector;TWeakObjectPtr<AActor> Follow;float Yaw0=0,Yaw1=0,Radius=900,Height=250,Duration=3,Fov=55;};

 EPhase Phase=EPhase::Loading;
 UPROPERTY() TObjectPtr<ARuptureDrivePawn> Pawn;
 UPROPERTY() TObjectPtr<ARuptureRegion> Region;
 UPROPERTY() TObjectPtr<ARuptureTraffic> Traffic;
 UPROPERTY() TObjectPtr<ACameraActor> Cine;
 UPROPERTY() TArray<TObjectPtr<AActor>> Spawned;      // rivals of the current race
 UPROPERTY() TArray<TObjectPtr<ARuptureBeacon>> Starts; // free-roam event markers
 UPROPERTY() TObjectPtr<ARuptureBeacon> Gate;           // next checkpoint during a race
 UPROPERTY() TObjectPtr<ARuptureRivalCar> Showcase;     // car shown during reveals
 UPROPERTY() TObjectPtr<URuptureCareerSave> Save;

 bool bDataReady=false,bDataFailed=false,bBoardOpen=false;
 FString DataError;
 TArray<FLine> IntroLines,NoticedLines,EndingLines;
 TArray<FString> Prologue;
 FString StarterCar;
 TMap<FString,FString> CarLabels;
 TArray<FLine> AfterReveal;
 TArray<FRival> Rivals;
 TArray<FRacer> Racers;
 TMap<FString,TArray<FString>> RacerLines;
 TArray<float> PurseShare;
 int32 WinRep=1000,RepPerRival=250,PodiumRep=400,DuelRep=2500;float RepeatFraction=.3f;
 TArray<FEvent> Events;

 // Dialogue / cinematic
 TArray<FLine> Queue;FLine Current;float LineClock=0;
 TArray<FShot> Shots;int32 ShotIndex=-1;float ShotClock=0;
 FString CardTitle,CardSubtitle;
 TArray<int32> RevealRivals;int32 RevealIndex=-1;
 FString Notice;float NoticeClock=0;

 // Race
 int32 ActiveEvent=-1;
 TArray<FOpponent> Opponents;
 float RaceClock=0,PhaseClock=0,PlayerS=0,PlayerLateral=0,PlayerFinish=-1,OffTrackClock=0,TalkCooldown=0,BumpCooldown=0;
 int32 PlayerSegment=0,Checkpoint=0,FinalPosition=0,LastCount=4;
 TArray<float> Checkpoints;
 TArray<int32> Selectable;int32 Selected=0;
 FString ResultTitle;TArray<FString> ResultRows;
 bool bPendingNoticed=false,bPendingEnding=false;int32 PendingPinkSlip=-1;

 void LoadData();
 bool ParseData(const FString& Json);
 void LoadSave();
 void WriteSave();
 void RefreshStarts();
 void RefreshSelectable();
 bool IsEventAvailable(int32 Index) const;
 int32 NextRivalIndex() const;
 bool RivalUnlocked(int32 RivalIndex) const;
 int32 DistinctWins() const;
 int32 NearestAvailableStart(float& OutMetres) const;
 const FRival* RivalByRank(int32 Rank) const;
 void ApplyAllowedCars();
 int32 CarIndexByName(const FString& Name) const;
 FString CarLabel(const FString& Stem) const;

 void StartEvent(int32 Index);
 void BeginIntro();
 void BeginRace();
 void TickRace(float Dt);
 void TickOpponent(FOpponent& O,const FEvent& E,float Dt);
 void UpdatePlayerProgress(const FEvent& E);
 void FinishRace();
 void ApplyRewards();
 void EndRaceCleanup();
 void Say(const FString& Speaker,const TArray<FString>* Pool);
 void SayRival(const FOpponent& O,const FString& Key);
 void QueueLines(const TArray<FLine>& Lines);
 void BeginStory(const TArray<FLine>& Lines);
 void BeginReveal(const TArray<int32>& RivalIndices);
 void ShowRevealCar(int32 RivalIndex);

 FVector PathAt(const FEvent& E,float S,FVector* Tangent=nullptr) const;
 bool GroundAt(FVector& P,AActor* Ignore) const;
 void PlayShots(const TArray<FShot>& NewShots);
 void TickCamera(float Dt);
 void StopCamera();
 void SetNotice(const FString& Text,float Seconds=4.f){Notice=Text;NoticeClock=Seconds;}
 ARuptureBeacon* MakeBeacon(const FVector& Where,const FLinearColor& Color,float HeightMetres,float RadiusMetres);
 FString EventLabel(int32 Index) const;
};
