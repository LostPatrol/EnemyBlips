// Editor-only declarations. Runtime objects and functions come from /Script/FSD.
#pragma once
#include "CoreMinimal.h"
#include "AIController.h"
#include "Components/StaticMeshComponent.h"
#include "StockScanner.generated.h"

UCLASS(BlueprintType)
class UHealthComponentBase : public UActorComponent
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure)
    bool IsAlive() const { return true; }
};

UCLASS(BlueprintType)
class AFSDPawn : public APawn
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure)
    bool IsElite() const { return false; }
    UFUNCTION(BlueprintPure)
    uint8 GetAttitude() const { return 0; }
    UFUNCTION(BlueprintPure)
    UHealthComponentBase* GetHealthComponent() const { return nullptr; }
};
UCLASS(meta=(BlueprintSpawnableComponent))
class UTerrainScannerStaticMesh : public UStaticMeshComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadWrite)
    bool bVisibleAtBeginPlay;

    UPROPERTY(BlueprintReadWrite)
    bool bUseFogOfWar;

    UPROPERTY(BlueprintReadOnly)
    bool bVisibleOnScanner;

    UFUNCTION(BlueprintCallable)
    void SetVisibleOnScanner(bool InShowOnScanner) {}
};

UCLASS()
class ATerrainScannerItem : public AActor
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly)
    bool IsLookingAtMap;
};
