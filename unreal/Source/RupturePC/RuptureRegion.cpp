#include "RuptureRegion.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Async/Async.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Compression.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Math/RandomStream.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Algo/Reverse.h"
#include "RuptureDrive.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/Info.h"
#include "GameFramework/Controller.h"

namespace {
constexpr int32 Grid=64,Side=65;
constexpr double Cell=62.5,RegionChunkSizeMetres=4000.;
const FName DriveSurfaceTag(TEXT("RuptureDriveSurface"));
const FName RoadSurfaceTag(TEXT("RuptureRoad"));
bool IsDriveSurface(const UPrimitiveComponent* Component){
 if(!Component)return false;
 if(Component->ComponentHasTag(DriveSurfaceTag))return true;
 // Published maps also contain these imported meshes from before surface tags were added.
 const auto* Static=Cast<UStaticMeshComponent>(Component);
 const UStaticMesh* Mesh=Static?Static->GetStaticMesh():nullptr;
 return Mesh&&(Mesh->GetName().StartsWith(TEXT("terrain_"))||Mesh->GetName().StartsWith(TEXT("roads_")));
}
struct FSection {
 TArray<FVector> V,N;
 TArray<int32> I;
 TArray<FVector2D> UV;
 TArray<FLinearColor> Color;
 TArray<FProcMeshTangent> T;
 void Vertex(const FVector& P,const FVector& Normal,const FVector2D& Tex){
  V.Add(P);N.Add(Normal);UV.Add(Tex);Color.Add(FLinearColor::White);
 }
 void Face(int32 A,int32 B,int32 C,const FVector& Normal){
  const FVector Cross=FVector::CrossProduct(V[B]-V[A],V[C]-V[A]);
  if(Cross.SizeSquared()<.00001)return;
  // Unreal render winding is clockwise; normals are explicit.
  if(FVector::DotProduct(Cross,Normal)>0)Swap(B,C);
  I.Append({A,B,C});
 }
 void Polygon(const TArray<FVector>& P,const FVector& Normal,const TArray<FVector2D>& Tex){
  if(P.Num()<3||P.Num()!=Tex.Num())return;
  const int32 Base=V.Num();
  for(int32 J=0;J<P.Num();++J)Vertex(P[J],Normal,Tex[J]);
  for(int32 J=1;J+1<P.Num();++J)Face(Base,Base+J,Base+J+1,Normal);
 }
};
struct FReader{
 const TArray<uint8>& B;int32 At=0;bool Ok=true;
 uint32 Read(int32 Size){
  if(!Ok||At<0||Size<1||Size>4||At>B.Num()-Size){Ok=false;return 0;}
  uint32 V=0;for(int32 J=0;J<Size;++J)V|=uint32(B[At++])<<(8*J);return V;
 }
};
struct FCoordinates{
 FVector E,N;double H0;
 FVector Point(const FVector& P)const{return (E*P.X+N*P.Y+FVector::UpVector*(P.Z-H0))*100.;}
 FVector Normal(const FVector& P)const{return (E*P.X+N*P.Y+FVector::UpVector*P.Z).GetSafeNormal();}
};
double Height(const TArray<int16>& H,double X,double Y){
 const double DX=FMath::Clamp(X/Cell,0.,64.),DY=FMath::Clamp(Y/Cell,0.,64.);
 const int32 I=FMath::Min(63,FMath::FloorToInt(DX)),J=FMath::Min(63,FMath::FloorToInt(DY)),K=J*Side+I;
 const double U=DX-I,W=DY-J,A=H[K],B=H[K+1],C=H[K+Side],D=H[K+Side+1];
 return .1*(U+W<=1?A*(1-U-W)+B*U+C*W:D*(U+W-1)+B*(1-W)+C*(1-U));
}
template<typename Fn>void Clip(TArray<FVector>& Poly,Fn Distance){
 if(Poly.IsEmpty())return;
 TArray<FVector> Out;Out.Reserve(Poly.Num()+2);
 FVector A=Poly.Last();double DA=Distance(A);
 for(const FVector& B:Poly){
  double DB=Distance(B);if((DA>=0)!=(DB>=0))Out.Add(FMath::Lerp(A,B,DA/(DA-DB)));
  if(DB>=0)Out.Add(B);A=B;DA=DB;
 }
 Poly=MoveTemp(Out);
}
void EmitRoad(FSection& S,TArray<FVector> P,const FCoordinates& Co,const FVector& Along,const FVector& Across,const FVector& A,double Len,double Half,double Overlap,double Lift=.10){
 Clip(P,[&](const FVector& V){return FVector::DotProduct(V-A,Along)+Overlap;});
 Clip(P,[&](const FVector& V){return Len+Overlap-FVector::DotProduct(V-A,Along);});
 Clip(P,[&](const FVector& V){return FVector::DotProduct(V-A,Across)+Half;});
 Clip(P,[&](const FVector& V){return Half-FVector::DotProduct(V-A,Across);});
 if(P.Num()<3)return;
 FVector Normal=FVector::CrossProduct(P[1]-P[0],P.Last()-P[0]).GetSafeNormal();if(Normal.Z<0)Normal=-Normal;if(Normal.Z<.1)Normal=FVector::UpVector;
 TArray<FVector2D> UV;for(FVector& V:P){UV.Add(FVector2D(V.X*.5,-V.Y*.5));V.Z+=Lift;V=Co.Point(V);}
 S.Polygon(P,Co.Normal(Normal),UV);
}
}
// Vegetation placed on the worker thread: chunk-local Unreal position, yaw, scale.
struct FRuptureFlora{FVector P;float Yaw=0,Scale=1;uint8 Kind=0;uint16 Variant=0;};
// A window or door on a building wall: centre, outward normal, horizontal direction (Unreal units).
struct FRuptureFacade{FVector C,N,U;float W=100,H=120;bool bDoor=false;};
// Yard and site props built on the game thread: pools, mobile homes, caravans, vans (metres, chunk-local).
struct FRuptureProp{uint8 Kind=0;double X=0,Y=0,Yaw=0;};
struct FRuptureRegionData{
 FSection Ground,Road,Gravel,Walls,Roof,Marks,RaisedRoad,Ditch,Island;
 // Land use from the .land file: real woods (8 m cells) and declared crops (RPG, 4 m cells), rows south to north.
 TArray<uint8> Forest,Crop,CropAngle;
 TArray<int16> Heights;
 TMap<int32,FSection> Fields;
 TArray<FRuptureProp> Props;
 TArray<FRuptureFlora> Flora;
 TArray<FRuptureFacade> Facades;
 TArray<FRuptureMapSegment> Map;
};
namespace {
// Kevin's place, 3 rue de Boullerand (BFC metres, from the IGN aerial photo): the pool in the yard and the
// mobile home at the back of the yard. The wood across the street is drawn denser around it.
const FVector2D BoullerandHome(3416.,-41873.);
const FVector2D BoullerandPool(3416.2,-41873.3),BoullerandMobileHome(3433.3,-41892.9);
// Travellers' sites (aires d'accueil des gens du voyage), approximate: the caravans settle on free ground nearby.
const FVector2D CaravanSites[]={FVector2D(-8368,-34072),FVector2D(-5354,-37278),FVector2D(18951,-52089)};
bool LoadLand(const FString& File,FRuptureRegionData& D){
 TArray<uint8> Encoded;if(!FFileHelper::LoadFileToArray(Encoded,*File)||Encoded.Num()<8)return false;
 uint32 Size=0;for(int J=0;J<4;++J)Size|=uint32(Encoded[J])<<(8*J);
 if(Size<8+250000||Size>8*1024*1024)return false;
 TArray<uint8> B;B.SetNumUninitialized(Size);
 if(!FCompression::UncompressMemory(NAME_Zlib,B.GetData(),Size,Encoded.GetData()+4,Encoded.Num()-4))return false;
 if(B[0]!='L'||B[1]!='N'||B[2]!='D'||B[3]!='1')return false;
 const uint32 Flags=B[4]|(B[5]<<8);
 D.Forest.Append(B.GetData()+8,250000);
 if((Flags&2)&&Size>=8+250000+2000000){D.Crop.Append(B.GetData()+8+250000,1000000);D.CropAngle.Append(B.GetData()+8+1250000,1000000);}
 return true;
}
// Box from its centre (metres, z at its base), half sizes along its own axes and yaw (degrees).
// Coordinates are east/north metres; Offset is along the box's own length/width axes.
void PropBox(FSection& S,const FCoordinates& Co,const FVector& Base,double Yaw,const FVector& Offset,const FVector& Half){
 const double R=FMath::DegreesToRadians(Yaw);const FVector U(FMath::Cos(R),FMath::Sin(R),0),V(-U.Y,U.X,0);
 const FVector O=Base+U*Offset.X+V*Offset.Y+FVector(0,0,Offset.Z);
 const FVector X=U*Half.X,Y=V*Half.Y,Z(0,0,Half.Z*2);
 const FVector C[8]={O-X-Y,O+X-Y,O+X+Y,O-X+Y,O-X-Y+Z,O+X-Y+Z,O+X+Y+Z,O-X+Y+Z};
 auto Q=[&](int a,int b,int c,int d,const FVector& N){S.Polygon({Co.Point(C[a]),Co.Point(C[b]),Co.Point(C[c]),Co.Point(C[d])},Co.Normal(N),{FVector2D(0,0),FVector2D(1,0),FVector2D(1,1),FVector2D(0,1)});};
 Q(4,5,6,7,FVector::UpVector);Q(0,3,2,1,-FVector::UpVector);Q(0,1,5,4,-V);Q(2,3,7,6,V);Q(1,2,6,5,U);Q(3,0,4,7,-U);
}
TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe> BuildChunk(const FString& File,const FCoordinates& Co,FIntPoint Key){
 TArray<uint8> Encoded;if(!FFileHelper::LoadFileToArray(Encoded,*File)||Encoded.Num()<8)return nullptr;
 uint32 Size=0;for(int J=0;J<4;++J)Size|=uint32(Encoded[J])<<(8*J);
 if(Size<16+Side*Side*2||Size>64*1024*1024)return nullptr;
 TArray<uint8> Bytes;Bytes.SetNumUninitialized(Size);
 if(!FCompression::UncompressMemory(NAME_Zlib,Bytes.GetData(),Size,Encoded.GetData()+4,Encoded.Num()-4))return nullptr;
 FReader R{Bytes};if(R.Read(4)!=0x31505552)return nullptr;
 const uint32 Roads=R.Read(4),Buildings=R.Read(4),G=R.Read(4);
 if(G!=Grid||Roads>300000||Buildings>150000)return nullptr;
 TArray<int16> H;H.SetNumUninitialized(Side*Side);for(int16& V:H)V=int16(R.Read(2));
 auto Data=MakeShared<FRuptureRegionData,ESPMode::ThreadSafe>();
 Data->Heights=H;
 LoadLand(FPaths::ChangeExtension(File,TEXT("land")),*Data);
 const FVector2D ChunkOrigin(Key.X*4000.,Key.Y*4000.);
 auto Land=[&](const TArray<uint8>& Cells,int32 Side2,double CellM,double X,double Y)->uint8{
  if(Cells.Num()!=Side2*Side2)return 0;
  return Cells[FMath::Clamp(int32(Y/CellM),0,Side2-1)*Side2+FMath::Clamp(int32(X/CellM),0,Side2-1)];
 };
 auto& Terrain=Data->Ground;
 struct FSeg{FVector2D A,B;double Half;};TArray<FSeg> RoadSegs;
 struct FDitchSeg{FVector2D A,B;double Half;bool bDitch;};TArray<FDitchSeg> DitchSegs;TArray<FBox2D> Blocks;
 struct FPaved{FVector2D A,B;double Half;uint8 Kind;};TArray<FPaved> PavedLegs;
 struct FHouse{FVector2D C;double Radius;};TArray<FHouse> Houses;
 auto P=[&](int32 X,int32 Y){return FVector(X*Cell,Y*Cell,.1*H[Y*Side+X]);};
 for(int32 Y=0;Y<Side;++Y)for(int32 X=0;X<Side;++X){
  const FVector Point=P(X,Y);const FVector A=P(FMath::Max(0,X-1),Y),B=P(FMath::Min(Grid,X+1),Y),C=P(X,FMath::Max(0,Y-1)),D=P(X,FMath::Min(Grid,Y+1));
  FVector Normal=FVector::CrossProduct(B-A,D-C).GetSafeNormal();if(Normal.Z<0)Normal=-Normal;
  Terrain.Vertex(Co.Point(Point),Co.Normal(Normal),FVector2D(Point.X*.5,-Point.Y*.5));
 }
 for(int32 Y=0;Y<Grid;++Y)for(int32 X=0;X<Grid;++X){
  const int32 A=Y*Side+X,B=A+1,C=A+Side,D=C+1;
  Terrain.Face(A,B,C,FVector::UpVector);Terrain.Face(B,D,C,FVector::UpVector);
 }
 for(uint32 J=0;J<Roads&&R.Ok;++J){
  const double AX=R.Read(2)*.25,AY=R.Read(2)*.25,BX=R.Read(2)*.25,BY=R.Read(2)*.25;
  const uint32 Meta=R.Read(4),Kind=Meta&255,Flags=Meta>>24;
  double Width=((Meta>>8)&255)*.1;
  // Wider than reality for a margin at speed; the surveyed local roads (flag 8) get 1.8 m more.
  if(Kind<=7&&Width>=.5){if(!(Flags&8))Width=Width*1.4+FMath::Min(Width*.14,1.1)+1.8;else if(Kind<=6)Width+=1.8;}
  // Ditches only along paved country roads (secondary to residential), never on bridges or tunnels.
  DitchSegs.Add({FVector2D(AX,AY),FVector2D(BX,BY),FMath::Max(Width,1.)*.5,Kind>=3&&Kind<=6&&!(Flags&3)&&!((Meta>>16)&255)&&Width>=.5});
  if(Kind<=8){const FVector MA=Co.Point(FVector(AX,AY,0)),MB=Co.Point(FVector(BX,BY,0));Data->Map.Add({FVector2D(MA.X,MA.Y),FVector2D(MB.X,MB.Y),uint8(Kind)});}
  // Footways and paths are not drawn: they made grey bands across fields and roads.
  if(Kind>7||Width<.5)continue;
  const FVector A(AX,AY,0),B(BX,BY,0),Delta=B-A;const double Len=Delta.Size();if(Len<.01)continue;
  const FVector Along=Delta/Len,Across(Along.Y,-Along.X,0);const double Half=Width*.5,Overlap=FMath::Min(.28*Width,FMath::Max(.1,Len*.13));
  const int32 MinX=FMath::Clamp(FMath::FloorToInt((FMath::Min(AX,BX)-Half-Overlap)/Cell),0,63),MaxX=FMath::Clamp(FMath::FloorToInt((FMath::Max(AX,BX)+Half+Overlap)/Cell),0,63);
  const int32 MinY=FMath::Clamp(FMath::FloorToInt((FMath::Min(AY,BY)-Half-Overlap)/Cell),0,63),MaxY=FMath::Clamp(FMath::FloorToInt((FMath::Max(AY,BY)+Half+Overlap)/Cell),0,63);
  FSection& S=((Meta>>16)&255)||Kind>=8?Data->Gravel:Data->Road;
  RoadSegs.Add({FVector2D(AX,AY),FVector2D(BX,BY),Half});
  for(int32 Y=MinY;Y<=MaxY;++Y)for(int32 X=MinX;X<=MaxX;++X){
   const FVector SW=P(X,Y),SE=P(X+1,Y),NW=P(X,Y+1),NE=P(X+1,Y+1);
   EmitRoad(S,{SW,SE,NW},Co,Along,Across,A,Len,Half,Overlap);
   EmitRoad(S,{SE,NE,NW},Co,Along,Across,A,Len,Half,Overlap);
  }
  // Road markings on paved roads wide enough for two lanes: edge lines and a dashed centre line.
  // Road markings on every paved road wide enough: edge lines, and a dashed centre line for two lanes.
  if(&S==&Data->Road&&Kind<=6&&Width>=5.){
   auto Strip=[&](const FVector& From,double L,double Offset,double HalfW){
    const FVector O=From+Across*Offset;
    const int32 X0=FMath::Clamp(FMath::FloorToInt((FMath::Min(O.X,O.X+Along.X*L)-1)/Cell),0,63),X1=FMath::Clamp(FMath::FloorToInt((FMath::Max(O.X,O.X+Along.X*L)+1)/Cell),0,63);
    const int32 Y0=FMath::Clamp(FMath::FloorToInt((FMath::Min(O.Y,O.Y+Along.Y*L)-1)/Cell),0,63),Y1=FMath::Clamp(FMath::FloorToInt((FMath::Max(O.Y,O.Y+Along.Y*L)+1)/Cell),0,63);
    for(int32 Y=Y0;Y<=Y1;++Y)for(int32 X=X0;X<=X1;++X){
     const FVector SW=P(X,Y),SE=P(X+1,Y),NW=P(X,Y+1),NE=P(X+1,Y+1);
     EmitRoad(Data->Marks,{SW,SE,NW},Co,Along,Across,O,L,HalfW,0.,.13);EmitRoad(Data->Marks,{SE,NE,NW},Co,Along,Across,O,L,HalfW,0.,.13);
    }
   };
   Strip(A,Len,Half-.45,.075);Strip(A,Len,-(Half-.45),.075);
   if(Width>=5.8)for(double D=1.;D+3.<=Len;D+=13.)Strip(A+Along*D,3.,0.,.07);
   PavedLegs.Add({FVector2D(AX,AY),FVector2D(BX,BY),Half,uint8(Kind)});
  }
 }
 for(uint32 J=0;J<Buildings&&R.Ok;++J){
  const int32 NV=R.Read(2),NT=R.Read(2);const double Hgt=FMath::Max(1.,R.Read(2)*.1);R.Read(1);const double Rise=R.Read(1)*.1;const int32 NH=R.Read(2);
  if(NV<3||NT<3||NT%3||NH>=NV)return nullptr;
  TArray<int32> Rings;Rings.Add(0);for(int32 K=0;K<NH;++K){int32 V=R.Read(2);if(V<=Rings.Last()||V>=NV)return nullptr;Rings.Add(V);}Rings.Add(NV);
  TArray<FVector> Foot;Foot.Reserve(NV);double Top=-1e9;
  for(int32 K=0;K<NV;++K){const double X=int16(R.Read(2))*.25,Y=int16(R.Read(2))*.25,Z=Height(H,X,Y);Foot.Add(FVector(X,Y,Z-.35));Top=FMath::Max(Top,Z);}
  Top+=Hgt;
  {FBox2D Box(ForceInit);for(const FVector& F:Foot)Box+=FVector2D(F.X,F.Y);Blocks.Add(Box.ExpandBy(3.));
   const FVector2D Sz=Box.GetSize();const double Area=Sz.X*Sz.Y;
   if(Area>=60&&Area<=320&&Hgt>=2.8&&Hgt<=10)Houses.Add({Box.GetCenter(),Sz.Size()*.5});}
  // Use stored footprint triangulation, including holes. Rectangular roofs use measured rise.
  TArray<int32> Tri;Tri.Reserve(NT);for(int32 K=0;K<NT;++K){const int32 V=R.Read(2);if(V>=NV)return nullptr;Tri.Add(V);}
  if(!R.Ok)return nullptr;
  for(int32 Q=0;Q+1<Rings.Num();++Q){
   // Outer ring walls face away from the building, hole walls face into the courtyard,
   // whatever the ring winding stored in the source data.
   double Area=0;for(int32 K=Rings[Q];K<Rings[Q+1];++K){const FVector& A=Foot[K];const FVector& B=Foot[K+1<Rings[Q+1]?K+1:Rings[Q]];Area+=A.X*B.Y-B.X*A.Y;}
   const double Outward=((Area>=0)==(Q==0))?1.:-1.;
   for(int32 K=Rings[Q];K<Rings[Q+1];++K){
    const FVector A=Foot[K],B=Foot[K+1<Rings[Q+1]?K+1:Rings[Q]];const double Len=FVector::Dist2D(A,B);if(Len<.05)continue;
    const FVector N=Co.Normal(FVector(B.Y-A.Y,A.X-B.X,0).GetSafeNormal()*Outward);
    Data->Walls.Polygon({Co.Point(A),Co.Point(B),Co.Point(FVector(B.X,B.Y,Top)),Co.Point(FVector(A.X,A.Y,Top))},N,{FVector2D(0,0),FVector2D(Len*.5,0),FVector2D(Len*.5,(Top-B.Z)*.5),FVector2D(0,(Top-A.Z)*.5)});
   }
  }
  // Facades: windows with frames and shutters on every floor, a front door on the longest wall.
  // Kept as features (Unreal units) so detailed tiles can snap them onto the imported walls.
  // Capped per chunk: a city chunk would otherwise hold hundreds of thousands of windows and exhaust memory.
  if(Hgt>=2.2&&Data->Facades.Num()<9000){
   const int32 R0=Rings[0],R1=Rings[1];
   double Area0=0;for(int32 K=R0;K<R1;++K){const FVector& A=Foot[K];const FVector& B=Foot[K+1<R1?K+1:R0];Area0+=A.X*B.Y-B.X*A.Y;}
   const double Out0=Area0>=0?1.:-1.;
   int32 Longest=-1;double LongLen=0;
   for(int32 K=R0;K<R1;++K){const double L=FVector::Dist2D(Foot[K],Foot[K+1<R1?K+1:R0]);if(L>LongLen){LongLen=L;Longest=K;}}
   const int32 Floors=FMath::Clamp(FMath::FloorToInt((Hgt-.6)/2.9),1,3);
   for(int32 K=R0;K<R1;++K){
    const FVector A=Foot[K],B=Foot[K+1<R1?K+1:R0];const double Len=FVector::Dist2D(A,B);if(Len<2.2)continue;
    const FVector U=FVector(B.X-A.X,B.Y-A.Y,0)/Len,Nl=FVector(B.Y-A.Y,A.X-B.X,0).GetSafeNormal()*Out0;
    const int32 Count=FMath::Max(1,FMath::FloorToInt((Len-.8)/3.2));
    const int32 DoorSlot=K==Longest?Count/2:-1;
    for(int32 F=0;F<Floors;++F)for(int32 S=0;S<Count;++S){
     const double T=Len*(S+.5)/Count;const double Base=FMath::Lerp(A.Z,B.Z,T/Len)+.35;
     const bool bDoor=F==0&&S==DoorSlot;
     const double W=bDoor?1.:1.05,Hh=bDoor?2.1:1.25,Mid=bDoor?Base+1.05:Base+F*2.9+.9+Hh*.5;
     if(Mid+Hh*.5>Top-.3)continue;
     const FVector C=A+U*T+FVector(0,0,Mid-A.Z);
     FRuptureFacade Fe;Fe.C=Co.Point(C);Fe.N=Co.Normal(Nl);Fe.U=Co.Normal(U);Fe.W=W*100.;Fe.H=Hh*100.;Fe.bDoor=bDoor;Data->Facades.Add(Fe);
    }
   }
  }
  if(NV==4&&NH==0&&Rise>=.3&&Rise<12){
   int32 K=FVector::Dist2D(Foot[0],Foot[1])>=FVector::Dist2D(Foot[1],Foot[2])?0:1;
   FVector A=Foot[K],B=Foot[(K+1)%4],C=Foot[(K+2)%4],D=Foot[(K+3)%4];A.Z=B.Z=C.Z=D.Z=Top;
   FVector L=(A+D)*.5,M=(B+C)*.5;L.Z=M.Z=Top+Rise;
   const FVector Centre=(A+B+C+D)*.25;
   auto Roof=[&](TArray<FVector> Poly,FSection& S){
    FVector Normal=FVector::CrossProduct(Poly[1]-Poly[0],Poly[2]-Poly[0]).GetSafeNormal();
    if(FMath::Abs(Normal.Z)<.2){
     // Gable end: vertical triangle, face it away from the building centre.
     const FVector Mid=(Poly[0]+Poly[1]+Poly[2])/3.;if(FVector::DotProduct(Normal,Mid-Centre)<0)Normal=-Normal;
    }else if(Normal.Z<0)Normal=-Normal;
    TArray<FVector2D> UV;for(FVector& V:Poly){UV.Add(FVector2D(V.X*.5,-V.Y*.5));V=Co.Point(V);}S.Polygon(Poly,Co.Normal(Normal),UV);
   };
   Roof({A,B,M,L},Data->Roof);Roof({M,C,D,L},Data->Roof);Roof({A,L,D},Data->Walls);Roof({B,C,M},Data->Walls);
  }else{
   const int32 Base=Data->Roof.V.Num();
   for(FVector V:Foot){V.Z=Top;Data->Roof.Vertex(Co.Point(V),FVector::UpVector,FVector2D(V.X*.5,-V.Y*.5));}
   for(int32 K=0;K<NT;K+=3)Data->Roof.Face(Base+Tri[K],Base+Tri[K+1],Base+Tri[K+2],FVector::UpVector);
  }
 }

 // Junction markings: pedestrian crossings in villages, give-way lines on the minor road,
 // hatched gores where two roads split (a raised island with kerbs on main roads).
 {
  auto MarkRect=[&](FSection& Out,const FVector2D& Centre,const FVector2D& Dir,double HalfLen,double HalfWidth,double Lift){
   const FVector Along(Dir.X,Dir.Y,0),Across(Dir.Y,-Dir.X,0);const FVector A(Centre.X-Dir.X*HalfLen,Centre.Y-Dir.Y*HalfLen,0);
   const double R=HalfLen+HalfWidth+1.;
   const int32 X0=FMath::Clamp(FMath::FloorToInt((Centre.X-R)/Cell),0,63),X1=FMath::Clamp(FMath::FloorToInt((Centre.X+R)/Cell),0,63);
   const int32 Y0=FMath::Clamp(FMath::FloorToInt((Centre.Y-R)/Cell),0,63),Y1=FMath::Clamp(FMath::FloorToInt((Centre.Y+R)/Cell),0,63);
   for(int32 Y=Y0;Y<=Y1;++Y)for(int32 X=X0;X<=X1;++X){
    const FVector SW=P(X,Y),SE=P(X+1,Y),NW=P(X,Y+1),NE=P(X+1,Y+1);
    EmitRoad(Out,{SW,SE,NW},Co,Along,Across,A,HalfLen*2,HalfWidth,0.,Lift);EmitRoad(Out,{SE,NE,NW},Co,Along,Across,A,HalfLen*2,HalfWidth,0.,Lift);
   }
  };
  auto NodeKey=[](const FVector2D& Q){return FIntPoint(FMath::RoundToInt(Q.X*2),FMath::RoundToInt(Q.Y*2));};
  struct FLeg{FVector2D Dir;double Half;uint8 Kind;};TMap<FIntPoint,TArray<FLeg>> Nodes;TMap<FIntPoint,FVector2D> NodePos;
  for(const FPaved& Pv:PavedLegs){
   const FVector2D AB=Pv.B-Pv.A;const double L=AB.Size();if(L<4)continue;
   Nodes.FindOrAdd(NodeKey(Pv.A)).Add({AB/L,Pv.Half,Pv.Kind});NodePos.Add(NodeKey(Pv.A),Pv.A);
   Nodes.FindOrAdd(NodeKey(Pv.B)).Add({-AB/L,Pv.Half,Pv.Kind});NodePos.Add(NodeKey(Pv.B),Pv.B);
  }
  // Buildings in 62.5 m cells: is there a house within 35 m of a junction?
  TArray<uint8> Built;Built.SetNumZeroed(Grid*Grid);
  for(const FBox2D& Bx:Blocks){const FVector2D C=Bx.GetCenter();Built[FMath::Clamp(int32(C.Y/Cell),0,Grid-1)*Grid+FMath::Clamp(int32(C.X/Cell),0,Grid-1)]=1;}
  auto Village=[&](const FVector2D& Q){const int32 CX=int32(Q.X/Cell),CY=int32(Q.Y/Cell);
   for(int32 Y=FMath::Max(0,CY-1);Y<=FMath::Min(Grid-1,CY+1);++Y)for(int32 X=FMath::Max(0,CX-1);X<=FMath::Min(Grid-1,CX+1);++X)if(Built[Y*Grid+X])return true;return false;};
  int32 Crossings=0;
  for(const auto& E:Nodes){
   const TArray<FLeg>& Legs=E.Value;if(Legs.Num()<3)continue;
   const FVector2D N=NodePos[E.Key];if(N.X<20||N.Y<20||N.X>3980||N.Y>3980)continue;
   double MaxHalf=0;uint8 Major=255;for(const FLeg& L:Legs){MaxHalf=FMath::Max(MaxHalf,L.Half);Major=FMath::Min(Major,L.Kind);}
   const bool bVillage=Village(N);const uint32 Hash=GetTypeHash(E.Key);
   for(const FLeg& L:Legs){
    const FVector2D Across(L.Dir.Y,-L.Dir.X);
    // Give-way line across the right-hand half of a minor road, just before the junction.
    if(L.Kind>Major){
     const FVector2D At=N+L.Dir*(MaxHalf+1.2);
     // The lane coming into the junction is on the right of a driver heading in -Dir.
     for(double O=.35;O<L.Half-.3;O+=1.1)MarkRect(Data->Marks,At-Across*O,L.Dir,.25,.3,.13);
    }
    // Zebra crossing a little further, in villages, on about half the junctions.
    if(bVillage&&L.Kind>=3&&(Hash%2)==0&&Crossings<120){
     const FVector2D At=N+L.Dir*(MaxHalf+4.);
     for(double O=-L.Half+.6;O<=L.Half-.6;O+=1.)MarkRect(Data->Marks,At+Across*O,L.Dir,1.25,.25,.13);
     ++Crossings;
    }
   }
   // Gores: two legs leaving at a narrow angle.
   for(int32 I=0;I<Legs.Num();++I)for(int32 J=I+1;J<Legs.Num();++J){
    const double Cos=FVector2D::DotProduct(Legs[I].Dir,Legs[J].Dir);if(Cos<FMath::Cos(FMath::DegreesToRadians(38.)))continue;
    const double Ang=FMath::Acos(FMath::Clamp(Cos,-1.,1.));if(Ang<FMath::DegreesToRadians(6.))continue;
    const FVector2D Bis=(Legs[I].Dir+Legs[J].Dir).GetSafeNormal();
    const double H2=Legs[I].Half+Legs[J].Half,Tan=FMath::Tan(Ang*.5),Start=H2*.5/Tan+1.,Len=FMath::Min(26.,Start*1.4+6.);
    const FVector2D Perp(Bis.Y,-Bis.X);
    const bool bRaised=FMath::Min(Legs[I].Kind,Legs[J].Kind)<=2;
    for(double T=Start;T<=Start+Len;T+=2.2){
     const double Gap=2.*T*Tan-H2-.4;if(Gap<.5)continue;
     if(bRaised&&Gap>7.)break; // past 7 m the two roads simply part: ordinary ground between them
     if(bRaised&&T>Start+4.){
      // Raised island: grass on top of a kerb.
      const FVector2D C=N+Bis*T;const double Hw=Gap*.5-.15;
      const FVector2D A=C-Perp*Hw-Bis*1.1,B=C+Perp*Hw-Bis*1.1,Cc=C+Perp*Hw+Bis*1.1,D=C-Perp*Hw+Bis*1.1;
      TArray<FVector> Poly;for(const FVector2D& Q:{A,B,Cc,D})Poly.Add(FVector(Q.X,Q.Y,Height(H,Q.X,Q.Y)+.2));
      TArray<FVector2D> UV;for(FVector& V:Poly){UV.Add(FVector2D(V.X*.5,-V.Y*.5));V=Co.Point(V);}
      Data->Island.Polygon(Poly,Co.Normal(FVector::UpVector),UV);for(int32 K=0;K<4;++K)Data->Island.Color[Data->Island.Color.Num()-1-K].R=.2f;
      MarkRect(Data->Marks,C-Perp*(Gap*.5),Bis,1.15,.12,.33);MarkRect(Data->Marks,C+Perp*(Gap*.5),Bis,1.15,.12,.33);
     }else{
      // Painted hatching (zebra): diagonal bars between two edge lines.
      const FVector2D C=N+Bis*T;const FVector2D Diag=(Bis+Perp).GetSafeNormal();
      MarkRect(Data->Marks,C,Diag,Gap*.5*1.41,.22,.13);
      MarkRect(Data->Marks,C-Perp*(Gap*.5),Bis,1.1,.08,.13);MarkRect(Data->Marks,C+Perp*(Gap*.5),Bis,1.1,.08,.13);
     }
    }
   }
  }
 }

 // Roadside ditches along country roads: the road sits on a low embankment, a ditch runs on each side
 // and a small bank separates it from the field. They fade out near junctions, dead ends, field
 // entrances and houses. The height above the ground is kept in Color.R for draping on detailed tiles.
 {
  auto NodeKey=[](const FVector2D& Q){return FIntPoint(FMath::RoundToInt(Q.X*4),FMath::RoundToInt(Q.Y*4));};
  TMap<FIntPoint,int32> Degree;TSet<FIntPoint> Stop;
  for(const FDitchSeg& D:DitchSegs){Degree.FindOrAdd(NodeKey(D.A))++;Degree.FindOrAdd(NodeKey(D.B))++;if(!D.bDitch){Stop.Add(NodeKey(D.A));Stop.Add(NodeKey(D.B));}}
  TArray<FVector2D> Blockers;
  for(const auto& E:Degree){
   const FVector2D Q(E.Key.X*.25,E.Key.Y*.25);const bool Border=Q.X<.5||Q.Y<.5||Q.X>3999.5||Q.Y>3999.5;
   if(!Border&&(E.Value!=2||Stop.Contains(E.Key)))Blockers.Add(Q);
  }
  constexpr int32 DB=64;constexpr double DBS=4000./DB;
  TArray<TArray<int32>> NB,HB;NB.SetNum(DB*DB);HB.SetNum(DB*DB);
  auto Cell2=[&](double V){return FMath::Clamp(FMath::FloorToInt(V/DBS),0,DB-1);};
  for(int32 K=0;K<Blockers.Num();++K)NB[Cell2(Blockers[K].Y)*DB+Cell2(Blockers[K].X)].Add(K);
  for(int32 K=0;K<Blocks.Num();++K)for(int32 Y=Cell2(Blocks[K].Min.Y);Y<=Cell2(Blocks[K].Max.Y);++Y)for(int32 X=Cell2(Blocks[K].Min.X);X<=Cell2(Blocks[K].Max.X);++X)HB[Y*DB+X].Add(K);
  auto Fade=[&](const FVector2D& Q,double Half){
   const int32 CX=Cell2(Q.X),CY=Cell2(Q.Y);double F=1;
   for(int32 Y=FMath::Max(0,CY-1);Y<=FMath::Min(DB-1,CY+1);++Y)for(int32 X=FMath::Max(0,CX-1);X<=FMath::Min(DB-1,CX+1);++X){
    for(int32 K:NB[Y*DB+X])F=FMath::Min(F,FMath::Clamp((FVector2D::Distance(Q,Blockers[K])-Half-4.)/10.,0.,1.));
    for(int32 K:HB[Y*DB+X]){const FBox2D& Bx=Blocks[K];const double DX=FMath::Max3(Bx.Min.X-Q.X,0.,Q.X-Bx.Max.X),DY=FMath::Max3(Bx.Min.Y-Q.Y,0.,Q.Y-Bx.Max.Y);
     F=FMath::Min(F,FMath::Clamp((FMath::Sqrt(DX*DX+DY*DY)-Half-1.)/5.,0.,1.));}
   }
   return F;
  };
  // Outward from the road edge: offset (m), height above the ground (m). Ditch about 50 cm below the road.
  // Deeper ditches: about 75 cm below the road, wider banks.
  const double ProfOff[]={0.,.45,1.35,1.95,3.0,4.3},ProfH[]={.18,.12,-.55,-.55,.22,-.1};
  for(const FDitchSeg& D:DitchSegs){
   if(!D.bDitch)continue;
   const FVector2D AB=D.B-D.A;const double Len=AB.Size();if(Len<1.)continue;
   const FVector2D Al=AB/Len,Ac(Al.Y,-Al.X);
   const int32 N=FMath::Max(1,FMath::CeilToInt(Len/6.));const double Ext=FMath::Min(1.2,Len*.2);
   TArray<double> F;F.SetNum(N+1);bool Any=false;
   for(int32 S=0;S<=N;++S){F[S]=Fade(D.A+AB*(double(S)/N),D.Half);Any|=F[S]>.05;}
   if(!Any)continue;
   auto Strip=[&](FSection& Out,const TArray<double>& Offs,const TArray<double>& Hs,double RoadLift){
    const int32 M=Offs.Num(),Base=Out.V.Num();
    for(int32 S=0;S<=N;++S)for(int32 J=0;J<M;++J){
     const double T=-Ext+(Len+2*Ext)*double(S)/N;const FVector2D Q=D.A+Al*T+Ac*Offs[J];
     auto Dz=[&](int32 K){return Hs[K]>0?Hs[K]*F[S]+RoadLift:Hs[K];};
     const int32 J0=FMath::Max(0,J-1),J1=FMath::Min(M-1,J+1);
     const double Grad=J1>J0?(Dz(J1)-Dz(J0))/(Offs[J1]-Offs[J0]):0.;
     const double Z=Dz(J);
     Out.Vertex(Co.Point(FVector(Q.X,Q.Y,Height(H,Q.X,Q.Y)+Z)),Co.Normal(FVector(-Grad*Ac.X,-Grad*Ac.Y,1.).GetSafeNormal()),FVector2D(Q.X*.5,-Q.Y*.5));
     Out.Color.Last().R=float(Z);
    }
    for(int32 S=0;S<N;++S){if(F[S]<.05&&F[S+1]<.05)continue;
     for(int32 J=0;J+1<M;++J){const int32 A0=Base+S*M+J,B0=A0+1,C0=A0+M,D0=C0+1;Out.Face(A0,B0,C0,FVector::UpVector);Out.Face(B0,D0,C0,FVector::UpVector);}}
   };
   TArray<double> RO,LO,Hs;for(int32 J=0;J<6;++J){RO.Add(D.Half+ProfOff[J]);LO.Add(-D.Half-ProfOff[J]);Hs.Add(ProfH[J]);}
   Strip(Data->Ditch,RO,Hs,0.);Strip(Data->Ditch,LO,Hs,0.);
   Strip(Data->RaisedRoad,{-D.Half,D.Half},{.18,.18},.12);
  }
 }

 // Outside the declared-crop area (RPG data covers the tiles around Boullerand only), the open
 // countryside gets fields too: plots of about 200 m between roads, woods and houses, with a typical
 // Burgundy mix (RPG kinds: 2 wheat, 3 maize, 4 rapeseed, 5 sunflower, 6 barley, 9 bare soil, 0 meadow).
 if(Data->Crop.Num()!=1000000){
  FRandomStream FieldRng(int32(GetTypeHash(File))^0x5eed);
  TArray<uint8> Blocked;Blocked.SetNumZeroed(1000000);
  auto Stamp=[&](double X0,double Y0,double X1,double Y1){
   const int32 XA=FMath::Clamp(int32(X0/4.),0,999),XB=FMath::Clamp(int32(X1/4.),0,999),YA=FMath::Clamp(int32(Y0/4.),0,999),YB=FMath::Clamp(int32(Y1/4.),0,999);
   for(int32 Row=YA;Row<=YB;++Row)FMemory::Memset(Blocked.GetData()+Row*1000+XA,1,XB-XA+1);
  };
  // Villages and hamlets: no fields within 22 m of a building, nor on the roads and their verges.
  for(const FBox2D& Bx:Blocks)Stamp(Bx.Min.X-22,Bx.Min.Y-22,Bx.Max.X+22,Bx.Max.Y+22);
  for(const FSeg& Sg:RoadSegs){
   const FVector2D AB=Sg.B-Sg.A;const double L=AB.Size();const double Rad=Sg.Half+4.;
   for(double T=0;T<=L;T+=3.){const FVector2D Q=Sg.A+AB*(L>0?T/L:0.);Stamp(Q.X-Rad,Q.Y-Rad,Q.X+Rad,Q.Y+Rad);}
  }
  // Field seeds on a jittered 200 m grid, each with its crop and row direction.
  constexpr int32 FG=21;struct FField{FVector2D C;uint8 Kind,Angle;};TArray<FField> Seeds;Seeds.SetNum(FG*FG);
  const TPair<uint8,float> Mix[]={{2,.30f},{4,.14f},{3,.14f},{6,.12f},{0,.16f},{5,.06f},{9,.08f}};
  for(int32 J=0;J<FG;++J)for(int32 I=0;I<FG;++I){
   FField& Fd=Seeds[J*FG+I];Fd.C=FVector2D((I+FieldRng.FRandRange(.15f,.85f))*200.-100.,(J+FieldRng.FRandRange(.15f,.85f))*200.-100.);
   float Roll=FieldRng.FRand();Fd.Kind=0;for(const auto& Mx:Mix){if(Roll<Mx.Value){Fd.Kind=Mx.Key;break;}Roll-=Mx.Value;}
   Fd.Angle=uint8(FieldRng.RandRange(0,255));
  }
  Data->Crop.SetNumZeroed(1000000);Data->CropAngle.SetNumZeroed(1000000);
  const bool bHasForest=Data->Forest.Num()==250000;
  for(int32 Y=0;Y<1000;++Y)for(int32 X=0;X<1000;++X){
   const int32 Cell4=Y*1000+X;if(Blocked[Cell4])continue;
   if(bHasForest&&Data->Forest[(Y/2)*500+X/2])continue;
   const FVector2D Pt(X*4.+2.,Y*4.+2.);
   const int32 GI=FMath::Clamp(int32((Pt.X+100.)/200.),0,FG-1),GJ=FMath::Clamp(int32((Pt.Y+100.)/200.),0,FG-1);
   double Best=1e18,Second=1e18;int32 Pick=-1;
   for(int32 DJ=-1;DJ<=1;++DJ)for(int32 DI=-1;DI<=1;++DI){
    const int32 I=GI+DI,J=GJ+DJ;if(I<0||J<0||I>=FG||J>=FG)continue;
    const double D2=FVector2D::DistSquared(Pt,Seeds[J*FG+I].C);
    if(D2<Best){Second=Best;Best=D2;Pick=J*FG+I;}else if(D2<Second)Second=D2;
   }
   // A grass strip of about 4 m between neighbouring plots.
   if(Pick<0||FMath::Sqrt(Second)-FMath::Sqrt(Best)<4.)continue;
   Data->Crop[Cell4]=Seeds[Pick].Kind;Data->CropAngle[Cell4]=Seeds[Pick].Angle;
  }
 }

 // Countryside vegetation: woods from low-frequency noise, isolated trees, hedges along roads.
 {
  FRandomStream Rng(int32(GetTypeHash(File)));
  constexpr int32 B=16;constexpr double BS=4000./B;
  TArray<TArray<int32>> RB,BB;RB.SetNum(B*B);BB.SetNum(B*B);
  auto Cells=[&](const FBox2D& Box,TFunctionRef<void(int32)> Fn){
   const int32 X0=FMath::Clamp(FMath::FloorToInt(Box.Min.X/BS),0,B-1),X1=FMath::Clamp(FMath::FloorToInt(Box.Max.X/BS),0,B-1);
   const int32 Y0=FMath::Clamp(FMath::FloorToInt(Box.Min.Y/BS),0,B-1),Y1=FMath::Clamp(FMath::FloorToInt(Box.Max.Y/BS),0,B-1);
   for(int32 Y=Y0;Y<=Y1;++Y)for(int32 X=X0;X<=X1;++X)Fn(Y*B+X);
  };
  for(int32 K=0;K<RoadSegs.Num();++K){FBox2D Box(ForceInit);Box+=RoadSegs[K].A;Box+=RoadSegs[K].B;Cells(Box.ExpandBy(RoadSegs[K].Half+12.),[&](int32 C){RB[C].Add(K);});}
  for(int32 K=0;K<Blocks.Num();++K)Cells(Blocks[K],[&](int32 C){BB[C].Add(K);});
  auto Free=[&](double X,double Y,double Margin){
   if(X<1||Y<1||X>3999||Y>3999)return false;
   const int32 C=FMath::Clamp(FMath::FloorToInt(Y/BS),0,B-1)*B+FMath::Clamp(FMath::FloorToInt(X/BS),0,B-1);
   const FVector2D Q(X,Y);
   for(int32 K:RB[C]){const FSeg& S=RoadSegs[K];const FVector2D AB=S.B-S.A;const double L2=AB.SizeSquared();
    const double T=L2>0?FMath::Clamp(FVector2D::DotProduct(Q-S.A,AB)/L2,0.,1.):0.;if(FVector2D::Distance(Q,S.A+AB*T)<S.Half+Margin)return false;}
   for(int32 K:BB[C])if(Blocks[K].IsInside(Q))return false;
   return true;
  };
  const FVector2D Off(Rng.FRandRange(0,1000),Rng.FRandRange(0,1000));
  auto Wood=[&](double X,double Y){return FMath::PerlinNoise2D(FVector2D(X,Y)/650.+Off)+.35*FMath::PerlinNoise2D(FVector2D(X,Y)/160.+Off*2.);};
  int32 Trees=0,Bushes=0,Grass=0;
  auto Put=[&](double X,double Y,uint8 Kind){
   FRuptureFlora F;F.P=Co.Point(FVector(X,Y,Height(H,X,Y)-.15));F.Yaw=Rng.FRandRange(0,360);
   F.Scale=Kind==2?Rng.FRandRange(.8f,1.4f):Kind?Rng.FRandRange(.7f,1.3f):Rng.FRandRange(.8f,1.25f);F.Kind=Kind;F.Variant=uint16(Rng.RandHelper(1024));
   Data->Flora.Add(F);(Kind==2?Grass:Kind?Bushes:Trees)++;
  };
  // Woods where they really are (OSM forest mask) when the sector has land data, noise otherwise.
  // Around Boullerand the wood across the street is planted much denser.
  const bool bRealWood=Data->Forest.Num()==250000;
  const FVector2D Home=BoullerandHome-ChunkOrigin;const bool bHomeHere=Home.X>-1500&&Home.Y>-1500&&Home.X<5500&&Home.Y<5500;
  const int32 MaxTrees=bHomeHere?22000:bRealWood?14000:9000;
  auto Plant=[&](double X,double Y,double Keep){
   const bool InWood=bRealWood?Land(Data->Forest,500,8.,X,Y)>0:Wood(X,Y)>.28;
   if(!(InWood?Rng.FRand()<Keep:Rng.FRand()<.012))return;
   if(bRealWood&&!InWood&&Land(Data->Crop,1000,4.,X,Y))return; // no stray trees in the middle of a crop
   if(!Free(X,Y,5.))return;
   Put(X,Y,0);if(InWood&&Bushes<12000&&Rng.FRand()<.4){const double BX=X+Rng.FRandRange(-4,4),BY=Y+Rng.FRandRange(-4,4);if(Free(BX,BY,3.))Put(BX,BY,1);}
  };
  for(int32 K=0;K<(bRealWood?50000:26000)&&Trees<MaxTrees;++K)Plant(Rng.FRandRange(2,3998),Rng.FRandRange(2,3998),bRealWood?.55:.6);
  if(bHomeHere)for(int32 K=0;K<26000&&Trees<MaxTrees;++K){
   const double Rad=1600.*FMath::Sqrt(Rng.FRand()),A=Rng.FRandRange(0,2*PI);const double X=Home.X+Rad*FMath::Cos(A),Y=Home.Y+Rad*FMath::Sin(A);
   if(X>2&&Y>2&&X<3998&&Y<3998)Plant(X,Y,1.);
  }
  // Tufts of tall grass along the roads, denser near the verge: only drawn close to the camera.
  for(const FSeg& S:RoadSegs){
   const FVector2D AB=S.B-S.A;const double Len=AB.Size();if(Len<2||S.Half>8)continue;
   const FVector2D Dir=AB/Len,Perp(Dir.Y,-Dir.X);
   for(double D=Rng.FRandRange(0,3);D<Len&&Grass<40000;D+=Rng.FRandRange(2.5,4.5))for(int32 Sgn=-1;Sgn<=1;Sgn+=2){
    const double Out=S.Half+.8+FMath::Square(Rng.FRand())*28.;const FVector2D Q=S.A+Dir*D+Perp*Sgn*Out;
    if(Free(Q.X,Q.Y,.6))Put(Q.X,Q.Y,2);
   }
  }
  for(const FSeg& S:RoadSegs){
   const FVector2D AB=S.B-S.A;const double Len=AB.Size();if(Len<2||S.Half>6)continue;
   const FVector2D Dir=AB/Len,Perp(Dir.Y,-Dir.X);
   for(double D=Rng.FRandRange(0,8);D<Len&&Bushes<9000;D+=Rng.FRandRange(6,11)){
    for(int32 Sgn=-1;Sgn<=1;Sgn+=2){
     const FVector2D Base=S.A+Dir*D;const double Hedge=FMath::PerlinNoise2D(Base/220.+Off*3.);
     if(Hedge<.05||Rng.FRand()>.55)continue;
     const FVector2D Q=Base+Perp*Sgn*(S.Half+Rng.FRandRange(2.5,4.));if(Free(Q.X,Q.Y,2.))Put(Q.X,Q.Y,1);
     if(Trees<9000&&Rng.FRand()<.07){const FVector2D T=Base+Perp*Sgn*(S.Half+Rng.FRandRange(6,9));if(Free(T.X,T.Y,5.))Put(T.X,T.Y,0);}
    }
   }
  }

  // Yards: a pool behind some houses (away from the road), a mobile home at the back of a few.
  auto Yard=[&](const FVector2D& Q,double Margin){return Free(Q.X,Q.Y,Margin)&&!Land(Data->Crop,1000,4.,Q.X,Q.Y)&&!Land(Data->Forest,500,8.,Q.X,Q.Y);};
  auto RectFree=[&](const FVector2D& C,double Yaw,double HL,double HW){
   const FVector2D U(FMath::Cos(FMath::DegreesToRadians(Yaw)),FMath::Sin(FMath::DegreesToRadians(Yaw))),V(-U.Y,U.X);
   for(int32 I=-1;I<=1;++I)for(int32 J=-1;J<=1;++J)if(!Yard(C+U*HL*I+V*HW*J,1.5))return false;return true;
  };
  for(const FHouse& Hs:Houses){
   if(FVector2D::Distance(Hs.C,Home)<80)continue;
   const uint32 Hash=GetTypeHash(FIntPoint(FMath::RoundToInt(Hs.C.X),FMath::RoundToInt(Hs.C.Y)))%1000;
   const bool bPool=Hash<110,bMobile=Hash>=110&&Hash<135;if(!bPool&&!bMobile)continue;
   // Away from the nearest road.
   FVector2D Away(0,1);double Best=1e9;
   for(const FSeg& Sg:RoadSegs){const FVector2D AB=Sg.B-Sg.A;const double L2=AB.SizeSquared();if(L2<1)continue;
    const FVector2D Q=Sg.A+AB*FMath::Clamp(FVector2D::DotProduct(Hs.C-Sg.A,AB)/L2,0.,1.);const double D=FVector2D::Distance(Q,Hs.C);
    if(D<Best&&D>.5){Best=D;Away=(Hs.C-Q)/D;}}
   if(Best>120)continue;
   const double Yaw=FMath::RadiansToDegrees(FMath::Atan2(Away.Y,Away.X))+90.;
   const FVector2D At=Hs.C+Away*(Hs.Radius+(bPool?6.5:14.));
   if(!RectFree(At,Yaw,bPool?5.:6.,bPool?3.:3.))continue;
   Data->Props.Add({uint8(bPool?0:1),At.X,At.Y,Yaw});
  }
  // Kevin's yard, from the aerial photo.
  for(const FVector2D& Q:{BoullerandPool-ChunkOrigin}) if(Q.X>0&&Q.Y>0&&Q.X<4000&&Q.Y<4000)Data->Props.Add({0,Q.X,Q.Y,90.});
  {const FVector2D Q=BoullerandMobileHome-ChunkOrigin;if(Q.X>0&&Q.Y>0&&Q.X<4000&&Q.Y<4000)Data->Props.Add({1,Q.X,Q.Y,90.});}
  // Travellers' sites: rows of caravans and vans on the first free ground near the given place.
  for(const FVector2D& Site:CaravanSites){
   const FVector2D S0=Site-ChunkOrigin;if(S0.X<0||S0.Y<0||S0.X>=4000||S0.Y>=4000)continue;
   bool bDone=false;
   for(double Ring=0;Ring<=320&&!bDone;Ring+=16)for(double A=0;A<360&&!bDone;A+=Ring>0?FMath::Max(8.,900./Ring):360){
    const FVector2D C=S0+FVector2D(FMath::Cos(FMath::DegreesToRadians(A)),FMath::Sin(FMath::DegreesToRadians(A)))*Ring;
    if(!RectFree(C,0,24,15))continue;
    for(int32 Row=0;Row<2;++Row)for(int32 K=0;K<5;++K){
     const uint32 Hash=GetTypeHash(FIntPoint(K,Row));
     Data->Props.Add({uint8((Hash%4)==0?3:2),C.X-18+K*9.,C.Y+(Row?7.:-7.),Row?-90.:90.});
    }
    bDone=true;
   }
  }
 }
 // Crops: the declared field (RPG) drawn on the ground in its colour, in 8 m strips following the relief.
 if(Data->Crop.Num()==1000000){
  for(int32 Row=0;Row<500;++Row){
   const uint8* Line=Data->Crop.GetData()+(Row*2+1)*1000;const double Y0=Row*8.,Y1=Y0+8.;
   int32 C=0;
   while(C<1000){
    const uint8 K=Line[C];int32 E=C+1;while(E<1000&&Line[E]==K)++E;
    if(K==2||K==3||K==4||K==5||K==6||K==9||K==16||K==17){
     FSection& F=Data->Fields.FindOrAdd(K);
     for(double X0=C*4.;X0<E*4.-.01;X0+=31.25){
      const double X1=FMath::Min(E*4.,X0+31.25);
      TArray<FVector> Q={FVector(X0,Y0,Height(H,X0,Y0)+.09),FVector(X1,Y0,Height(H,X1,Y0)+.09),FVector(X1,Y1,Height(H,X1,Y1)+.09),FVector(X0,Y1,Height(H,X0,Y1)+.09)};
      TArray<FVector2D> UV;for(FVector& V:Q){UV.Add(FVector2D(V.X*.25,-V.Y*.25));V=Co.Point(V);}
      F.Polygon(Q,FVector::UpVector,UV);
     }
    }
    C=E;
   }
  }
 }
 if(!R.Ok||R.At!=Bytes.Num())return nullptr;return Data;
}
}
ARuptureRegion::ARuptureRegion(){PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.25f;SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));}
void ARuptureRegion::BeginPlay(){
 Super::BeginPlay();DataDirectory=FPaths::ProjectContentDir()/TEXT("RuptureRegion");
 ApplyVisualPack();
 // Seen from above in Unreal (left-handed), east must be 90 degrees clockwise from north.
 // Levels imported before the fix stored mirrored axes: correct them so streamed sectors are not mirrored.
 if(FVector::CrossProduct(NorthDirection,EastDirection).Z<=0){
  UnmirrorLevel();
 }
 FString Json;if(!FFileHelper::LoadFileToString(Json,*(DataDirectory/TEXT("index.json")))){UE_LOG(LogTemp,Error,TEXT("Rupture: regional data not found: %s"),*DataDirectory);bIndexFailed=true;return;}
 TSharedPtr<FJsonObject> Root;auto Reader=TJsonReaderFactory<>::Create(Json);
 if(!FJsonSerializer::Deserialize(Reader,Root)||!Root.IsValid()){bIndexFailed=true;return;}
 const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;if(!Root->TryGetArrayField(TEXT("chunks"),Rows)||!Rows){bIndexFailed=true;return;}
 for(const auto& Row:*Rows){const auto& O=Row->AsObject();if(O.IsValid())Available.Add(FIntPoint(O->GetIntegerField(TEXT("x")),O->GetIntegerField(TEXT("z"))));}
 bIndexReady=!Available.IsEmpty();bIndexFailed=!bIndexReady;
 FString DestinationJson;
 if(FFileHelper::LoadFileToString(DestinationJson,*(DataDirectory/TEXT("destinations.json")))){
  TArray<TSharedPtr<FJsonValue>> RowsDest;auto DR=TJsonReaderFactory<>::Create(DestinationJson);
  if(FJsonSerializer::Deserialize(DR,RowsDest))for(const auto& Row:RowsDest){
   const auto O=Row->AsObject();if(!O.IsValid())continue;
   FRuptureDestination D;D.Name=O->GetStringField(TEXT("name"));
   D.Position=(EastDirection*(O->GetNumberField(TEXT("east"))-OriginMetres.X)+NorthDirection*(O->GetNumberField(TEXT("north"))-OriginMetres.Y)+FVector::UpVector*(O->GetNumberField(TEXT("height"))-OriginMetres.Z+1.5))*100.;
   const FVector Dir=EastDirection*O->GetNumberField(TEXT("dirEast"))+NorthDirection*O->GetNumberField(TEXT("dirNorth"));D.Yaw=Dir.Rotation().Yaw;
   if(Available.Contains(PositionKey(D.Position)))Destinations.Add(MoveTemp(D));
 }
 }UE_LOG(LogTemp,Display,TEXT("Rupture: %d regional chunks indexed"),Available.Num());
}
FIntPoint ARuptureRegion::PositionKey(const FVector& P) const {
 const double X=FVector::DotProduct(P,EastDirection)/100.+OriginMetres.X,Y=FVector::DotProduct(P,NorthDirection)/100.+OriginMetres.Y;
 return FIntPoint(FMath::FloorToInt(X/RegionChunkSizeMetres),FMath::FloorToInt(Y/RegionChunkSizeMetres));
}
bool ARuptureRegion::HasGroundCollision(const FVector& Position) const {
 const APlayerController* PC=GetWorld()->GetFirstPlayerController();
 FHitResult Hit;
 return TraceDriveSurface(Hit,Position+FVector(0,0,180000),Position-FVector(0,0,180000),PC?PC->GetPawn():nullptr);
}
bool ARuptureRegion::IsRoadSurface(const UPrimitiveComponent* Component){
 if(!Component)return false;if(Component->ComponentHasTag(RoadSurfaceTag))return true;
 const auto* Static=Cast<UStaticMeshComponent>(Component);const UStaticMesh* Mesh=Static?Static->GetStaticMesh():nullptr;
 return Mesh&&Mesh->GetName().StartsWith(TEXT("roads_"));
}
bool ARuptureRegion::TraceDriveSurface(FHitResult& Ground,const FVector& Start,const FVector& End,const AActor* Ignore) const {
 FCollisionQueryParams Query(SCENE_QUERY_STAT(RuptureDriveSurface),true,Ignore);
 FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_WorldStatic);
 if(GetWorld()->LineTraceSingleByObjectType(Ground,Start,End,Objects,Query)&&
    Ground.ImpactNormal.Z>.45&&IsDriveSurface(Ground.GetComponent()))return true;
 if(!Ground.bBlockingHit)return false;
 TArray<FHitResult> Hits;
 GetWorld()->LineTraceMultiByObjectType(Hits,Start,End,Objects,Query);
 for(const FHitResult& Hit:Hits){
  if(Hit.ImpactNormal.Z>.45&&IsDriveSurface(Hit.GetComponent())){Ground=Hit;return true;}
 }
 return false;
}
bool ARuptureRegion::IsTravelPositionAvailable(const FVector& Position) const {return bIndexReady&&Available.Contains(PositionKey(Position));}
bool ARuptureRegion::IsPositionStreamed(const FVector& Position) const {
 const FIntPoint Key=PositionKey(Position);
 return bIndexReady&&Available.Contains(Key)&&(IsDetailed(Key)||Loaded.Contains(Key));
}
void ARuptureRegion::RetryFailedSectors(){Failed.Reset();}
bool ARuptureRegion::IsAreaReady(const FVector& Position) const {
 if(!bIndexReady||!bRefreshStarted)return false;
 const FIntPoint Key=PositionKey(Position);
 if(CurrentKey!=Key||!Available.Contains(Key))return false;
 if(!IsDetailed(Key)&&!Loaded.Contains(Key))return false;
 for(const FIntPoint& K:Desired)if(!Loaded.Contains(K))return false;
 return HasGroundCollision(Position);
}
float ARuptureRegion::LoadingProgress()const{
 if(!bIndexReady)return 0.f;if(!bRefreshStarted)return .1f;
 int32 Count=0;for(const FIntPoint& K:Desired)if(Loaded.Contains(K))++Count;
 return .15f+.75f*(Desired.IsEmpty()?1.f:float(Count)/Desired.Num());
}
FString ARuptureRegion::LoadingStatus()const{
 if(bIndexFailed)return TEXT("Donnees regionales absentes ou invalides.");
 if(!bIndexReady)return TEXT("Lecture de la carte regionale");
 if(!bRefreshStarted)return TEXT("Localisation du secteur de depart");
 if(!Available.Contains(CurrentKey))return TEXT("Position hors de la carte disponible");
 for(const FIntPoint& K:Desired)if(Failed.Contains(K))return TEXT("Un secteur est illisible. Consulter le journal.");
 int32 Count=0;for(const FIntPoint& K:Desired)if(Loaded.Contains(K))++Count;
 if(Count<Desired.Num())return FString::Printf(TEXT("Relief, routes et batiments : %d / %d secteurs"),Count,Desired.Num());
 return TEXT("Verification des collisions du terrain");
}
void ARuptureRegion::GetNearbyTrafficPaths(const FVector& Position,bool bFoot,TArray<FRupturePath>& Out){
 if(!bIndexReady)return;
 const FIntPoint Center=PositionKey(Position);
 TSet<FIntPoint> Keep;
 for(int32 DY=-1;DY<=1;++DY)for(int32 DX=-1;DX<=1;++DX){
  FIntPoint K(Center.X+DX,Center.Y+DY);if(!Available.Contains(K))continue;
  if(!IsDetailed(K)&&!Loaded.Contains(K))continue;
  Keep.Add(K);
  if(!TrafficCache.Contains(K)){
   FLocalRoutes Local;FString Json;
   if(FFileHelper::LoadFileToString(Json,*(DataDirectory/FString::Printf(TEXT("%d_%d.routes.json"),K.X,K.Y)))){
    TSharedPtr<FJsonObject> Root;auto Reader=TJsonReaderFactory<>::Create(Json);
    if(FJsonSerializer::Deserialize(Reader,Root)&&Root.IsValid()){
     auto Read=[&](const TCHAR* Name,TArray<FRupturePath>& Paths){
      const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;if(!Root->TryGetArrayField(Name,Rows)||!Rows)return;
      int32 Index=0;
      for(const auto& Row:*Rows){
       const auto O=Row->AsObject();if(!O.IsValid())continue;
       FRupturePath Path;Path.SpeedKmh=O->GetNumberField(TEXT("speed"));
       Path.RouteId=FString::Printf(TEXT("%d_%d_%s_%d"),K.X,K.Y,Name,Index++);
       const TArray<TSharedPtr<FJsonValue>>* Points=nullptr;if(!O->TryGetArrayField(TEXT("points"),Points)||!Points)continue;
       for(const auto& Value:*Points){
        const auto& P=Value->AsArray();if(P.Num()!=2)continue;
        Path.Points.Add(ChunkPosition(K)+(EastDirection*P[0]->AsNumber()+NorthDirection*P[1]->AsNumber())*100.);
       }
       if(Path.Points.Num()>=2){if(Name[0]==TEXT('c'))AdjustTrafficPath(Path);Paths.Add(MoveTemp(Path));}
      }
     };
     Read(TEXT("cars"),Local.Cars);Read(TEXT("feet"),Local.Feet);
    }
   }
   TrafficCache.Add(K,MoveTemp(Local));
  }
  const FLocalRoutes& Local=TrafficCache.FindChecked(K);
  for(const FRupturePath& P:bFoot?Local.Feet:Local.Cars){
   if(P.Points.Num()>1&&FVector::Dist2D(P.Points[0],Position)<160000)Out.Add(P);
  }
 }
 for(auto It=TrafficCache.CreateIterator();It;++It)if(!Keep.Contains(It.Key()))It.RemoveCurrent();
}
bool ARuptureRegion::IsDetailed(FIntPoint K)const{return DetailedTiles.Contains(FIntPoint(FMath::FloorToInt(K.X/2.),FMath::FloorToInt(K.Y/2.)));}
FVector ARuptureRegion::ChunkPosition(FIntPoint K)const{return (EastDirection*(K.X*RegionChunkSizeMetres-OriginMetres.X)+NorthDirection*(K.Y*RegionChunkSizeMetres-OriginMetres.Y))*100.;}
void ARuptureRegion::Refresh(const FVector& Player){
 const double X=FVector::DotProduct(Player,EastDirection)/100.+OriginMetres.X,Y=FVector::DotProduct(Player,NorthDirection)/100.+OriginMetres.Y;
 const int32 CX=FMath::FloorToInt(X/RegionChunkSizeMetres),CY=FMath::FloorToInt(Y/RegionChunkSizeMetres);
 CurrentKey=FIntPoint(CX,CY);bRefreshStarted=true;
 Desired.Reset();
 // Always keep current and prefetch adjacent chunks near their boundaries, up to 4 at once.
 for(int32 DY=-1;DY<=1;++DY)for(int32 DX=-1;DX<=1;++DX){
  FIntPoint K(CX+DX,CY+DY);if(!Available.Contains(K)||(IsDetailed(K)&&TreeMeshes.IsEmpty()&&BushMeshes.IsEmpty()))continue;
  const double GapX=FMath::Max(0.,FMath::Max(K.X*RegionChunkSizeMetres-X,X-(K.X+1)*RegionChunkSizeMetres)),GapY=FMath::Max(0.,FMath::Max(K.Y*RegionChunkSizeMetres-Y,Y-(K.Y+1)*RegionChunkSizeMetres));
  if(FMath::Max(GapX,GapY)<=PreloadMetres)Desired.Add(K);
 }
 for(auto It=Loaded.CreateIterator();It;++It){if(!Desired.Contains(It.Key())){if(IsValid(It.Value().Get()))It.Value()->Destroy();MapRoads.Remove(It.Key());LandData.Remove(It.Key());It.RemoveCurrent();}}
 if(Pending.IsValid()){
  if(!Pending.IsReady())return;
  auto Data=Pending.Get();if(Data.IsValid()&&Desired.Contains(PendingKey))Publish(PendingKey,Data);
  else if(!Data.IsValid()){Failed.Add(PendingKey);UE_LOG(LogTemp,Error,TEXT("Rupture: chunk %d,%d rejected"),PendingKey.X,PendingKey.Y);}
  Pending=TFuture<TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe>>();
 }
 double Best=1e30;bool Found=false;FIntPoint Key;
 for(const FIntPoint& K:Desired){
  if(Loaded.Contains(K)||Failed.Contains(K))continue;
  const double Dist=FMath::Square(X-(K.X+.5)*RegionChunkSizeMetres)+FMath::Square(Y-(K.Y+.5)*RegionChunkSizeMetres);
  if(Dist<Best){Best=Dist;Found=true;Key=K;}
 }
 if(!Found)return;
 PendingKey=Key;const FString File=DataDirectory/FString::Printf(TEXT("%d_%d.rup"),Key.X,Key.Y);const FCoordinates Co{EastDirection,NorthDirection,OriginMetres.Z};
 Pending=Async(EAsyncExecution::ThreadPool,[File,Co,Key](){return BuildChunk(File,Co,Key);});
}
void ARuptureRegion::Publish(FIntPoint Key,const TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe>& Data){
 AActor* A=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),FVector::ZeroVector,FRotator::ZeroRotator);if(!A)return;
 USceneComponent* Root=NewObject<USceneComponent>(A);A->SetRootComponent(Root);A->AddInstanceComponent(Root);Root->RegisterComponent();A->SetActorLocation(ChunkPosition(Key));
 auto Add=[&](const FSection& S,UMaterialInterface* Material,bool Collision,bool bDriveSurface=false,bool bRoad=false){
  if(S.I.IsEmpty())return;
  UProceduralMeshComponent* M=NewObject<UProceduralMeshComponent>(A);A->AddInstanceComponent(M);M->SetupAttachment(Root);M->SetMobility(EComponentMobility::Movable);M->bUseAsyncCooking=bRoad;M->bUseComplexAsSimpleCollision=true;
  M->SetCollisionProfileName(Collision?TEXT("BlockAll"):TEXT("NoCollision"));M->SetCollisionObjectType(ECC_WorldStatic);M->RegisterComponent();
  if(bDriveSurface)M->ComponentTags.Add(DriveSurfaceTag);
  if(bRoad)M->ComponentTags.Add(RoadSurfaceTag);
  M->CreateMeshSection_LinearColor(0,S.V,S.I,S.N,S.UV,S.Color,S.T,Collision);
  if(Material)M->SetMaterial(0,Material);
 };
 // Detailed tiles already have imported meshes: add the widened roads, draped on the imported ground, and vegetation.
 if(IsDetailed(Key)){
  FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureDrape),false);const FVector Origin=A->GetActorLocation();
  auto Drape=[&](FSection& S,double Lift){
   for(FVector& V:S.V){
    FHitResult Hit;const FVector W=Origin+V;
    if(!GetWorld()->LineTraceSingleByChannel(Hit,W+FVector(0,0,3000),W-FVector(0,0,3000),ECC_WorldStatic,Q))continue;
    const auto* SM=Cast<UStaticMeshComponent>(Hit.GetComponent());const UStaticMesh* HM=SM?SM->GetStaticMesh():nullptr;
    if(HM&&(HM->GetName().StartsWith(TEXT("terrain_"))||HM->GetName().StartsWith(TEXT("roads_"))))V.Z=Hit.ImpactPoint.Z-Origin.Z+Lift;
   }
  };
  // Only paved roads and their markings: the imported meshes already show tracks and paths.
  FSection Road=Data->Road,Marks=Data->Marks;Drape(Road,7.);Drape(Marks,10.);
  Add(Road,RoadMaterial,false);if(MarkMaterial)Add(Marks,MarkMaterial,false);
  // Embanked roads and ditches keep their height above the imported ground.
  auto DrapeRelative=[&](FSection& S){
   for(int32 K=0;K<S.V.Num();++K){
    FHitResult Hit;const FVector W=Origin+S.V[K];
    if(!GetWorld()->LineTraceSingleByChannel(Hit,W+FVector(0,0,3000),W-FVector(0,0,3000),ECC_WorldStatic,Q))continue;
    const auto* SM=Cast<UStaticMeshComponent>(Hit.GetComponent());const UStaticMesh* HM=SM?SM->GetStaticMesh():nullptr;
    if(HM&&HM->GetName().StartsWith(TEXT("terrain_")))S.V[K].Z=Hit.ImpactPoint.Z-Origin.Z+S.Color[K].R*100.;
   }
  };
  FSection Raised=Data->RaisedRoad,Ditch=Data->Ditch,Island=Data->Island;DrapeRelative(Raised);DrapeRelative(Ditch);DrapeRelative(Island);
  Add(Island,GroundMaterial,true,true,false);
  Add(Raised,RoadMaterial,true,true,true);Add(Ditch,GroundMaterial,true,true,false);
 }else{
  Add(Data->Ground,GroundMaterial,true,true);Add(Data->Road,RoadMaterial,true,true,true);
  Add(Data->RaisedRoad,RoadMaterial,true,true,true);Add(Data->Ditch,GroundMaterial,true,true,false);Add(Data->Gravel,GravelMaterial?GravelMaterial.Get():RoadMaterial.Get(),false);
  Add(Data->Walls,WallMaterial,true);Add(Data->Roof,RoofMaterial,true);
  if(MarkMaterial)Add(Data->Marks,MarkMaterial,false);
  Add(Data->Island,GroundMaterial,true,true,false);
  // Declared crops coloured on the ground (the detailed area shows the real fields on its aerial photo).
  for(const auto& F:Data->Fields)if(const TObjectPtr<UMaterialInterface>* M=FieldMaterials.Find(F.Key))Add(F.Value,*M,false);
 }
 SpawnFacades(A,Key,*Data);
 SpawnProps(A,Key,*Data);
 if(Data->Crop.Num()==1000000)LandData.Add(Key,Data);
 {TArray<FRuptureMapSegment>& M=MapRoads.FindOrAdd(Key);M=Data->Map;const FVector O=A->GetActorLocation();for(FRuptureMapSegment& G:M){G.A+=FVector2D(O.X,O.Y);G.B+=FVector2D(O.X,O.Y);}}
 SpawnFlora(A,Key,*Data);
 Loaded.Add(Key,A);
}
void ARuptureRegion::Tick(float Dt){
 Super::Tick(Dt);if(!bIndexReady)return;
 APlayerController* PC=GetWorld()->GetFirstPlayerController();if(PC&&PC->GetPawn()){const FVector Focus=RupturePlayerFocus(GetWorld());Refresh(Focus);UpdateCrops(Focus);}
}
void ARuptureRegion::EndPlay(const EEndPlayReason::Type Reason){
 for(auto& K:Loaded)if(IsValid(K.Value.Get()))K.Value->Destroy();Loaded.Empty();Super::EndPlay(Reason);
}

