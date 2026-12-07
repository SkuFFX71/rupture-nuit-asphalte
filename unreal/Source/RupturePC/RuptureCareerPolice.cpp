// Police pursuits (NFS Most Wanted style): patrols, heat levels, bounty, roadblocks,
// spike strips, busted and escape. Part of ARuptureCareer.
#include "RuptureCareer.h"
#include "RuptureDrive.h"
#include "RuptureRegion.h"
#include "RuptureAudio.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/Canvas.h"
#include "GameFramework/HUD.h"

namespace {
constexpr float TrailStep=800.f;      // cm between trail points
constexpr int32 MaxTrail=4000;
FString Euros(int32 V){return FString::Printf(TEXT("%d €"),V);}
}

void ARuptureRivalCar::MakePolice(UStaticMesh* Cube,UMaterialInterface* Base,UTexture* White){
 const FLinearColor Livery(.92f,.93f,.95f);
 RupturePaintMesh(Visual,White,&Livery,0,nullptr);
 if(Cube){
  UStaticMeshComponent* Bar=NewObject<UStaticMeshComponent>(this);
  Bar->SetupAttachment(Body);Bar->SetStaticMesh(Cube);Bar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  Bar->SetRelativeLocation(FVector(-15,0,88));Bar->SetRelativeScale3D(FVector(.3f,1.25f,.1f));
  if(Base){UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Base,Bar);M->SetVectorParameterValue(TEXT("Color"),FLinearColor(.04f,.18f,1));Bar->SetMaterial(0,M);}
  Bar->RegisterComponent();
 }
 Flash=NewObject<UPointLightComponent>(this);
 Flash->SetupAttachment(Body);Flash->SetRelativeLocation(FVector(-15,0,110));
 Flash->SetMobility(EComponentMobility::Movable);Flash->SetIntensityUnits(ELightUnits::Lumens);Flash->SetIntensity(0.f);
 Flash->SetAttenuationRadius(2600.f);Flash->SetLightColor(FLinearColor(.1f,.3f,1));Flash->SetCastShadows(false);
 Flash->RegisterComponent();
 URuptureSynth* Synth=nullptr;SirenAudio=RuptureMakeSynthSound(this,URuptureSynth::Siren,true,Synth);SirenSynth=Synth;
}
void ARuptureRivalCar::SetSiren(bool bOn,float Dt){
 FlashClock+=Dt;
 // Double blue flash, like French police light bars.
 const float T=FMath::Fmod(FlashClock,.7f);
 if(Flash)Flash->SetIntensity(bOn&&(T<.08f||(T>.16f&&T<.24f))?80000.f:0.f);
 if(SirenSynth)SirenSynth->Volume=bOn?.6f:0.f;
}

ARuptureRivalCar* ARuptureCareer::SpawnCop(const FVector& Where,float Yaw){
 if(!Pawn||!Traffic)return nullptr;
 FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 ARuptureRivalCar* Car=GetWorld()->SpawnActor<ARuptureRivalCar>(ARuptureRivalCar::StaticClass(),Where,FRotator(0,Yaw,0),P);
 if(!Car)return nullptr;
 // The family saloon of the traffic library, in police livery.
 int32 Model=CarIndexByName(TEXT("family-sedan-lod2"));if(Model==INDEX_NONE)Model=CivilianModel(3);
 Car->SetModel(Traffic->GetModel(Model),Traffic->ModelYawOffset);
 Car->MakePolice(Pawn->GetCubeMesh(),Pawn->GetBeaconMaterial(),Pawn->GetWhiteTexture());
 return Car;
}

void ARuptureCareer::StartPursuit(){
 if(Heat>0)return;
 Heat=1;PursuitTime=Bounty=BustClock=EvadeClock=0;RoadblockClock=20.f;
 Trail.Reset();Trail.Add(Pawn->PlayerLocation()-FVector(0,0,13));
 for(FCop& C:Cops)C.bPatrol=false;
 bBoardOpen=false;
 SetNotice(TEXT("POURSUITE ! Sème la police"),3.f);
 Say(TEXT("Radio police"),&PoliceLines);
}

