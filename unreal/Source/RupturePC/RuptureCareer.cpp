#include "RuptureCareer.h"
#include "RuptureDrive.h"
#include "RuptureRegion.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace {
const TCHAR* CareerSlot=TEXT("RuptureCareer");
constexpr float Gravity=980.f;      // cm/s2
constexpr float RivalGrip=1.05f;    // lateral friction used for corner speeds
constexpr float RivalBrake=850.f;   // cm/s2
constexpr float CheckpointSpacing=30000.f; // 300 m

FString Clock(float Seconds){
 if(Seconds<0)return TEXT("--:--.-");
 const int32 M=FMath::FloorToInt(Seconds/60.f);
 return FString::Printf(TEXT("%02d:%04.1f"),M,Seconds-M*60.f);
}
FString Money(int32 Value){
 FString Digits=FString::FromInt(FMath::Abs(Value)),Out;
 for(int32 I=0;I<Digits.Len();++I){if(I>0&&(Digits.Len()-I)%3==0)Out.AppendChar(' ');Out.AppendChar(Digits[I]);}
 return (Value<0?TEXT("-"):TEXT(""))+Out+TEXT(" €");
}
float Smooth(float T){T=FMath::Clamp(T,0.f,1.f);return T*T*(3-2*T);}
}

// ---------------------------------------------------------------- actors
ARuptureRivalCar::ARuptureRivalCar(){
 PrimaryActorTick.bCanEverTick=false;
 Body=CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));SetRootComponent(Body);
 Body->InitBoxExtent(FVector(205,85,55));
 // WorldDynamic: blocks the player's car but is ignored by ground and suspension traces (WorldStatic).
 Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
 Visual=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visual"));Visual->SetupAttachment(Body);
 Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}
void ARuptureRivalCar::SetModel(UStaticMesh* Mesh,float YawOffset){
 // Root sits 60 cm above the road; the body is placed so the wheels touch the ground.
 RuptureFitCar(Visual,Mesh,-60.f,YawOffset);
}

ARuptureBeacon::ARuptureBeacon(){
 PrimaryActorTick.bCanEverTick=false;
 Pillar=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pillar"));SetRootComponent(Pillar);
 Pillar->SetCollisionEnabled(ECollisionEnabled::NoCollision);Pillar->SetCastShadow(false);
}
void ARuptureBeacon::Setup(UStaticMesh* Mesh,UMaterialInterface* Base,const FLinearColor& Color,float HeightMetres,float RadiusMetres){
 if(!Mesh)return;
 Pillar->SetStaticMesh(Mesh);
 // Engine cylinder: 1 m wide, 1 m tall, pivot at its centre.
 Pillar->SetWorldScale3D(FVector(RadiusMetres*2,RadiusMetres*2,HeightMetres));
 if(Base){Material=UMaterialInstanceDynamic::Create(Base,this);Material->SetVectorParameterValue(TEXT("Color"),Color);Pillar->SetMaterial(0,Material);}
}

// ---------------------------------------------------------------- career
ARuptureCareer::ARuptureCareer(){PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickGroup=TG_PostPhysics;}

void ARuptureCareer::BeginPlay(){
 Super::BeginPlay();
 if(APlayerController* PC=GetWorld()->GetFirstPlayerController())Pawn=Cast<ARuptureDrivePawn>(PC->GetPawn());
}
void ARuptureCareer::EndPlay(const EEndPlayReason::Type Reason){
 if(Phase==EPhase::Racing||Phase==EPhase::Finish)WriteSave();
 Super::EndPlay(Reason);
}

bool ARuptureCareer::LocksPlayer()const{
 return Phase==EPhase::Story||Phase==EPhase::Transfer||Phase==EPhase::Intro||Phase==EPhase::Countdown||Phase==EPhase::Finish||Phase==EPhase::Reveal;
}
bool ARuptureCareer::IsCinematic()const{
 return Phase==EPhase::Story||Phase==EPhase::Intro||Phase==EPhase::Finish||Phase==EPhase::Reveal;
}

void ARuptureCareer::LoadData(){
 const FString File=FPaths::ProjectContentDir()/TEXT("RuptureRegion")/TEXT("career.json");
 FString Json;
 if(!FFileHelper::LoadFileToString(Json,*File)){bDataFailed=true;DataError=TEXT("Carrière absente : relancer Tools/build-career.py");UE_LOG(LogTemp,Warning,TEXT("Rupture: career data not found: %s"),*File);return;}
 if(!ParseData(Json)){bDataFailed=true;if(DataError.IsEmpty())DataError=TEXT("Fichier de carrière illisible");UE_LOG(LogTemp,Error,TEXT("Rupture: career data invalid: %s"),*DataError);return;}
 bDataReady=true;
 UE_LOG(LogTemp,Display,TEXT("Rupture: career ready, %d events, %d Blacklist rivals"),Events.Num(),Rivals.Num());
}

