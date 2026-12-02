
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
 * - Mantener el estado real del mercado.
 * - Recibir la KEY identificadora del activo.
 * - Recibir la textura correspondiente.
 * - Administrar su material dinámico.
 * - Notificar a Blueprint cuando cambia la información.
 *
 * No consulta Binance ni accede directamente al Subsystem.
 */
UCLASS(Blueprintable)
class VANTAGE_API ACryptoSlotActor : public AActor
{
    GENERATED_BODY()

public:

    ACryptoSlotActor();

    // ========================================================
    // INICIALIZACIÓN DEL SLOT
    // ========================================================

    UFUNCTION(BlueprintCallable, Category = "Vantage|Slot")
    virtual void InitSlot(
        const FCryptoAssetData& AssetData,
        const FCryptoAssetStatus& AssetStatus,
        UTexture2D* IconTexture,
        const FString& AssetKey
    );

    // ========================================================
    // CONSULTAS PÚBLICAS
    // ========================================================

    UFUNCTION(BlueprintPure, Category = "Vantage|Slot")
    FCryptoAssetData GetCurrentAssetData() const;

    UFUNCTION(BlueprintPure, Category = "Vantage|Slot")
    FCryptoAssetStatus GetCurrentAssetStatus() const;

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

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Vantage|Materials")
    FName TextureParameterName = FName("IconTexture");

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly,
        Category = "Vantage|Materials", meta = (ClampMin = "0"))
    int32 IconMaterialIndex = 0;

    // ========================================================
    // EVENTOS BLUEPRINT
    // ========================================================

    /**
     * Entrega a Blueprint toda la información necesaria
     * para actualizar la presentación del activo.
     *
     * AssetData:
     * Datos financieros.
     *
     * AssetStatus:
     * ACTIVE, SIN-DATA o INACTIVO.
     *
     * AssetKey:
     * Identificador visual, por ejemplo BTC.
     */
    UFUNCTION(BlueprintImplementableEvent, Category = "Vantage|Slot|Events")
    void BP_OnSlotDataUpdated(
        const FCryptoAssetData& AssetData,
        const FCryptoAssetStatus& AssetStatus,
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
    FCryptoAssetStatus CurrentAssetStatus;

    UPROPERTY(Transient)
    FString CurrentAssetKey;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> CurrentIconTexture;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> LastAppliedIconTexture;

    FString LastMissingTextureSymbol;

    bool bHasLoggedMaterialFailure = false;

    bool bHasInitializedData = false;

    // ========================================================
    // FUNCIONES INTERNAS
    // ========================================================

    void CreateDynamicIconMaterial();

    void ApplyIconTexture();
};
