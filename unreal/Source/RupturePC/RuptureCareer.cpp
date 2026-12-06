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
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "Engine/PointLight.h"
#include "RuptureAudio.h"
#include "Kismet/GameplayStatics.h"
#include "Components/PointLightComponent.h"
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

void ARuptureBeacon::SetupBox(UStaticMesh* Mesh,UMaterialInterface* Base,const FLinearColor& Color,const FVector& SizeMetres){
 if(!Mesh)return;
 Pillar->SetStaticMesh(Mesh);Pillar->SetWorldScale3D(SizeMetres);Pillar->SetCastShadow(true);
 if(Base){Material=UMaterialInstanceDynamic::Create(Base,this);Material->SetVectorParameterValue(TEXT("Color"),Color);Pillar->SetMaterial(0,Material);}
}

// ---------------------------------------------------------------- career
ARuptureCareer::ARuptureCareer(){PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickGroup=TG_PostPhysics;}

void ARuptureCareer::BeginPlay(){
 Super::BeginPlay();
 if(APlayerController* PC=GetWorld()->GetFirstPlayerController())Pawn=Cast<ARuptureDrivePawn>(PC->GetPawn());
}
void ARuptureCareer::EndPlay(const EEndPlayReason::Type Reason){
 if(bSlowMo)UGameplayStatics::SetGlobalTimeDilation(GetWorld(),1.f);
 if(Phase==EPhase::Racing||Phase==EPhase::Finish)WriteSave();
 Super::EndPlay(Reason);
}

bool ARuptureCareer::LocksPlayer()const{
 return Phase==EPhase::Story||Phase==EPhase::Transfer||Phase==EPhase::Intro||Phase==EPhase::Countdown||(Phase==EPhase::Finish&&!bSlowMo)||Phase==EPhase::Reveal||Phase==EPhase::Garage;
}
bool ARuptureCareer::IsCinematic()const{
 return Phase==EPhase::Story||Phase==EPhase::Intro||Phase==EPhase::Countdown||Phase==EPhase::Finish||Phase==EPhase::Reveal;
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
 B->TryGetStringArrayField(TEXT("policeLines"),PoliceLines);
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
  O->TryGetStringField(TEXT("mode"),E.Mode);O->TryGetNumberField(TEXT("tier"),E.Tier);
  const TArray<TSharedPtr<FJsonValue>>* RadarRows=nullptr;
  if(O->TryGetArrayField(TEXT("radars"),RadarRows)&&RadarRows)for(const auto& R:*RadarRows)E.Radars.Add(float(R->AsNumber()*100.));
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
  // Time along the profile at skill 1 (chrono targets).
  for(int32 I=0;I+1<N;++I)E.BaseTime+=(E.Dist[I+1]-E.Dist[I])/FMath::Max(300.f,.5f*(E.Profile[I]+E.Profile[I+1]));
  Events.Add(MoveTemp(E));
 }
 if(Events.IsEmpty()){DataError=TEXT("Aucune épreuve dans la région");return false;}
 LoadGarageData(Root);
 return true;
}

void ARuptureCareer::LoadSave(){
 if(UGameplayStatics::DoesSaveGameExist(CareerSlot,0))Save=Cast<URuptureCareerSave>(UGameplayStatics::LoadGameFromSlot(CareerSlot,0));
 if(!Save||Save->Version!=1)Save=Cast<URuptureCareerSave>(UGameplayStatics::CreateSaveGameObject(URuptureCareerSave::StaticClass()));
 if(Save->OwnedCars.IsEmpty())Save->OwnedCars.Add(StarterCar.IsEmpty()?TEXT("bmw-116i-e87"):StarterCar);
 if(Save->Money==0&&Save->WonEvents.IsEmpty())Save->Money=1500;
 // Test credit: Saved/Rupture-Credit.txt holding an amount is added once to the account, then removed.
 const FString CreditFile=FPaths::ProjectSavedDir()/TEXT("Rupture-Credit.txt");FString Credit;
 if(FFileHelper::LoadFileToString(Credit,*CreditFile)){
  const int64 Add=FCString::Atoi64(*Credit.TrimStartAndEnd());
  if(Add>0){Save->Money=int32(FMath::Min<int64>(int64(Save->Money)+Add,MAX_int32));UE_LOG(LogTemp,Display,TEXT("Rupture: %lld credited, account %d"),Add,Save->Money);}
  IFileManager::Get().Delete(*CreditFile);WriteSave();
 }
}
void ARuptureCareer::WriteSave(){if(Save)UGameplayStatics::SaveGameToSlot(Save,CareerSlot,0);}