bool ARuptureCareer::ParseData(const FString& Json){
 TSharedPtr<FJsonObject> Root;auto Reader=TJsonReaderFactory<>::Create(Json);
 if(!FJsonSerializer::Deserialize(Reader,Root)||!Root.IsValid())return false;
 const TSharedPtr<FJsonObject>* BlackPtr=nullptr;if(!Root->TryGetObjectField(TEXT("blacklist"),BlackPtr)||!BlackPtr)return false;
 const TSharedPtr<FJsonObject>& B=*BlackPtr;
 auto ReadLines=[&](const TCHAR* Field,TArray<FLine>& Out){
  const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;if(!B->TryGetArrayField(Field,Rows))return;
  for(const auto& V:*Rows){const auto O=V->AsObject();if(O.IsValid())Out.Add({O->GetStringField(TEXT("speaker")),O->GetStringField(TEXT("text"))});}
 };
 auto ReadPools=[](const TSharedPtr<FJsonObject>& O,TMap<FString,TArray<FString>>& Out){
  if(!O.IsValid())return;
  for(const auto& Pair:O->Values){
   TArray<FString>& Pool=Out.FindOrAdd(FString(Pair.Key));
   const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
   if(Pair.Value.IsValid()&&Pair.Value->TryGetArray(Rows))for(const auto& L:*Rows)Pool.Add(L->AsString());
  }
 };
 ReadLines(TEXT("intro"),IntroLines);ReadLines(TEXT("noticed"),NoticedLines);ReadLines(TEXT("ending"),EndingLines);
 B->TryGetStringField(TEXT("starterCar"),StarterCar);
 B->TryGetStringArrayField(TEXT("prologue"),Prologue);
 const TSharedPtr<FJsonObject>* Names=nullptr;
 if(B->TryGetObjectField(TEXT("cars"),Names)&&Names)for(const auto& Pair:(*Names)->Values)CarLabels.Add(FString(Pair.Key),Pair.Value->AsString());
 const TSharedPtr<FJsonObject>* RewardsPtr=nullptr;
 if(B->TryGetObjectField(TEXT("rewards"),RewardsPtr)&&RewardsPtr){
  const auto& R=*RewardsPtr;
  const TArray<TSharedPtr<FJsonValue>>* Share=nullptr;if(R->TryGetArrayField(TEXT("purseShare"),Share))for(const auto& V:*Share)PurseShare.Add(V->AsNumber());
  R->TryGetNumberField(TEXT("winReputation"),WinRep);R->TryGetNumberField(TEXT("reputationPerRivalBeaten"),RepPerRival);
  R->TryGetNumberField(TEXT("podiumReputation"),PodiumRep);R->TryGetNumberField(TEXT("duelReputation"),DuelRep);
  double Repeat=RepeatFraction;if(R->TryGetNumberField(TEXT("repeatFraction"),Repeat))RepeatFraction=Repeat;
 }
 if(PurseShare.IsEmpty())PurseShare={1.f,.4f,.2f,0.f};
 const TArray<TSharedPtr<FJsonValue>>* RacerRows=nullptr;
 if(B->TryGetArrayField(TEXT("racers"),RacerRows))for(const auto& V:*RacerRows){
  const auto O=V->AsObject();if(!O.IsValid())continue;
  FRacer R;R.Name=O->GetStringField(TEXT("name"));R.Car=O->GetStringField(TEXT("car"));R.Skill=O->GetNumberField(TEXT("skill"));Racers.Add(R);
 }
 const TSharedPtr<FJsonObject>* RacerLinePtr=nullptr;if(B->TryGetObjectField(TEXT("racerLines"),RacerLinePtr)&&RacerLinePtr)ReadPools(*RacerLinePtr,RacerLines);
 const TArray<TSharedPtr<FJsonValue>>* RivalRows=nullptr;
 if(!B->TryGetArrayField(TEXT("rivals"),RivalRows)||!RivalRows||RivalRows->IsEmpty()){DataError=TEXT("Blacklist vide");return false;}
 for(const auto& V:*RivalRows){
  const auto O=V->AsObject();if(!O.IsValid())continue;
  FRival R;R.Rank=O->GetIntegerField(TEXT("rank"));R.Name=O->GetStringField(TEXT("name"));R.Car=O->GetStringField(TEXT("car"));
  R.Duel=O->GetStringField(TEXT("duel"));R.Bio=O->GetStringField(TEXT("bio"));R.Wins=O->GetIntegerField(TEXT("wins"));
  R.Reputation=O->GetIntegerField(TEXT("reputation"));R.Skill=O->GetNumberField(TEXT("skill"));
  const TSharedPtr<FJsonObject>* L=nullptr;if(O->TryGetObjectField(TEXT("lines"),L)&&L)ReadPools(*L,R.Lines);
  Rivals.Add(MoveTemp(R));
 }
 // Rivals are challenged from the last rank (Rivals[0]) up to #1.
 Rivals.Sort([](const FRival& A,const FRival& C){return A.Rank>C.Rank;});

 const TArray<TSharedPtr<FJsonValue>>* EventRows=nullptr;
 if(!Root->TryGetArrayField(TEXT("events"),EventRows)||!EventRows){DataError=TEXT("Aucune épreuve");return false;}
 for(const auto& V:*EventRows){
  const auto O=V->AsObject();if(!O.IsValid())continue;
  FEvent E;E.Id=O->GetStringField(TEXT("id"));E.Name=O->GetStringField(TEXT("name"));E.City=O->GetStringField(TEXT("city"));
  E.Kind=O->GetStringField(TEXT("kind"));E.Purse=O->GetIntegerField(TEXT("purse"));E.Pace=O->GetNumberField(TEXT("pace"));
  O->TryGetNumberField(TEXT("rival"),E.Rival);
  const TArray<TSharedPtr<FJsonValue>>* Pts=nullptr;if(!O->TryGetArrayField(TEXT("points"),Pts)||!Pts||Pts->Num()<2)continue;
  for(const auto& P:*Pts){
   const TArray<TSharedPtr<FJsonValue>>* C=nullptr;if(!P->TryGetArray(C)||!C||C->Num()<3)continue;
   E.Points.Add(Region->RegionToWorld((*C)[0]->AsNumber(),(*C)[1]->AsNumber(),(*C)[2]->AsNumber()));
  }
  const int32 N=E.Points.Num();if(N<2)continue;
  E.Dist.SetNumZeroed(N);
  for(int32 I=1;I<N;++I)E.Dist[I]=E.Dist[I-1]+FVector::Dist2D(E.Points[I-1],E.Points[I]);
  E.Length=E.Dist.Last();
  // Speed profile: corner speed from the local radius, then braking distance backwards.
  const float Top=FMath::Clamp(E.Pace*1.8f,140.f,250.f)/.036f;
  E.Profile.SetNumZeroed(N);
  for(int32 I=0;I<N;++I){
   const int32 A=FMath::Max(0,I-2),C=FMath::Min(N-1,I+2);
   float Limit=Top;
   if(C-A>=2&&I>A&&C>I){
    const FVector D1=(E.Points[I]-E.Points[A]).GetSafeNormal2D(),D2=(E.Points[C]-E.Points[I]).GetSafeNormal2D();
    const float Angle=FMath::Acos(FMath::Clamp((float)FVector::DotProduct(D1,D2),-1.f,1.f));
    if(Angle>.002f){const float Radius=(E.Dist[C]-E.Dist[A])/Angle;Limit=FMath::Min(Top,FMath::Sqrt(RivalGrip*Gravity*Radius));}
   }
   E.Profile[I]=FMath::Max(Limit,800.f);
  }
  for(int32 I=N-2;I>=0;--I){
   const float Ds=E.Dist[I+1]-E.Dist[I];
   E.Profile[I]=FMath::Min(E.Profile[I],FMath::Sqrt(FMath::Square(E.Profile[I+1])+2*RivalBrake*Ds));
  }
  Events.Add(MoveTemp(E));
 }
 if(Events.IsEmpty()){DataError=TEXT("Aucune épreuve dans la région");return false;}
 return true;
}

void ARuptureCareer::LoadSave(){
 if(UGameplayStatics::DoesSaveGameExist(CareerSlot,0))Save=Cast<URuptureCareerSave>(UGameplayStatics::LoadGameFromSlot(CareerSlot,0));
 if(!Save||Save->Version!=1)Save=Cast<URuptureCareerSave>(UGameplayStatics::CreateSaveGameObject(URuptureCareerSave::StaticClass()));
 if(Save->OwnedCars.IsEmpty())Save->OwnedCars.Add(StarterCar.IsEmpty()?TEXT("bmw-116i-e87"):StarterCar);
 if(Save->Money==0&&Save->WonEvents.IsEmpty())Save->Money=1500;
}
void ARuptureCareer::WriteSave(){if(Save)UGameplayStatics::SaveGameToSlot(Save,CareerSlot,0);}

