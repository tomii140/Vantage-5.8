
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/CryptoFinanceSubsystem.h"
#include "ACryptoTerminalActor.generated.h"

class ACryptoSlotActor;
class UTexture2D;
class USceneComponent;

/**
 * Modos disponibles para distribuir espacialmente los slots.
 */
UENUM(BlueprintType)
enum class ETerminalMode : uint8
{
    Mode3D_Horizontal UMETA(DisplayName = "3D Horizontal"),
    Mode3D_Vertical   UMETA(DisplayName = "3D Vertical"),
    Mode3D_Diagonal   UMETA(DisplayName = "3D Diagonal"),
    Mode3D_Circular   UMETA(DisplayName = "3D Circular")
};

/** Notifica qué activo financiero fue seleccionado desde un slot. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FOnCryptoAssetSelected,
    const FString&,
    AssetSymbol
);

/** Notifica que el estado de paginación del terminal cambió. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnTerminalNavigationUpdated);

/**
 * Actor principal del terminal de criptomonedas Vantage.
 */
UCLASS()
class VANTAGE_API ACryptoTerminalActor : public AActor
{
    GENERATED_BODY()

public:

    ACryptoTerminalActor();

    // ========================================================
    // DEBUG
    // ========================================================

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Debug",
        meta = (ClampMin = "0.1"))
    float PrintInterval = 2.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Debug")
    bool bEnableDebugOutput = true;

    // ========================================================
    // DIAGNÓSTICOS
    // ========================================================

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics")
    bool bEnableDiagnostics = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics")
    bool bEnableDetailedDiagnostics = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics",
        meta = (ClampMin = "1.0", ClampMax = "60.0"))
    float DiagnosticInterval = 5.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics")
    bool bLogOnlyChanges = true;

    // ========================================================
    // DISTRIBUCIÓN DE SLOTS
    // ========================================================

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout")
    ETerminalMode CurrentLayoutMode = ETerminalMode::Mode3D_Horizontal;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout",
        meta = (ClampMin = "1", ClampMax = "25"))
    int32 DisplaySlotCount = 5;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout",
        meta = (ClampMin = "1.0"))
    float SlotSpacing = 120.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout",
        meta = (ClampMin = "1.0"))
    float CircularLayoutRadius = 200.0f;

    // ========================================================
    // TRANSFORMACIÓN DE SLOTS
    // ========================================================

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vantage|Components")
    TObjectPtr<USceneComponent> SlotsRootComponent;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout|Transform")
    FVector SlotsRelativeLocation = FVector::ZeroVector;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout|Transform")
    FRotator SlotsRelativeRotation = FRotator::ZeroRotator;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Layout|Transform")
    FVector SlotsRelativeScale = FVector::OneVector;

    // ========================================================
    // ACTIVOS E ICONOS
    // ========================================================

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Setup")
    TSubclassOf<ACryptoSlotActor> BaseSlotClass;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Setup")
    TMap<FString, TObjectPtr<UTexture2D>> CoinTextureMap;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Setup")
    bool bSpawnSlotActors = true;

    // ========================================================
    // EVENTOS
    // ========================================================

    UPROPERTY(BlueprintAssignable, Category = "Vantage|Events")
    FOnCryptoAssetSelected OnCryptoAssetSelected;

    UPROPERTY(BlueprintAssignable, Category = "Vantage|Events|Pagination")
    FOnTerminalNavigationUpdated OnTerminalNavigationUpdated;

    // ========================================================
    // PAGINACIÓN
    // ========================================================

    UFUNCTION(BlueprintCallable, Category = "Vantage|Terminal")
    static void SetGlobalScrollOffset(int32 NewOffset);

    UFUNCTION(BlueprintPure, Category = "Vantage|Terminal")
    static int32 GetGlobalScrollOffset();

    UFUNCTION(BlueprintCallable, Category = "Vantage|Terminal|Pagination")
    void NavigatePage(int32 PageDelta);

    UFUNCTION(BlueprintPure, Category = "Vantage|Terminal|Pagination")
    int32 GetCurrentPageIndex() const;

    UFUNCTION(BlueprintCallable, Category = "Vantage|Terminal|Pagination")
    int32 GetTotalPageCount();

    UFUNCTION(BlueprintCallable, Category = "Vantage|Terminal")
    void RefreshTerminal();

    UFUNCTION(BlueprintCallable, Category = "Vantage|Layout")
    FVector CalculateSlotPosition(int32 Index, int32 TotalElements) const;

    UFUNCTION(BlueprintCallable, Category = "Vantage|Input")
    void HandleSlotTap(const FString& AssetSymbol);

    // ========================================================
    // FILTRO DE SLOTS INACTIVOS
    // ========================================================

    UFUNCTION(BlueprintCallable, Category = "Vantage|Terminal|Filter")
    void SetHideInactiveSlots(bool bHide);

    UFUNCTION(BlueprintPure, Category = "Vantage|Terminal|Filter")
    bool GetHideInactiveSlots() const
    {
        return bHideInactiveSlots;
    }

protected:

    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    UFUNCTION()
    void HandleCryptoDataUpdated(
        const TArray<FCryptoAssetData>& UpdatedAssets
    );

public:

    virtual void Tick(float DeltaTime) override;

private:

    // ========================================================
    // ESTADO INTERNO
    // ========================================================

    UPROPERTY(Transient)
    TObjectPtr<UCryptoFinanceSubsystem> FinanceSubsystem;

    UPROPERTY(Transient)
    TArray<TObjectPtr<ACryptoSlotActor>> SpawnedSlots;

    float TimeSinceLastPrint = 0.0f;

    int32 LastAppliedScrollOffset = INDEX_NONE;

    // Último estado de navegación notificado.
    int32 LastNotifiedAssetCount = INDEX_NONE;
    int32 LastNotifiedDisplaySlotCount = INDEX_NONE;
    int32 LastNotifiedScrollOffset = INDEX_NONE;

    bool bLastNotifiedHideInactiveSlots = false;

    static int32 GlobalScrollOffset;

    // ========================================================
    // FILTRO
    // ========================================================

    bool bHideInactiveSlots = false;

    void GetFilteredAssetSnapshot(
        TArray<FCryptoAssetData>& OutAssets,
        TArray<FCryptoAssetStatus>& OutStatuses
    ) const;

    // ========================================================
    // DIAGNÓSTICOS
    // ========================================================

    FTimerHandle DiagnosticTimerHandle;

    FString LastDiagnosticSummary;

    // ========================================================
    // GESTIÓN DE SLOTS
    // ========================================================

    void CreateSlotActors();

    void UpdateVisibleSlots(
        const TArray<FCryptoAssetData>* UpdatedAssets = nullptr
    );

    void NotifyNavigationIfChanged(int32 TotalAssets);

    void ClampScrollOffset(int32 TotalAssets);

    bool ResolveAssetPresentation(
        const FString& AssetSymbol,
        FString& OutAssetKey,
        UTexture2D*& OutIconTexture
    ) const;

    void ApplySlotsRootTransform();

    UCryptoFinanceSubsystem* ResolveFinanceSubsystem();

    void PrintVisibleAssets() const;

    // ========================================================
    // DIAGNÓSTICOS PERIÓDICOS
    // ========================================================

    void StartDiagnosticTimer();

    void StopDiagnosticTimer();

    void EmitPeriodicDiagnostics();
};