float ARuptureCareer::EaseFor(const FString& EventId)const{
 // First races: opponents at 85 % rising to 100 % over the first 6 wins; then -3 % per defeat in a row (max -12 %).
 float Ease=FMath::Lerp(.85f,1.f,FMath::Clamp(DistinctWins()/6.f,0.f,1.f));
 if(const int32* L=Save?Save->Losses.Find(EventId):nullptr)Ease-=FMath::Min(4,*L)*.03f;
 return FMath::Clamp(Ease,.7f,1.f);
}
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
 // Street races open tier by tier: each Blacklist rival beaten unlocks four new races.
 return E.Tier<=Save->RivalsBeaten;
}
void ARuptureCareer::RefreshSelectable(){
 Selectable.Reset();
 for(int32 I=0;I<Events.Num();++I)if(IsEventAvailable(I)){
  // A Blacklist duel goes first in the list.
  if(Events[I].Kind==TEXT("duel"))Selectable.Insert(I,0);else Selectable.Add(I);
 }
 // Garages after the races (index 1000+).
 for(int32 I=0;I<Garages.Num();++I)Selectable.Add(1000+I);
 // Move the hideout here (when parked).
 if(Pawn&&Pawn->SpeedKmh()<5.f&&Garages.Num()>0)Selectable.Add(2000);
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
  if(!Events.IsValidIndex(I))continue;
  const FEvent& E=Events[I];
  const FLinearColor Color=E.Kind==TEXT("duel")?FLinearColor(1,.08f,.06f):E.Kind==TEXT("prologue")?FLinearColor(1,.7f,.08f):FLinearColor(.15f,.55f,1);
  if(ARuptureBeacon* B=MakeBeacon(E.Points[0],Color,70,.9f))Starts.Add(B);
 }
}
int32 ARuptureCareer::NearestAvailableStart(float& OutMetres)const{
 OutMetres=TNumericLimits<float>::Max();int32 Best=INDEX_NONE;
 if(!Pawn)return Best;
 for(int32 I:Selectable){
  if(!Events.IsValidIndex(I))continue;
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
 if(I==2000)return TEXT("Installer ma planque ici");
 if(I==1000)return TEXT("Ma planque - am\u00e9liorations, d\u00e9cor");
 if(I>=1000&&Garages.IsValidIndex(I-1000))return Garages[I-1000].Name+TEXT(" - am\u00e9liorations, concession");
 if(!Events.IsValidIndex(I))return FString();
 const FEvent& E=Events[I];
 const TCHAR* Mode=E.Kind==TEXT("duel")?TEXT("DUEL"):E.Mode==TEXT("chrono")?TEXT("CHRONO"):E.Mode==TEXT("radar")?TEXT("RADARS"):TEXT("SPRINT");
 return FString::Printf(TEXT("[%s] %s - %s (%.1f km)"),Mode,*E.Name,*E.City,E.Length/100000.f);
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
  if(bBoardOpen){
   if(Heat>0){SetNotice(TEXT("Sème d'abord la police !"));return;}
   if(Selectable.IsValidIndex(Selected)){const int32 V=Selectable[Selected];if(V==2000)PlaceHome();else if(V>=1000)EnterGarage(V-1000);else StartEvent(V);}
   return;
  }
  if(Heat>0){SetNotice(TEXT("Sème d'abord la police !"));return;}
  float GarageMetres=0;const int32 Garage=NearestGarage(GarageMetres);
  if(Garage!=INDEX_NONE&&GarageMetres<35.f&&Pawn->SpeedKmh()<30.f){EnterGarage(Garage);return;}
  float Metres=0;const int32 Near=NearestAvailableStart(Metres);
  if(Near!=INDEX_NONE&&Metres<45.f)StartEvent(Near);
  else if(Selectable.Num()>0)SetNotice(TEXT("Tab : ouvrir la Blacklist pour choisir une course"));
  return;}
 case EPhase::Story:LineClock=100.f;return;
 case EPhase::Intro:if(PhaseClock>.6f)BeginCountdown();return;
 case EPhase::Finish:if(!bSlowMo&&PhaseClock>1.5f)PhaseClock=100.f;return;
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
 if(!Shots[0].Title.IsEmpty()){CardTitle=Shots[0].Title;CardSubtitle=Shots[0].Subtitle;}
 if(!bWasActive||PC->GetViewTarget()!=Cine.Get())PC->SetViewTargetWithBlend(Cine.Get(),.6f,VTBlend_Cubic);
}
void ARuptureCareer::TickCamera(float Dt){
 if(!Cine||!Shots.IsValidIndex(FMath::Min(ShotIndex,Shots.Num()-1))||ShotIndex<0)return;
 ShotClock+=Dt;
 if(ShotIndex<Shots.Num()&&ShotClock>=Shots[ShotIndex].Duration){
  if(ShotIndex+1<Shots.Num()){++ShotIndex;ShotClock=0;if(!Shots[ShotIndex].Title.IsEmpty()){CardTitle=Shots[ShotIndex].Title;CardSubtitle=Shots[ShotIndex].Subtitle;}}else ShotIndex=Shots.Num();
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
 const bool bPinkSlip=PendingPinkSlip==RI,bChallenge=PendingChallenge==RI;
 CardTitle=bChallenge?FString::Printf(TEXT("DÉFI DISPONIBLE  -  #%d %s"),R.Rank,*R.Name.ToUpper()):FString::Printf(TEXT("#%d  %s"),R.Rank,*R.Name.ToUpper());
 CardSubtitle=bPinkSlip?TEXT("Nouvelle voiture : ")+CarLabel(R.Car):bChallenge?CarLabel(R.Car)+TEXT("  -  Le duel t'attend dans la Blacklist (Tab)"):CarLabel(R.Car)+TEXT("  -  ")+R.Bio;
 Queue.Reset();LineClock=0;Current={};
 Say(R.Name,R.Lines.Find(bPinkSlip?TEXT("lose"):bChallenge?TEXT("intro"):TEXT("taunt")));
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
 if(Heat>0)return;
 bBoardOpen=false;ApplyAllowedCars();ClearPolice();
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
 const bool bChrono=E.Mode==TEXT("chrono");
 TArray<FSlot> Slots=bDuel?TArray<FSlot>{{1000,180}}:bChrono?TArray<FSlot>():TArray<FSlot>{{1800,180},{1800,-180},{1000,180}};
 Opponents.Reset();
 const int32 Beaten=Save?Save->RivalsBeaten:0;
 CurrentEase=EaseFor(E.Id);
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
  O.Skill*=CurrentEase;
  O.Actor=Car;Spawned.Add(Car);Opponents.Add(O);
 }
 Checkpoints.Reset();PlayerRadarKmh.Reset();
 TargetTime=bChrono?E.BaseTime/(.86f+.022f*E.Tier)/CurrentEase:0.f;
 for(float R:E.Radars)if(ARuptureBeacon* B=MakeBeacon(PathAt(E,R),FLinearColor(1,.85f,.05f),30,.7f))Spawned.Add(B);
 for(float S=CheckpointSpacing;S<E.Length-5000.f;S+=CheckpointSpacing)Checkpoints.Add(S);
 Checkpoints.Add(E.Length);
 Checkpoint=0;PlayerS=1000;PlayerSegment=0;PlayerFinish=-1;RaceClock=0;OffTrackClock=0;TalkCooldown=4;BumpCooldown=0;
 if(Gate)Gate->Destroy();
 Gate=MakeBeacon(PathAt(E,Checkpoints[0]),FLinearColor(.1f,.9f,1),40,1.2f);

 SpawnCivilians();
 // Cinematic. Street race: wide shot of the grid, an opponent up close, then the player.
 // Blacklist duel: face-off of both cars, the rival, then the player's car with its class.
 const FVector Grid=PathAt(E,1400.f);
 TArray<FShot> Seq;
 FString PlayerCard;
 {const FCarStats St=Stats(Pawn->GetSpec());PlayerCard=FString::Printf(TEXT("%s  -  %s %d"),*CarLabel(CurrentCarName()),*St.Class,St.Index);}
 if(bDuel){
  const FRival* R=RivalByRank(E.Rival);
  FShot Face;Face.Center=PathAt(E,1000.f);Face.Yaw0=FwdYaw-14;Face.Yaw1=FwdYaw+14;Face.Radius=1150;Face.Height=55;Face.Duration=3.8f;Face.Fov=38;
  Face.Title=FString::Printf(TEXT("BLACKLIST #%d"),E.Rival);Face.Subtitle=FString::Printf(TEXT("%s  contre  toi  -  %s"),R?*R->Name:TEXT(""),*E.Name);Seq.Add(Face);
  if(Opponents.Num()>0){
   FShot Close;Close.Follow=Opponents[0].Actor.Get();Close.Yaw0=FwdYaw-35;Close.Yaw1=FwdYaw+20;Close.Radius=600;Close.Height=95;Close.Duration=3.8f;Close.Fov=42;
   Close.Title=FString::Printf(TEXT("#%d  %s"),E.Rival,R?*R->Name.ToUpper():TEXT(""));
   if(R){FRuptureCarSpec S;Pawn->GetBaseSpec(R->Car,S);const FCarStats St=Stats(S);Close.Subtitle=FString::Printf(TEXT("%s  -  %s %d  -  %s"),*CarLabel(R->Car),*St.Class,St.Index,*R->Bio);}
   Seq.Add(Close);
  }
  FShot Me;Me.Follow=Pawn.Get();Me.Yaw0=FwdYaw+25;Me.Yaw1=FwdYaw-15;Me.Radius=620;Me.Height=85;Me.Duration=2.8f;Me.Fov=42;Me.Title=TEXT("TOI");Me.Subtitle=PlayerCard;Seq.Add(Me);
  if(Opponents.Num()>0)SayRival(Opponents[0],TEXT("intro"));
 }else{
  FShot Wide;Wide.Center=Grid;Wide.Yaw0=FwdYaw-75;Wide.Yaw1=FwdYaw+70;Wide.Radius=2100;Wide.Height=750;Wide.Duration=4.f;Wide.Fov=55;
  Wide.Title=E.Name.ToUpper();
  if(bChrono)Wide.Subtitle=FString::Printf(TEXT("Contre-la-montre  -  %.1f km  -  temps à battre %s  -  %s"),E.Length/100000.f,*Clock(TargetTime),*Money(E.Purse));
  else if(E.Mode==TEXT("radar"))Wide.Subtitle=FString::Printf(TEXT("Radars  -  passe le plus vite possible devant les 3 radars  -  %.1f km  -  %s"),E.Length/100000.f,*Money(E.Purse));
  else Wide.Subtitle=FString::Printf(TEXT("Sprint  -  %s  -  %.1f km  -  %d adversaires  -  %s"),*E.City,E.Length/100000.f,Opponents.Num(),*Money(E.Purse));
  if(CurrentEase<.99f)Wide.Subtitle+=FString::Printf(TEXT("  -  difficulté %d %%"),FMath::RoundToInt(CurrentEase*100.f));
  Seq.Add(Wide);
  if(Opponents.Num()>0){
   FShot Close;Close.Follow=Opponents[0].Actor.Get();Close.Yaw0=FwdYaw-30;Close.Yaw1=FwdYaw+25;Close.Radius=640;Close.Height=105;Close.Duration=3.2f;Close.Fov=44;
   Close.Title=Opponents[0].Name.ToUpper();Close.Subtitle=CarLabel(Opponents[0].Car);Seq.Add(Close);
   SayRival(Opponents[FMath::RandRange(0,Opponents.Num()-1)],TEXT("start"));
  }
  FShot Me;Me.Follow=Pawn.Get();Me.Yaw0=FwdYaw+30;Me.Yaw1=FwdYaw-10;Me.Radius=650;Me.Height=90;Me.Duration=2.4f;Me.Fov=44;Me.Title=TEXT("TOI");Me.Subtitle=PlayerCard;Seq.Add(Me);
 }
 PlayShots(Seq);
 Phase=EPhase::Intro;PhaseClock=0;
}

void ARuptureCareer::BeginCountdown(){
 // 3, 2, 1: front of the player's car, an opponent, then behind the grid; GO hands back the wheel.
 const FEvent& E=Events[ActiveEvent];FVector T;PathAt(E,0,&T);const float FwdYaw=T.Rotation().Yaw;
 TArray<FShot> Seq;
 FShot A;A.Follow=Pawn.Get();A.Yaw0=FwdYaw+35;A.Yaw1=FwdYaw+15;A.Radius=470;A.Height=45;A.Duration=1.f;A.Fov=48;Seq.Add(A);
 FShot B;B.Follow=Opponents.Num()>0?Cast<AActor>(Opponents[0].Actor.Get()):Cast<AActor>(Pawn.Get());B.Yaw0=FwdYaw-70;B.Yaw1=FwdYaw-45;B.Radius=520;B.Height=70;B.Duration=1.f;B.Fov=46;Seq.Add(B);
 FShot C;C.Follow=Pawn.Get();C.Yaw0=FwdYaw+192;C.Yaw1=FwdYaw+180;C.Radius=640;C.Height=170;C.Duration=1.1f;C.Fov=62;Seq.Add(C);
 PlayShots(Seq);CardTitle.Empty();CardSubtitle.Empty();
 Phase=EPhase::Countdown;PhaseClock=0;LastCount=4;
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
  else if(Gap<-12000.f)Target*=1.f+FMath::Min(bBoss?.06f:.12f,(-Gap-12000.f)/100000.f)*(CurrentEase<.99f?.3f:1.f);
  const float Top=FMath::Clamp(E.Pace*1.8f,140.f,250.f)/.036f;
  if(O.Speed<Target)O.Speed=FMath::Min(Target,O.Speed+Dt*720.f*O.Skill*FMath::Clamp(1.f-O.Speed/(Top*1.15f),.15f,1.f));
  else O.Speed=FMath::Max(Target,O.Speed-Dt*RivalBrake*1.1f);
  const float Before=O.S;O.S+=O.Speed*Dt;
  for(int32 K=O.RadarKmh.Num();K<E.Radars.Num()&&Before<E.Radars[K]&&O.S>=E.Radars[K];K=O.RadarKmh.Num())O.RadarKmh.Add(O.Speed*.036f);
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
  // Traffic: overtake slow cars on the free lane, keep right when a car comes the other way.
  bool bSameAhead=false,bOncoming=false;float SlowCar=0;
  for(const FCivilian& C:Civilians){
   const float D=C.S-O.S;
   if(!C.bOncoming&&D>0&&D<3500.f){bSameAhead=true;SlowCar=C.Speed;}
   if(C.bOncoming&&D>0&&D<6000.f)bOncoming=true;
  }
  if(bSameAhead&&!bOncoming)O.TargetLateral=-200.f;
  else if(bOncoming)O.TargetLateral=FMath::Max(O.TargetLateral,150.f);
  if(bSameAhead&&bOncoming)O.Speed=FMath::Min(O.Speed,FMath::Max(SlowCar,O.Speed-Dt*RivalBrake));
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
  if(PlayerRadarKmh.Num()<E.Radars.Num()&&PlayerS>=E.Radars[PlayerRadarKmh.Num()]&&FMath::Abs(PlayerLateral)<3000.f){
   PlayerRadarKmh.Add(Pawn->SpeedKmh());
   SetNotice(FString::Printf(TEXT("Radar %d : %.0f km/h"),PlayerRadarKmh.Num(),PlayerRadarKmh.Last()),2.5f);
  }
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
 TickCivilians(Dt,E);
 for(FOpponent& O:Opponents)TickOpponent(O,E,Dt);
}