int32 ARuptureCareer::DistinctWins()const{
 int32 Count=0;
 if(Save)for(const FString& Id:Save->WonEvents)for(const FEvent& E:Events)if(E.Id==Id&&E.Kind!=TEXT("duel")){++Count;break;}
 return Count;
}
int32 ARuptureCareer::NextRivalIndex()const{return Save&&Save->RivalsBeaten<Rivals.Num()?Save->RivalsBeaten:INDEX_NONE;}
bool ARuptureCareer::RivalUnlocked(int32 R)const{
 return Save&&Save->bNoticed&&Rivals.IsValidIndex(R)&&DistinctWins()>=Rivals[R].Wins&&Save->Reputation>=Rivals[R].Reputation;
}
const ARuptureCareer::FRival* ARuptureCareer::RivalByRank(int32 Rank)const{
 for(const FRival& R:Rivals)if(R.Rank==Rank)return &R;
 return nullptr;
}
bool ARuptureCareer::IsEventAvailable(int32 I)const{
 if(!Save||!Events.IsValidIndex(I))return false;
 const FEvent& E=Events[I];
 if(!Save->bNoticed){
  // Prologue: the two street races that get the Blacklist's attention, in order.
  for(const FString& Id:Prologue)if(!Save->WonEvents.Contains(Id))return E.Id==Id;
  return false;
 }
 if(E.Kind==TEXT("duel")){
  const int32 R=NextRivalIndex();
  return R!=INDEX_NONE&&Rivals[R].Rank==E.Rival&&RivalUnlocked(R);
 }
 return true;
}
void ARuptureCareer::RefreshSelectable(){
 Selectable.Reset();
 for(int32 I=0;I<Events.Num();++I)if(IsEventAvailable(I)){
  // A Blacklist duel goes first in the list.
  if(Events[I].Kind==TEXT("duel"))Selectable.Insert(I,0);else Selectable.Add(I);
 }
 Selected=FMath::Clamp(Selected,0,FMath::Max(0,Selectable.Num()-1));
}
ARuptureBeacon* ARuptureCareer::MakeBeacon(const FVector& Where,const FLinearColor& Color,float HeightMetres,float RadiusMetres){
 if(!Pawn)return nullptr;
 FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 ARuptureBeacon* B=GetWorld()->SpawnActor<ARuptureBeacon>(ARuptureBeacon::StaticClass(),Where+FVector(0,0,HeightMetres*50.f-300.f),FRotator::ZeroRotator,P);
 if(B)B->Setup(Pawn->GetBeaconMesh(),Pawn->GetBeaconMaterial(),Color,HeightMetres,RadiusMetres);
 return B;
}
void ARuptureCareer::RefreshStarts(){
 for(ARuptureBeacon* B:Starts)if(B)B->Destroy();
 Starts.Reset();RefreshSelectable();
 for(int32 I:Selectable){
  const FEvent& E=Events[I];
  const FLinearColor Color=E.Kind==TEXT("duel")?FLinearColor(1,.08f,.06f):E.Kind==TEXT("prologue")?FLinearColor(1,.7f,.08f):FLinearColor(.15f,.55f,1);
  if(ARuptureBeacon* B=MakeBeacon(E.Points[0],Color,70,.9f))Starts.Add(B);
 }
}
int32 ARuptureCareer::NearestAvailableStart(float& OutMetres)const{
 OutMetres=TNumericLimits<float>::Max();int32 Best=INDEX_NONE;
 if(!Pawn)return Best;
 for(int32 I:Selectable){
  const float D=FVector::Dist2D(Events[I].Points[0],Pawn->GetActorLocation())/100.f;
  if(D<OutMetres){OutMetres=D;Best=I;}
 }
 return Best;
}
int32 ARuptureCareer::CarIndexByName(const FString& Name)const{
 if(!Traffic)return INDEX_NONE;
 for(int32 I=0;I<Traffic->CarNames.Num();++I)if(Traffic->CarNames[I]==Name)return I;
 return INDEX_NONE;
}
FString ARuptureCareer::CarLabel(const FString& Stem)const{
 if(const FString* L=CarLabels.Find(Stem))return *L;
 return Stem;
}
FString ARuptureCareer::EventLabel(int32 I)const{
 if(!Events.IsValidIndex(I))return FString();
 const FEvent& E=Events[I];
 return FString::Printf(TEXT("%s - %s (%.1f km)"),*E.Name,*E.City,E.Length/100000.f);
}
void ARuptureCareer::ApplyAllowedCars(){
 // Every car can be driven freely; career races need a car you own.
 if(!Pawn||!Save||!Traffic)return;
 const int32 CurrentCar=Pawn->GetCarIndex();
 if(Traffic->CarNames.IsValidIndex(CurrentCar)&&Save->OwnedCars.Contains(Traffic->CarNames[CurrentCar]))return;
 for(int32 I=Save->OwnedCars.Num()-1;I>=0;--I){
  const int32 Index=CarIndexByName(Save->OwnedCars[I]);
  if(Index!=INDEX_NONE){Pawn->SetCarIndex(Index);SetNotice(TEXT("Course en ")+CarLabel(Save->OwnedCars[I])+TEXT(" : seules tes voitures peuvent courir"));return;}
 }
}

// ---------------------------------------------------------------- input
void ARuptureCareer::OnBoardKey(){
 if(Phase!=EPhase::Idle)return;
 bBoardOpen=!bBoardOpen;if(bBoardOpen)RefreshSelectable();
}
void ARuptureCareer::OnSelectKey(){
 if(bBoardOpen&&Selectable.Num()>0)Selected=(Selected+1)%Selectable.Num();
}
void ARuptureCareer::OnEventKey(){
 switch(Phase){
 case EPhase::Idle:{
  if(bBoardOpen){if(Selectable.IsValidIndex(Selected))StartEvent(Selectable[Selected]);return;}
  float Metres=0;const int32 Near=NearestAvailableStart(Metres);
  if(Near!=INDEX_NONE&&Metres<45.f)StartEvent(Near);
  else if(Selectable.Num()>0)SetNotice(TEXT("Tab : ouvrir la Blacklist pour choisir une course"));
  return;}
 case EPhase::Story:LineClock=100.f;return;
 case EPhase::Intro:if(PhaseClock>.6f){StopCamera();Phase=EPhase::Countdown;PhaseClock=0;LastCount=4;}return;
 case EPhase::Finish:if(PhaseClock>1.5f)PhaseClock=100.f;return;
 case EPhase::Reveal:if(ShotClock>.6f)ShotIndex=Shots.Num();return;
 default:return;
 }
}

