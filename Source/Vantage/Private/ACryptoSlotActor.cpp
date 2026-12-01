
#include "ACryptoSlotActor.h"

// Componentes.
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"

// Materiales.
#include "Materials/MaterialInstanceDynamic.h"

// Texturas.
#include "Engine/Texture2D.h"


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
 *
 * El plano contiene el logo y el Widget contiene los datos.
 */
ACryptoSlotActor::ACryptoSlotActor()
{
    // El slot recibe actualizaciones mediante InitSlot.
    // No necesita ejecutar lógica continuamente por Tick.
    PrimaryActorTick.bCanEverTick = false;

    // --------------------------------------------------------
    // ROOT COMPONENT
    // --------------------------------------------------------

    RootComponent = CreateDefaultSubobject<USceneComponent>(
        TEXT("RootComponent")
    );

    // --------------------------------------------------------
    // CARD MESH
    // --------------------------------------------------------

    CardMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(
        TEXT("CardMeshComponent")
    );

    CardMeshComponent->SetupAttachment(RootComponent);

    // --------------------------------------------------------
    // ICON PLANE
    // --------------------------------------------------------

    IconPlaneComponent = CreateDefaultSubobject<UStaticMeshComponent>(
        TEXT("IconPlaneComponent")
    );

    IconPlaneComponent->SetupAttachment(CardMeshComponent);

    // --------------------------------------------------------
    // WIDGET COMPONENT
    // --------------------------------------------------------

    UIWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(
        TEXT("UIWidgetComponent")
    );

    UIWidgetComponent->SetupAttachment(CardMeshComponent);

    // El Widget se representa físicamente dentro del mundo.
    UIWidgetComponent->SetWidgetSpace(EWidgetSpace::World);

    // Permite ajustar el tamaño según el contenido del Widget.
    UIWidgetComponent->SetDrawAtDesiredSize(true);
}


// ============================================================
// CICLO DE VIDA
// ============================================================

/**
 * BeginPlay
 *
 * Crea el material dinámico y vuelve a aplicar la textura
 * almacenada por si InitSlot fue llamado antes de BeginPlay.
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
 * InitSlot
 *
 * Recibe los datos financieros, la textura y la KEY identificadora.
 *
 * IMPORTANTE:
 * El símbolo original del mercado no se modifica.
 *
 * Ejemplo:
 * AssetData.Symbol = BTCUSDT
 * AssetKey = BTC
 *
 * Cada slot conserva su propia información y su propia instancia
 * dinámica del material.
 */
void ACryptoSlotActor::InitSlot(
    const FCryptoAssetData& AssetData,
    UTexture2D* IconTexture,
    const FString& AssetKey
)
{
    // --------------------------------------------------------
    // 1. GUARDAR LOS DATOS
    // --------------------------------------------------------

    CurrentAssetData = AssetData;
    CurrentAssetKey = AssetKey;
    CurrentIconTexture = IconTexture;

    bHasInitializedData = true;

    // --------------------------------------------------------
    // 2. VALIDAR Y CREAR EL MATERIAL DINÁMICO
    // --------------------------------------------------------

    /*
     * Si BeginPlay ya ocurrió, normalmente el material existe.
     *
     * Si todavía no ocurrió, intentamos crearlo cuando el
     * componente y su material ya estén disponibles.
     */
    CreateDynamicIconMaterial();

    // --------------------------------------------------------
    // 3. APLICAR O LIMPIAR EL LOGO
    // --------------------------------------------------------

    ApplyIconTexture();

    // --------------------------------------------------------
    // 4. ACTUALIZAR BLUEPRINT
    // --------------------------------------------------------

    /*
     * Se notifican los dos valores en el mismo evento.
     *
     * AssetData actualiza WBP_CryptoSlot.
     * AssetKey actualiza WBP_CryptoKey.
     */
    BP_OnSlotDataUpdated(
        CurrentAssetData,
        CurrentAssetKey
    );
}


// ============================================================
// CONSULTA DE DATOS
// ============================================================

/** Devuelve una copia de los datos actuales. */
FCryptoAssetData ACryptoSlotActor::GetCurrentAssetData() const
{
    return CurrentAssetData;
}


/** Devuelve la KEY identificadora almacenada en el slot. */
FString ACryptoSlotActor::GetCurrentAssetKey() const
{
    return CurrentAssetKey;
}


// ============================================================
// CREACIÓN DEL MATERIAL DINÁMICO
// ============================================================

/**
 * CreateDynamicIconMaterial
 *
 * Crea una instancia dinámica del material del IconPlaneComponent.
 *
 * El material original puede estar compartido por los slots.
 * La instancia dinámica permite que cada slot tenga su propia
 * textura sin modificar los demás.
 */