void ARuptureCareer::FinishRace(){
 const FEvent& E=Events[ActiveEvent];
 for(FOpponent& O:Opponents)if(O.FinishTime<0)O.FinishTime=RaceClock+(E.Length-O.S)/FMath::Max(O.Speed,1500.f);
 FinalPosition=1;for(const FOpponent& O:Opponents)if(O.FinishTime<PlayerFinish)++FinalPosition;
 auto Sum=[](const TArray<float>& V){float T=0;for(float X:V)T+=X;return T;};
 if(E.Mode==TEXT("radar")){
  // Radars: total speed at the cameras decides; missing cameras count at the current speed.
  while(PlayerRadarKmh.Num()<E.Radars.Num())PlayerRadarKmh.Add(0.f);
  FinalPosition=1;
  for(FOpponent& O:Opponents){while(O.RadarKmh.Num()<E.Radars.Num())O.RadarKmh.Add(O.Speed*.036f);if(Sum(O.RadarKmh)>Sum(PlayerRadarKmh))++FinalPosition;}
  ResultRows.Reset();
  struct FScore{FString Name;float Total;bool bPlayer;};TArray<FScore> Scores;
  Scores.Add({TEXT("Toi"),Sum(PlayerRadarKmh),true});
  for(const FOpponent& O:Opponents)Scores.Add({O.Name,Sum(O.RadarKmh),false});
  Scores.Sort([](const FScore& A,const FScore& B){return A.Total>B.Total;});
  for(int32 I=0;I<Scores.Num();++I)ResultRows.Add(FString::Printf(TEXT("%d.  %-18s %.0f km/h cumul\u00e9s%s"),I+1,*Scores[I].Name,Scores[I].Total,Scores[I].bPlayer?TEXT("   <"):TEXT("")));
 }else if(E.Mode==TEXT("chrono")){
  FinalPosition=PlayerFinish<=TargetTime?1:2;
  ResultRows.Reset();
  ResultRows.Add(FString::Printf(TEXT("Ton temps         %s"),*Clock(PlayerFinish)));
  ResultRows.Add(FString::Printf(TEXT("Temps \u00e0 battre   %s"),*Clock(TargetTime)));
 }
 // Result rows sorted by time.
 struct FRow{FString Name;float Time;bool bPlayer;};TArray<FRow> Rows;
 Rows.Add({TEXT("Toi"),PlayerFinish,true});
 for(const FOpponent& O:Opponents)Rows.Add({O.Rank>0?FString::Printf(TEXT("#%d %s"),O.Rank,*O.Name):O.Name,O.FinishTime,false});
 Rows.Sort([](const FRow& A,const FRow& B){return A.Time<B.Time;});
 if(E.Mode!=TEXT("radar")&&E.Mode!=TEXT("chrono")){
  ResultRows.Reset();
  for(int32 I=0;I<Rows.Num();++I)ResultRows.Add(FString::Printf(TEXT("%d.  %-18s %s%s"),I+1,*Rows[I].Name,*Clock(Rows[I].Time),Rows[I].bPlayer?TEXT("   <"):TEXT("")));
 }
 ApplyRewards();
 if(Gate){Gate->Destroy();Gate=nullptr;}
 // Finish line: slow motion with a low side tracking shot, then the results orbit.
 FShot S;S.Follow=Pawn.Get();const float Yaw=Pawn->GetActorRotation().Yaw;S.Yaw0=Yaw+70;S.Yaw1=Yaw+118;S.Radius=680;S.Height=85;S.Duration=.8f;S.Fov=44;
 PlayShots({S});
 UGameplayStatics::SetGlobalTimeDilation(GetWorld(),.3f);bSlowMo=true;
 Phase=EPhase::Finish;PhaseClock=0;
}

void ARuptureCareer::ApplyRewards(){
 if(!Save)return;
 const FEvent& E=Events[ActiveEvent];
 const bool bWin=FinalPosition==1;
 if(bWin)Save->Losses.Remove(E.Id);else Save->Losses.FindOrAdd(E.Id)++;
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
  const bool bChrono=E.Mode==TEXT("chrono");
  const int32 Cash=bChrono&&!bWin?0:FMath::RoundToInt(E.Purse*(PurseShare.IsValidIndex(FinalPosition-1)?PurseShare[FinalPosition-1]:0.f)*Scale);
  const int32 Rep=bChrono&&!bWin?0:FMath::RoundToInt((bWin?WinRep+RepPerRival*Save->RivalsBeaten:FinalPosition<=3?PodiumRep:0)*Scale);
  Save->Money+=Cash;Save->Reputation+=Rep;
  if(bWin)Save->WonEvents.AddUnique(E.Id);
  ResultTitle=bWin?TEXT("VICTOIRE"):bChrono?FString(TEXT("TEMPS D\u00c9PASS\u00c9")):FString::Printf(TEXT("%de PLACE"),FinalPosition);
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
 Spawned.Reset();Opponents.Reset();Civilians.Reset();
 if(Gate){Gate->Destroy();Gate=nullptr;}
 ActiveEvent=-1;
}