// ---------------------------------------------------------------- dialogue & camera
void ARuptureCareer::QueueLines(const TArray<FLine>& Lines){Queue.Append(Lines);}
void ARuptureCareer::Say(const FString& Speaker,const TArray<FString>* Pool){
 if(!Pool||Pool->IsEmpty())return;
 if(Queue.Num()>1)return; // never pile up chatter
 Queue.Add({Speaker,(*Pool)[FMath::RandRange(0,Pool->Num()-1)]});
}
void ARuptureCareer::SayRival(const FOpponent& O,const FString& Key){
 if(O.Rank>0){if(const FRival* R=RivalByRank(O.Rank))Say(R->Name,R->Lines.Find(Key));}
 else Say(O.Name,RacerLines.Find(Key));
}
void ARuptureCareer::PlayShots(const TArray<FShot>& NewShots){
 APlayerController* PC=GetWorld()->GetFirstPlayerController();if(!PC||NewShots.IsEmpty())return;
 if(!Cine){
  FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  Cine=GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(),Pawn?Pawn->GetActorLocation():FVector::ZeroVector,FRotator::ZeroRotator,P);
  if(Cine&&Cine->GetCameraComponent())Cine->GetCameraComponent()->bConstrainAspectRatio=false;
 }
 if(!Cine)return;
 const bool bWasActive=ShotIndex>=0;
 Shots=NewShots;ShotIndex=0;ShotClock=0;TickCamera(0);
 if(!bWasActive||PC->GetViewTarget()!=Cine.Get())PC->SetViewTargetWithBlend(Cine.Get(),.6f,VTBlend_Cubic);
}
void ARuptureCareer::TickCamera(float Dt){
 if(!Cine||!Shots.IsValidIndex(FMath::Min(ShotIndex,Shots.Num()-1))||ShotIndex<0)return;
 ShotClock+=Dt;
 if(ShotIndex<Shots.Num()&&ShotClock>=Shots[ShotIndex].Duration){
  if(ShotIndex+1<Shots.Num()){++ShotIndex;ShotClock=0;}else ShotIndex=Shots.Num();
 }
 const int32 I=FMath::Min(ShotIndex,Shots.Num()-1);const FShot& S=Shots[I];
 const float T=ShotIndex>=Shots.Num()?1.f:Smooth(ShotClock/FMath::Max(.01f,S.Duration));
 const FVector Center=S.Follow.IsValid()?S.Follow->GetActorLocation():S.Center;
 const float Yaw=FMath::Lerp(S.Yaw0,S.Yaw1,T);
 const FVector Eye=Center+FRotator(0,Yaw,0).Vector()*S.Radius+FVector(0,0,S.Height);
 const FVector Look=Center+FVector(0,0,70);
 Cine->SetActorLocationAndRotation(Eye,(Look-Eye).Rotation());
 if(UCameraComponent* C=Cine->GetCameraComponent())C->SetFieldOfView(S.Fov);
}
void ARuptureCareer::StopCamera(){
 Shots.Reset();ShotIndex=-1;CardTitle.Empty();CardSubtitle.Empty();
 if(APlayerController* PC=GetWorld()->GetFirstPlayerController())if(Pawn)PC->SetViewTargetWithBlend(Pawn.Get(),.7f,VTBlend_Cubic);
}
void ARuptureCareer::BeginStory(const TArray<FLine>& Lines){
 Phase=EPhase::Story;PhaseClock=0;bBoardOpen=false;Queue.Reset();QueueLines(Lines);LineClock=0;Current={};
 if(Pawn){
  FShot S;S.Follow=Pawn.Get();const float Yaw=Pawn->GetActorRotation().Yaw;
  S.Yaw0=Yaw+25;S.Yaw1=Yaw+25+22.f*FMath::Max(1,Lines.Num());S.Radius=950;S.Height=260;S.Duration=5.5f*FMath::Max(1,Lines.Num());S.Fov=50;
  PlayShots({S});
 }
}
void ARuptureCareer::BeginReveal(const TArray<int32>& RivalIndices){
 Phase=EPhase::Reveal;bBoardOpen=false;RevealRivals=RivalIndices;RevealIndex=0;
 ShowRevealCar(RevealRivals.IsValidIndex(0)?RevealRivals[0]:INDEX_NONE);
}
void ARuptureCareer::ShowRevealCar(int32 RI){
 if(Showcase){Showcase->Destroy();Showcase=nullptr;}
 if(!Pawn||!Rivals.IsValidIndex(RI))return;
 const FRival& R=Rivals[RI];
 const FVector Fwd=Pawn->GetActorForwardVector().GetSafeNormal2D();
 FVector Where=Pawn->GetActorLocation()+Fwd*1500.f;GroundAt(Where,Pawn);
 FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 const float Yaw=Fwd.Rotation().Yaw+180.f;
 Showcase=GetWorld()->SpawnActor<ARuptureRivalCar>(ARuptureRivalCar::StaticClass(),Where+FVector(0,0,60),FRotator(0,Yaw,0),P);
 if(Showcase){
  Showcase->Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  const int32 Index=CarIndexByName(R.Car);
  Showcase->SetModel(Traffic->GetModel(Index!=INDEX_NONE?Index:0),Traffic->ModelYawOffset);
 }
 FShot S;S.Follow=Showcase.Get();S.Yaw0=Yaw-55;S.Yaw1=Yaw+35;S.Radius=720;S.Height=140;S.Duration=4.5f;S.Fov=48;
 PlayShots({S});
 const bool bPinkSlip=PendingPinkSlip==RI;
 CardTitle=FString::Printf(TEXT("#%d  %s"),R.Rank,*R.Name.ToUpper());
 CardSubtitle=bPinkSlip?TEXT("Nouvelle voiture : ")+CarLabel(R.Car):CarLabel(R.Car)+TEXT("  -  ")+R.Bio;
 Queue.Reset();LineClock=0;Current={};
 Say(R.Name,R.Lines.Find(bPinkSlip?TEXT("lose"):TEXT("taunt")));
}

// ---------------------------------------------------------------- race
FVector ARuptureCareer::PathAt(const FEvent& E,float S,FVector* Tangent)const{
 const int32 N=E.Points.Num();
 S=FMath::Clamp(S,0.f,E.Length);
 int32 Lo=0,Hi=N-1;
 while(Hi-Lo>1){const int32 Mid=(Lo+Hi)/2;if(E.Dist[Mid]<=S)Lo=Mid;else Hi=Mid;}
 const float Seg=FMath::Max(1.f,E.Dist[Hi]-E.Dist[Lo]);const float T=FMath::Clamp((S-E.Dist[Lo])/Seg,0.f,1.f);
 if(Tangent)*Tangent=(E.Points[Hi]-E.Points[Lo]).GetSafeNormal2D();
 return FMath::Lerp(E.Points[Lo],E.Points[Hi],T);
}
bool ARuptureCareer::GroundAt(FVector& P,AActor* Ignore)const{return RuptureRoadGround(GetWorld(),P,Ignore);}

void ARuptureCareer::StartEvent(int32 Index){
 if(!Pawn||!Events.IsValidIndex(Index)||!IsEventAvailable(Index))return;
 bBoardOpen=false;ApplyAllowedCars();
 const FEvent& E=Events[Index];FVector T;
 const FVector Start=PathAt(E,1000.f,&T);const FVector Right=FVector::CrossProduct(FVector::UpVector,T).GetSafeNormal();
 if(!Pawn->BeginTransfer(Start-Right*180.f+FVector(0,0,60),T.Rotation().Yaw)){SetNotice(TEXT("Départ indisponible : secteur absent du paquet régional"));return;}
 for(ARuptureBeacon* B:Starts)if(B)B->Destroy();
 Starts.Reset();
 ActiveEvent=Index;Phase=EPhase::Transfer;PhaseClock=0;Queue.Reset();
}

