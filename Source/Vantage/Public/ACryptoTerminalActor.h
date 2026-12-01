
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CryptoFinanceSubsystem.h"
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

/**
 * Notifica que el estado de paginación del terminal cambió.
 * ACryptoNavigationActor escucha este evento para refrescar el widget.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnTerminalNavigationUpdated);

/**
 * Actor principal del terminal de criptomonedas Vantage.
 *
 * RESPONSABILIDADES:
 * - Obtener y distribuir datos del Subsystem financiero.
 * - Crear y administrar los actores visuales de slots.
 * - Resolver las KEY y texturas de los activos.
 * - Calcular la distribución espacial.
 * - Administrar la paginación.
 * - Emitir diagnósticos periódicos sin intervenir en el flujo financiero.
 *
 * La navegación vive en ACryptoNavigationActor, un Actor independiente.
 *
 * Jerarquía:
 * RootComponent
 * └── SlotsRootComponent
 *     └── SpawnedSlots
 */
UCLASS()
class VANTAGE_API ACryptoTerminalActor : public AActor
{
    GENERATED_BODY()

public:

    ACryptoTerminalActor();

    // ========================================================
    // CONFIGURACIÓN DE DEPURACIÓN EN PANTALLA
    // ========================================================

    /** Intervalo entre impresiones de información en pantalla. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Debug",
        meta = (ClampMin = "0.1"))
    float PrintInterval = 2.0f;

    /** Habilita o deshabilita la información de depuración en pantalla. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Debug")
    bool bEnableDebugOutput = true;

    // ========================================================
    // CONFIGURACIÓN DE DIAGNÓSTICOS PERIÓDICOS
    // ========================================================

    /**
     * Activa el resumen periódico del estado de los slots.
     * No controla ni modifica la frecuencia de actualización financiera.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics")
    bool bEnableDiagnostics = true;

    /**
     * Activa información individual de cada slot durante el diagnóstico.
     * Se ejecuta únicamente cuando vence DiagnosticInterval.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics")
    bool bEnableDetailedDiagnostics = false;

    /** Intervalo entre diagnósticos, expresado en segundos. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics",
        meta = (ClampMin = "1.0", ClampMax = "60.0"))
    float DiagnosticInterval = 5.0f;

    /**
     * Si está activo, solo imprime el resumen cuando cambia su contenido.
     * Los diagnósticos detallados se mantienen sujetos al temporizador.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Diagnostics")
    bool bLogOnlyChanges = true;

    // ========================================================
    // CONFIGURACIÓN DE DISTRIBUCIÓN DE SLOTS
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
    // TRANSFORMACIÓN DEL GRUPO DE SLOTS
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
    // CONFIGURACIÓN DE ACTIVOS E ICONOS
    // ========================================================

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Setup")
    TSubclassOf<ACryptoSlotActor> BaseSlotClass;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Setup")
    TMap<FString, TObjectPtr<UTexture2D>> CoinTextureMap;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Setup")
    bool bSpawnSlotActors = true;

    // ========================================================
    // EVENTOS PÚBLICOS
    // ========================================================

    UPROPERTY(BlueprintAssignable, Category = "Vantage|Events")
    FOnCryptoAssetSelected OnCryptoAssetSelected;

    UPROPERTY(BlueprintAssignable, Category = "Vantage|Events|Pagination")
    FOnTerminalNavigationUpdated OnTerminalNavigationUpdated;

    // ========================================================
    // API PÚBLICA: PAGINACIÓN Y ACTUALIZACIÓN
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

protected:

    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    /** Callback del Subsystem financiero cuando cambian los datos. */
    UFUNCTION()
    void HandleCryptoDataUpdated(const TArray<FCryptoAssetData>& UpdatedAssets);

public:

    /** Detecta cambios de página y controla la depuración en pantalla. */
    virtual void Tick(float DeltaTime) override;

private:

    // ========================================================
    // ESTADO INTERNO
    // ========================================================

    UPROPERTY(Transient)
    TObjectPtr<UCryptoFinanceSubsystem> FinanceSubsystem;

    UPROPERTY(Transient)
    TArray<TObjectPtr<ACryptoSlotActor>> SpawnedSlots;

    /** Tiempo acumulado para la depuración en pantalla. */
    float TimeSinceLastPrint = 0.0f;

    /** Último desplazamiento aplicado a los slots visibles. */
    int32 LastAppliedScrollOffset = INDEX_NONE;

    /** Desplazamiento compartido entre instancias del terminal. */
    static int32 GlobalScrollOffset;

    // ========================================================
    // ESTADO DEL SISTEMA DE DIAGNÓSTICO
    // ========================================================

    /** Handle privado del temporizador periódico. */
    FTimerHandle DiagnosticTimerHandle;

    /** Último resumen emitido; permite evitar mensajes repetidos. */
    FString LastDiagnosticSummary;

    // ========================================================
    // FUNCIONES PRIVADAS DE GESTIÓN
    // ========================================================

    void CreateSlotActors();
    void UpdateVisibleSlots();
    void ClampScrollOffset(int32 TotalAssets);

    /**
     * Resuelve la KEY y textura del activo.
     * Devuelve true si encontró una KEY compatible.
     * La validez de la textura se comprueba por separado.
     */
    bool ResolveAssetPresentation(
        const FString& AssetSymbol,
        FString& OutAssetKey,
        UTexture2D*& OutIconTexture
    ) const;

    void ApplySlotsRootTransform();

    UCryptoFinanceSubsystem* ResolveFinanceSubsystem();

    /** Imprime información de los activos visibles en pantalla. */
    void PrintVisibleAssets() const;

    // ========================================================
    // FUNCIONES PRIVADAS DE DIAGNÓSTICO
    // ========================================================

    /** Registra el temporizador de diagnóstico. */
    void StartDiagnosticTimer();

    /** Detiene y libera el temporizador de diagnóstico. */
    void StopDiagnosticTimer();

    /** Construye y emite el resumen periódico del estado visible. */
    void EmitPeriodicDiagnostics();
};
