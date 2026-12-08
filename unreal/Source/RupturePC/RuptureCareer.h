#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SaveGame.h"
#include "RuptureDrive.h"
#include "RuptureCareer.generated.h"

class AHUD;
class UCanvas;
class UBoxComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UAudioComponent;
class UPointLightComponent;
class URuptureSynth;
class ACameraActor;
class ARuptureDrivePawn;
class ARuptureRegion;
class ARuptureTraffic;
class UTexture;
class FJsonObject;
struct FRuptureCarSpec;
struct FRuptureTuning;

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
 // Races lost in a row per event: each one makes that race a little easier (difficulty regulator).
 UPROPERTY(SaveGame) TMap<FString,int32> Losses;
 UPROPERTY(SaveGame) TArray<FString> OwnedCars;
 // Garage: "car:group" -> installed level, "car:group:max" -> best level bought.
 UPROPERTY(SaveGame) TMap<FString,int32> Upgrades;
 // The player's hideout (own garage), placed anywhere on the map.
 UPROPERTY(SaveGame) bool bHasHome=false;
 UPROPERTY(SaveGame) FVector Home=FVector::ZeroVector;
 UPROPERTY(SaveGame) float HomeYaw=0;
 UPROPERTY(SaveGame) bool bHomeTrueAxes=false;
 // Garage interior: floor, walls, neon, lighting, turntable.
 UPROPERTY(SaveGame) TArray<int32> Decor;
 // Last Blacklist rival announced by a cinematic.
 UPROPERTY(SaveGame) int32 AnnouncedRival=-1;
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
 // Police: white paint, light bar, blue flashing light and two-tone siren.
 void MakePolice(UStaticMesh* Cube,UMaterialInterface* Base,UTexture* White);
 void SetSiren(bool bOn,float Dt);
 UPROPERTY() TObjectPtr<UPointLightComponent> Flash;
 UPROPERTY() TObjectPtr<UAudioComponent> SirenAudio;
 UPROPERTY() TObjectPtr<URuptureSynth> SirenSynth;
 float FlashClock=0;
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
 // Box or slab: engine cube (1 m) scaled to SizeMetres, centred on the actor.
 void SetupBox(UStaticMesh* Mesh,UMaterialInterface* Base,const FLinearColor& Color,const FVector& SizeMetres);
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
 // Menu navigation (garage, Blacklist board): 0 up, 1 down, 2 left, 3 right, 4 confirm, 5 back.
 void OnUIKey(int32 Key);
 bool IsInGarage() const {return Phase==EPhase::Garage;}
 bool IsPursued() const {return Heat>0;}
 // State queried by the pawn and the HUD.
 bool IsBoardOpen() const {return bBoardOpen;}
 bool IsBusy() const {return Phase!=EPhase::Idle||Heat>0;}
 bool LocksPlayer() const;
 bool IsRacing() const {return Phase==EPhase::Racing||Phase==EPhase::Countdown;}
 // Street gameplay (RuptureStreet.cpp): money, crimes, police on foot.
 int32 GetMoney() const;
 void AddMoney(int32 Amount);
 int32 GetHeat() const {return Heat;}
 // Raises the wanted level to at least Stars (1-5), starting a pursuit if needed.
 void ReportCrime(int32 Stars,const FString& Why);
 float NearestCopCm(const FVector& Where) const;
 bool ShootCop(const FVector& Start,const FVector& End,int32 Damage,FVector& OutHit);
 // Ends a pursuit as an arrest (player down on foot).
 void Surrender(){if(Heat>0)EndPursuit(true);}
 bool IsCinematic() const;
 void DrawCareerHUD(AHUD* HUD,UCanvas* Canvas);