void ARuptureCareer::BeginIntro(){
 const FEvent& E=Events[ActiveEvent];
 const bool bDuel=E.Kind==TEXT("duel");
 FVector T;const FVector Start=PathAt(E,0,&T);const FVector Right=FVector::CrossProduct(FVector::UpVector,T).GetSafeNormal();
 const float FwdYaw=T.Rotation().Yaw;
 // Grid: the player starts at 10 m on the left lane.
 struct FSlot{float S,Lateral;};
 TArray<FSlot> Slots=bDuel?TArray<FSlot>{{1000,180}}:TArray<FSlot>{{1800,180},{1800,-180},{1000,180}};
 Opponents.Reset();
 const int32 Beaten=Save?Save->RivalsBeaten:0;
 for(int32 I=0;I<Slots.Num();++I){
  FOpponent O;O.S=Slots[I].S;O.Lateral=O.TargetLateral=Slots[I].Lateral;
  if(bDuel){
   const FRival* R=RivalByRank(E.Rival);if(!R)continue;
   O.Name=R->Name;O.Car=R->Car;O.Rank=R->Rank;O.Skill=R->Skill;
  }else if(Racers.Num()>0){
   const bool bPrologue=E.Kind==TEXT("prologue");
   const FRacer& R=Racers[bPrologue?I%Racers.Num():(ActiveEvent*7+I*3+Beaten)%Racers.Num()];
   O.Name=R.Name;O.Car=R.Car;O.Skill=FMath::Min(.97f,(bPrologue?R.Skill-.04f:R.Skill)+.015f*Beaten);
  }else{O.Name=TEXT("Pilote");O.Car=TEXT("");O.Skill=.85f;}
  FVector P=PathAt(E,O.S)+Right*O.Lateral;GroundAt(P,Pawn);O.Z=(float)P.Z;
  FActorSpawnParameters SP;SP.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  ARuptureRivalCar* Car=GetWorld()->SpawnActor<ARuptureRivalCar>(ARuptureRivalCar::StaticClass(),P+FVector(0,0,60),FRotator(0,FwdYaw,0),SP);
  if(!Car)continue;
  int32 Model=CarIndexByName(O.Car);if(Model==INDEX_NONE&&Traffic->CarModels.Num()>0)Model=(I+1)%Traffic->CarModels.Num();
  Car->SetModel(Traffic->GetModel(Model),Traffic->ModelYawOffset);
  O.Actor=Car;Spawned.Add(Car);Opponents.Add(O);
 }
 Checkpoints.Reset();
 for(float S=CheckpointSpacing;S<E.Length-5000.f;S+=CheckpointSpacing)Checkpoints.Add(S);
 Checkpoints.Add(E.Length);
 Checkpoint=0;PlayerS=1000;PlayerSegment=0;PlayerFinish=-1;RaceClock=0;OffTrackClock=0;TalkCooldown=4;BumpCooldown=0;
 if(Gate)Gate->Destroy();
 Gate=MakeBeacon(PathAt(E,Checkpoints[0]),FLinearColor(.1f,.9f,1),40,1.2f);

 // Cinematic: wide shot of the grid, the rival up close, then behind the player.
 const FVector Grid=PathAt(E,1400.f);
 TArray<FShot> Seq;
 FShot Wide;Wide.Center=Grid;Wide.Yaw0=FwdYaw-75;Wide.Yaw1=FwdYaw+70;Wide.Radius=2100;Wide.Height=750;Wide.Duration=4.f;Wide.Fov=55;Seq.Add(Wide);
 if(Opponents.Num()>0){
  FShot Close;Close.Follow=Opponents[0].Actor.Get();Close.Yaw0=FwdYaw-30;Close.Yaw1=FwdYaw+25;Close.Radius=640;Close.Height=105;Close.Duration=3.6f;Close.Fov=44;Seq.Add(Close);
 }
 FShot Behind;Behind.Follow=Pawn.Get();Behind.Yaw0=FwdYaw+200;Behind.Yaw1=FwdYaw+180;Behind.Radius=800;Behind.Height=230;Behind.Duration=2.2f;Behind.Fov=60;Seq.Add(Behind);
 PlayShots(Seq);
 if(bDuel){
  const FRival* R=RivalByRank(E.Rival);
  CardTitle=FString::Printf(TEXT("BLACKLIST #%d  -  %s"),E.Rival,R?*R->Name.ToUpper():TEXT(""));
  CardSubtitle=E.Name+TEXT("  -  ")+(R?CarLabel(R->Car):FString());
  if(Opponents.Num()>0)SayRival(Opponents[0],TEXT("intro"));
 }else{
  CardTitle=E.Name.ToUpper();
  CardSubtitle=FString::Printf(TEXT("%s  -  %.1f km  -  %d adversaires  -  %s"),*E.City,E.Length/100000.f,Opponents.Num(),*Money(E.Purse));
  if(Opponents.Num()>0)SayRival(Opponents[FMath::RandRange(0,Opponents.Num()-1)],TEXT("start"));
 }
 Phase=EPhase::Intro;PhaseClock=0;
}

void ARuptureCareer::BeginRace(){Phase=EPhase::Racing;PhaseClock=0;RaceClock=0;}

void ARuptureCareer::UpdatePlayerProgress(const FEvent& E){
 const FVector P=Pawn->GetActorLocation();
 const int32 N=E.Points.Num();
 float BestD=TNumericLimits<float>::Max();int32 BestI=PlayerSegment;float BestT=0;
 for(int32 I=FMath::Max(0,PlayerSegment-4);I<FMath::Min(N-1,PlayerSegment+30);++I){
  const FVector A=E.Points[I],B=E.Points[I+1];const FVector AB=(B-A)*FVector(1,1,0);
  const float L2=FMath::Max(1.f,(float)AB.SizeSquared());
  const float T=FMath::Clamp((float)FVector::DotProduct((P-A)*FVector(1,1,0),AB)/L2,0.f,1.f);
  const float D=FVector::Dist2D(P,A+AB*T);
  if(D<BestD){BestD=D;BestI=I;BestT=T;}
 }
 PlayerSegment=BestI;
 PlayerS=E.Dist[BestI]+(E.Dist[BestI+1]-E.Dist[BestI])*BestT;
 const FVector Tangent=(E.Points[BestI+1]-E.Points[BestI]).GetSafeNormal2D();
 const FVector Right=FVector::CrossProduct(FVector::UpVector,Tangent);
 PlayerLateral=FVector::DotProduct(P-PathAt(E,PlayerS),Right);
}

void ARuptureCareer::TickOpponent(FOpponent& O,const FEvent& E,float Dt){
 ARuptureRivalCar* Car=O.Actor.Get();if(!Car)return;
 const bool bBoss=O.Rank>0;
 if(Phase==EPhase::Racing&&O.FinishTime<0){
  // Target speed: reachable profile ahead, scaled by skill, with mild catch-up (less for Blacklist bosses).
  const int32 N=E.Profile.Num();int32 I=0;
  {int32 Lo=0,Hi=N-1;while(Hi-Lo>1){const int32 Mid=(Lo+Hi)/2;if(E.Dist[Mid]<=O.S)Lo=Mid;else Hi=Mid;}I=Hi;}
  float Target=E.Profile[I]*O.Skill;
  const float Gap=O.S-PlayerS;
  if(Gap>15000.f)Target*=bBoss?.95f:.9f;
  else if(Gap<-12000.f)Target*=1.f+FMath::Min(bBoss?.06f:.12f,(-Gap-12000.f)/100000.f);
  const float Top=FMath::Clamp(E.Pace*1.8f,140.f,250.f)/.036f;
  if(O.Speed<Target)O.Speed=FMath::Min(Target,O.Speed+Dt*720.f*O.Skill*FMath::Clamp(1.f-O.Speed/(Top*1.15f),.15f,1.f));
  else O.Speed=FMath::Max(Target,O.Speed-Dt*RivalBrake*1.1f);
  O.S+=O.Speed*Dt;
  if(O.S>=E.Length){O.S=E.Length;O.FinishTime=RaceClock;}
  // Racing line: drift to the inside of the next corner.
  FVector T0,T1;PathAt(E,O.S,&T0);PathAt(E,O.S+4000.f,&T1);
  const float Turn=FMath::Clamp((float)FVector::CrossProduct(T0,T1).Z*3.f,-1.f,1.f);
  O.TargetLateral=Turn*160.f;
  // Smarter driving: pass the player on the free side; bosses also cover the inside when followed.
  const float Rel=PlayerS-O.S;
  if(Rel>0&&Rel<1400.f&&FMath::Abs(PlayerLateral-O.Lateral)<230.f)O.TargetLateral=PlayerLateral>0?PlayerLateral-320.f:PlayerLateral+320.f;
  else if(bBoss&&Rel<0&&Rel>-2500.f)O.TargetLateral=FMath::Lerp(O.TargetLateral,PlayerLateral,.6f);
  // Keep a car's width from the other opponents.
  for(const FOpponent& Other:Opponents)if(&Other!=&O&&FMath::Abs(Other.S-O.S)<700.f&&FMath::Abs(Other.Lateral-O.Lateral)<210.f)O.TargetLateral+=O.Lateral>=Other.Lateral?200.f:-200.f;
 }else if(O.FinishTime>=0){
  O.Speed=FMath::Max(0.f,O.Speed-Dt*500.f);O.TargetLateral=380.f;O.S=FMath::Min(E.Length,O.S+O.Speed*Dt);
 }
 O.TargetLateral=FMath::Clamp(O.TargetLateral,-280.f,280.f);
 O.Lateral=FMath::FInterpTo(O.Lateral,O.TargetLateral,Dt,1.4f);
 FVector T;FVector P=PathAt(E,O.S,&T);const FVector Right=FVector::CrossProduct(FVector::UpVector,T).GetSafeNormal();
 P+=Right*O.Lateral;
 FVector Normal=FVector::UpVector;
 FHitResult Hit;FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureRivalGround),true,Car);FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_WorldStatic);
 if(GetWorld()->LineTraceSingleByObjectType(Hit,P+FVector(0,0,600),P-FVector(0,0,1500),Objects,Q)&&Hit.ImpactNormal.Z>.55){
  O.Z=FMath::FInterpTo(O.Z,(float)Hit.ImpactPoint.Z,Dt,12.f);Normal=Hit.ImpactNormal;
 }else O.Z=FMath::FInterpTo(O.Z,(float)P.Z,Dt,4.f);
 P.Z=O.Z+60.f;
 const FRotator Rot=FRotationMatrix::MakeFromXZ(FVector::VectorPlaneProject(T,Normal).GetSafeNormal(),Normal).Rotator();
 Car->SetActorLocationAndRotation(P,Rot,false,nullptr,ETeleportType::None);
}

