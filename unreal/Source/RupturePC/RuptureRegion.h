#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Async/Future.h"
#include "RuptureDrive.h"
#include "RuptureRegion.generated.h"

class UMaterialInterface;
class UStaticMesh;
class UHierarchicalInstancedStaticMeshComponent;
struct FRuptureDestination { FString Name; FVector Position=FVector::ZeroVector; float Yaw=0; };
struct FRuptureRegionData;

// Native streaming layer: loads only geographically adjacent 4km chunks.
// All worker-thread data is plain geometry; UObjects are created on the game thread.
UCLASS()
class RUPTUREPC_API ARuptureRegion : public AActor {
 GENERATED_BODY()
public:
 ARuptureRegion();
 UPROPERTY(EditAnywhere,BlueprintReadWrite) FVector EastDirection=FVector(1,0,0);
 UPROPERTY(EditAnywhere,BlueprintReadWrite) FVector NorthDirection=FVector(0,1,0);
 UPROPERTY(EditAnywhere,BlueprintReadWrite) FVector OriginMetres=FVector(3277,-40012,190);
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TArray<FIntPoint> DetailedTiles;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<UMaterialInterface> GroundMaterial;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<UMaterialInterface> RoadMaterial;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<UMaterialInterface> WallMaterial;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<UMaterialInterface> RoofMaterial;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) TObjectPtr<UMaterialInterface> GravelMaterial;
 UPROPERTY(EditAnywhere,BlueprintReadWrite) float PreloadMetres=1400;
 bool IsIndexReady() const { return bIndexReady; }
 bool IsIndexFailed() const { return bIndexFailed; }
 bool IsAreaReady(const FVector& Position) const;
 bool IsPositionStreamed(const FVector& Position) const;
 bool TraceDriveSurface(FHitResult& Ground,const FVector& Start,const FVector& End,const AActor* Ignore) const;
 static bool IsRoadSurface(const UPrimitiveComponent* Component);
 void RetryFailedSectors();
 const TArray<FRuptureDestination>& GetDestinations()const{return Destinations;}
 void GetMapSegments(const FVector& Center,double Radius,TArray<FRuptureMapSegment>& Out)const;
 bool IsTravelPositionAvailable(const FVector& Position)const;
 FVector RegionToWorld(double East,double North,double Height)const{return (EastDirection*(East-OriginMetres.X)+NorthDirection*(North-OriginMetres.Y)+FVector::UpVector*(Height-OriginMetres.Z))*100.;}
 void GetNearbyTrafficPaths(const FVector& Position,bool bFoot,TArray<FRupturePath>& Out);
 bool IsMirroredAxes()const{return FVector::CrossProduct(NorthDirection,EastDirection).Z<=0;}
 void AdjustTrafficPath(FRupturePath& Path)const;
 float LoadingProgress() const;
 FString LoadingStatus() const;
 virtual void BeginPlay() override;
 virtual void Tick(float Dt) override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
 UPROPERTY() TMap<FIntPoint,TObjectPtr<AActor>> Loaded;
 UPROPERTY() TObjectPtr<UMaterialInterface> MarkMaterial;
 UPROPERTY() TArray<TObjectPtr<UStaticMesh>> TreeMeshes;
 UPROPERTY() TArray<TObjectPtr<UStaticMesh>> BushMeshes;
 UPROPERTY() TArray<TObjectPtr<UStaticMesh>> GrassMeshes;
 UPROPERTY() TArray<TObjectPtr<UStaticMesh>> CropMeshes;
 UPROPERTY() TMap<int32,TObjectPtr<UMaterialInterface>> FieldMaterials;
 UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> PropMaterials;
 UPROPERTY() TObjectPtr<UMaterialInterface> IslandMaterial;
 UPROPERTY() TObjectPtr<AActor> CropHolder;
 // Land use kept for the sectors that have crops, so the plants can be laid out around the player.
 TMap<FIntPoint,TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe>> LandData;
 TMap<FIntPoint,TArray<UHierarchicalInstancedStaticMeshComponent*>> CropCells;
 void UpdateCrops(const FVector& Player);
 void SpawnProps(AActor* Chunk,FIntPoint Key,const FRuptureRegionData& Data);
 void ApplyVisualPack();
 void UnmirrorLevel();
 bool bUnmirrored=false;FMatrix UnmirrorMatrix=FMatrix::Identity;
public:
 // Positions saved while the level was still mirrored: move them to the corrected map.
 void FixLegacyPlacement(FVector& Position,float& Yaw)const{if(!bUnmirrored)return;Position=UnmirrorMatrix.TransformPosition(Position);const FVector F=UnmirrorMatrix.TransformVector(FRotator(0,Yaw,0).Vector());Yaw=F.Rotation().Yaw;}
private:
 void SpawnFlora(AActor* Chunk,FIntPoint Key,const FRuptureRegionData& Data);
 void SpawnFacades(AActor* Chunk,FIntPoint Key,const FRuptureRegionData& Data);
 TMap<FIntPoint,TArray<FRuptureMapSegment>> MapRoads;
 TSet<FIntPoint> Available,Failed,Desired;
 TFuture<TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe>> Pending;
 FIntPoint PendingKey=FIntPoint::ZeroValue;
 FString DataDirectory;
 TArray<FRuptureDestination> Destinations;
 bool bIndexReady=false,bIndexFailed=false;
 bool bRefreshStarted=false;
 struct FLocalRoutes {TArray<FRupturePath> Cars,Feet;};
 TMap<FIntPoint,FLocalRoutes> TrafficCache;
 FIntPoint CurrentKey=FIntPoint::ZeroValue;
 FIntPoint PositionKey(const FVector& P) const;
 bool HasGroundCollision(const FVector& Position) const;
 void Refresh(const FVector& Player);
 void Publish(FIntPoint Key,const TSharedPtr<FRuptureRegionData,ESPMode::ThreadSafe>& Data);
 bool IsDetailed(FIntPoint Key)const;
 FVector ChunkPosition(FIntPoint Key)const;
};
