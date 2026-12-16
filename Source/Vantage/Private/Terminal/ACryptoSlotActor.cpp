
#include "Terminal/ACryptoSlotActor.h"

// Componentes.
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"

// Materiales.
#include "Materials/MaterialInstanceDynamic.h"

// Texturas.
#include "Engine/Texture2D.h"

// ============================================================
// COMPARACIÓN DE DATOS
// ============================================================

/**
 * Comprueba si los datos financieros cambiaron.
 * La comparación exacta permite detectar cualquier variación recibida.
 */
static bool HasAssetDataChanged(
    const FCryptoAssetData& CurrentData,
    const FCryptoAssetData& NewData)
{
    return
        CurrentData.Symbol != NewData.Symbol ||
        CurrentData.LastPrice != NewData.LastPrice ||
        CurrentData.PriceChange != NewData.PriceChange ||
        CurrentData.PriceChangePercent != NewData.PriceChangePercent ||
        CurrentData.HighPrice != NewData.HighPrice ||
        CurrentData.LowPrice != NewData.LowPrice ||
        CurrentData.Volume != NewData.Volume ||
        CurrentData.bHasValidData != NewData.bHasValidData;
}

/**
 * Comprueba si cambió el estado del mercado.
 */
static bool HasAssetStatusChanged(
    const FCryptoAssetStatus& CurrentStatus,
    const FCryptoAssetStatus& NewStatus)
{
    return
        CurrentStatus.Status != NewStatus.Status ||
        CurrentStatus.Reason != NewStatus.Reason ||
        CurrentStatus.bMarketAvailable != NewStatus.bMarketAvailable ||
        CurrentStatus.bHasValidStatus != NewStatus.bHasValidStatus;
}

// ============================================================
// CONSTRUCTOR
// ============================================================

/**
 * Construye la jerarquía visual del slot.
 *
 * ESTRUCTURA:
 *
 * RootComponent
 * └── CardMeshComponent
 *     ├── IconPlaneComponent
 *     └── UIWidgetComponent
 */
ACryptoSlotActor::ACryptoSlotActor()
{
    // El slot recibe actualizaciones mediante InitSlot.
    PrimaryActorTick.bCanEverTick = false;

    RootComponent = CreateDefaultSubobject<USceneComponent>(
        TEXT("RootComponent")
    );

    CardMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(
        TEXT("CardMeshComponent")
    );

    CardMeshComponent->SetupAttachment(RootComponent);

    IconPlaneComponent = CreateDefaultSubobject<UStaticMeshComponent>(
        TEXT("IconPlaneComponent")
    );

    IconPlaneComponent->SetupAttachment(CardMeshComponent);

    UIWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(
        TEXT("UIWidgetComponent")
    );

    UIWidgetComponent->SetupAttachment(CardMeshComponent);

    UIWidgetComponent->SetWidgetSpace(EWidgetSpace::World);
    UIWidgetComponent->SetDrawAtDesiredSize(true);
}

// ============================================================
// CICLO DE VIDA
// ============================================================

/**
 * Crea el material dinámico y aplica la textura almacenada
 * si InitSlot fue ejecutado antes de BeginPlay.
 */
void ACryptoSlotActor::BeginPlay()
{
    Super::BeginPlay();

    CreateDynamicIconMaterial();

    if (bHasInitializedData)
    {
        ApplyIconTexture();
    }
}

// ============================================================
// INICIALIZACIÓN DEL SLOT
// ============================================================

/**
 * Recibe los datos financieros, el estado y la presentación.
 *
 * Solo notifica a Blueprint cuando existe un cambio real.
 * La textura únicamente se reaplica cuando cambia su referencia.
 */
void ACryptoSlotActor::InitSlot(
    const FCryptoAssetData& AssetData,
    const FCryptoAssetStatus& AssetStatus,
    UTexture2D* IconTexture,
    const FString& AssetKey)
{
    const bool bFirstInitialization = !bHasInitializedData;

    const bool bDataChanged =
        bFirstInitialization ||
        HasAssetDataChanged(CurrentAssetData, AssetData);

    const bool bStatusChanged =
        bFirstInitialization ||
        HasAssetStatusChanged(CurrentAssetStatus, AssetStatus);

    const bool bPresentationChanged =
        bFirstInitialization ||
        CurrentAssetKey != AssetKey ||
        CurrentIconTexture != IconTexture;

    // No repetir trabajo si nada cambió.
    if (!bDataChanged && !bStatusChanged && !bPresentationChanged)
    {
        return;
    }

    // Guardar la información recibida.
    CurrentAssetData = AssetData;
    CurrentAssetStatus = AssetStatus;
    CurrentAssetKey = AssetKey;

    // Actualizar la referencia de textura.
    if (bPresentationChanged)
    {
        CurrentIconTexture = IconTexture;
    }

    bHasInitializedData = true;

    // Crear el material únicamente si todavía no existe.
    if (bPresentationChanged || !IsValid(DynamicIconMaterial))
    {
        CreateDynamicIconMaterial();
    }

    // Aplicar la textura solamente si cambió su referencia.
    if (bPresentationChanged)
    {
        ApplyIconTexture();
    }

    // Notificar a Blueprint únicamente ante cambios reales.
    BP_OnSlotDataUpdated(
        CurrentAssetData,
        CurrentAssetStatus,
        CurrentAssetKey
    );
}