void ARuptureCareer::TickRace(float Dt){
 const FEvent& E=Events[ActiveEvent];
 if(Phase==EPhase::Racing){
  RaceClock+=Dt;TalkCooldown-=Dt;BumpCooldown-=Dt;
  if(!Pawn->IsLoading())UpdatePlayerProgress(E);
  // Checkpoints
  if(Checkpoints.IsValidIndex(Checkpoint)&&PlayerS>=Checkpoints[Checkpoint]-600.f&&FMath::Abs(PlayerLateral)<4000.f){
   ++Checkpoint;
   if(Checkpoints.IsValidIndex(Checkpoint)){if(Gate)Gate->SetActorLocation(PathAt(E,Checkpoints[Checkpoint])+FVector(0,0,40*50.f-300.f));}
   else{PlayerFinish=RaceClock;FinishRace();return;}
  }
  // Off course: back to the last checkpoint after a few seconds.
  if(!Pawn->IsLoading()&&FMath::Abs(PlayerLateral)>6000.f){
   OffTrackClock+=Dt;
   if(OffTrackClock>6.f){
    OffTrackClock=0;const float S=Checkpoint>0?Checkpoints[Checkpoint-1]:1000.f;FVector T;const FVector P=PathAt(E,S,&T);
    if(Pawn->BeginTransfer(P+FVector(0,0,60),T.Rotation().Yaw)){
     PlayerSegment=0;while(PlayerSegment<E.Dist.Num()-2&&E.Dist[PlayerSegment+1]<S)++PlayerSegment;
     SetNotice(TEXT("Hors parcours : retour au dernier point de passage"));
    }
   }
  }else OffTrackClock=0;
  // Chatter: overtakes and contacts.
  const FVector PP=Pawn->GetActorLocation();
  for(FOpponent& O:Opponents){
   if(O.FinishTime>=0)continue;
   const bool bAhead=O.S>PlayerS;
   if(bAhead!=O.bAheadOfPlayer&&TalkCooldown<=0&&FMath::Abs(O.S-PlayerS)<2000.f){SayRival(O,bAhead?TEXT("ahead"):TEXT("passed"));TalkCooldown=9.f;}
   O.bAheadOfPlayer=bAhead;
   if(BumpCooldown<=0&&O.Actor.IsValid()&&FVector::Dist(O.Actor->GetActorLocation(),PP)<380.f){SayRival(O,TEXT("bump"));BumpCooldown=12.f;TalkCooldown=FMath::Max(TalkCooldown,4.f);}
  }
 }
 for(FOpponent& O:Opponents)TickOpponent(O,E,Dt);
}

void ARuptureCareer::FinishRace(){
 const FEvent& E=Events[ActiveEvent];
 for(FOpponent& O:Opponents)if(O.FinishTime<0)O.FinishTime=RaceClock+(E.Length-O.S)/FMath::Max(O.Speed,1500.f);
 FinalPosition=1;for(const FOpponent& O:Opponents)if(O.FinishTime<PlayerFinish)++FinalPosition;
 // Result rows sorted by time.
 struct FRow{FString Name;float Time;bool bPlayer;};TArray<FRow> Rows;
 Rows.Add({TEXT("Toi"),PlayerFinish,true});
 for(const FOpponent& O:Opponents)Rows.Add({O.Rank>0?FString::Printf(TEXT("#%d %s"),O.Rank,*O.Name):O.Name,O.FinishTime,false});
 Rows.Sort([](const FRow& A,const FRow& B){return A.Time<B.Time;});
 ResultRows.Reset();
 for(int32 I=0;I<Rows.Num();++I)ResultRows.Add(FString::Printf(TEXT("%d.  %-18s %s%s"),I+1,*Rows[I].Name,*Clock(Rows[I].Time),Rows[I].bPlayer?TEXT("   <"):TEXT("")));
 ApplyRewards();
 if(Gate){Gate->Destroy();Gate=nullptr;}
 FShot S;S.Follow=Pawn.Get();const float Yaw=Pawn->GetActorRotation().Yaw;S.Yaw0=Yaw+20;S.Yaw1=Yaw+140;S.Radius=900;S.Height=240;S.Duration=7.f;S.Fov=50;
 PlayShots({S});
 Phase=EPhase::Finish;PhaseClock=0;
}

void ARuptureCareer::ApplyRewards(){
 if(!Save)return;
 const FEvent& E=Events[ActiveEvent];
 const bool bWin=FinalPosition==1;
 FString Rewards;
 if(E.Kind==TEXT("duel")){
  const int32 RI=NextRivalIndex();
  const FOpponent* Boss=Opponents.Num()>0?&Opponents[0]:nullptr;
  if(bWin&&RI!=INDEX_NONE){
   const FRival& R=Rivals[RI];
   Save->RivalsBeaten=RI+1;Save->Money+=E.Purse;Save->Reputation+=DuelRep;Save->WonEvents.AddUnique(E.Id);
   Save->OwnedCars.AddUnique(R.Car);PendingPinkSlip=RI;
   if(R.Rank==1){Save->bFinished=true;bPendingEnding=true;}
   ResultTitle=FString::Printf(TEXT("%s BATTU"),*R.Name.ToUpper());
   Rewards=FString::Printf(TEXT("+%s   +%d réputation   +%s"),*Money(E.Purse),DuelRep,*CarLabel(R.Car));
  }else{
   ResultTitle=TEXT("DÉFAITE");Rewards=TEXT("Le défi reste ouvert. Retente quand tu veux.");
   if(Boss)SayRival(*Boss,TEXT("win"));
  }
  if(bWin&&Boss)SayRival(*Boss,TEXT("lose"));
 }else{
  const bool bRepeat=Save->WonEvents.Contains(E.Id);
  const float Scale=bRepeat?RepeatFraction:1.f;
  const int32 Cash=FMath::RoundToInt(E.Purse*(PurseShare.IsValidIndex(FinalPosition-1)?PurseShare[FinalPosition-1]:0.f)*Scale);
  const int32 Rep=FMath::RoundToInt((bWin?WinRep+RepPerRival*Save->RivalsBeaten:FinalPosition<=3?PodiumRep:0)*Scale);
  Save->Money+=Cash;Save->Reputation+=Rep;
  if(bWin)Save->WonEvents.AddUnique(E.Id);
  ResultTitle=bWin?TEXT("VICTOIRE"):FString::Printf(TEXT("%de PLACE"),FinalPosition);
  Rewards=FString::Printf(TEXT("+%s   +%d réputation%s"),*Money(Cash),Rep,bRepeat?TEXT("   (course déjà gagnée)"):TEXT(""));
  if(Opponents.Num()>0)SayRival(Opponents[0],bWin?TEXT("lose"):TEXT("win"));
  if(!Save->bNoticed){
   bool bAll=Prologue.Num()>0;for(const FString& Id:Prologue)bAll&=Save->WonEvents.Contains(Id);
   if(bAll){Save->bNoticed=true;bPendingNoticed=true;}
  }
 }
 ResultRows.Add(FString());ResultRows.Add(Rewards);
 WriteSave();
}