void ARuptureRegion::ApplyVisualPack(){
 // Realistic materials and vegetation from the City Park pack, when it is in the project.
 auto Mat=[](const TCHAR* Path)->UMaterialInterface*{return Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(),nullptr,Path,nullptr,LOAD_NoWarn|LOAD_Quiet));};
 TMap<UMaterialInterface*,UMaterialInterface*> Replace;
 auto Use=[&](TObjectPtr<UMaterialInterface>& Slot,const TCHAR* Path){
  UMaterialInterface* New=Mat(Path);if(!New)return;
  if(Slot&&Slot.Get()!=New)Replace.Add(Slot.Get(),New);
  Slot=New;
 };
 // Choices can be changed without recompiling in Content/RuptureRegion/visuals.json
 // ({"road":"/Game/...","ground":"","wall":"none",...}); "none" keeps the level's material.
 TMap<FString,FString> Pick={{TEXT("road"),TEXT("/Game/CityPark/Materials/Road/MI_Asphalt03.MI_Asphalt03")},
  {TEXT("gravel"),TEXT("/Game/CityPark/Materials/Ground/MI_Ground01.MI_Ground01")},
  {TEXT("ground"),TEXT("/Game/CityPark/Materials/Ground/MI_Ground02.MI_Ground02")},
  {TEXT("wall"),TEXT("none")},{TEXT("roof"),TEXT("none")}};
 {FString Json;TSharedPtr<FJsonObject> Root;
  if(FFileHelper::LoadFileToString(Json,*(DataDirectory/TEXT("visuals.json")))){auto Reader=TJsonReaderFactory<>::Create(Json);
   if(FJsonSerializer::Deserialize(Reader,Root)&&Root.IsValid())for(auto& Pair:Pick){FString V;if(Root->TryGetStringField(Pair.Key,V))Pair.Value=V;}}}
 auto UseKey=[&](TObjectPtr<UMaterialInterface>& Slot,const TCHAR* Key){const FString& V=Pick.FindChecked(Key);if(!V.IsEmpty()&&V!=TEXT("none"))Use(Slot,*V);};
 UseKey(RoadMaterial,TEXT("road"));UseKey(GravelMaterial,TEXT("gravel"));UseKey(GroundMaterial,TEXT("ground"));
 UseKey(WallMaterial,TEXT("wall"));UseKey(RoofMaterial,TEXT("roof"));
 // Road paint: engine basic material tinted off-white (always cooked with /Engine/BasicShapes).
 if(UMaterialInterface* Basic=Mat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"))){
  UMaterialInstanceDynamic* Paint=UMaterialInstanceDynamic::Create(Basic,this);Paint->SetVectorParameterValue(TEXT("Color"),FLinearColor(.82f,.82f,.78f));MarkMaterial=Paint;
 }
 // Detailed area: the imported roads (BD TOPO) and the widened regional roads (OSM) did not line up
 // and showed double roads. Keep only the widened roads with markings; the old ones keep their collision.
 for(TActorIterator<AActor> It(GetWorld());It;++It){
  TArray<UStaticMeshComponent*> Comps;It->GetComponents(Comps);
  for(UStaticMeshComponent* C:Comps)if(C->GetStaticMesh()&&C->GetStaticMesh()->GetName().StartsWith(TEXT("roads_")))C->SetHiddenInGame(true);
  // Water no longer carries the car: it is only detected (overlap) so the car can sink.
  for(UStaticMeshComponent* C:Comps)if(C->GetStaticMesh()&&C->GetStaticMesh()->GetName().StartsWith(TEXT("water_"))){
   C->SetMobility(EComponentMobility::Movable);C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionResponseToAllChannels(ECR_Overlap);
  }
 }
 int32 Swapped=0;
 if(!Replace.IsEmpty())for(TActorIterator<AActor> It(GetWorld());It;++It){
  TArray<UStaticMeshComponent*> Comps;It->GetComponents(Comps);
  for(UStaticMeshComponent* C:Comps)for(int32 J=0;J<C->GetNumMaterials();++J)if(UMaterialInterface** New=Replace.Find(C->GetMaterial(J))){C->SetMaterial(J,*New);++Swapped;}
 }
 auto Mesh=[](const FString& Path){return Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(),nullptr,*Path,nullptr,LOAD_NoWarn|LOAD_Quiet));};
 for(const TCHAR* N:{TEXT("Elm01"),TEXT("Elm02"),TEXT("Elm03"),TEXT("Elm04"),TEXT("Elm05"),TEXT("Elm06"),TEXT("Maple01"),TEXT("Maple02"),TEXT("Maple03"),TEXT("Maple04"),TEXT("AmurCork01"),TEXT("AmurCork02")}){
  if(UStaticMesh* M=Mesh(FString::Printf(TEXT("/Game/CityPark/Meshes/Flora/Trees/SM_%s.SM_%s"),N,N)))TreeMeshes.Add(M);
 }
 for(const TCHAR* N:{TEXT("Bush1_01"),TEXT("Bush1_02"),TEXT("Bush2_01"),TEXT("Bush2_02"),TEXT("Bush3_01"),TEXT("Bush4_01"),TEXT("Bush4_02"),TEXT("Bush5_01")}){
  if(UStaticMesh* M=Mesh(FString::Printf(TEXT("/Game/CityPark/Meshes/Flora/Bushs/SM_%s.SM_%s"),N,N)))BushMeshes.Add(M);
 }
 for(const TCHAR* N:{TEXT("grass01_1"),TEXT("grass01_3"),TEXT("grass02"),TEXT("grass03"),TEXT("grass06_1"),TEXT("grass09_1"),TEXT("Grass12_1"),TEXT("Grass13_1")}){
  if(UStaticMesh* M=Mesh(FString::Printf(TEXT("/Game/CityPark/Meshes/Flora/Grass/SM_%s.SM_%s"),N,N)))GrassMeshes.Add(M);
 }
 // Field plants (Tools/make-crop-plants.py): wheat, maize, sunflower, rapeseed.
 for(const TCHAR* N:{TEXT("SM_Wheat"),TEXT("SM_Maize"),TEXT("SM_Sunflower"),TEXT("SM_Rapeseed")}){
  if(UStaticMesh* M=Mesh(FString::Printf(TEXT("/Game/Rupture/Crops/%s/%s.%s"),N,N,N)))CropMeshes.Add(M);
 }
 // Crop colours on the ground (summer), by RPG kind: 2 wheat, 3 maize, 4 rapeseed, 5 sunflower, 6 barley, 9 bare soil, 16 soya, 17 fodder.
 if(UMaterialInterface* Basic=Mat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"))){
  const TPair<int32,FLinearColor> Colours[]={{2,FLinearColor(.42f,.33f,.12f)},{3,FLinearColor(.11f,.19f,.045f)},{4,FLinearColor(.3f,.31f,.06f)},{5,FLinearColor(.15f,.21f,.055f)},
   {6,FLinearColor(.47f,.39f,.18f)},{9,FLinearColor(.19f,.13f,.075f)},{16,FLinearColor(.14f,.21f,.065f)},{17,FLinearColor(.19f,.27f,.085f)}};
  for(const auto& C:Colours){UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Basic,this);M->SetVectorParameterValue(TEXT("Color"),C.Value);FieldMaterials.Add(C.Key,M);}
  UMaterialInstanceDynamic* G=UMaterialInstanceDynamic::Create(Basic,this);G->SetVectorParameterValue(TEXT("Color"),FLinearColor(.07f,.13f,.035f));IslandMaterial=G;
  const FLinearColor PropColours[]={FLinearColor(.02f,.25f,.42f),FLinearColor(.7f,.68f,.62f),FLinearColor(.82f,.82f,.8f),FLinearColor(.03f,.04f,.05f),FLinearColor(.25f,.25f,.26f),FLinearColor(.3f,.18f,.08f),FLinearColor(.35f,.12f,.05f)};
  for(const FLinearColor& C:PropColours){UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Basic,this);M->SetVectorParameterValue(TEXT("Color"),C);PropMaterials.Add(M);}
 }
 // Light distance haze, unless the level already has its own fog.
 bool bFog=false;for(TActorIterator<AExponentialHeightFog> It(GetWorld());It;++It)bFog=true;
 if(!bFog)if(AExponentialHeightFog* Fog=GetWorld()->SpawnActor<AExponentialHeightFog>()){
  UExponentialHeightFogComponent* C=Fog->GetComponent();C->SetFogDensity(.006f);C->SetFogHeightFalloff(.12f);C->SetStartDistance(25000.f);
  C->SetFogInscatteringColor(FLinearColor(.45f,.55f,.7f));C->SetDirectionalInscatteringColor(FLinearColor(.8f,.7f,.55f));
 }
 UE_LOG(LogTemp,Display,TEXT("Rupture: visual pack %s, %d materials swapped, %d trees, %d bushes"),Replace.IsEmpty()?TEXT("unchanged"):TEXT("loaded"),Swapped,TreeMeshes.Num(),BushMeshes.Num());
}
void ARuptureRegion::SpawnFlora(AActor* Chunk,FIntPoint Key,const FRuptureRegionData& Data){
 if(Data.Flora.IsEmpty()||(TreeMeshes.IsEmpty()&&BushMeshes.IsEmpty()&&GrassMeshes.IsEmpty()))return;
 const bool bDetailed=IsDetailed(Key);const FVector Origin=Chunk->GetActorLocation();
 TMap<UStaticMesh*,TArray<FTransform>> Groups;
 FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureFlora),false);
 for(const FRuptureFlora& F:Data.Flora){
  const auto& Set=F.Kind==2?GrassMeshes:F.Kind?BushMeshes:TreeMeshes;if(Set.IsEmpty())continue;
  FVector P=F.P;
  if(bDetailed){
   // Imported pilot meshes differ slightly from regional heights: rest on what is really there.
   FHitResult Hit;const FVector W=Origin+P;
   if(!GetWorld()->LineTraceSingleByChannel(Hit,W+FVector(0,0,8000),W-FVector(0,0,8000),ECC_WorldStatic,Q))continue;
   const auto* SM=Cast<UStaticMeshComponent>(Hit.GetComponent());const UStaticMesh* HitMesh=SM?SM->GetStaticMesh():nullptr;
   if(!HitMesh||!HitMesh->GetName().StartsWith(TEXT("terrain_")))continue;
   P.Z=Hit.ImpactPoint.Z-Origin.Z-15.;
  }
  Groups.FindOrAdd(Set[F.Variant%Set.Num()]).Add(FTransform(FRotator(0,F.Yaw,0),P,FVector(F.Scale)));
 }
 for(auto& G:Groups){
  const bool bTree=TreeMeshes.Contains(G.Key),bGrass=GrassMeshes.Contains(G.Key);
  auto* H=NewObject<UHierarchicalInstancedStaticMeshComponent>(Chunk);
  H->SetStaticMesh(G.Key);H->SetupAttachment(Chunk->GetRootComponent());H->SetMobility(EComponentMobility::Movable);
  H->SetCullDistances(bTree?18000:bGrass?2500:9000,bTree?30000:bGrass?4500:14000);H->SetCastShadow(bTree);
  H->SetCollisionEnabled(bTree?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
  if(bTree)H->SetCollisionProfileName(TEXT("BlockAll"));
  Chunk->AddInstanceComponent(H);H->RegisterComponent();
  H->AddInstances(G.Value,false,false);
 }
}
void ARuptureRegion::AdjustTrafficPath(FRupturePath& Path)const{
 // Routes are offset to the right of travel in east/north space. A level imported with mirrored
 // axes turns that into the left: run the route the other way so cars keep right.
 if(IsMirroredAxes())Algo::Reverse(Path.Points);
 // Roads are drawn wider than the source data: move the lane out by 70 cm, to the right in world space.
 TArray<FVector> Out=Path.Points;
 for(int32 J=0;J<Out.Num();++J){
  const FVector D=(Path.Points[FMath::Min(J+1,Out.Num()-1)]-Path.Points[FMath::Max(J-1,0)]).GetSafeNormal2D();
  Out[J]+=FVector::CrossProduct(FVector::UpVector,D)*70.;
 }
 Path.Points=MoveTemp(Out);
}
void ARuptureRegion::UnmirrorLevel(){
 // Levels imported before the axis fix put north on the wrong side: the pilot meshes, props and
 // imported routes are a mirror image of reality. Reflect them across the plane holding east and
 // up, then use the true north for streaming, so the whole map is the right way round.
 const FVector N=NorthDirection.GetSafeNormal();
 auto Reflect=[&](const FVector& P){return P-2.*FVector::DotProduct(P,N)*N;};
 const FVector X=Reflect(FVector::ForwardVector),Y=Reflect(FVector::RightVector),Z=Reflect(FVector::UpVector);
 const FMatrix M(FPlane(X.X,X.Y,X.Z,0),FPlane(Y.X,Y.Y,Y.Z,0),FPlane(Z.X,Z.Y,Z.Z,0),FPlane(0,0,0,1));
 int32 Count=0;
 for(TActorIterator<AActor> It(GetWorld());It;++It){
  AActor* A=*It;
  if(A==this||A->IsA<APawn>()||A->IsA<AController>()||A->IsA<AInfo>()||A->IsA<ARuptureTraffic>())continue;
  if(!A->FindComponentByClass<UStaticMeshComponent>()&&!A->IsA<APlayerStart>())continue;
  if(!A->GetRootComponent())continue;
  TArray<USceneComponent*> Scene;A->GetComponents(Scene);for(USceneComponent* C:Scene)C->SetMobility(EComponentMobility::Movable);
  A->SetActorTransform(FTransform(A->GetActorTransform().ToMatrixWithScale()*M),false,nullptr,ETeleportType::TeleportPhysics);
  ++Count;
 }
 for(TActorIterator<ARuptureDrivePawn> It(GetWorld());It;++It)It->ReflectPlacement(M);
 for(TActorIterator<ARuptureTraffic> It(GetWorld());It;++It){
  for(FRupturePath& P:It->CarPaths)for(FVector& V:P.Points)V=Reflect(V);
  for(FRupturePath& P:It->FootPaths)for(FVector& V:P.Points)V=Reflect(V);
 }
 bUnmirrored=true;UnmirrorMatrix=M;
 NorthDirection=-NorthDirection;
 UE_LOG(LogTemp,Warning,TEXT("Rupture: level imported mirrored, %d actors and the routes put back the right way round"),Count);
}