// ---------------------------------------------------------------- tick
void ARuptureCareer::Tick(float Dt){
 Super::Tick(Dt);
 if(Dt<=0)return;
 if(!Pawn)if(APlayerController* PC=GetWorld()->GetFirstPlayerController())Pawn=Cast<ARuptureDrivePawn>(PC->GetPawn());
 if(!Pawn)return;
 // Real time even during the finish-line slow motion.
 const float Real=bSlowMo?Dt/FMath::Max(.05f,UGameplayStatics::GetGlobalTimeDilation(GetWorld())):Dt;
 if(NoticeClock>0)NoticeClock-=Real;
 PhaseClock+=Real;
 TickCamera(Dt);
 if(bDataReady&&Save&&Pawn->GetCarIndex()!=LastPaintedCar)ApplyCarPaint();
 // Subtitles
 if(!Current.Text.IsEmpty()){LineClock+=Dt;if(LineClock>FMath::Clamp(Current.Text.Len()*.07f,3.f,6.f)){Current={};LineClock=0;}}
 if(Current.Text.IsEmpty()&&Queue.Num()>0){Current=Queue[0];Queue.RemoveAt(0);LineClock=0;}

 switch(Phase){
 case EPhase::Loading:
  Region=Pawn->GetRegion();Traffic=Pawn->GetTraffic();
  if(!Region||!Traffic||!Region->IsIndexReady()||Pawn->IsLoading())return;
  LoadData();if(!bDataReady){Phase=EPhase::Idle;return;}
  LoadSave();LoadUpgrades();PushTunings();
  if(Save->bHasHome&&!Save->bHomeTrueAxes&&Region){FVector H=Save->Home;Region->FixLegacyPlacement(H,Save->HomeYaw);Save->Home=H;Save->bHomeTrueAxes=true;}
  if(Save->bHasHome&&Garages.Num()>0){Garages[0].Road=Save->Home;Garages[0].Yaw=Save->HomeYaw;}
  SpawnGarageBeacons();RefreshStarts();Phase=EPhase::Idle;
  if(!Save->bIntroSeen){Save->bIntroSeen=true;WriteSave();BeginStory(IntroLines);}
  return;
 case EPhase::Idle:TickPolice(Dt);return;
 case EPhase::Garage:TickGarage(Dt);return;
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
  if(ShotIndex>=Shots.Num())BeginCountdown();
  return;
 case EPhase::Countdown:
  TickRace(Dt);
  if(PhaseClock>=3.f){StopCamera();BeginRace();}
  return;
 case EPhase::Racing:TickRace(Dt);return;
 case EPhase::Finish:
  TickRace(Dt);
  if(bSlowMo){
   if(PhaseClock>2.6f){
    UGameplayStatics::SetGlobalTimeDilation(GetWorld(),1.f);bSlowMo=false;PhaseClock=0;
    FShot S;S.Follow=Pawn.Get();const float Yaw=Pawn->GetActorRotation().Yaw;S.Yaw0=Yaw+20;S.Yaw1=Yaw+140;S.Radius=900;S.Height=240;S.Duration=7.f;S.Fov=50;
    PlayShots({S});
   }
   return;
  }
  if(PhaseClock>7.f){
   StopCamera();EndRaceCleanup();
   TArray<int32> Reveal;TArray<FLine> After;
   if(PendingPinkSlip!=INDEX_NONE)Reveal.Add(PendingPinkSlip);
   // A rival who becomes challengeable gets his own entrance.
   const int32 Next=NextRivalIndex();
   if(Next!=INDEX_NONE&&RivalUnlocked(Next)&&Save->AnnouncedRival<Next&&!bPendingNoticed){Save->AnnouncedRival=Next;PendingChallenge=Next;Reveal.Add(Next);WriteSave();}
   if(bPendingNoticed){bPendingNoticed=false;for(int32 I=0;I<Rivals.Num();++I)Reveal.Add(I);After=NoticedLines;}
   AfterReveal=After;
   if(Reveal.Num()>0)BeginReveal(Reveal);
   else{Phase=EPhase::Idle;RefreshStarts();if(bPendingEnding){bPendingEnding=false;BeginStory(EndingLines);}}
  }
  return;
 case EPhase::Reveal:
  if(ShotIndex>=Shots.Num()&&ShotClock>.2f){
   if(RevealRivals.IsValidIndex(RevealIndex)&&RevealRivals[RevealIndex]==PendingPinkSlip)PendingPinkSlip=INDEX_NONE;
   else if(RevealRivals.IsValidIndex(RevealIndex)&&RevealRivals[RevealIndex]==PendingChallenge)PendingChallenge=INDEX_NONE;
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
 if(Phase==EPhase::Finish&&bSlowMo){const float Bar=H*.11f;HUD->DrawRect(FLinearColor::Black,0,0,W,Bar);HUD->DrawRect(FLinearColor::Black,0,H-Bar,W,Bar);return;}
 if(IsCinematic()){
  const float Bar=H*.11f;HUD->DrawRect(FLinearColor::Black,0,0,W,Bar);HUD->DrawRect(FLinearColor::Black,0,H-Bar,W,Bar);
  if(!CardTitle.IsEmpty()&&Phase!=EPhase::Finish){
   HUD->DrawText(CardTitle,Accent,W*.07f,H*.16f,Big,1.9f);
   HUD->DrawText(CardSubtitle,White,W*.07f,H*.16f+56,Small,1.25f);
  }
  if(Phase!=EPhase::Finish&&Phase!=EPhase::Countdown)HUD->DrawText(TEXT("E : passer"),Dim,W-170,H-Bar*.62f,Small,1.1f);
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
 if(Phase==EPhase::Garage){DrawGarage(HUD,Canvas);return;}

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
  if(E.Mode==TEXT("chrono")){
   const float Left=TargetTime-RaceClock;
   HUD->DrawText(FString::Printf(TEXT("Objectif %s   (%s%.1f s)"),*Clock(TargetTime),Left>=0?TEXT("reste "):TEXT("+"),FMath::Abs(Left)),Left>=0?FLinearColor(.4f,1,.5f,1):Red,X+16,Y+124,Small,1.05f);
  }else if(E.Mode==TEXT("radar")){
   float Total=0;for(float V:PlayerRadarKmh)Total+=V;
   HUD->DrawText(FString::Printf(TEXT("Radars %d/%d   -   %.0f km/h cumul\u00e9s"),PlayerRadarKmh.Num(),E.Radars.Num(),Total),Accent,X+16,Y+124,Small,1.05f);
  }
  if(E.Kind==TEXT("duel")&&Opponents.Num()>0){
   const float Gap=(Opponents[0].S-PlayerS)/100.f;
   HUD->DrawText(FString::Printf(TEXT("%s %s%.0f m"),*Opponents[0].Name,Gap>0?TEXT("+"):TEXT(""),Gap),Gap>0?Red:FLinearColor(.4f,1,.5f,1),X+16,Y+124,Small,1.05f);
  }
  if(OffTrackClock>0)Centered(FString::Printf(TEXT("HORS PARCOURS - retour dans %.0f s"),FMath::Max(0.f,6.f-OffTrackClock)),H*.26f,Big,1.2f,Red);
  return;
 }
 if(Phase!=EPhase::Idle)return;
 DrawPolice(HUD,Canvas);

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
 float GarageMetres=0;const int32 Garage=NearestGarage(GarageMetres);
 if(Garage!=INDEX_NONE&&!bBoardOpen){
  if(GarageMetres<35.f)Centered(TEXT("E : entrer - ")+Garages[Garage].Name,H*.56f,Big,1.3f,FLinearColor(.35f,1,.55f,1));
  else HUD->DrawText(FString::Printf(TEXT("%s \u00e0 %.1f km"),*Garages[Garage].Name,GarageMetres/1000.f),FLinearColor(.45f,1,.6f,1),30,162,Small,1.05f);
 }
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
 const int32 First=FMath::Clamp(Selected-10,0,FMath::Max(0,Selectable.Num()-14));
 for(int32 Row=0;Row<14&&First+Row<Selectable.Num();++Row){const int32 I=First+Row;
  const int32 Ev=Selectable[I];const bool bSel=I==Selected;const bool bGarage=Ev>=1000;const bool bHomeRow=Ev==1000||Ev==2000;
  const bool bWon=!bGarage&&Save->WonEvents.Contains(Events[Ev].Id);
  const FLinearColor C=bHomeRow?FLinearColor(1,.78f,.2f,1):bGarage?FLinearColor(.45f,1,.6f,1):Events[Ev].Kind==TEXT("duel")?Red:bSel?Accent:White;
  if(bSel)HUD->DrawRect(FLinearColor(1,1,1,.08f),RX-10,Top+152+Row*34.f,W*.4f,30);
  HUD->DrawText((bSel?TEXT("> "):TEXT("  "))+EventLabel(Ev)+(bWon?TEXT("  [gagnée]"):TEXT("")),C,RX,Top+156+Row*34.f,Small,1.15f);
 }
 if(Selectable.IsEmpty())HUD->DrawText(TEXT("Aucune course disponible"),Dim,RX,Top+156,Small,1.15f);
 HUD->DrawText(TEXT("G / fl\u00e8ches : choisir     E : y aller     Tab : fermer"),Dim,L,H-70,Small,1.2f);
}

// ---------------------------------------------------------------- garages (Forza-style showroom)
void ARuptureCareer::LoadGarageData(const TSharedPtr<FJsonObject>& Root){
 if(!Root.IsValid())return;
 TArray<TSharedPtr<FJsonValue>> All;
 // Garages[0] is always the player's hideout.
 const TSharedPtr<FJsonObject>* HomePtr=nullptr;
 if(Root->TryGetObjectField(TEXT("home"),HomePtr)&&HomePtr&&HomePtr->IsValid())All.Add(MakeShared<FJsonValueObject>(*HomePtr));
 const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
 if(Root->TryGetArrayField(TEXT("garages"),Rows)&&Rows)All.Append(*Rows);
 for(const auto& V:All){
  const auto O=V->AsObject();if(!O.IsValid())continue;
  FGarage G;G.Name=O->GetStringField(TEXT("name"));
  G.Road=Region->RegionToWorld(O->GetNumberField(TEXT("east")),O->GetNumberField(TEXT("north")),O->GetNumberField(TEXT("height"))+.6);
  const FVector Dir=Region->RegionToWorld(NumberField(O,TEXT("dirEast")),NumberField(O,TEXT("dirNorth")),0)-Region->RegionToWorld(0,0,0);
  G.Yaw=Dir.Rotation().Yaw;
  Garages.Add(G);
 }
}
double ARuptureCareer::NumberField(const TSharedPtr<FJsonObject>& O,const TCHAR* Field){double V=0;O->TryGetNumberField(Field,V);return V;}

void ARuptureCareer::LoadUpgrades(){
 FString Json;
 if(!FFileHelper::LoadFileToString(Json,*(FPaths::ProjectContentDir()/TEXT("RuptureRegion")/TEXT("cars.json"))))return;
 TSharedPtr<FJsonObject> Root;auto Reader=TJsonReaderFactory<>::Create(Json);
 if(!FJsonSerializer::Deserialize(Reader,Root)||!Root.IsValid())return;
 double Scale=PriceScale;if(Root->TryGetNumberField(TEXT("priceScale"),Scale))PriceScale=Scale;
 const TArray<TSharedPtr<FJsonValue>>* Groups=nullptr;if(!Root->TryGetArrayField(TEXT("upgrades"),Groups)||!Groups)return;
 for(const auto& GV:*Groups){
  const auto GO=GV->AsObject();if(!GO.IsValid())continue;
  FUpgradeGroup G;G.Id=GO->GetStringField(TEXT("id"));G.Label=GO->GetStringField(TEXT("label"));
  const TArray<TSharedPtr<FJsonValue>>* Levels=nullptr;if(!GO->TryGetArrayField(TEXT("levels"),Levels)||!Levels)continue;
  for(const auto& LV:*Levels){
   const auto LO=LV->AsObject();if(!LO.IsValid())continue;
   FUpgradeLevel L;L.Name=LO->GetStringField(TEXT("name"));LO->TryGetNumberField(TEXT("price"),L.Price);
   LO->TryGetNumberField(TEXT("torque"),L.Torque);LO->TryGetNumberField(TEXT("final"),L.Final);LO->TryGetNumberField(TEXT("shift"),L.Shift);
   LO->TryGetNumberField(TEXT("mass"),L.Mass);LO->TryGetNumberField(TEXT("grip"),L.Grip);LO->TryGetNumberField(TEXT("brake"),L.Brake);
   G.Levels.Add(L);
  }
  if(G.Levels.Num()>0)UpgradeGroups.Add(MoveTemp(G));
 }
}
int32 ARuptureCareer::InstalledLevel(const FString& Car,int32 Group)const{
 if(!Save||!UpgradeGroups.IsValidIndex(Group))return 0;
 const int32* L=Save->Upgrades.Find(Car+TEXT(":")+UpgradeGroups[Group].Id);
 return L?FMath::Clamp(*L,0,UpgradeGroups[Group].Levels.Num()-1):0;
}
FRuptureTuning ARuptureCareer::TuningFor(const FString& Car,int32 PreviewGroup,int32 PreviewLevel)const{
 FRuptureTuning T;
 for(int32 G=0;G<UpgradeGroups.Num();++G){
  const int32 L=G==PreviewGroup?PreviewLevel:InstalledLevel(Car,G);
  if(!UpgradeGroups[G].Levels.IsValidIndex(L))continue;
  const FUpgradeLevel& U=UpgradeGroups[G].Levels[L];
  T.Torque*=U.Torque;T.Final*=U.Final;T.Shift*=U.Shift;T.Mass*=U.Mass;T.Grip*=U.Grip;T.Brake*=U.Brake;
 }
 return T;
}
void ARuptureCareer::PushTunings(){
 if(!Pawn||!Save)return;
 for(const FString& Car:Save->OwnedCars)Pawn->SetTuning(Car,TuningFor(Car));
}
int32 ARuptureCareer::CarPrice(const FString& Car)const{
 FRuptureCarSpec S;
 if(!Pawn||!Pawn->GetBaseSpec(Car,S))return 20000;
 return FMath::RoundToInt(S.Price*PriceScale/10.f)*10;
}
int32 ARuptureCareer::UpgradePrice(const FString& Car,int32 Group,int32 Level)const{
 if(!UpgradeGroups.IsValidIndex(Group)||!UpgradeGroups[Group].Levels.IsValidIndex(Level))return 0;
 FRuptureCarSpec S;const double Value=Pawn&&Pawn->GetBaseSpec(Car,S)?S.Price:20000.;
 // Parts for an expensive car cost more.
 return FMath::RoundToInt(UpgradeGroups[Group].Levels[Level].Price*FMath::Clamp(.6+Value/60000.,.6,2.6)/10.)*10;
}
bool ARuptureCareer::IsRivalCar(const FString& Car)const{
 for(const FRival& R:Rivals)if(R.Car==Car)return true;
 return false;
}
FString ARuptureCareer::CurrentCarName()const{
 return Pawn&&Traffic&&Traffic->CarNames.IsValidIndex(Pawn->GetCarIndex())?Traffic->CarNames[Pawn->GetCarIndex()]:FString();
}
ARuptureCareer::FCarStats ARuptureCareer::Stats(const FRuptureCarSpec& S){
 FCarStats R;
 const double PowerW=S.Hp*735.5*.85;
 const double AeroTop=FMath::Pow(2.*PowerW/(1.225*FMath::Max(.3,S.CdA)),1./3.)*3.6;
 const double LastRatio=S.Ratios.Num()>0?S.Ratios.Last():1.;
 const double GearTop=S.Redline/60.*2.*PI*S.TyreRadiusM/(LastRatio*S.Final)*3.6;
 R.Top=FMath::Min(AeroTop,GearTop);if(S.bLimited)R.Top=FMath::Min(R.Top,S.TopKmh);
 R.ZeroTo100=FMath::Max(2.4,1.37+.779*S.MassKg/FMath::Max(40.,S.Hp)-(S.FrontShare>0.?.3:0.));
 R.Handling=S.Grip*(1.+S.Downforce*.5)*FMath::Pow(1400./S.MassKg,.25);
 R.Braking=S.Brake*S.Grip;
 const double PW=S.Hp/S.MassKg*1000.;
 R.Index=FMath::Clamp(FMath::RoundToInt(100+1.55*PW+520.*(S.Grip*(1.+S.Downforce*.3)-.95)+.9*(R.Top-200.)+60.*(S.Brake-1.)),100,999);
 R.Class=R.Index<=400?TEXT("D"):R.Index<=500?TEXT("C"):R.Index<=600?TEXT("B"):R.Index<=700?TEXT("A"):R.Index<=800?TEXT("S1"):TEXT("S2");
 return R;
}

void ARuptureCareer::SpawnGarageBeacons(){
 for(ARuptureBeacon* B:GarageBeacons)if(B)B->Destroy();
 GarageBeacons.Reset();
 for(int32 I=0;I<Garages.Num();++I)if(ARuptureBeacon* B=MakeBeacon(Garages[I].Road,I==0?FLinearColor(1,.75f,.1f):FLinearColor(.1f,1,.35f),I==0?60:45,1.6f))GarageBeacons.Add(B);
}
int32 ARuptureCareer::NearestGarage(float& OutMetres)const{
 OutMetres=TNumericLimits<float>::Max();int32 Best=INDEX_NONE;
 if(!Pawn)return Best;
 for(int32 I=0;I<Garages.Num();++I){
  const float D=FVector::Dist2D(Garages[I].Road,Pawn->GetActorLocation())/100.f;
  if(D<OutMetres){OutMetres=D;Best=I;}
 }
 return Best;
}
void ARuptureCareer::RefreshGarageCars(){
 GarageCars.Reset();
 if(!Save||!Traffic)return;
 if(GarageTab==1){for(const FString& C:Save->OwnedCars)if(CarIndexByName(C)!=INDEX_NONE)GarageCars.Add(C);}
 else if(GarageTab==2){
  for(const FString& C:Traffic->CarNames)
   if(Pawn&&Pawn->GetCarCatalog().Contains(C)&&!Save->OwnedCars.Contains(C)&&!IsRivalCar(C))GarageCars.AddUnique(C);
  GarageCars.Sort([this](const FString& A,const FString& B){return CarPrice(A)<CarPrice(B);});
 }
 GarageRow=FMath::Clamp(GarageRow,0,FMath::Max(0,GarageCars.Num()-1));
}


namespace {
struct FDecorOption {const TCHAR* Name;FLinearColor Color;};
const FDecorOption Floors[]={{TEXT("Béton ciré"),FLinearColor(.06f,.06f,.065f)},{TEXT("Résine noire"),FLinearColor(.008f,.008f,.01f)},{TEXT("Époxy gris clair"),FLinearColor(.28f,.29f,.31f)},{TEXT("Carrelage blanc"),FLinearColor(.62f,.62f,.6f)}};
const FDecorOption Walls[]={{TEXT("Anthracite"),FLinearColor(.05f,.055f,.065f)},{TEXT("Brique"),FLinearColor(.26f,.09f,.055f)},{TEXT("Blanc atelier"),FLinearColor(.58f,.58f,.57f)},{TEXT("Bleu nuit"),FLinearColor(.02f,.035f,.12f)}};
const FDecorOption Neons[]={{TEXT("Orange"),FLinearColor(1,.42f,.05f)},{TEXT("Bleu"),FLinearColor(.1f,.45f,1)},{TEXT("Rouge"),FLinearColor(1,.08f,.06f)},{TEXT("Vert"),FLinearColor(.15f,1,.3f)},{TEXT("Violet"),FLinearColor(.6f,.15f,1)},{TEXT("Blanc"),FLinearColor(.95f,.95f,.95f)}};
const TCHAR* Lightings[]={TEXT("Showroom"),TEXT("Atelier chaud"),TEXT("Nuit néon"),TEXT("Studio froid")};
const TCHAR* Turntables[]={TEXT("Rotation lente"),TEXT("Rotation rapide"),TEXT("Arrêté")};
const TCHAR* DecorRows[]={TEXT("Sol"),TEXT("Murs"),TEXT("Néons"),TEXT("Éclairage"),TEXT("Plateau tournant")};
const int32 DecorCounts[]={4,4,6,4,3};
}
// ---------------------------------------------------------------- paint and rims
namespace {
const FDecorOption Paints[]={{TEXT("D'origine"),FLinearColor::White},{TEXT("Noir"),FLinearColor(.01f,.01f,.012f)},{TEXT("Blanc"),FLinearColor(.85f,.86f,.87f)},
 {TEXT("Gris Nardo"),FLinearColor(.33f,.34f,.34f)},{TEXT("Argent"),FLinearColor(.6f,.62f,.64f)},{TEXT("Rouge"),FLinearColor(.6f,.02f,.02f)},
 {TEXT("Rouge corsa"),FLinearColor(.9f,.04f,.02f)},{TEXT("Bleu"),FLinearColor(.03f,.12f,.6f)},{TEXT("Bleu nuit"),FLinearColor(.01f,.02f,.1f)},
 {TEXT("Jaune"),FLinearColor(.95f,.7f,.02f)},{TEXT("Orange"),FLinearColor(1,.28f,.02f)},{TEXT("Vert anglais"),FLinearColor(.01f,.1f,.04f)},
 {TEXT("Vert lime"),FLinearColor(.35f,.8f,.05f)},{TEXT("Violet"),FLinearColor(.25f,.04f,.5f)},{TEXT("Rose"),FLinearColor(.9f,.25f,.5f)},{TEXT("Bronze"),FLinearColor(.42f,.24f,.09f)}};
const TCHAR* Finishes[]={TEXT("Brillant"),TEXT("Métallisé"),TEXT("Mat")};
const FDecorOption Rims[]={{TEXT("D'origine"),FLinearColor::White},{TEXT("Noir brillant"),FLinearColor(.012f,.012f,.014f)},{TEXT("Argent"),FLinearColor(.7f,.72f,.74f)},
 {TEXT("Gunmetal"),FLinearColor(.12f,.13f,.14f)},{TEXT("Bronze"),FLinearColor(.4f,.24f,.09f)},{TEXT("Or"),FLinearColor(.8f,.58f,.15f)},{TEXT("Blanc"),FLinearColor(.9f,.9f,.9f)},
 {TEXT("Couleur carrosserie"),FLinearColor::White}};
const TCHAR* PaintRows[]={TEXT("Couleur"),TEXT("Finition"),TEXT("Jantes")};
const int32 PaintCounts[]={UE_ARRAY_COUNT(Paints),UE_ARRAY_COUNT(Finishes),UE_ARRAY_COUNT(Rims)};
const TCHAR* PaintKeys[]={TEXT(":paint"),TEXT(":finish"),TEXT(":rim")};
}
int32 ARuptureCareer::DecorValue(int32 Row)const{
 return Save&&Save->Decor.IsValidIndex(Row)?FMath::Clamp(Save->Decor[Row],0,DecorCounts[Row]-1):0;
}
void ARuptureCareer::BuildShowroom(){
 for(AActor* A:Showroom)if(A)A->Destroy();
 Showroom.Reset();
 UStaticMesh* Cube=Pawn->GetCubeMesh();UStaticMesh* Cyl=Pawn->GetBeaconMesh();UMaterialInterface* Mat=Pawn->GetBeaconMaterial();
 FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 auto Box=[&](const FVector& Offset,const FVector& Size,const FLinearColor& Color){
  if(ARuptureBeacon* B=GetWorld()->SpawnActor<ARuptureBeacon>(ARuptureBeacon::StaticClass(),ShowroomCenter+Offset*100.,FRotator::ZeroRotator,P)){B->SetupBox(Cube,Mat,Color,Size);Showroom.Add(B);}
 };
 auto Disc=[&](const FVector& Offset,float Radius,float Height,const FLinearColor& Color){
  if(ARuptureBeacon* B=GetWorld()->SpawnActor<ARuptureBeacon>(ARuptureBeacon::StaticClass(),ShowroomCenter+Offset*100.,FRotator::ZeroRotator,P)){B->Setup(Cyl,Mat,Color,Height,Radius);Showroom.Add(B);}
 };
 const FLinearColor Floor=Floors[DecorValue(0)].Color,Wall=Walls[DecorValue(1)].Color,Accent=Neons[DecorValue(2)].Color;
 Box(FVector(0,0,-.15),FVector(32,32,.3),Floor);
 Box(FVector(0,0,9.2),FVector(32,32,.3),Wall);
 Box(FVector(16,0,4.5),FVector(.4,32,9.4),Wall);Box(FVector(-16,0,4.5),FVector(.4,32,9.4),Wall);
 Box(FVector(0,16,4.5),FVector(32,.4,9.4),Wall);Box(FVector(0,-16,4.5),FVector(32,.4,9.4),Wall);
 // Neon strips along the walls and around the ceiling.
 for(int32 S=0;S<4;++S){
  const FVector Dir=FRotator(0,90.f*S,0).Vector();
  Box(Dir*15.7+FVector(0,0,1.2),S%2?FVector(30,.1,.18):FVector(.1,30,.18),Accent);
  Box(Dir*15.7+FVector(0,0,8.6),S%2?FVector(30,.1,.12):FVector(.1,30,.12),Accent);
 }
 // Workbench, tool cabinet and a stack of tyres along the back wall.
 Box(FVector(-9,-14.6,.5),FVector(5,1.4,1),FLinearColor(.12f,.12f,.13f));
 Box(FVector(-12.5,-14.8,1.2),FVector(1.6,.8,2.4),Accent*.6f);
 for(int32 T=0;T<4;++T)Disc(FVector(10,-13.8,.15+T*.26),.34f,.24f,FLinearColor(.015f,.015f,.015f));
 Disc(FVector(0,0,.02),3.5f,.08f,Accent);
 Disc(FVector(0,0,.1),3.3f,.2f,FLinearColor(.09f,.095f,.11f));
 auto Light=[&](const FVector& Offset,float Lumens,const FLinearColor& Color){
  APointLight* L=GetWorld()->SpawnActor<APointLight>(APointLight::StaticClass(),ShowroomCenter+Offset*100.,FRotator::ZeroRotator,P);
  if(!L)return;
  if(UPointLightComponent* C=Cast<UPointLightComponent>(L->GetLightComponent())){
   C->SetMobility(EComponentMobility::Movable);C->SetIntensityUnits(ELightUnits::Lumens);C->SetIntensity(Lumens);
   C->SetAttenuationRadius(2600.f);C->SetLightColor(Color);C->SetCastShadows(true);
  }
  Showroom.Add(L);
 };
 switch(DecorValue(3)){
 case 1: // warm workshop
  Light(FVector(0,0,7.5),70000.f,FLinearColor(1,.78f,.5f));Light(FVector(6,-6,3.5),30000.f,FLinearColor(1,.7f,.45f));Light(FVector(-6,6,3.5),30000.f,FLinearColor(1,.75f,.5f));break;
 case 2: // neon night
  Light(FVector(0,0,7.5),22000.f,FLinearColor(.8f,.85f,1));Light(FVector(6,-6,2.5),55000.f,Accent);Light(FVector(-6,6,2.5),55000.f,Accent);break;
 case 3: // cold studio
  Light(FVector(0,0,7.5),110000.f,FLinearColor(.85f,.92f,1));Light(FVector(6,-6,3.5),40000.f,FLinearColor(.8f,.9f,1));Light(FVector(-6,6,3.5),40000.f,FLinearColor(.8f,.9f,1));break;
 default: // showroom
  Light(FVector(0,0,7.5),90000.f,FLinearColor(1,.97f,.92f));Light(FVector(6,-6,3.5),35000.f,FLinearColor(.75f,.85f,1));Light(FVector(-6,6,3.5),35000.f,FLinearColor(1,.75f,.55f));break;
 }
}
void ARuptureCareer::PlaceHome(){
 if(!Pawn||!Save||Garages.Num()==0)return;
 if(Pawn->SpeedKmh()>5.f){SetNotice(TEXT("Arrête-toi pour installer ta planque"));return;}
 FVector Where=Pawn->GetActorLocation();GroundAt(Where,Pawn);
 Garages[0].Road=Where+FVector(0,0,60);Garages[0].Yaw=Pawn->GetActorRotation().Yaw;
 Save->bHasHome=true;Save->bHomeTrueAxes=true;Save->Home=Garages[0].Road;Save->HomeYaw=Garages[0].Yaw;WriteSave();
 bBoardOpen=false;SpawnGarageBeacons();RefreshSelectable();
 SetNotice(TEXT("Ta planque est installée ici (colonne dorée)"));
}
void ARuptureCareer::EnterGarage(int32 Index){
 if(!Pawn||!Garages.IsValidIndex(Index)||Phase!=EPhase::Idle)return;
 bBoardOpen=false;ActiveGarage=Index;GarageTab=0;GarageRow=0;GarageDepth=0;
 if(Pawn->HasFlatTyres()){Pawn->SetFlatTyres(false);SetNotice(TEXT("Pneus changés"));}
 ClearPolice();
 // Showroom built high above the garage: same streamed sector, isolated from the street.
 ShowroomCenter=Garages[Index].Road+FVector(0,0,30000);
 BuildShowroom();
 TurntableYaw=Garages[Index].Yaw;
 Pawn->EnterShowroom(FTransform(FRotator(0,TurntableYaw,0),ShowroomCenter+FVector(0,0,95)));
 FShot S;S.Center=ShowroomCenter+FVector(0,0,40);const float Cam=TurntableYaw+215.f;
 S.Yaw0=Cam;S.Yaw1=Cam+25.f;S.Radius=760;S.Height=150;S.Duration=40.f;S.Fov=48;
 PlayShots({S});CardTitle.Empty();CardSubtitle.Empty();
 Queue.Reset();Current={};
 Phase=EPhase::Garage;PhaseClock=0;
 RefreshGarageCars();
}
void ARuptureCareer::ExitGarage(){
 if(Phase!=EPhase::Garage)return;
 for(AActor* A:Showroom)if(A)A->Destroy();
 Showroom.Reset();StopCamera();
 Phase=EPhase::Idle;
 if(Pawn&&Garages.IsValidIndex(ActiveGarage))Pawn->ExitShowroom(Garages[ActiveGarage].Road+FVector(0,0,60),Garages[ActiveGarage].Yaw);
 ActiveGarage=-1;WriteSave();RefreshStarts();
}
void ARuptureCareer::TickGarage(float Dt){
 // Turntable: the car turns slowly, the camera drifts (Forza Horizon garage).
 const float Spin=DecorValue(4)==1?24.f:DecorValue(4)==2?0.f:9.f;
 TurntableYaw=FMath::UnwindDegrees(TurntableYaw+Dt*Spin);
 if(Pawn)Pawn->SetShowroomYaw(TurntableYaw);
 if(ShotIndex>=Shots.Num()){FShot S=Shots.Num()>0?Shots[0]:FShot();Swap(S.Yaw0,S.Yaw1);PlayShots({S});}
}
void ARuptureCareer::OnUIKey(int32 Key){
 if(Phase==EPhase::Idle&&bBoardOpen){
  if(Selectable.Num()==0)return;
  if(Key==0)Selected=(Selected+Selectable.Num()-1)%Selectable.Num();
  else if(Key==1)Selected=(Selected+1)%Selectable.Num();
  return;
 }
 if(Phase!=EPhase::Garage||PhaseClock<.3f)return;
 const int32 Tabs=6;
 if(GarageDepth==1){
  const int32 N=UpgradeGroups.IsValidIndex(GarageRow)?UpgradeGroups[GarageRow].Levels.Num():1;
  if(Key==0)GarageLevel=(GarageLevel+N-1)%N;
  else if(Key==1)GarageLevel=(GarageLevel+1)%N;
  else if(Key==4)GarageConfirm();
  else if(Key==5||Key==2)GarageDepth=0;
  return;
 }
 const int32 Rows=GarageTab==0?UpgradeGroups.Num():GarageTab==3?5:GarageTab==4?3:GarageTab==5?1:GarageCars.Num();
 if(Key==2||Key==3){GarageTab=(GarageTab+(Key==3?1:Tabs-1))%Tabs;GarageRow=0;RefreshGarageCars();}
 else if(Key==0&&Rows>0)GarageRow=(GarageRow+Rows-1)%Rows;
 else if(Key==1&&Rows>0)GarageRow=(GarageRow+1)%Rows;
 else if(Key==4)GarageConfirm();
 else if(Key==5)ExitGarage();
}
void ARuptureCareer::GarageConfirm(){
 if(!Save||!Pawn)return;
 const FString Car=CurrentCarName();
 switch(GarageTab){
 case 0:{
  if(!UpgradeGroups.IsValidIndex(GarageRow))return;
  if(!Save->OwnedCars.Contains(Car)){SetNotice(TEXT("Voiture d'essai : achète-la à la concession pour la préparer"));return;}
  if(GarageDepth==0){GarageDepth=1;GarageLevel=InstalledLevel(Car,GarageRow);return;}
  const FString Key=Car+TEXT(":")+UpgradeGroups[GarageRow].Id,MaxKey=Key+TEXT(":max");
  const int32* Bought=Save->Upgrades.Find(MaxKey);const int32 Best=Bought?*Bought:0;
  if(GarageLevel==InstalledLevel(Car,GarageRow)){GarageDepth=0;return;}
  if(GarageLevel>Best){
   const int32 Price=UpgradePrice(Car,GarageRow,GarageLevel);
   if(Save->Money<Price){SetNotice(FString::Printf(TEXT("Il te manque %s"),*Money(Price-Save->Money)));return;}
   Save->Money-=Price;Save->Upgrades.Add(MaxKey,GarageLevel);
   SetNotice(TEXT("Installé : ")+UpgradeGroups[GarageRow].Levels[GarageLevel].Name+TEXT(" (-")+Money(Price)+TEXT(")"));
  }else SetNotice(TEXT("Pièce déjà achetée, remontée gratuitement"));
  Save->Upgrades.Add(Key,GarageLevel);
  Pawn->SetTuning(Car,TuningFor(Car));GarageDepth=0;WriteSave();
  return;}
 case 1:
  if(GarageCars.IsValidIndex(GarageRow)){const int32 I=CarIndexByName(GarageCars[GarageRow]);if(I!=INDEX_NONE){Pawn->SetCarIndex(I);Pawn->SetTuning(GarageCars[GarageRow],TuningFor(GarageCars[GarageRow]));}}
  return;
 case 2:{
  if(!GarageCars.IsValidIndex(GarageRow))return;
  const FString Buy=GarageCars[GarageRow];const int32 Price=CarPrice(Buy);
  if(Save->Money<Price){SetNotice(FString::Printf(TEXT("Il te manque %s"),*Money(Price-Save->Money)));return;}
  Save->Money-=Price;Save->OwnedCars.AddUnique(Buy);WriteSave();
  const int32 I=CarIndexByName(Buy);if(I!=INDEX_NONE)Pawn->SetCarIndex(I);
  Pawn->SetTuning(Buy,TuningFor(Buy));
  SetNotice(TEXT("Achetée : ")+CarLabel(Buy));
  RefreshGarageCars();return;}
 case 3:{
  // Decor: Enter cycles the option of the selected row and rebuilds the room.
  while(Save->Decor.Num()<5)Save->Decor.Add(0);
  Save->Decor[GarageRow]=(DecorValue(GarageRow)+1)%DecorCounts[GarageRow];
  BuildShowroom();WriteSave();return;}
 case 4:{
  // Paint: Enter cycles colour, finish or rims of the car on the turntable (free, like Forza).
  if(!Save->OwnedCars.Contains(Car)){SetNotice(TEXT("Voiture d'essai : achète-la pour la peindre"));return;}
  const FString Key=Car+PaintKeys[GarageRow];const int32* V=Save->Upgrades.Find(Key);
  Save->Upgrades.Add(Key,((V?*V:0)+1)%PaintCounts[GarageRow]);
  ApplyCarPaint();WriteSave();return;}
 default:ExitGarage();return;
 }
}
void ARuptureCareer::DrawGarage(AHUD* HUD,UCanvas* Canvas){
 UFont* Big=GEngine->GetLargeFont();UFont* Small=GEngine->GetSmallFont();
 const float W=Canvas->ClipX,H=Canvas->ClipY;
 const FLinearColor White=FLinearColor::White,Dim(.66f,.7f,.78f,1),Accent(1,.48f,.08f,1),Good(.35f,1,.5f,1),Bad(1,.35f,.3f,1),Panel(0,0,0,.62f);
 const FString Car=CurrentCarName();
 const bool bOwned=Save->OwnedCars.Contains(Car);
 FRuptureCarSpec Base;Pawn->GetBaseSpec(Car,Base);
 const FRuptureCarSpec Now=ARuptureDrivePawn::ApplyTuningTo(Base,TuningFor(Car));
 FRuptureCarSpec Preview=Now;bool bPreview=false;
 if(GarageTab==0&&GarageDepth==1){Preview=ARuptureDrivePawn::ApplyTuningTo(Base,TuningFor(Car,GarageRow,GarageLevel));bPreview=true;}
 else if((GarageTab==1||GarageTab==2)&&GarageCars.IsValidIndex(GarageRow)){
  FRuptureCarSpec Other;Pawn->GetBaseSpec(GarageCars[GarageRow],Other);
  Preview=ARuptureDrivePawn::ApplyTuningTo(Other,TuningFor(GarageCars[GarageRow]));bPreview=GarageCars[GarageRow]!=Car;
 }
 // Top bar: garage name, tabs, money.
 HUD->DrawRect(FLinearColor(0,0,0,.72f),0,0,W,96);
 HUD->DrawText(Garages.IsValidIndex(ActiveGarage)?Garages[ActiveGarage].Name.ToUpper():TEXT("GARAGE"),Accent,W*.04f,14,Big,1.2f);
 const TCHAR* TabNames[]={TEXT("AMÉLIORATIONS"),TEXT("MES VOITURES"),TEXT("CONCESSION"),TEXT("DÉCOR"),TEXT("PEINTURE"),TEXT("QUITTER")};
 for(int32 T=0;T<6;++T){
  const float X=W*.04f+T*W*.115f;const bool bSel=T==GarageTab;
  if(bSel)HUD->DrawRect(Accent,X,84,W*.1f,4);
  HUD->DrawText(TabNames[T],bSel?White:Dim,X,56,Small,1.2f);
 }
 HUD->DrawText(Money(Save->Money),White,W-260,22,Big,1.2f);
 HUD->DrawText(FString::Printf(TEXT("Réputation %d"),Save->Reputation),Dim,W-260,60,Small,1.05f);
 // Left list.
 const float LX=W*.04f,LY=130,LW=W*.3f;
 if(GarageTab==0){
  HUD->DrawRect(Panel,LX-12,LY-12,LW+24,40+FMath::Max(1,UpgradeGroups.Num())*58.f);
  for(int32 G=0;G<UpgradeGroups.Num();++G){
   const bool bSel=G==GarageRow;const float Y=LY+G*58.f;
   if(bSel)HUD->DrawRect(FLinearColor(1,.48f,.08f,.22f),LX-12,Y-6,LW+24,54);
   HUD->DrawText(UpgradeGroups[G].Label.ToUpper(),bSel?White:Dim,LX,Y,Small,1.25f);
   const int32 L=InstalledLevel(Car,G);
   HUD->DrawText(UpgradeGroups[G].Levels[L].Name,L>0?Accent:Dim,LX,Y+24,Small,1.05f);
  }
  if(GarageDepth==1&&UpgradeGroups.IsValidIndex(GarageRow)){
   const FUpgradeGroup& G=UpgradeGroups[GarageRow];const float X=LX+LW+40,Y=LY;
   HUD->DrawRect(Panel,X-12,Y-12,W*.3f,40+G.Levels.Num()*58.f);
   const int32* Bought=Save->Upgrades.Find(Car+TEXT(":")+G.Id+TEXT(":max"));
   for(int32 L=0;L<G.Levels.Num();++L){
    const bool bSel=L==GarageLevel;const float RY=Y+L*58.f;
    if(bSel)HUD->DrawRect(FLinearColor(1,.48f,.08f,.22f),X-12,RY-6,W*.3f,54);
    HUD->DrawText(G.Levels[L].Name,bSel?White:Dim,X,RY,Small,1.2f);
    const bool bInstalled=L==InstalledLevel(Car,GarageRow);const bool bHas=L==0||(Bought&&*Bought>=L);
    HUD->DrawText(bInstalled?TEXT("Installé"):bHas?TEXT("Acheté - gratuit"):*Money(UpgradePrice(Car,GarageRow,L)),bInstalled?Good:bHas?Dim:(Save->Money>=UpgradePrice(Car,GarageRow,L)?White:Bad),X,RY+24,Small,1.05f);
   }
  }
  if(!bOwned)HUD->DrawText(TEXT("Voiture d'essai : achète-la pour la préparer"),Bad,LX,LY+UpgradeGroups.Num()*58.f+40,Small,1.1f);
 }else if(GarageTab==1||GarageTab==2){
  const int32 First=FMath::Clamp(GarageRow-8,0,FMath::Max(0,GarageCars.Num()-10));
  HUD->DrawRect(Panel,LX-12,LY-12,LW+24,40+FMath::Max(1,FMath::Min(10,GarageCars.Num()))*52.f);
  for(int32 Row=0;Row<10&&First+Row<GarageCars.Num();++Row){
   const int32 I=First+Row;const bool bSel=I==GarageRow;const float Y=LY+Row*52.f;
   FRuptureCarSpec S;Pawn->GetBaseSpec(GarageCars[I],S);const FCarStats St=Stats(ARuptureDrivePawn::ApplyTuningTo(S,TuningFor(GarageCars[I])));
   if(bSel)HUD->DrawRect(FLinearColor(1,.48f,.08f,.22f),LX-12,Y-6,LW+24,48);
   HUD->DrawText(CarLabel(GarageCars[I]),bSel?White:Dim,LX,Y,Small,1.15f);
   const FString Right=GarageTab==2?Money(CarPrice(GarageCars[I])):GarageCars[I]==Car?FString(TEXT("au volant")):FString();
   HUD->DrawText(FString::Printf(TEXT("%s %d   %s"),*St.Class,St.Index,*Right),GarageTab==2&&Save->Money<CarPrice(GarageCars[I])?Bad:Accent,LX,Y+22,Small,1.f);
  }
  if(GarageCars.IsEmpty())HUD->DrawText(GarageTab==2?TEXT("Tu possèdes déjà tout le catalogue"):TEXT("Aucune voiture"),Dim,LX,LY,Small,1.15f);
 }else if(GarageTab==3){
  HUD->DrawRect(Panel,LX-12,LY-12,LW+24,40+5*58.f);
  for(int32 R=0;R<5;++R){
   const bool bSel=R==GarageRow;const float Y=LY+R*58.f;const int32 V=DecorValue(R);
   if(bSel)HUD->DrawRect(FLinearColor(1,.48f,.08f,.22f),LX-12,Y-6,LW+24,54);
   HUD->DrawText(FString(DecorRows[R]).ToUpper(),bSel?White:Dim,LX,Y,Small,1.25f);
   const TCHAR* Value=R==0?Floors[V].Name:R==1?Walls[V].Name:R==2?Neons[V].Name:R==3?Lightings[V]:Turntables[V];
   HUD->DrawText(FString::Printf(TEXT("%s   (%d/%d)"),Value,V+1,DecorCounts[R]),Accent,LX,Y+24,Small,1.05f);
  }
  HUD->DrawText(TEXT("Entrée : changer"),Dim,LX,LY+5*58.f+30,Small,1.05f);
 }else if(GarageTab==4){
  HUD->DrawRect(Panel,LX-12,LY-12,LW+24,40+3*58.f);
  for(int32 R=0;R<3;++R){
   const bool bSel=R==GarageRow;const float Y=LY+R*58.f;
   const int32* V=Save->Upgrades.Find(Car+PaintKeys[R]);const int32 Value=V?FMath::Clamp(*V,0,PaintCounts[R]-1):0;
   if(bSel)HUD->DrawRect(FLinearColor(1,.48f,.08f,.22f),LX-12,Y-6,LW+24,54);
   HUD->DrawText(FString(PaintRows[R]).ToUpper(),bSel?White:Dim,LX,Y,Small,1.25f);
   const TCHAR* Name=R==0?Paints[Value].Name:R==1?Finishes[Value]:Rims[Value].Name;
   if(R!=1&&Value>0){const FLinearColor Swatch=R==0?Paints[Value].Color:Rims[Value].Color;HUD->DrawRect(Swatch,LX+LW-40,Y+4,30,30);}
   HUD->DrawText(FString::Printf(TEXT("%s   (%d/%d)"),Name,Value+1,PaintCounts[R]),Accent,LX,Y+24,Small,1.05f);
  }
  HUD->DrawText(bOwned?TEXT("Entrée : changer  -  gratuit"):TEXT("Voiture d'essai : achète-la pour la peindre"),bOwned?Dim:Bad,LX,LY+3*58.f+30,Small,1.05f);
 }else{
  HUD->DrawRect(Panel,LX-12,LY-12,LW+24,70);
  HUD->DrawText(TEXT("Reprendre la route"),White,LX,LY+6,Big,1.f);
 }
 // Right card: car identity, performance index, stat bars, figures.
 const float RX=W*.66f,RW=W*.3f,RY=130;
 const FCarStats S0=Stats(Now),S1=Stats(Preview);
 const FRuptureCarSpec& Shown=bPreview&&GarageTab!=0?Preview:Now;
 HUD->DrawRect(Panel,RX-14,RY-14,RW+28,470);
 HUD->DrawText(Shown.Name.IsEmpty()?CarLabel(Car):Shown.Name,White,RX,RY,Big,1.1f);
 HUD->DrawText(FString::Printf(TEXT("%d  -  %s"),Shown.Year,*Shown.Engine),Dim,RX,RY+34,Small,1.f);
 const FCarStats& SS=bPreview?S1:S0;
 const FLinearColor ClassColor=SS.Class==TEXT("D")?FLinearColor(.3f,.75f,1,1):SS.Class==TEXT("C")?FLinearColor(1,.85f,.2f,1):SS.Class==TEXT("B")?FLinearColor(1,.55f,.15f,1):SS.Class==TEXT("A")?FLinearColor(1,.25f,.25f,1):FLinearColor(.75f,.35f,1,1);
 HUD->DrawRect(ClassColor,RX,RY+64,56,40);HUD->DrawRect(FLinearColor(.08f,.08f,.1f,1),RX+56,RY+64,84,40);
 HUD->DrawText(SS.Class,FLinearColor::Black,RX+12,RY+70,Big,1.f);
 HUD->DrawText(FString::FromInt(SS.Index),White,RX+70,RY+70,Big,1.f);
 if(bPreview&&S1.Index!=S0.Index)HUD->DrawText(FString::Printf(TEXT("%s%d"),S1.Index>S0.Index?TEXT("+"):TEXT(""),S1.Index-S0.Index),S1.Index>S0.Index?Good:Bad,RX+150,RY+74,Small,1.2f);
 struct FBar{const TCHAR* Label;double A,B;};
 auto Score=[](double V,double Lo,double Hi){return FMath::Clamp((V-Lo)/(Hi-Lo),0.,1.);};
 const FBar Bars[]={
  {TEXT("Vitesse"),Score(S0.Top,150,340),Score(S1.Top,150,340)},
  {TEXT("Accélération"),Score(12.-S0.ZeroTo100,0,9.5),Score(12.-S1.ZeroTo100,0,9.5)},
  {TEXT("Maniabilité"),Score(S0.Handling,.85,1.35),Score(S1.Handling,.85,1.35)},
  {TEXT("Freinage"),Score(S0.Braking,.85,1.55),Score(S1.Braking,.85,1.55)}};
 for(int32 B=0;B<4;++B){
  const float Y=RY+124+B*44.f,BW=RW-130;
  HUD->DrawText(Bars[B].Label,Dim,RX,Y,Small,1.05f);
  HUD->DrawRect(FLinearColor(.15f,.15f,.18f,1),RX+130,Y+6,BW,10);
  const double A=bPreview?Bars[B].B:Bars[B].A,Old=Bars[B].A;
  HUD->DrawRect(White,RX+130,Y+6,BW*float(FMath::Min(A,Old)),10);
  if(bPreview&&A>Old)HUD->DrawRect(Good,RX+130+BW*float(Old),Y+6,BW*float(A-Old),10);
  if(bPreview&&A<Old)HUD->DrawRect(Bad,RX+130+BW*float(A),Y+6,BW*float(Old-A),10);
 }
 const FRuptureCarSpec& F=bPreview?Preview:Now;const FCarStats& FS=bPreview?S1:S0;
 const FString Lines[]={
  FString::Printf(TEXT("Puissance   %d ch     Couple   %d Nm"),FMath::RoundToInt(F.Hp),FMath::RoundToInt(F.TorquePeak)),
  FString::Printf(TEXT("Poids   %d kg     Rapport   %.1f kg/ch"),FMath::RoundToInt(F.MassKg),F.MassKg/FMath::Max(1.,F.Hp)),
  FString::Printf(TEXT("Vmax   %d km/h%s     0-100   %.1f s"),FMath::RoundToInt(FS.Top),F.bLimited?TEXT(" (limitée)"):TEXT(""),FS.ZeroTo100),
  FString::Printf(TEXT("%s   -   %d rapports   -   rupteur %d tr/min"),*F.Drive,F.Ratios.Num(),FMath::RoundToInt(F.Redline))};
 for(int32 L=0;L<4;++L)HUD->DrawText(Lines[L],White,RX,RY+316+L*30.f,Small,1.05f);
 if(NoticeClock>0&&!Notice.IsEmpty()){float TW=0,TH=0;HUD->GetTextSize(Notice,TW,TH,Small,1.3f);HUD->DrawRect(FLinearColor(0,0,0,.75f),(W-TW)*.5f-16,H-150,TW+32,44);HUD->DrawText(Notice,Accent,(W-TW)*.5f,H-140,Small,1.3f);}
 HUD->DrawRect(FLinearColor(0,0,0,.72f),0,H-60,W,60);
 HUD->DrawText(TEXT("Q/D ou ←/→ : onglets     Z/S ou ↑/↓ : choisir     Entrée / E : valider     Retour arrière : retour / sortir"),Dim,W*.04f,H-40,Small,1.1f);
}

// ---------------------------------------------------------------- race traffic
int32 ARuptureCareer::CivilianModel(int32 Seed)const{
 TArray<int32> Pool;
 if(Traffic&&Pawn)for(int32 I=0;I<Traffic->CarNames.Num();++I)if(!Pawn->GetCarCatalog().Contains(Traffic->CarNames[I]))Pool.Add(I);
 return Pool.Num()>0?Pool[FMath::Abs(Seed)%Pool.Num()]:0;
}
void ARuptureCareer::SpawnCivilians(){
 const FEvent& E=Events[ActiveEvent];
 const int32 N=FMath::Clamp(int32(E.Length/45000.f)+4,4,12);
 FActorSpawnParameters SP;SP.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 for(int32 I=0;I<N;++I){
  FCivilian C;C.bOncoming=I%2==1;
  C.S=FMath::Clamp(FMath::Lerp(25000.f,E.Length-5000.f,(I+.5f)/N)+FMath::FRandRange(-6000.f,6000.f),15000.f,FMath::Max(15000.f,E.Length-3000.f));
  C.Cruise=FMath::FRandRange(45.f,75.f)/.036f;C.Speed=C.Cruise;C.Lateral=C.bOncoming?-230.f:230.f;
  FVector T;FVector P=PathAt(E,C.S,&T)+FVector::CrossProduct(FVector::UpVector,T).GetSafeNormal()*C.Lateral;GroundAt(P,Pawn);C.Z=P.Z;
  ARuptureRivalCar* Car=GetWorld()->SpawnActor<ARuptureRivalCar>(ARuptureRivalCar::StaticClass(),P+FVector(0,0,60),FRotator(0,T.Rotation().Yaw+(C.bOncoming?180.f:0.f),0),SP);
  if(!Car)continue;
  Car->SetModel(Traffic->GetModel(CivilianModel(I*7+ActiveEvent)),Traffic->ModelYawOffset);
  C.Actor=Car;Spawned.Add(Car);Civilians.Add(C);
 }
}
void ARuptureCareer::TickCivilians(float Dt,const FEvent& E){
 const FVector PP=Pawn->GetActorLocation();
 for(FCivilian& C:Civilians){
  ARuptureRivalCar* Car=C.Actor.Get();if(!Car)continue;
  const float Dir=C.bOncoming?-1.f:1.f;
  if(C.Stunned>0){C.Stunned-=Dt;C.Speed=FMath::Max(0.f,C.Speed-Dt*900.f);}
  else{
   float Want=C.Cruise;
   // Drivers brake for whatever is in front of them in their lane.
   auto Blocked=[&](float OtherS,float OtherLateral){const float Gap=(OtherS-C.S)*Dir;return Gap>0&&Gap<1800.f&&FMath::Abs(OtherLateral-C.Lateral)<240.f?Gap:-1.f;};
   float Gap=Blocked(PlayerS,PlayerLateral);
   for(const FOpponent& O:Opponents){const float G=Blocked(O.S,O.Lateral);if(G>0)Gap=Gap>0?FMath::Min(Gap,G):G;}
   if(Gap>0)Want=FMath::Min(Want,FMath::Max(0.f,(Gap-500.f)/1300.f)*C.Cruise);
   C.Speed=FMath::FInterpConstantTo(C.Speed,Want,Dt,Want<C.Speed?800.f:250.f);
  }
  C.S+=Dir*C.Speed*Dt;
  // Recycle cars left behind: they reappear 500-900 m ahead of the player.
  if((C.bOncoming?C.S<PlayerS-6000.f:C.S<PlayerS-25000.f)||C.S<500.f||C.S>E.Length-500.f){
   const float Ahead=PlayerS+FMath::FRandRange(50000.f,90000.f);
   if(Ahead<E.Length-3000.f){C.S=Ahead;C.Stunned=0;C.Speed=C.Cruise;}
   else{Car->SetActorHiddenInGame(true);Car->SetActorEnableCollision(false);continue;}
  }
  FVector T;FVector P=PathAt(E,C.S,&T)+FVector::CrossProduct(FVector::UpVector,T).GetSafeNormal()*C.Lateral;
  if(FVector::DistSquared2D(P,PP)<FMath::Square(150000.f)){
   FVector G=P;if(GroundAt(G,Car))C.Z=FMath::FInterpTo(C.Z,float(G.Z),Dt,10.f);
  }else C.Z=float(P.Z);
  P.Z=C.Z+60.f;
  // Hit by the player: the car stops for a few seconds.
  if(FVector::Dist(P,PP)<380.f&&Pawn->SpeedKmh()>25.f&&C.Stunned<=0)C.Stunned=4.f;
  Car->SetActorLocationAndRotation(P,FRotator(0,T.Rotation().Yaw+(C.bOncoming?180.f:0.f),0));
 }
}

void ARuptureCareer::ApplyCarPaint(){
 if(!Pawn||!Save)return;
 LastPaintedCar=Pawn->GetCarIndex();
 const FString Car=CurrentCarName();
 auto Get=[&](int32 Row){const int32* V=Save->Upgrades.Find(Car+PaintKeys[Row]);return V?FMath::Clamp(*V,0,PaintCounts[Row]-1):0;};
 const int32 Paint=Get(0),Finish=Get(1),Rim=Get(2);
 const FLinearColor Body=Paints[Paint].Color;
 Pawn->SetPaint(Paint>0,Body,Finish,Rim>0,Rim==7?(Paint>0?Body:FLinearColor(.5f,.5f,.5f)):Rims[Rim].Color);
}