void ARuptureCareer::EndRaceCleanup(){
 for(AActor* A:Spawned)if(A)A->Destroy();
 Spawned.Reset();Opponents.Reset();
 if(Gate){Gate->Destroy();Gate=nullptr;}
 ActiveEvent=-1;
}

// ---------------------------------------------------------------- tick
void ARuptureCareer::Tick(float Dt){
 Super::Tick(Dt);
 if(Dt<=0)return;
 if(!Pawn)if(APlayerController* PC=GetWorld()->GetFirstPlayerController())Pawn=Cast<ARuptureDrivePawn>(PC->GetPawn());
 if(!Pawn)return;
 if(NoticeClock>0)NoticeClock-=Dt;
 PhaseClock+=Dt;
 TickCamera(Dt);
 // Subtitles
 if(!Current.Text.IsEmpty()){LineClock+=Dt;if(LineClock>FMath::Clamp(Current.Text.Len()*.07f,3.f,6.f)){Current={};LineClock=0;}}
 if(Current.Text.IsEmpty()&&Queue.Num()>0){Current=Queue[0];Queue.RemoveAt(0);LineClock=0;}

 switch(Phase){
 case EPhase::Loading:
  Region=Pawn->GetRegion();Traffic=Pawn->GetTraffic();
  if(!Region||!Traffic||!Region->IsIndexReady()||Pawn->IsLoading())return;
  LoadData();if(!bDataReady){Phase=EPhase::Idle;return;}
  LoadSave();RefreshStarts();Phase=EPhase::Idle;
  if(!Save->bIntroSeen){Save->bIntroSeen=true;WriteSave();BeginStory(IntroLines);}
  return;
 case EPhase::Idle:return;
 case EPhase::Story:
  if(Current.Text.IsEmpty()&&Queue.IsEmpty()&&PhaseClock>1.f){
   StopCamera();Phase=EPhase::Idle;RefreshStarts();
   if(bPendingEnding&&Save&&Save->bFinished&&EndingLines.Num()>0){bPendingEnding=false;BeginStory(EndingLines);}
  }
  return;
 case EPhase::Transfer:
  if(PhaseClock>.3f&&!Pawn->IsLoading())BeginIntro();
  return;
 case EPhase::Intro:
  TickRace(Dt);
  if(ShotIndex>=Shots.Num()){StopCamera();Phase=EPhase::Countdown;PhaseClock=0;LastCount=4;}
  return;
 case EPhase::Countdown:
  TickRace(Dt);
  if(PhaseClock>=3.f)BeginRace();
  return;
 case EPhase::Racing:TickRace(Dt);return;
 case EPhase::Finish:
  TickRace(Dt);
  if(PhaseClock>7.f){
   StopCamera();EndRaceCleanup();
   TArray<int32> Reveal;TArray<FLine> After;
   if(PendingPinkSlip!=INDEX_NONE)Reveal.Add(PendingPinkSlip);
   if(bPendingNoticed){bPendingNoticed=false;for(int32 I=0;I<Rivals.Num();++I)Reveal.Add(I);After=NoticedLines;}
   AfterReveal=After;
   if(Reveal.Num()>0)BeginReveal(Reveal);
   else{Phase=EPhase::Idle;RefreshStarts();if(bPendingEnding){bPendingEnding=false;BeginStory(EndingLines);}}
  }
  return;
 case EPhase::Reveal:
  if(ShotIndex>=Shots.Num()&&ShotClock>.2f){
   if(RevealRivals.IsValidIndex(RevealIndex)&&RevealRivals[RevealIndex]==PendingPinkSlip)PendingPinkSlip=INDEX_NONE;
   ++RevealIndex;
   if(RevealRivals.IsValidIndex(RevealIndex))ShowRevealCar(RevealRivals[RevealIndex]);
   else{
    if(Showcase){Showcase->Destroy();Showcase=nullptr;}
    StopCamera();Phase=EPhase::Idle;RefreshStarts();
    if(AfterReveal.Num()>0){const TArray<FLine> Lines=AfterReveal;AfterReveal.Reset();BeginStory(Lines);}
    else if(bPendingEnding){bPendingEnding=false;BeginStory(EndingLines);}
   }
  }
  return;
 }
}