void ARuptureRegion::GetMapSegments(const FVector& Center,double Radius,TArray<FRuptureMapSegment>& Out)const{
 const FVector2D C(Center.X,Center.Y);const double R2=FMath::Square(Radius);
 for(const auto& E:MapRoads)for(const FRuptureMapSegment& G:E.Value){
  const FVector2D AB=G.B-G.A;const double L2=AB.SizeSquared();
  const double T=L2>0?FMath::Clamp(FVector2D::DotProduct(C-G.A,AB)/L2,0.,1.):0.;
  if(FVector2D::DistSquared(C,G.A+AB*T)<=R2)Out.Add(G);
 }
}
void ARuptureRegion::SpawnFacades(AActor* Chunk,FIntPoint Key,const FRuptureRegionData& Data){
 if(Data.Facades.IsEmpty())return;
 auto Mid=[&](FLinearColor Color)->UMaterialInterface*{
  UMaterialInterface* Base=Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(),nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
  if(!Base)return nullptr;UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Base,Chunk);M->SetVectorParameterValue(TEXT("Color"),Color);return M;
 };
 UMaterialInterface* Mats[4]={Mid(FLinearColor(.86f,.85f,.82f)),Mid(FLinearColor(.035f,.05f,.065f)),Mid(FLinearColor(.24f,.14f,.07f)),Mid(FLinearColor(.29f,.17f,.08f))};
 const bool bDetailed=IsDetailed(Key);const FVector Origin=Chunk->GetActorLocation();
 FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureFacade),false);
 // 500 m blocks so far blocks are culled; sections: 0 frames, 1 glass, 2 shutters, 3 doors.
 TMap<int32,TArray<FSection>> Blocks;
 const double BlockSize=RegionChunkSizeMetres*100./8.;
 for(const FRuptureFacade& F0:Data.Facades){
  FRuptureFacade F=F0;
  if(bDetailed){
   // Snap onto the imported wall; skip when there is no wall there.
   FHitResult Hit;const FVector W=Origin+F.C;
   if(!GetWorld()->LineTraceSingleByChannel(Hit,W+F.N*250.,W-F.N*350.,ECC_WorldStatic,Q))continue;
   const auto* SM=Cast<UStaticMeshComponent>(Hit.GetComponent());const UStaticMesh* HM=SM?SM->GetStaticMesh():nullptr;
   if(!HM||HM->GetName().StartsWith(TEXT("terrain_"))||HM->GetName().StartsWith(TEXT("roads_"))||HM->GetName().StartsWith(TEXT("water_")))continue;
   if(FVector::DotProduct(Hit.ImpactNormal,F.N)<.6)continue;
   F.N=Hit.ImpactNormal;F.U=FVector::CrossProduct(FVector::UpVector,F.N).GetSafeNormal();if(F.U.IsNearlyZero())continue;
   F.C=Hit.ImpactPoint-Origin;
  }
  const int32 BX=FMath::Clamp(FMath::FloorToInt(F.C.X/BlockSize),-16,16),BY=FMath::Clamp(FMath::FloorToInt(F.C.Y/BlockSize),-16,16);
  TArray<FSection>& S=Blocks.FindOrAdd((BY+16)*64+BX+16);if(S.IsEmpty())S.SetNum(4);
  auto Quad=[&](FSection& Out,const FVector& Centre,double W,double H,double Off){
   const FVector C=Centre+F.N*Off,X=F.U*(W*.5),Z=FVector(0,0,H*.5);
   Out.Polygon({C-X-Z,C+X-Z,C+X+Z,C-X+Z},F.N,{FVector2D(0,1),FVector2D(1,1),FVector2D(1,0),FVector2D(0,0)});
  };
  if(F.bDoor){
   Quad(S[0],F.C,F.W+16.,F.H+8.,3.);Quad(S[3],F.C-FVector(0,0,2.),F.W,F.H,5.);
  }else{
   Quad(S[0],F.C,F.W+18.,F.H+18.,3.);Quad(S[1],F.C,F.W,F.H,5.);
   Quad(S[2],F.C-F.U*(F.W*.75+12.),F.W*.5,F.H+10.,4.);Quad(S[2],F.C+F.U*(F.W*.75+12.),F.W*.5,F.H+10.,4.);
  }
 }
 for(auto& E:Blocks){
  UProceduralMeshComponent* M=NewObject<UProceduralMeshComponent>(Chunk);Chunk->AddInstanceComponent(M);M->SetupAttachment(Chunk->GetRootComponent());
  M->SetMobility(EComponentMobility::Movable);M->SetCollisionEnabled(ECollisionEnabled::NoCollision);M->SetCastShadow(false);M->SetCullDistance(90000.f);M->RegisterComponent();
  for(int32 I=0;I<4;++I){const FSection& S=E.Value[I];if(S.I.IsEmpty())continue;M->CreateMeshSection_LinearColor(I,S.V,S.I,S.N,S.UV,S.Color,S.T,false);if(Mats[I])M->SetMaterial(I,Mats[I]);}
 }
}