void ARuptureCareer::ClearPolice(){
 for(FCop& C:Cops)if(C.Actor.IsValid())C.Actor->Destroy();
 Cops.Reset();
 for(AActor* A:PoliceProps)if(A)A->Destroy();
 PoliceProps.Reset();bSpikes=false;
 Heat=0;Trail.Reset();BustClock=EvadeClock=0;
}

void ARuptureCareer::EndPursuit(bool bBusted){
 if(!Save)return;
 const int32 Level=Heat;
 if(bBusted){
  const int32 Fine=FMath::Min(Save->Money,500*Level+FMath::RoundToInt(Bounty*.25f));
  Save->Money-=Fine;
  PursuitResult=FString::Printf(TEXT("ARRÊTÉ  -  amende %s"),*Euros(Fine));
  ClearPolice();WriteSave();
  BeginStory({{TEXT("Police"),FString::Printf(TEXT("Contrôle terminé. Amende de %s, et on ne veut plus te revoir."),*Euros(Fine))}});
 }else{
  const int32 Gain=FMath::RoundToInt(Bounty);
  Save->Reputation+=Gain;Save->Money+=Gain/5;
  PursuitResult=FString::Printf(TEXT("SEMÉS !  +%d réputation  +%s"),Gain,*Euros(Gain/5));
  ClearPolice();WriteSave();
  RefreshStarts();
 }
 PursuitResultClock=5.f;
}

void ARuptureCareer::SpawnRoadblock(){
 const FVector Velocity=Pawn->GetVelocity();
 const FVector Fwd=(Velocity.Size2D()>300.?Velocity:Pawn->GetActorForwardVector()).GetSafeNormal2D();
 const FVector Right=FVector::CrossProduct(FVector::UpVector,Fwd);
 FVector Centre=Pawn->GetActorLocation()+Fwd*35000.f;
 if(!Region||!Region->IsPositionStreamed(Centre)||!GroundAt(Centre,Pawn))return;
 const float Yaw=Fwd.Rotation().Yaw+90.f;
 // Two cruisers across the road; a narrow gap is left on one side.
 const float Gap=FMath::RandBool()?1.f:-1.f;
 for(int32 I=0;I<2;++I){
  FVector P=Centre+Right*(Gap*120.f+(I==0?-1.f:1.f)*230.f);GroundAt(P,Pawn);
  if(ARuptureRivalCar* Car=SpawnCop(P+FVector(0,0,60),Yaw))PoliceProps.Add(Car);
 }
 if(Heat>=4){
  // Spike strip 25 m before the roadblock.
  FVector S=Centre-Fwd*2500.f;GroundAt(S,Pawn);
  FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  if(ARuptureBeacon* Strip=GetWorld()->SpawnActor<ARuptureBeacon>(ARuptureBeacon::StaticClass(),S+FVector(0,0,4),FRotator(0,Fwd.Rotation().Yaw,0),P)){
   Strip->SetupBox(Pawn->GetCubeMesh(),Pawn->GetBeaconMaterial(),FLinearColor(.9f,.75f,.05f),FVector(.6f,7.f,.08f));
   PoliceProps.Add(Strip);
  }
  SpikeA=S-Right*350.f;SpikeB=S+Right*350.f;bSpikes=true;
 }
 SetNotice(Heat>=4?TEXT("Barrage et herse droit devant !"):TEXT("Barrage de police droit devant !"),3.f);
}