private:
 enum class EPhase : uint8 {Loading,Idle,Story,Transfer,Intro,Countdown,Racing,Finish,Reveal,Garage};
 struct FGarage {FString Name;FVector Road=FVector::ZeroVector;float Yaw=0;};
 struct FUpgradeLevel {FString Name;int32 Price=0;double Torque=1,Final=1,Shift=1,Mass=1,Grip=1,Brake=1;};
 struct FUpgradeGroup {FString Id,Label;TArray<FUpgradeLevel> Levels;};
 struct FCarStats {double Top=0,ZeroTo100=0,Handling=0,Braking=0;int32 Index=100;FString Class;};
 struct FLine {FString Speaker,Text;};
 struct FRival {int32 Rank=0;FString Name,Car,Duel,Bio;int32 Wins=0,Reputation=0;float Skill=1;TMap<FString,TArray<FString>> Lines;};
 struct FRacer {FString Name,Car;float Skill=.85f;};
 struct FEvent {
  FString Id,Name,City,Kind,Mode=TEXT("sprint");int32 Purse=0,Rival=0,Tier=0;float Pace=60,Length=0,BaseTime=0;
  TArray<float> Radars;   // speed cameras, cm along the route
  TArray<FVector> Points; // world, cm
  TArray<float> Dist;     // cumulative cm
  TArray<float> Profile;  // reachable speed at skill 1, cm/s
 };
 struct FOpponent {
  TWeakObjectPtr<ARuptureRivalCar> Actor;
  FString Name,Car;int32 Rank=0;float Skill=.85f;
  float S=0,Speed=0,Lateral=0,TargetLateral=0,Z=0;
  float FinishTime=-1;bool bAheadOfPlayer=true;
  TArray<float> RadarKmh;
 };
 struct FCivilian {TWeakObjectPtr<ARuptureRivalCar> Actor;float S=0,Speed=0,Cruise=0,Lateral=0,Z=0,Stunned=0;bool bOncoming=false;};
 struct FCop {TWeakObjectPtr<ARuptureRivalCar> Actor;float Trail=0,Speed=0,Lateral=0,Z=0,Stunned=0;bool bPatrol=true;FRupturePath Route;int32 Segment=0;float Along=0;};
 struct FShot {FVector Center=FVector::ZeroVector;TWeakObjectPtr<AActor> Follow;float Yaw0=0,Yaw1=0,Radius=900,Height=250,Duration=3,Fov=55;FString Title,Subtitle;};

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
 UPROPERTY() TArray<TObjectPtr<AActor>> PoliceProps; // roadblocks, spike strips
 UPROPERTY() TArray<TObjectPtr<ARuptureBeacon>> GarageBeacons;
 UPROPERTY() TArray<TObjectPtr<AActor>> Showroom; // garage room, lights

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
 TArray<FString> PoliceLines;
 TArray<float> PurseShare;
 int32 WinRep=1000,RepPerRival=250,PodiumRep=400,DuelRep=2500;float RepeatFraction=.3f;
 TArray<FEvent> Events;
 TArray<FGarage> Garages;
 TArray<FUpgradeGroup> UpgradeGroups;
 float PriceScale=.7f;
 // Garage UI
 int32 ActiveGarage=-1,GarageTab=0,GarageRow=0,GarageLevel=0,GarageDepth=0;
 float TurntableYaw=0;FVector ShowroomCenter=FVector::ZeroVector;
 TArray<FString> GarageCars;
 int32 LastPaintedCar=-1;
 // Race traffic
 TArray<FCivilian> Civilians;
 // Police
 TArray<FCop> Cops;
 TArray<FVector> Trail;           // player's driven path during a pursuit (every 8 m)
 int32 Heat=0;float PursuitTime=0,Bounty=0,BustClock=0,EvadeClock=0,PatrolClock=0,RoadblockClock=0,ImpactCooldown=0;
 FVector SpikeA=FVector::ZeroVector,SpikeB=FVector::ZeroVector;bool bSpikes=false;
 FString PursuitResult;float PursuitResultClock=0;
 // Cinematics
 bool bSlowMo=false;int32 PendingChallenge=-1;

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
 TArray<float> PlayerRadarKmh;float TargetTime=0;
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
 // 1 = full difficulty; lower in the first races and after repeated defeats.
 float EaseFor(const FString& EventId) const;
 float CurrentEase=1.f;
 float EvadeTarget() const {return 6.f+1.5f*Heat;}
 int32 NearestAvailableStart(float& OutMetres) const;
 const FRival* RivalByRank(int32 Rank) const;
 void ApplyAllowedCars();
 int32 CarIndexByName(const FString& Name) const;
 FString CarLabel(const FString& Stem) const;

 void StartEvent(int32 Index);
 void BeginIntro();
 void BeginRace();
 void BeginCountdown();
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
 void LoadGarageData(const TSharedPtr<FJsonObject>& Root);
 static double NumberField(const TSharedPtr<FJsonObject>& O,const TCHAR* Field);
 void LoadUpgrades();
 void SpawnGarageBeacons();
 int32 NearestGarage(float& OutMetres) const;
 void EnterGarage(int32 Index);
 void BuildShowroom();
 void PlaceHome();
 int32 DecorValue(int32 Row) const;
 void ExitGarage();
 void TickGarage(float Dt);
 void GarageConfirm();
 void RefreshGarageCars();
 void DrawGarage(AHUD* HUD,UCanvas* Canvas);
 FRuptureTuning TuningFor(const FString& Car,int32 PreviewGroup=-1,int32 PreviewLevel=-1) const;
 void PushTunings();
 int32 InstalledLevel(const FString& Car,int32 Group) const;
 int32 UpgradePrice(const FString& Car,int32 Group,int32 Level) const;
 int32 CarPrice(const FString& Car) const;
 bool IsRivalCar(const FString& Car) const;
 FString CurrentCarName() const;
 static FCarStats Stats(const FRuptureCarSpec& Spec);
 void ApplyCarPaint();
 int32 CivilianModel(int32 Seed) const;
 void SpawnCivilians();
 void TickCivilians(float Dt,const FEvent& E);
 // Police (RuptureCareerPolice.cpp)
 ARuptureRivalCar* SpawnCop(const FVector& Where,float Yaw);
 void TickPolice(float Dt);
 void StartPursuit();
 void EndPursuit(bool bBusted);
 void SpawnRoadblock();
 void ClearPolice();
 void DrawPolice(AHUD* HUD,UCanvas* Canvas);
};