void ARuptureRegion::SpawnProps(AActor* Chunk,FIntPoint Key,const FRuptureRegionData& Data){
 if(Data.Props.IsEmpty()||PropMaterials.Num()<7)return;
 // Sections: 0 pool water, 1 stone coping, 2 white body, 3 dark glass, 4 grey roof and chassis, 5 wood deck, 6 stripe.
 TArray<FSection> S;S.SetNum(7);
 const FCoordinates Co{EastDirection,NorthDirection,OriginMetres.Z};const bool bDetailed=IsDetailed(Key);const FVector Origin=Chunk->GetActorLocation();
 FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureProps),false);
 for(const FRuptureProp& P:Data.Props){
  double Z=Height(Data.Heights,P.X,P.Y);
  if(bDetailed){
   FHitResult Hit;const FVector W=Origin+Co.Point(FVector(P.X,P.Y,Z));
   if(!GetWorld()->LineTraceSingleByChannel(Hit,W+FVector(0,0,8000),W-FVector(0,0,8000),ECC_WorldStatic,Q))continue;
   const auto* SM=Cast<UStaticMeshComponent>(Hit.GetComponent());const UStaticMesh* HM=SM?SM->GetStaticMesh():nullptr;
   if(!HM||!HM->GetName().StartsWith(TEXT("terrain_")))continue;
   Z=(Hit.ImpactPoint.Z-Origin.Z)/100.+OriginMetres.Z;
  }
  const FVector B(P.X,P.Y,Z);
  auto Box=[&](int32 Sec,double OX,double OY,double OZ,double HX,double HY,double HZ){PropBox(S[Sec],Co,B,P.Yaw,FVector(OX,OY,OZ),FVector(HX,HY,HZ));};
  switch(P.Kind){
  case 0: // pool, 8 x 4 m, water just below the stone edge
   Box(0,0,0,-.02,4,2,.03);
   Box(1,0,2.2,0,4.4,.2,.07);Box(1,0,-2.2,0,4.4,.2,.07);Box(1,4.2,0,0,.2,2,.07);Box(1,-4.2,0,0,.2,2,.07);
   break;
  case 1: // mobile home, 10 x 3.4 m on blocks, with its deck
   for(double X=-4;X<=4;X+=2)Box(4,X,0,0,.25,1.3,.25);
   Box(2,0,0,.5,5,1.7,1.25);Box(4,0,0,3.,5.15,1.85,.08);
   for(double X:{-3.3,.6,3.4})Box(3,X,1.72,1.45,.6,.03,.45);
   for(double X:{-2.6,2.6})Box(3,X,-1.72,1.45,.6,.03,.45);
   Box(3,-1.3,1.72,.65,.45,.03,1.);Box(5,-1.3,2.85,0,1.7,1.1,.28);
   break;
  case 2: // caravan, 6.5 x 2.3 m
   for(double Y:{-1.2,1.2})Box(3,-.3,Y,0,.32,.1,.32);
   Box(2,0,0,.35,3.2,1.15,1.15);Box(6,0,0,.95,3.22,1.17,.1);Box(4,3.9,0,.3,.7,.06,.06);
   for(double Y:{-1.17,1.17})for(double X:{-1.7,1.6})Box(3,X,Y,1.55,.5,.03,.32);
   Box(3,.2,1.17,.45,.33,.03,.85);
   break;
  default: // van, 5.4 x 2 m
   for(double X:{-1.8,1.7})for(double Y:{-.98,.98})Box(3,X,Y,0,.34,.12,.34);
   Box(2,0,0,.3,2.7,1.,1.05);Box(3,2.72,0,1.35,.03,.86,.38);
   for(double Y:{-1.01,1.01})Box(3,1.7,Y,1.45,.5,.03,.3);
   break;
  }
 }
 UProceduralMeshComponent* M=NewObject<UProceduralMeshComponent>(Chunk);Chunk->AddInstanceComponent(M);M->SetupAttachment(Chunk->GetRootComponent());
 M->SetMobility(EComponentMobility::Movable);M->bUseComplexAsSimpleCollision=true;M->SetCollisionProfileName(TEXT("BlockAll"));M->SetCollisionObjectType(ECC_WorldStatic);
 M->SetCullDistance(60000.f);M->RegisterComponent();
 for(int32 I=0;I<S.Num();++I){if(S[I].I.IsEmpty())continue;M->CreateMeshSection_LinearColor(I,S[I].V,S[I].I,S[I].N,S[I].UV,S[I].Color,S[I].T,I>=2&&I!=3);M->SetMaterial(I,PropMaterials[I]);}
 UE_LOG(LogTemp,Display,TEXT("Rupture: chunk %d,%d props %d (pools, mobile homes, caravans)"),Key.X,Key.Y,Data.Props.Num());
}
void ARuptureRegion::UpdateCrops(const FVector& Player){
 if(CropMeshes.Num()<4)return;
 if(!CropHolder){CropHolder=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),FVector::ZeroVector,FRotator::ZeroRotator);if(!CropHolder)return;
  USceneComponent* Root=NewObject<USceneComponent>(CropHolder);CropHolder->SetRootComponent(Root);CropHolder->AddInstanceComponent(Root);Root->RegisterComponent();}
 constexpr double CS=24.;constexpr int32 Reach=3;
 const double X=FVector::DotProduct(Player,EastDirection)/100.+OriginMetres.X,Y=FVector::DotProduct(Player,NorthDirection)/100.+OriginMetres.Y;
 const int32 CX=FMath::FloorToInt(X/CS),CY=FMath::FloorToInt(Y/CS);
 for(auto It=CropCells.CreateIterator();It;++It){
  if(FMath::Max(FMath::Abs(It.Key().X-CX),FMath::Abs(It.Key().Y-CY))<=Reach+1)continue;
  for(UHierarchicalInstancedStaticMeshComponent* C:It.Value())if(IsValid(C))C->DestroyComponent();It.RemoveCurrent();
 }
 int32 Budget=3;
 for(int32 R=0;R<=Reach&&Budget>0;++R)for(int32 DY=-R;DY<=R&&Budget>0;++DY)for(int32 DX=-R;DX<=R&&Budget>0;++DX){
  if(FMath::Max(FMath::Abs(DX),FMath::Abs(DY))!=R)continue;
  const FIntPoint CellKey(CX+DX,CY+DY);if(CropCells.Contains(CellKey))continue;
  --Budget;TArray<UHierarchicalInstancedStaticMeshComponent*>& Made=CropCells.Add(CellKey);
  const double GX=(CellKey.X+.5)*CS,GY=(CellKey.Y+.5)*CS;
  const FIntPoint K(FMath::FloorToInt(GX/RegionChunkSizeMetres),FMath::FloorToInt(GY/RegionChunkSizeMetres));
  // Sector not streamed yet (or without crops): try again later only if it may still come.
  const TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe>* Found=LandData.Find(K);
  if(!Found||!Found->IsValid()){if(!Loaded.Contains(K)&&!IsDetailed(K))CropCells.Remove(CellKey);continue;}
  const FRuptureRegionData& D=**Found;const double LX=GX-K.X*RegionChunkSizeMetres,LY=GY-K.Y*RegionChunkSizeMetres;
  auto At=[&](double PX,double PY,const TArray<uint8>& G){return G[FMath::Clamp(int32(PY/4.),0,999)*1000+FMath::Clamp(int32(PX/4.),0,999)];};
  const uint8 Kind=At(LX,LY,D.Crop);
  // Plant per crop: mesh, spacing along the row, between rows (metres), and how far it is drawn.
  int32 MeshIndex=-1;double Step=1,RowGap=1;
  switch(Kind){case 2:case 6:MeshIndex=0;Step=.95;RowGap=.95;break;case 3:MeshIndex=1;Step=.9;RowGap=1.05;break;case 5:MeshIndex=2;Step=.85;RowGap=1.;break;case 4:MeshIndex=3;Step=1.;RowGap=1.;break;default:break;}
  if(MeshIndex<0||(MeshIndex==0&&R>2))continue;
  const double Angle=At(LX,LY,D.CropAngle)*PI/256.;const FVector2D U(FMath::Cos(Angle),FMath::Sin(Angle)),V(-U.Y,U.X);
  const bool bDetailed=IsDetailed(K);const FVector ChunkO=ChunkPosition(K);
  FCollisionQueryParams Q(SCENE_QUERY_STAT(RuptureCrops),false);
  FRandomStream Rng(GetTypeHash(CellKey));TArray<FTransform> Out;
  const FVector2D CellMin(CellKey.X*CS-K.X*RegionChunkSizeMetres,CellKey.Y*CS-K.Y*RegionChunkSizeMetres);
  for(double A=-CS;A<=CS;A+=RowGap)for(double B=-CS;B<=CS;B+=Step){
   const FVector2D P=FVector2D(LX,LY)+V*A+U*(B+Rng.FRandRange(-.12,.12));
   if(P.X<CellMin.X||P.Y<CellMin.Y||P.X>=CellMin.X+CS||P.Y>=CellMin.Y+CS||P.X<0||P.Y<0||P.X>=4000||P.Y>=4000)continue;
   if(At(P.X,P.Y,D.Crop)!=Kind)continue;
   const FVector Local=(EastDirection*P.X+NorthDirection*P.Y)*100.;
   double Z=(Height(D.Heights,P.X,P.Y)-OriginMetres.Z)*100.;
   if(bDetailed){
    FHitResult Hit;const FVector W=ChunkO+Local;
    if(!GetWorld()->LineTraceSingleByChannel(Hit,W+FVector(0,0,500000),W-FVector(0,0,500000),ECC_WorldStatic,Q))continue;
    const auto* SM=Cast<UStaticMeshComponent>(Hit.GetComponent());const UStaticMesh* HM=SM?SM->GetStaticMesh():nullptr;
    if(!HM||!HM->GetName().StartsWith(TEXT("terrain_")))continue;
    Z=Hit.ImpactPoint.Z-ChunkO.Z;
   }
   const double Yaw=MeshIndex==2?EastDirection.Rotation().Yaw:Rng.FRandRange(0,360);
   Out.Add(FTransform(FRotator(0,Yaw,0),ChunkO+Local+FVector(0,0,Z-4.),FVector(Rng.FRandRange(.88f,1.12f))));
  }
  if(Out.IsEmpty())continue;
  auto* H=NewObject<UHierarchicalInstancedStaticMeshComponent>(CropHolder);H->SetStaticMesh(CropMeshes[MeshIndex]);H->SetupAttachment(CropHolder->GetRootComponent());
  H->SetMobility(EComponentMobility::Movable);H->SetCollisionEnabled(ECollisionEnabled::NoCollision);H->SetCastShadow(false);
  const float Far=(MeshIndex==0?2.:3.)*CS*100.f;H->SetCullDistances(Far*.75f,Far);
  CropHolder->AddInstanceComponent(H);H->RegisterComponent();H->AddInstances(Out,false,true);Made.Add(H);
 }
}