// ---------------------------------------------------------------- HUD
void ARuptureCareer::DrawCareerHUD(AHUD* HUD,UCanvas* Canvas){
 if(!HUD||!Canvas||!GEngine)return;
 UFont* Big=GEngine->GetLargeFont();UFont* Small=GEngine->GetSmallFont();
 const float W=Canvas->ClipX,H=Canvas->ClipY;
 const FLinearColor White=FLinearColor::White,Dim(.72f,.78f,.86f,1),Accent(1,.72f,.15f,1),Red(1,.25f,.2f,1),Panel(.012f,.02f,.032f,.84f);
 auto Centered=[&](const FString& Text,float Y,UFont* Font,float Scale,const FLinearColor& Color){
  float TW=0,TH=0;HUD->GetTextSize(Text,TW,TH,Font,Scale);HUD->DrawText(Text,Color,(W-TW)*.5f,Y,Font,Scale);
 };
 if(IsCinematic()){
  const float Bar=H*.11f;HUD->DrawRect(FLinearColor::Black,0,0,W,Bar);HUD->DrawRect(FLinearColor::Black,0,H-Bar,W,Bar);
  if(!CardTitle.IsEmpty()&&Phase!=EPhase::Finish){
   HUD->DrawText(CardTitle,Accent,W*.07f,H*.16f,Big,1.9f);
   HUD->DrawText(CardSubtitle,White,W*.07f,H*.16f+56,Small,1.25f);
  }
  if(Phase!=EPhase::Finish)HUD->DrawText(TEXT("E : passer"),Dim,W-170,H-Bar*.62f,Small,1.1f);
 }
 if(!Current.Text.IsEmpty()){
  const float BoxW=FMath::Min(900.f,W*.8f),X=(W-BoxW)*.5f,Y=H*(IsCinematic()?.74f:.70f);
  HUD->DrawRect(FLinearColor(0,0,0,.66f),X,Y,BoxW,76);
  HUD->DrawText(Current.Speaker.ToUpper(),Accent,X+18,Y+10,Small,1.15f);
  HUD->DrawText(Current.Text,White,X+18,Y+36,Small,1.3f);
 }
 if(NoticeClock>0&&!Notice.IsEmpty())Centered(Notice,H*.2f,Small,1.3f,Accent);
 if(bDataFailed){HUD->DrawText(DataError,Red,30,70,Small,1);return;}
 if(!bDataReady||!Save)return;

 if(Phase==EPhase::Finish){
  const float PW=FMath::Min(620.f,W*.6f),X=(W-PW)*.5f,Y=H*.2f;
  HUD->DrawRect(Panel,X,Y,PW,90+ResultRows.Num()*30.f);
  Centered(ResultTitle,Y+16,Big,1.7f,FinalPosition==1?Accent:Red);
  for(int32 I=0;I<ResultRows.Num();++I)HUD->DrawText(ResultRows[I],White,X+30,Y+80+I*30.f,Small,1.25f);
  if(PhaseClock>1.5f)Centered(TEXT("E : continuer"),Y+100+ResultRows.Num()*30.f,Small,1.1f,Dim);
  return;
 }
 if(Phase==EPhase::Countdown||Phase==EPhase::Racing){
  const FEvent& E=Events[ActiveEvent];
  if(Phase==EPhase::Countdown){
   const int32 N=3-FMath::FloorToInt(PhaseClock);
   Centered(FString::FromInt(FMath::Max(1,N)),H*.32f,Big,5.f,Accent);
  }else if(PhaseClock<1.2f)Centered(TEXT("GO !"),H*.32f,Big,5.f,FLinearColor(.3f,1,.45f,1));
  int32 Position=1;for(const FOpponent& O:Opponents)if(O.S>PlayerS)++Position;
  const float X=W-330,Y=28;
  HUD->DrawRect(Panel,X,Y,300,148);
  HUD->DrawText(FString::Printf(TEXT("%d / %d"),Position,Opponents.Num()+1),White,X+16,Y+8,Big,2.f);
  HUD->DrawText(TEXT("POSITION"),Dim,X+170,Y+22,Small,1.f);
  HUD->DrawText(Clock(RaceClock),White,X+16,Y+70,Big,1.f);
  HUD->DrawText(FString::Printf(TEXT("Passage %d / %d   -   %.2f km"),FMath::Min(Checkpoint+1,Checkpoints.Num()),Checkpoints.Num(),FMath::Max(0.f,E.Length-PlayerS)/100000.f),Dim,X+16,Y+104,Small,1.05f);
  if(E.Kind==TEXT("duel")&&Opponents.Num()>0){
   const float Gap=(Opponents[0].S-PlayerS)/100.f;
   HUD->DrawText(FString::Printf(TEXT("%s %s%.0f m"),*Opponents[0].Name,Gap>0?TEXT("+"):TEXT(""),Gap),Gap>0?Red:FLinearColor(.4f,1,.5f,1),X+16,Y+124,Small,1.05f);
  }
  if(OffTrackClock>0)Centered(FString::Printf(TEXT("HORS PARCOURS - retour dans %.0f s"),FMath::Max(0.f,6.f-OffTrackClock)),H*.26f,Big,1.2f,Red);
  return;
 }
 if(Phase!=EPhase::Idle)return;

 // Free roam: progress line and nearest event.
 HUD->DrawText(FString::Printf(TEXT("Réputation %d   -   %s"),Save->Reputation,*Money(Save->Money)),Dim,30,66,Small,1.15f);
 FString Objective;
 if(Save->bFinished)Objective=TEXT("Numéro 1 de la Blacklist. Les courses restent ouvertes.");
 else if(!Save->bNoticed)Objective=FString::Printf(TEXT("Fais-toi remarquer : gagne les courses de rue (%d / %d)"),DistinctWins(),Prologue.Num());
 else if(const int32 R=NextRivalIndex();R!=INDEX_NONE){
  const FRival& Rv=Rivals[R];
  Objective=RivalUnlocked(R)?FString::Printf(TEXT("Défi disponible : #%d %s"),Rv.Rank,*Rv.Name)
   :FString::Printf(TEXT("Prochain : #%d %s  -  victoires %d/%d  -  réputation %d/%d"),Rv.Rank,*Rv.Name,DistinctWins(),Rv.Wins,Save->Reputation,Rv.Reputation);
 }
 HUD->DrawText(Objective,Accent,30,90,Small,1.15f);
 HUD->DrawText(TEXT("Tab : Blacklist"),Dim,30,114,Small,1.f);
 float Metres=0;const int32 Near=NearestAvailableStart(Metres);
 if(Near!=INDEX_NONE&&!bBoardOpen){
  if(Metres<45.f)Centered(TEXT("E : lancer ")+Events[Near].Name,H*.62f,Big,1.3f,Accent);
  else if(Metres<3000.f)HUD->DrawText(FString::Printf(TEXT("%s à %.0f m"),*Events[Near].Name,Metres),White,30,138,Small,1.1f);
 }
 if(!bBoardOpen)return;

 // Blacklist board
 HUD->DrawRect(FLinearColor(.01f,.015f,.025f,.93f),0,0,W,H);
 const float L=W*.06f,Top=H*.08f;
 HUD->DrawText(TEXT("BLACKLIST"),Red,L,Top,Big,2.2f);
 HUD->DrawText(FString::Printf(TEXT("Réputation %d   -   %s   -   %d course(s) gagnée(s)"),Save->Reputation,*Money(Save->Money),DistinctWins()),Dim,L,Top+66,Small,1.2f);
 for(int32 I=Rivals.Num()-1,Row=0;I>=0;--I,++Row){
  const FRival& R=Rivals[I];const float Y=Top+120+Row*58.f;
  FString State;FLinearColor C=Dim;
  if(I<Save->RivalsBeaten){State=TEXT("BATTU - sa voiture est à toi");C=FLinearColor(.4f,1,.5f,1);}
  else if(I==Save->RivalsBeaten&&RivalUnlocked(I)){State=TEXT("DÉFI DISPONIBLE");C=Accent;}
  else if(I==Save->RivalsBeaten&&Save->bNoticed){State=FString::Printf(TEXT("victoires %d/%d  -  réputation %d/%d"),DistinctWins(),R.Wins,Save->Reputation,R.Reputation);C=White;}
  else State=TEXT("verrouillé");
  HUD->DrawText(FString::Printf(TEXT("#%d  %s"),R.Rank,*R.Name),I==Save->RivalsBeaten?White:Dim,L,Y,Big,1.15f);
  HUD->DrawText(CarLabel(R.Car)+TEXT("   -   ")+State,C,L+240,Y+8,Small,1.1f);
 }
 const float RX=W*.56f;
 HUD->DrawText(TEXT("COURSES DISPONIBLES"),White,RX,Top+120,Small,1.3f);
 for(int32 I=0;I<Selectable.Num()&&I<14;++I){
  const int32 Ev=Selectable[I];const bool bSel=I==Selected;const bool bWon=Save->WonEvents.Contains(Events[Ev].Id);
  const FLinearColor C=Events[Ev].Kind==TEXT("duel")?Red:bSel?Accent:White;
  if(bSel)HUD->DrawRect(FLinearColor(1,1,1,.08f),RX-10,Top+152+I*34.f,W*.4f,30);
  HUD->DrawText((bSel?TEXT("> "):TEXT("  "))+EventLabel(Ev)+(bWon?TEXT("  [gagnée]"):TEXT("")),C,RX,Top+156+I*34.f,Small,1.15f);
 }
 if(Selectable.IsEmpty())HUD->DrawText(TEXT("Aucune course disponible"),Dim,RX,Top+156,Small,1.15f);
 HUD->DrawText(TEXT("G : choisir     E : y aller     Tab : fermer"),Dim,L,H-70,Small,1.2f);
}