// ============================================================
// CONSULTAS DE DATOS
// ============================================================

FCryptoAssetData ACryptoSlotActor::GetCurrentAssetData() const
{
    return CurrentAssetData;
}

FCryptoAssetStatus ACryptoSlotActor::GetCurrentAssetStatus() const
{
    return CurrentAssetStatus;
}

FString ACryptoSlotActor::GetCurrentAssetKey() const
{
    return CurrentAssetKey;
}

// ============================================================
// CREACIÓN DEL MATERIAL DINÁMICO
// ============================================================

/**
 * Crea una instancia dinámica independiente para cada slot.
 */
void ACryptoSlotActor::CreateDynamicIconMaterial()
{
    if (!IsValid(IconPlaneComponent))
    {
        if (!bHasLoggedMaterialFailure)
        {
            UE_LOG(
                LogTemp,
                Error,
                TEXT("[Vantage][Slot] IconPlaneComponent no existe. Actor: %s"),
                *GetName()
            );

            bHasLoggedMaterialFailure = true;
        }

        return;
    }

    // Evitar crear instancias duplicadas.
    if (IsValid(DynamicIconMaterial))
    {
        return;
    }

    const int32 MaterialCount = IconPlaneComponent->GetNumMaterials();

    if (IconMaterialIndex < 0 || IconMaterialIndex >= MaterialCount)
    {
        if (!bHasLoggedMaterialFailure)
        {
            UE_LOG(
                LogTemp,
                Error,
                TEXT("[Vantage][Slot] Índice de material inválido. Actor: %s | Índice: %d | Materiales: %d"),
                *GetName(),
                IconMaterialIndex,
                MaterialCount
            );

            bHasLoggedMaterialFailure = true;
        }

        return;
    }

    UMaterialInterface* OriginalMaterial =
        IconPlaneComponent->GetMaterial(IconMaterialIndex);

    if (!IsValid(OriginalMaterial))
    {
        if (!bHasLoggedMaterialFailure)
        {
            UE_LOG(
                LogTemp,
                Error,
                TEXT("[Vantage][Slot] No existe material asignado. Actor: %s"),
                *GetName()
            );

            bHasLoggedMaterialFailure = true;
        }

        return;
    }

    DynamicIconMaterial =
        IconPlaneComponent->CreateAndSetMaterialInstanceDynamic(
            IconMaterialIndex
        );

    if (!IsValid(DynamicIconMaterial))
    {
        if (!bHasLoggedMaterialFailure)
        {
            UE_LOG(
                LogTemp,
                Error,
                TEXT("[Vantage][Slot] No se pudo crear el material dinámico. Actor: %s"),
                *GetName()
            );

            bHasLoggedMaterialFailure = true;
        }

        return;
    }

    LastAppliedIconTexture = nullptr;
    bHasLoggedMaterialFailure = false;

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage][Slot] Material dinámico creado. Actor: %s | Material: %s"),
        *GetName(),
        *OriginalMaterial->GetName()
    );
}

// ============================================================
// APLICACIÓN DE TEXTURAS
// ============================================================

/**
 * Aplica o limpia la textura del activo actual.
 */
void ACryptoSlotActor::ApplyIconTexture()
{
    if (!IsValid(DynamicIconMaterial))
    {
        CreateDynamicIconMaterial();

        if (!IsValid(DynamicIconMaterial))
        {
            return;
        }
    }

    if (TextureParameterName.IsNone())
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage][Slot] TextureParameterName está vacío. Actor: %s"),
            *GetName()
        );

        return;
    }

    // Limpiar la textura anterior cuando no existe una nueva.
    if (!IsValid(CurrentIconTexture))
    {
        if (LastAppliedIconTexture != nullptr)
        {
            DynamicIconMaterial->SetTextureParameterValue(
                TextureParameterName,
                nullptr
            );

            LastAppliedIconTexture = nullptr;
        }

        if (LastMissingTextureSymbol != CurrentAssetData.Symbol)
        {
            UE_LOG(
                LogTemp,
                Warning,
                TEXT("[Vantage][Slot] No existe textura. Actor: %s | Símbolo: %s | KEY: %s"),
                *GetName(),
                *CurrentAssetData.Symbol,
                *CurrentAssetKey
            );

            LastMissingTextureSymbol = CurrentAssetData.Symbol;
        }

        return;
    }

    // Evitar volver a aplicar la misma textura.
    if (LastAppliedIconTexture == CurrentIconTexture)
    {
        LastMissingTextureSymbol.Empty();
        return;
    }

    DynamicIconMaterial->SetTextureParameterValue(
        TextureParameterName,
        CurrentIconTexture
    );

    LastAppliedIconTexture = CurrentIconTexture;
    LastMissingTextureSymbol.Empty();

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage][Slot] Textura aplicada. Actor: %s | Símbolo: %s | KEY: %s | Textura: %s"),
        *GetName(),
        *CurrentAssetData.Symbol,
        *CurrentAssetKey,
        *GetNameSafe(CurrentIconTexture)
    );
}