void ACryptoSlotActor::CreateDynamicIconMaterial()
{
    // --------------------------------------------------------
    // 1. VALIDAR COMPONENTE
    // --------------------------------------------------------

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

    // --------------------------------------------------------
    // 2. EVITAR INSTANCIAS DUPLICADAS
    // --------------------------------------------------------

    if (IsValid(DynamicIconMaterial))
    {
        return;
    }

    // --------------------------------------------------------
    // 3. VALIDAR ÍNDICE
    // --------------------------------------------------------

    const int32 MaterialCount = IconPlaneComponent->GetNumMaterials();

    if (IconMaterialIndex < 0 ||
        IconMaterialIndex >= MaterialCount)
    {
        if (!bHasLoggedMaterialFailure)
        {
            UE_LOG(
                LogTemp,
                Error,
                TEXT(
                    "[Vantage][Slot] Índice de material inválido. "
                    "Actor: %s | Índice: %d | Materiales: %d"
                ),
                *GetName(),
                IconMaterialIndex,
                MaterialCount
            );

            bHasLoggedMaterialFailure = true;
        }

        return;
    }

    // --------------------------------------------------------
    // 4. VALIDAR MATERIAL ORIGINAL
    // --------------------------------------------------------

    UMaterialInterface* OriginalMaterial =
        IconPlaneComponent->GetMaterial(IconMaterialIndex);

    if (!IsValid(OriginalMaterial))
    {
        if (!bHasLoggedMaterialFailure)
        {
            UE_LOG(
                LogTemp,
                Error,
                TEXT(
                    "[Vantage][Slot] No existe material asignado "
                    "al índice %d de IconPlaneComponent. Actor: %s"
                ),
                IconMaterialIndex,
                *GetName()
            );

            bHasLoggedMaterialFailure = true;
        }

        return;
    }

    // --------------------------------------------------------
    // 5. CREAR MATERIAL DINÁMICO
    // --------------------------------------------------------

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

    // Una nueva instancia debe recibir nuevamente la textura actual.
    LastAppliedIconTexture = nullptr;
    bHasLoggedMaterialFailure = false;

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage][Slot] Material dinámico creado. "
            "Actor: %s | Material: %s | Parámetro: %s"
        ),
        *GetName(),
        *OriginalMaterial->GetName(),
        *TextureParameterName.ToString()
    );
}


// ============================================================
// APLICACIÓN DE TEXTURAS
// ============================================================

/**
 * ApplyIconTexture
 *
 * Aplica la textura correspondiente al activo actual.
 *
 * COMPORTAMIENTO:
 * - Textura válida: la aplica si es diferente de la anterior.
 * - Textura nullptr: limpia el parámetro dinámico.
 * - Material inválido: informa el problema una sola vez.
 * - Parámetro vacío: informa el error.
 *
 * La limpieza de nullptr evita que un slot reutilizado conserve
 * el logo del activo que ocupaba anteriormente esa posición.
 */
void ACryptoSlotActor::ApplyIconTexture()
{
    // --------------------------------------------------------
    // 1. VALIDAR MATERIAL DINÁMICO
    // --------------------------------------------------------

    if (!IsValid(DynamicIconMaterial))
    {
        CreateDynamicIconMaterial();

        if (!IsValid(DynamicIconMaterial))
        {
            return;
        }
    }

    // --------------------------------------------------------
    // 2. VALIDAR NOMBRE DEL PARÁMETRO
    // --------------------------------------------------------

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

    // --------------------------------------------------------
    // 3. LIMPIAR TEXTURA CUANDO NO EXISTE UNA PRESENTACIÓN
    // --------------------------------------------------------

    if (!IsValid(CurrentIconTexture))
    {
        /*
         * No dejamos la textura anterior aplicada.
         *
         * SetTextureParameterValue con nullptr restablece el valor
         * del parámetro de la instancia dinámica y evita que el slot
         * muestre un logo que pertenece a otro símbolo.
         */
        if (LastAppliedIconTexture != nullptr)
        {
            DynamicIconMaterial->SetTextureParameterValue(
                TextureParameterName,
                nullptr
            );

            LastAppliedIconTexture = nullptr;
        }

        // Evitar repetir el mismo warning en cada actualización.
        if (LastMissingTextureSymbol != CurrentAssetData.Symbol)
        {
            UE_LOG(
                LogTemp,
                Warning,
                TEXT(
                    "[Vantage][Slot] No existe textura para el activo. "
                    "Actor: %s | Símbolo: %s | KEY: %s"
                ),
                *GetName(),
                *CurrentAssetData.Symbol,
                *CurrentAssetKey
            );

            LastMissingTextureSymbol = CurrentAssetData.Symbol;
        }

        return;
    }

    // --------------------------------------------------------
    // 4. EVITAR APLICACIONES REDUNDANTES
    // --------------------------------------------------------

    if (LastAppliedIconTexture == CurrentIconTexture)
    {
        // La textura actual ya está aplicada.
        LastMissingTextureSymbol.Empty();
        return;
    }

    // --------------------------------------------------------
    // 5. APLICAR TEXTURA AL MATERIAL DINÁMICO
    // --------------------------------------------------------

    DynamicIconMaterial->SetTextureParameterValue(
        TextureParameterName,
        CurrentIconTexture
    );

    // Guardar la última textura aplicada.
    LastAppliedIconTexture = CurrentIconTexture;

    // Limpiar el registro de textura faltante.
    LastMissingTextureSymbol.Empty();

    // --------------------------------------------------------
    // 6. REGISTRAR APLICACIÓN
    // --------------------------------------------------------

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage][Slot] Textura aplicada. "
            "Actor: %s | Símbolo: %s | KEY: %s | Textura: %s"
        ),
        *GetName(),
        *CurrentAssetData.Symbol,
        *CurrentAssetKey,
        *GetNameSafe(CurrentIconTexture)
    );
}