void ARuptureCareer::TickPolice(float Dt){
 if(!Pawn||!Region||Pawn->IsLoading()||Pawn->IsInShowroom())return;
 // On foot, the police goes after the walker, not the parked car.
 const FVector PP=Pawn->PlayerLocation();
 const float PlayerKmh=Pawn->PlayerKmh();
 ImpactCooldown-=Dt;if(PursuitResultClock>0)PursuitResultClock-=Dt;

 // ---- Patrols (no pursuit): two cruisers on the nearby roads.
 if(Heat==0){
  PatrolClock-=Dt;
  int32 Patrols=0;for(const FCop& C:Cops)if(C.Actor.IsValid())++Patrols;
  if(Patrols<2&&PatrolClock<=0){
   PatrolClock=6.f;
   TArray<FRupturePath> Paths;Region->GetNearbyTrafficPaths(PP,false,Paths);
   Paths.RemoveAll([&](const FRupturePath& P){const double D=P.Points.Num()>1?FVector::Dist2D(P.Points[0],PP):0.;return D<40000.||D>150000.;});
   if(Paths.Num()>0){
    const FRupturePath& Route=Paths[FMath::RandRange(0,Paths.Num()-1)];
    FVector Start=Route.Points[0];
    if(GroundAt(Start,Pawn))if(ARuptureRivalCar* Car=SpawnCop(Start+FVector(0,0,60),(Route.Points[1]-Route.Points[0]).Rotation().Yaw)){
     FCop C;C.Actor=Car;C.Route=Route;C.bPatrol=true;C.Z=Start.Z;C.Speed=1300.f;Cops.Add(C);
    }
   }
  }
 }

 // ---- Pursuit bookkeeping.
 if(Heat>0){
  // Heat only builds while the police is on you (closer than 150 m), one star per minute.
  if(EvadeClock<=0.f)PursuitTime+=Dt;
  Bounty+=Dt*35.f*Heat;
  const int32 Wanted=FMath::Clamp(1+FMath::FloorToInt(PursuitTime/60.f),1,5);
  if(Wanted>Heat){Heat=Wanted;SetNotice(FString::Printf(TEXT("Niveau de recherche %d"),Heat),2.5f);}
  if(Trail.Num()==0||FVector::Dist(Trail.Last(),PP-FVector(0,0,13))>TrailStep){
   Trail.Add(PP-FVector(0,0,13));
   if(Trail.Num()>MaxTrail)Trail.RemoveAt(0,Trail.Num()-MaxTrail);
  }
  // Reinforcements arrive along the player's path, 250 m behind.
  int32 Active=0;for(const FCop& C:Cops)if(C.Actor.IsValid()&&C.Stunned<=0)++Active;
  const int32 Units=FMath::Min(2+Heat,6);
  // No reinforcements once the player is getting away.
  if(Active<Units&&EvadeClock<=0.f&&Trail.Num()>40&&FMath::FRand()<Dt*.35f){
   const int32 I=FMath::Max(0,Trail.Num()-32);
   if(ARuptureRivalCar* Car=SpawnCop(Trail[I],(Trail[FMath::Min(I+1,Trail.Num()-1)]-Trail[I]).Rotation().Yaw)){
    FCop C;C.Actor=Car;C.bPatrol=false;C.Trail=float(I);C.Z=Trail[I].Z;C.Speed=PlayerKmh/.036f;C.Lateral=(Cops.Num()%2?1.f:-1.f)*150.f;Cops.Add(C);
   }
  }
  RoadblockClock-=Dt;
  if(Heat>=3&&RoadblockClock<=0&&PoliceProps.Num()==0){RoadblockClock=50.f;SpawnRoadblock();}
 }

 // ---- Move every cruiser.
 float Nearest=TNumericLimits<float>::Max();
 for(int32 Index=0;Index<Cops.Num();++Index){
  FCop& C=Cops[Index];
  ARuptureRivalCar* Car=C.Actor.Get();if(!Car)continue;
  FVector Pos=Car->GetActorLocation();
  const float Dist=FVector::Dist2D(Pos,PP);
  if(C.bPatrol){
   Car->SetSiren(false,Dt);
   if(Dist>250000.f||C.Segment+1>=C.Route.Points.Num()){Car->Destroy();continue;}
   // Drive the route at town speed.
   const FVector A=C.Route.Points[C.Segment],B=C.Route.Points[C.Segment+1];const float L=FMath::Max(1.f,float(FVector::Dist2D(A,B)));
   C.Along+=C.Speed*Dt;
   if(C.Along>=L){C.Along-=L;++C.Segment;continue;}
   FVector P=FMath::Lerp(A,B,C.Along/L);
   if(GroundAt(P,Car))C.Z=FMath::FInterpTo(C.Z,float(P.Z),Dt,8.f);
   P.Z=C.Z+60.f;
   Car->SetActorLocationAndRotation(P,FMath::RInterpTo(Car->GetActorRotation(),FRotator(0,(B-A).Rotation().Yaw,0),Dt,6.f));
   // Spotted: speeding close to a patrol, or hitting it.
   if(Dist<4500.f&&(PlayerKmh>100.f||(Dist<600.f&&PlayerKmh>25.f))){StartPursuit();}
   continue;
  }
  Car->SetSiren(true,Dt);
  if(C.Stunned>0){C.Stunned-=Dt;C.Speed=FMath::Max(0.f,C.Speed-Dt*1500.f);}
  const float MaxSpeed=(150.f+18.f*Heat)/.036f;
  const bool bDirect=Dist<12000.f||Trail.Num()<3||C.Trail>=Trail.Num()-3;
  FVector Goal;
  if(bDirect){
   // Close: box the player in, beside and behind.
   const FVector Fwd=Pawn->GetActorForwardVector().GetSafeNormal2D(),Right=FVector::CrossProduct(FVector::UpVector,Fwd);
   Goal=PP+Right*(Index%2?260.f:-260.f)-Fwd*(Dist>2500.f?300.f:120.f);
   const float Want=C.Stunned>0?0.f:FMath::Min(MaxSpeed,PlayerKmh/.036f*1.08f+(Dist>2500.f?900.f:200.f));
   C.Speed=FMath::FInterpConstantTo(C.Speed,Want,Dt,900.f);
   const FVector Dir=(Goal-Pos).GetSafeNormal2D();
   FVector P=Pos+Dir*C.Speed*Dt;
   if(GroundAt(P,Car))C.Z=FMath::FInterpTo(C.Z,float(P.Z),Dt,8.f);
   P.Z=C.Z+60.f;
   FHitResult Hit;
   Car->SetActorLocationAndRotation(P,FMath::RInterpTo(Car->GetActorRotation(),FRotator(0,Dir.Rotation().Yaw,0),Dt,5.f),true,&Hit);
   if(Hit.bBlockingHit)C.Speed*=.6f;
   // Re-attach to the trail from the closest point if the player gets away.
   if(Dist>12000.f&&Trail.Num()>3){
    int32 Best=0;float BestD=TNumericLimits<float>::Max();
    for(int32 I=FMath::Max(0,Trail.Num()-200);I<Trail.Num();++I){const float D=FVector::DistSquared2D(Trail[I],Pos);if(D<BestD){BestD=D;Best=I;}}
    C.Trail=float(Best);
   }
  }else{
   // Far: follow the exact path the player drove. They close in on a slow driver,
   // but a player flat out stays ahead and can get away.
   const float Want=C.Stunned>0?0.f:FMath::Min(MaxSpeed,PlayerKmh/.036f*.92f+400.f);
   C.Speed=FMath::FInterpConstantTo(C.Speed,Want,Dt,700.f);
   float Move=C.Speed*Dt;
   while(Move>0&&C.Trail<Trail.Num()-1){
    const int32 I=FMath::FloorToInt(C.Trail);const float L=FMath::Max(1.f,float(FVector::Dist(Trail[I],Trail[I+1])));
    const float Left=(1.f-(C.Trail-I))*L;
    if(Move>=Left){C.Trail=float(I+1);Move-=Left;}else{C.Trail+=Move/L;Move=0;}
   }
   const int32 I=FMath::Min(FMath::FloorToInt(C.Trail),Trail.Num()-2);const float T=C.Trail-I;
   const FVector Dir=(Trail[I+1]-Trail[I]).GetSafeNormal2D();
   FVector P=FMath::Lerp(Trail[I],Trail[I+1],T)+FVector::CrossProduct(FVector::UpVector,Dir)*C.Lateral;
   Car->SetActorLocationAndRotation(P,FMath::RInterpTo(Car->GetActorRotation(),FRotator(0,Dir.Rotation().Yaw,0),Dt,6.f));
   C.Z=P.Z-60.f;
  }
  // Ramming a cruiser hard takes it out for a while and raises the bounty.
  if(Dist<420.f&&PlayerKmh>65.f&&C.Stunned<=0&&ImpactCooldown<=0){
   C.Stunned=8.f;Bounty+=750.f;ImpactCooldown=1.f;PursuitTime+=4.f;
   SetNotice(TEXT("Voiture de police neutralisée  +750"),2.f);
  }
  if(C.Stunned<=0)Nearest=FMath::Min(Nearest,Dist);
 }
 Cops.RemoveAll([](const FCop& C){return !C.Actor.IsValid();});
 for(AActor* A:PoliceProps)if(ARuptureRivalCar* Car=Cast<ARuptureRivalCar>(A))Car->SetSiren(true,Dt);
 if(Heat==0)return;

 // ---- Spike strip, roadblock clean-up.
 if(bSpikes&&!Pawn->HasFlatTyres()){
  const FVector P2(PP.X,PP.Y,0),A(SpikeA.X,SpikeA.Y,0),B(SpikeB.X,SpikeB.Y,0);
  if(FMath::PointDistToSegment(P2,A,B)<140.f){Pawn->SetFlatTyres(true);SetNotice(TEXT("Pneus crevés ! Passe au garage pour les changer"),4.f);}
 }
 if(PoliceProps.Num()>0&&FVector::Dist2D(PoliceProps[0]->GetActorLocation(),PP)>60000.f&&RoadblockClock<35.f){
  for(AActor* A:PoliceProps)if(A)A->Destroy();
  PoliceProps.Reset();bSpikes=false;
 }

 // ---- Busted / escaped.
 if(PlayerKmh<12.f&&Nearest<900.f)BustClock+=Dt;else BustClock=FMath::Max(0.f,BustClock-Dt*1.5f);
 if(BustClock>=3.5f){EndPursuit(true);return;}
 // Escape: no working cruiser within 150 m for 6 s (+1.5 s per star); the bar drains slowly if one comes back.
 if(Nearest>15000.f)EvadeClock+=Dt;else EvadeClock=FMath::Max(0.f,EvadeClock-Dt*2.f);
 if(EvadeClock>=EvadeTarget())EndPursuit(false);
}

