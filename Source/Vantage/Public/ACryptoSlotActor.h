
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CryptoFinanceSubsystem.h"
#include "ACryptoSlotActor.generated.h"

class UStaticMeshComponent;
class UWidgetComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

/**
 * Representa visualmente un activo individual dentro del terminal.
 *
 * RESPONSABILIDADES:
 * - Mantener los datos financieros asignados al slot.
 * - Recibir la KEY identificadora del activo.
 * - Recibir la textura correspondiente a la criptomoneda.
 * - Crear una instancia dinámica e independiente del material.
 * - Aplicar o limpiar la textura del plano 3D.
 * - Notificar a Blueprint cuando cambian los datos y la KEY.
 *
 * El Actor no consulta Binance ni accede directamente al Subsystem.
 * Recibe los datos desde ACryptoTerminalActor.
 */
UCLASS(Blueprintable)
class VANTAGE_API ACryptoSlotActor : public AActor
{
    GENERATED_BODY()

public:

    ACryptoSlotActor();

    /**
     * Inicializa o actualiza el contenido del slot.
     *
     * @param AssetData Datos financieros originales del activo.
     * @param IconTexture Textura correspondiente a la criptomoneda.
     * @param AssetKey Abreviación identificadora, por ejemplo BTC.
     */
    UFUNCTION(BlueprintCallable, Category = "Vantage|Slot")
    virtual void InitSlot(
        const FCryptoAssetData& AssetData,
        UTexture2D* IconTexture,
        const FString& AssetKey
    );

    UFUNCTION(BlueprintPure, Category = "Vantage|Slot")
    FCryptoAssetData GetCurrentAssetData() const;

    UFUNCTION(BlueprintPure, Category = "Vantage|Slot")
    FString GetCurrentAssetKey() const;

protected:

    virtual void BeginPlay() override;

    // ========================================================
    // COMPONENTES VISUALES
    // ========================================================

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vantage|Components")
    TObjectPtr<UStaticMeshComponent> CardMeshComponent;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vantage|Components")
    TObjectPtr<UStaticMeshComponent> IconPlaneComponent;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Vantage|Components")
    TObjectPtr<UWidgetComponent> UIWidgetComponent;

    // ========================================================
    // CONFIGURACIÓN DEL MATERIAL
    // ========================================================

    /**
     * Debe coincidir exactamente con el parámetro Texture Sample
     * Parameter2D del material asignado al IconPlaneComponent.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Vantage|Materials")
    FName TextureParameterName = FName("IconTexture");

    /** Índice del material que recibirá la instancia dinámica. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly,
        Category = "Vantage|Materials", meta = (ClampMin = "0"))
    int32 IconMaterialIndex = 0;

    // ========================================================
    // EVENTOS BLUEPRINT
    // ========================================================

    /**
     * Notifica a Blueprint que el slot recibió información nueva.
     *
     * AssetData conserva el símbolo del mercado, por ejemplo BTCUSDT.
     * AssetKey contiene la abreviación visual, por ejemplo BTC.
     *
     * Blueprint puede utilizar ambos parámetros para actualizar:
     * - WBP_CryptoSlot.
     * - WBP_CryptoKey.
     */
    UFUNCTION(BlueprintImplementableEvent, Category = "Vantage|Slot|Events")
    void BP_OnSlotDataUpdated(
        const FCryptoAssetData& AssetData,
        const FString& AssetKey
    );

private:

    // ========================================================
    // ESTADO INTERNO
    // ========================================================

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> DynamicIconMaterial;

    UPROPERTY(Transient)
    FCryptoAssetData CurrentAssetData;

    UPROPERTY(Transient)
    FString CurrentAssetKey;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> CurrentIconTexture;

    /** Última textura aplicada al parámetro dinámico. */
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> LastAppliedIconTexture;

    /** Último símbolo para el que se informó que faltaba textura. */
    FString LastMissingTextureSymbol;

    /** Evita repetir el diagnóstico de ausencia de material. */
    bool bHasLoggedMaterialFailure = false;

    /** Indica si el slot ya recibió una inicialización. */
    bool bHasInitializedData = false;

    // ========================================================
    // FUNCIONES INTERNAS
    // ========================================================

    /** Crea una instancia dinámica si todavía no existe. */
    void CreateDynamicIconMaterial();

    /**
     * Aplica la textura actual.
     * Si es nullptr, limpia el parámetro para evitar logos anteriores.
     */
    void ApplyIconTexture();
};