void ARuptureCareer::DrawPolice(AHUD* HUD,UCanvas* Canvas){
 UFont* Big=GEngine->GetLargeFont();UFont* Small=GEngine->GetSmallFont();
 const float W=Canvas->ClipX,H=Canvas->ClipY;
 if(PursuitResultClock>0&&!PursuitResult.IsEmpty()){
  float TW=0,TH=0;HUD->GetTextSize(PursuitResult,TW,TH,Big,1.6f);
  HUD->DrawRect(FLinearColor(0,0,0,.7f),(W-TW)*.5f-24,H*.3f-12,TW+48,TH+24);
  HUD->DrawText(PursuitResult,PursuitResult.StartsWith(TEXT("SEM"))?FLinearColor(.35f,1,.5f,1):FLinearColor(1,.3f,.25f,1),(W-TW)*.5f,H*.3f,Big,1.6f);
 }
 if(Heat==0)return;
 const float PW=420,X=(W-PW)*.5f,Y=18;
 HUD->DrawRect(FLinearColor(0,0,0,.72f),X,Y,PW,112);
 // Blue/red flashing border.
 const bool bBlue=FMath::Fmod(PursuitTime,.6f)<.3f;
 HUD->DrawRect(bBlue?FLinearColor(.1f,.3f,1,1):FLinearColor(1,.1f,.1f,1),X,Y,PW,4);
 FString Stars;for(int32 I=0;I<5;++I)Stars+=I<Heat?TEXT("★"):TEXT("☆");
 HUD->DrawText(TEXT("POURSUITE"),FLinearColor::White,X+16,Y+12,Big,1.1f);
 HUD->DrawText(Stars,FLinearColor(1,.8f,.2f,1),X+PW-150,Y+12,Big,1.1f);
 int32 Units=0;for(const FCop& C:Cops)if(C.Actor.IsValid()&&!C.bPatrol)++Units;
 HUD->DrawText(FString::Printf(TEXT("Prime %d   -   %d unités   -   %02d:%02d"),FMath::RoundToInt(Bounty),Units,FMath::FloorToInt(PursuitTime/60),FMath::FloorToInt(FMath::Fmod(PursuitTime,60.f))),FLinearColor(.8f,.85f,.9f,1),X+16,Y+46,Small,1.1f);
 if(BustClock>0){
  HUD->DrawText(TEXT("ARRESTATION"),FLinearColor(1,.3f,.25f,1),X+16,Y+74,Small,1.f);
  HUD->DrawRect(FLinearColor(.2f,.05f,.05f,1),X+130,Y+80,PW-150,10);HUD->DrawRect(FLinearColor(1,.25f,.2f,1),X+130,Y+80,(PW-150)*FMath::Min(1.f,BustClock/3.5f),10);
 }else if(EvadeClock>0){
  HUD->DrawText(TEXT("FUITE"),FLinearColor(.35f,1,.5f,1),X+16,Y+74,Small,1.f);
  HUD->DrawRect(FLinearColor(.05f,.2f,.08f,1),X+130,Y+80,PW-150,10);HUD->DrawRect(FLinearColor(.35f,1,.5f,1),X+130,Y+80,(PW-150)*FMath::Min(1.f,EvadeClock/EvadeTarget()),10);
 }
}

// ---------------------------------------------------------------- street gameplay
int32 ARuptureCareer::GetMoney()const{return Save?Save->Money:0;}
void ARuptureCareer::AddMoney(int32 Amount){
 if(!Save)return;
 Save->Money=FMath::Max(0,Save->Money+Amount);WriteSave();
}
void ARuptureCareer::ReportCrime(int32 Stars,const FString& Why){
 if(!Pawn||!Save||Phase==EPhase::Loading||Pawn->IsLoading())return;
 Stars=FMath::Clamp(Stars,1,5);
 const bool bNew=Heat==0;
 if(bNew)StartPursuit();
 if(Stars>Heat){Heat=Stars;PursuitTime=FMath::Max(PursuitTime,(Heat-1)*60.f);}
 // A new crime resets the escape and adds to the bounty.
 EvadeClock=0.f;Bounty+=250.f*Stars;
 SetNotice(FString::Printf(TEXT("%s  -  recherché niveau %d"),*Why,Heat),3.f);
 UE_LOG(LogTemp,Display,TEXT("Rupture: crime '%s', wanted level %d"),*Why,Heat);
}
float ARuptureCareer::NearestCopCm(const FVector& Where)const{
 float Best=TNumericLimits<float>::Max();
 for(const FCop& C:Cops)if(C.Actor.IsValid())Best=FMath::Min(Best,float(FVector::Dist2D(C.Actor->GetActorLocation(),Where)));
 for(const AActor* A:PoliceProps)if(A&&A->IsA<ARuptureRivalCar>())Best=FMath::Min(Best,float(FVector::Dist2D(A->GetActorLocation(),Where)));
 return Best;
}
bool ARuptureCareer::ShootCop(const FVector& Start,const FVector& End,int32 Damage,FVector& OutHit){
 FCop* Best=nullptr;float BestT=TNumericLimits<float>::Max();
 for(FCop& C:Cops){
  const ARuptureRivalCar* Car=C.Actor.Get();if(!Car)continue;
  const FVector Centre=Car->GetActorLocation();
  const FVector OnRay=FMath::ClosestPointOnSegment(Centre,Start,End);
  if(FVector::Dist(OnRay,Centre)>240.f)continue;
  const float T=FVector::Dist(Start,OnRay);if(T<BestT){BestT=T;Best=&C;OutHit=OnRay;}
 }
 if(!Best)return false;
 // Enough hits put the car out of action for a while.
 Best->Stunned=FMath::Max(Best->Stunned,float(Damage)*.3f);Bounty+=150.f;
 if(Best->bPatrol){Best->bPatrol=false;}
 return true;
}
