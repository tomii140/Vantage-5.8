
#include "ACryptoTerminalActor.h"

// Actores visuales.
#include "ACryptoSlotActor.h"

// Componentes.
#include "Components/SceneComponent.h"

// Sistema financiero.
#include "CryptoFinanceSubsystem.h"

// Unreal Engine.
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "TimerManager.h"


// ============================================================
// ESTADO ESTÁTICO
// ============================================================

int32 ACryptoTerminalActor::GlobalScrollOffset = 0;


// ============================================================
// CONSTRUCTOR
// ============================================================

ACryptoTerminalActor::ACryptoTerminalActor()
{
    PrimaryActorTick.bCanEverTick = true;

    USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(
        TEXT("SceneRoot")
    );

    RootComponent = SceneRoot;

    SlotsRootComponent = CreateDefaultSubobject<USceneComponent>(
        TEXT("SlotsRootComponent")
    );

    SlotsRootComponent->SetupAttachment(RootComponent);
}


// ============================================================
// CONSTRUCCIÓN
// ============================================================

void ACryptoTerminalActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);

    ApplySlotsRootTransform();
}


void ACryptoTerminalActor::ApplySlotsRootTransform()
{
    if (!IsValid(SlotsRootComponent))
    {
        return;
    }

    SlotsRootComponent->SetRelativeLocation(SlotsRelativeLocation);
    SlotsRootComponent->SetRelativeRotation(SlotsRelativeRotation);
    SlotsRootComponent->SetRelativeScale3D(SlotsRelativeScale);
}


// ============================================================
// CICLO DE VIDA
// ============================================================

void ACryptoTerminalActor::BeginPlay()
{
    Super::BeginPlay();

    ApplySlotsRootTransform();

    FinanceSubsystem = ResolveFinanceSubsystem();

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] Terminal: no se pudo obtener CryptoFinanceSubsystem.")
        );

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    FinanceSubsystem->OnCryptoDataUpdated.AddUniqueDynamic(
        this,
        &ACryptoTerminalActor::HandleCryptoDataUpdated
    );

    if (bSpawnSlotActors)
    {
        CreateSlotActors();
    }

    RefreshTerminal();

    StartDiagnosticTimer();

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage] Terminal inicializado. "
            "Slots: %d | Modo: %d | Diagnóstico: %s"
        ),
        SpawnedSlots.Num(),
        static_cast<int32>(CurrentLayoutMode),
        bEnableDiagnostics ? TEXT("ACTIVO") : TEXT("INACTIVO")
    );
}


void ACryptoTerminalActor::EndPlay(
    const EEndPlayReason::Type EndPlayReason
)
{
    StopDiagnosticTimer();

    if (IsValid(FinanceSubsystem))
    {
        FinanceSubsystem->OnCryptoDataUpdated.RemoveDynamic(
            this,
            &ACryptoTerminalActor::HandleCryptoDataUpdated
        );
    }

    for (ACryptoSlotActor* Slot : SpawnedSlots)
    {
        if (IsValid(Slot))
        {
            Slot->Destroy();
        }
    }

    SpawnedSlots.Empty();

    FinanceSubsystem = nullptr;

    LastDiagnosticSummary.Empty();

    Super::EndPlay(EndPlayReason);
}


// ============================================================
// OBTENCIÓN DEL SUBSYSTEM
// ============================================================

UCryptoFinanceSubsystem* ACryptoTerminalActor::ResolveFinanceSubsystem()
{
    UGameInstance* GameInstance = GetGameInstance();

    if (!GameInstance)
    {
        return nullptr;
    }

    return GameInstance->GetSubsystem<UCryptoFinanceSubsystem>();
}


// ============================================================
// SNAPSHOT FILTRADA: DATA + STATUS
// ============================================================

/**
 * Obtiene los activos y sus estados manteniendo la correspondencia
 * entre ambos arrays.
 *
 * Si bHideInactiveSlots está activo, excluye únicamente los activos
 * cuyo estado sea ECryptoAssetStatus::Inactive.
 *
 * Los activos sin estado correspondiente no se eliminan:
 * se conservan con el estado predeterminado NoData.
 */
void ACryptoTerminalActor::GetFilteredAssetSnapshot(
    TArray<FCryptoAssetData>& OutAssets,
    TArray<FCryptoAssetStatus>& OutStatuses
) const
{
    OutAssets.Reset();
    OutStatuses.Reset();

    if (!IsValid(FinanceSubsystem))
    {
        return;
    }

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    FinanceSubsystem->GetOrderedTargetAssetsWithStatuses(
        OrderedAssets,
        OrderedStatuses
    );

    for (int32 Index = 0; Index < OrderedAssets.Num(); ++Index)
    {
        const bool bHasStatus = OrderedStatuses.IsValidIndex(Index);

        const bool bIsInactive =
            bHasStatus &&
            OrderedStatuses[Index].Status == ECryptoAssetStatus::Inactive;

        if (bHideInactiveSlots && bIsInactive)
        {
            continue;
        }

        OutAssets.Add(OrderedAssets[Index]);

        if (bHasStatus)
        {
            OutStatuses.Add(OrderedStatuses[Index]);
        }
        else
        {
            FCryptoAssetStatus DefaultStatus;

            DefaultStatus.Status = ECryptoAssetStatus::NoData;
            DefaultStatus.Reason =
                TEXT("No se pudo obtener el estado del activo.");

            DefaultStatus.bMarketAvailable = false;
            DefaultStatus.bHasValidStatus = false;

            OutStatuses.Add(DefaultStatus);
        }
    }
}


// ============================================================
// PAGINACIÓN
// ============================================================

void ACryptoTerminalActor::SetGlobalScrollOffset(int32 NewOffset)
{
    GlobalScrollOffset = FMath::Max(0, NewOffset);
}


int32 ACryptoTerminalActor::GetGlobalScrollOffset()
{
    return GlobalScrollOffset;
}


/**
 * Activa o desactiva el filtro de activos INACTIVOS.
 *
 * No modifica el catálogo ni el Subsystem financiero.
 */
void ACryptoTerminalActor::SetHideInactiveSlots(bool bHide)
{
    if (bHideInactiveSlots == bHide)
    {
        return;
    }

    bHideInactiveSlots = bHide;

    // Volver a la primera página al cambiar el filtro.
    GlobalScrollOffset = 0;

    // Forzar la actualización de los slots.
    LastAppliedScrollOffset = INDEX_NONE;

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage][Filter] Ocultar inactivos: %s"
        ),
        bHideInactiveSlots ? TEXT("ACTIVADO") : TEXT("DESACTIVADO")
    );

    UpdateVisibleSlots();
}


/**
 * Avanza o retrocede una cantidad determinada de páginas.
 */
void ACryptoTerminalActor::NavigatePage(int32 PageDelta)
{
    if (PageDelta == 0)
    {
        return;
    }

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage][Navigation] No se puede navegar: FinanceSubsystem inválido.")
        );

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    // Obtener catálogo filtrado.
    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    GetFilteredAssetSnapshot(
        OrderedAssets,
        OrderedStatuses
    );

    if (OrderedAssets.IsEmpty())
    {
        GlobalScrollOffset = 0;
        UpdateVisibleSlots();
        return;
    }

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    const int32 TotalPages = FMath::DivideAndRoundUp(
        OrderedAssets.Num(),
        SafeDisplayCount
    );

    const int32 CurrentPage = FMath::Clamp(
        GlobalScrollOffset / SafeDisplayCount,
        0,
        TotalPages - 1
    );

    const int32 NewPage = FMath::Clamp(
        CurrentPage + PageDelta,
        0,
        TotalPages - 1
    );

    if (NewPage == CurrentPage)
    {
        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    const int32 NewOffset = NewPage * SafeDisplayCount;

    SetGlobalScrollOffset(NewOffset);

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage][Navigation] Navegación | "
            "Página anterior: %d | Página nueva: %d | "
            "Total páginas: %d | Offset: %d"
        ),
        CurrentPage + 1,
        NewPage + 1,
        TotalPages,
        NewOffset
    );

    RefreshTerminal();
}


/** Devuelve el índice de la página actual, comenzando en cero. */
int32 ACryptoTerminalActor::GetCurrentPageIndex() const
{
    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    return FMath::Max(
        0,
        GlobalScrollOffset / SafeDisplayCount
    );
}


/** Calcula la cantidad de páginas usando el catálogo filtrado. */
int32 ACryptoTerminalActor::GetTotalPageCount()
{
    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        return 1;
    }

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    GetFilteredAssetSnapshot(
        OrderedAssets,
        OrderedStatuses
    );

    if (OrderedAssets.IsEmpty())
    {
        return 1;
    }

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    return FMath::Max(
        1,
        FMath::DivideAndRoundUp(
            OrderedAssets.Num(),
            SafeDisplayCount
        )
    );
}


/** Alinea el desplazamiento con el comienzo de una página válida. */
void ACryptoTerminalActor::ClampScrollOffset(int32 TotalAssets)
{
    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    if (TotalAssets <= 0)
    {
        GlobalScrollOffset = 0;
        return;
    }

    const int32 TotalPages = FMath::DivideAndRoundUp(
        TotalAssets,
        SafeDisplayCount
    );

    const int32 MaximumPageIndex = FMath::Max(
        0,
        TotalPages - 1
    );

    const int32 CurrentPageIndex =
        GlobalScrollOffset / SafeDisplayCount;

    const int32 ClampedPageIndex = FMath::Clamp(
        CurrentPageIndex,
        0,
        MaximumPageIndex
    );

    GlobalScrollOffset = ClampedPageIndex * SafeDisplayCount;
}


// ============================================================
// DISTRIBUCIÓN ESPACIAL
// ============================================================

FVector ACryptoTerminalActor::CalculateSlotPosition(
    int32 Index,
    int32 TotalElements
) const
{
    const int32 SafeTotalElements = FMath::Max(TotalElements, 1);
    const float SafeSpacing = FMath::Max(SlotSpacing, 1.0f);
    const float SafeRadius = FMath::Max(CircularLayoutRadius, 1.0f);

    FVector Offset = FVector::ZeroVector;

    switch (CurrentLayoutMode)
    {
    case ETerminalMode::Mode3D_Horizontal:
    {
        const float CenterOffset =
            Index - (SafeTotalElements - 1) / 2.0f;

        Offset = FVector(
            0.0f,
            CenterOffset * SafeSpacing,
            0.0f
        );

        break;
    }

    case ETerminalMode::Mode3D_Vertical:
    {
        const float CenterOffset =
            (SafeTotalElements - 1) / 2.0f - Index;

        Offset = FVector(
            0.0f,
            0.0f,
            CenterOffset * SafeSpacing
        );

        break;
    }

    case ETerminalMode::Mode3D_Diagonal:
    {
        const float CenterOffset =
            Index - (SafeTotalElements - 1) / 2.0f;

        Offset = FVector(
            0.0f,
            CenterOffset * SafeSpacing,
            -CenterOffset * SafeSpacing
        );

        break;
    }

    case ETerminalMode::Mode3D_Circular:
    {
        const float Angle =
            (2.0f * PI * Index) / SafeTotalElements;

        Offset = FVector(
            0.0f,
            FMath::Cos(Angle) * SafeRadius,
            FMath::Sin(Angle) * SafeRadius
        );

        break;
    }

    default:
        break;
    }

    return Offset;
}


// ============================================================
// CREACIÓN DE SLOTS
// ============================================================

void ACryptoTerminalActor::CreateSlotActors()
{
    if (!SpawnedSlots.IsEmpty())
    {
        return;
    }

    if (!GetWorld())
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] Terminal: no existe un World válido para crear slots.")
        );

        return;
    }

    if (!BaseSlotClass)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Terminal: BaseSlotClass no está configurada.")
        );

        return;
    }

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    SpawnedSlots.Reserve(SafeDisplayCount);

    for (int32 Index = 0; Index < SafeDisplayCount; ++Index)
    {
        FActorSpawnParameters SpawnParameters;

        SpawnParameters.Owner = this;

        SpawnParameters.SpawnCollisionHandlingOverride =
            ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

        const FTransform SlotSpawnTransform = IsValid(SlotsRootComponent)
            ? SlotsRootComponent->GetComponentTransform()
            : GetActorTransform();

        ACryptoSlotActor* NewSlot = GetWorld()->SpawnActor<ACryptoSlotActor>(
            BaseSlotClass,
            SlotSpawnTransform,
            SpawnParameters
        );

        if (!NewSlot)
        {
            UE_LOG(
                LogTemp,
                Warning,
                TEXT("[Vantage] Terminal: no se pudo crear el slot %d."),
                Index
            );

            continue;
        }

        if (IsValid(SlotsRootComponent))
        {
            NewSlot->AttachToComponent(
                SlotsRootComponent.Get(),
                FAttachmentTransformRules::KeepWorldTransform
            );
        }
        else
        {
            NewSlot->AttachToActor(
                this,
                FAttachmentTransformRules::KeepWorldTransform
            );
        }

        NewSlot->SetActorRelativeLocation(
            CalculateSlotPosition(Index, SafeDisplayCount)
        );

        NewSlot->SetActorRelativeRotation(FRotator::ZeroRotator);

        SpawnedSlots.Add(NewSlot);
    }

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Terminal: %d de %d slots creados."),
        SpawnedSlots.Num(),
        SafeDisplayCount
    );
}


// ============================================================
// RESOLUCIÓN DE PRESENTACIÓN: KEY + TEXTURA
// ============================================================

bool ACryptoTerminalActor::ResolveAssetPresentation(
    const FString& AssetSymbol,
    FString& OutAssetKey,
    UTexture2D*& OutIconTexture
) const
{
    OutAssetKey.Empty();
    OutIconTexture = nullptr;

    const FString NormalizedSymbol =
        AssetSymbol.ToUpper().TrimStartAndEnd();

    if (NormalizedSymbol.IsEmpty())
    {
        return false;
    }

    // Buscar coincidencia exacta.
    for (const TPair<FString, TObjectPtr<UTexture2D>>& Entry : CoinTextureMap)
    {
        const FString NormalizedKey =
            Entry.Key.ToUpper().TrimStartAndEnd();

        if (NormalizedKey == NormalizedSymbol)
        {
            OutAssetKey = NormalizedKey;
            OutIconTexture = Entry.Value.Get();

            return true;
        }
    }

    const FString MarketSuffix = TEXT("USDT");

    if (!NormalizedSymbol.EndsWith(
        MarketSuffix,
        ESearchCase::CaseSensitive
    ))
    {
        return false;
    }

    if (NormalizedSymbol.Len() <= MarketSuffix.Len())
    {
        return false;
    }

    const FString BaseSymbol = NormalizedSymbol.LeftChop(
        MarketSuffix.Len()
    );

    for (const TPair<FString, TObjectPtr<UTexture2D>>& Entry : CoinTextureMap)
    {
        const FString NormalizedKey =
            Entry.Key.ToUpper().TrimStartAndEnd();

        if (NormalizedKey == BaseSymbol)
        {
            OutAssetKey = NormalizedKey;
            OutIconTexture = Entry.Value.Get();

            return true;
        }
    }

    return false;
}


// ============================================================
// ACTUALIZACIÓN DE SLOTS
// ============================================================

void ACryptoTerminalActor::UpdateVisibleSlots()
{
    // --------------------------------------------------------
    // 1. VALIDAR SUBSYSTEM
    // --------------------------------------------------------

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage][Terminal] UpdateVisibleSlots: FinanceSubsystem inválido.")
        );

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    // --------------------------------------------------------
    // 2. VALIDAR SLOTS
    // --------------------------------------------------------

    if (SpawnedSlots.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage][Terminal] UpdateVisibleSlots: no hay slots creados.")
        );

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    // --------------------------------------------------------
    // 3. OBTENER SNAPSHOT FILTRADA
    // --------------------------------------------------------

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    GetFilteredAssetSnapshot(
        OrderedAssets,
        OrderedStatuses
    );

    // --------------------------------------------------------
    // 4. SI NO HAY ACTIVOS VISIBLES, OCULTAR TODOS LOS SLOTS
    // --------------------------------------------------------

    if (OrderedAssets.IsEmpty())
    {
        GlobalScrollOffset = 0;

        for (ACryptoSlotActor* Slot : SpawnedSlots)
        {
            if (!IsValid(Slot))
            {
                continue;
            }

            Slot->SetActorHiddenInGame(true);
            Slot->SetActorEnableCollision(false);
        }

        LastAppliedScrollOffset = GlobalScrollOffset;

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    // --------------------------------------------------------
    // 5. VALIDAR DESPLAZAMIENTO
    // --------------------------------------------------------

    ClampScrollOffset(OrderedAssets.Num());

    // --------------------------------------------------------
    // 6. ACTUALIZAR SLOTS VISIBLES
    // --------------------------------------------------------

    for (int32 SlotIndex = 0;
        SlotIndex < SpawnedSlots.Num();
        ++SlotIndex)
    {
        ACryptoSlotActor* Slot = SpawnedSlots[SlotIndex];

        if (!IsValid(Slot))
        {
            continue;
        }

        const int32 AssetIndex =
            GlobalScrollOffset + SlotIndex;

        // ----------------------------------------------------
        // SLOT SIN ACTIVO ASIGNADO
        // ----------------------------------------------------

        if (!OrderedAssets.IsValidIndex(AssetIndex))
        {
            Slot->SetActorHiddenInGame(true);
            Slot->SetActorEnableCollision(false);

            continue;
        }

        // ----------------------------------------------------
        // OBTENER DATOS FINANCIEROS
        // ----------------------------------------------------

        const FCryptoAssetData& AssetData =
            OrderedAssets[AssetIndex];

        // ----------------------------------------------------
        // OBTENER ESTADO DEL MERCADO
        // ----------------------------------------------------

        FCryptoAssetStatus AssetStatus;

        if (OrderedStatuses.IsValidIndex(AssetIndex))
        {
            AssetStatus = OrderedStatuses[AssetIndex];
        }
        else
        {
            AssetStatus.Status = ECryptoAssetStatus::NoData;

            AssetStatus.Reason =
                TEXT("No se pudo obtener el estado del activo.");

            AssetStatus.bMarketAvailable = false;
            AssetStatus.bHasValidStatus = false;

            UE_LOG(
                LogTemp,
                Error,
                TEXT(
                    "[Vantage][Terminal] Estado faltante. "
                    "Indice: %d | Simbolo: %s"
                ),
                AssetIndex,
                *AssetData.Symbol
            );
        }

        // ----------------------------------------------------
        // RESOLVER KEY Y TEXTURA
        // ----------------------------------------------------

        FString AssetKey;
        UTexture2D* IconTexture = nullptr;

        ResolveAssetPresentation(
            AssetData.Symbol,
            AssetKey,
            IconTexture
        );

        // ----------------------------------------------------
        // ACTUALIZAR ACTOR
        // ----------------------------------------------------

        Slot->SetActorHiddenInGame(false);
        Slot->SetActorEnableCollision(true);

        Slot->InitSlot(
            AssetData,
            AssetStatus,
            IconTexture,
            AssetKey
        );

        // ----------------------------------------------------
        // ACTUALIZAR POSICIÓN
        // ----------------------------------------------------

        Slot->SetActorRelativeLocation(
            CalculateSlotPosition(
                SlotIndex,
                SpawnedSlots.Num()
            )
        );

        Slot->SetActorRelativeRotation(
            FRotator::ZeroRotator
        );
    }

    // --------------------------------------------------------
    // 7. GUARDAR DESPLAZAMIENTO APLICADO
    // --------------------------------------------------------

    LastAppliedScrollOffset = GlobalScrollOffset;

    // --------------------------------------------------------
    // 8. NOTIFICAR NAVEGACIÓN
    // --------------------------------------------------------

    OnTerminalNavigationUpdated.Broadcast();
}


// ============================================================
// ACTUALIZACIÓN PÚBLICA DEL TERMINAL
// ============================================================

void ACryptoTerminalActor::RefreshTerminal()
{
    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    UpdateVisibleSlots();
}


// ============================================================
// EVENTO DE DATOS FINANCIEROS
// ============================================================

void ACryptoTerminalActor::HandleCryptoDataUpdated(
    const TArray<FCryptoAssetData>& UpdatedAssets
)
{
    UpdateVisibleSlots();
}


// ============================================================
// INTERACCIÓN CON ACTIVOS
// ============================================================

void ACryptoTerminalActor::HandleSlotTap(const FString& AssetSymbol)
{
    const FString NormalizedSymbol =
        AssetSymbol.ToUpper().TrimStartAndEnd();

    if (NormalizedSymbol.IsEmpty())
    {
        return;
    }

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        return;
    }

    FCryptoAssetData AssetData;

    if (!FinanceSubsystem->GetAssetData(NormalizedSymbol, AssetData))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Terminal: no hay datos disponibles para el activo %s."),
            *NormalizedSymbol
        );

        return;
    }

    OnCryptoAssetSelected.Broadcast(AssetData.Symbol);

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Activo seleccionado: %s | Precio: $%.8f"),
        *AssetData.Symbol,
        AssetData.LastPrice
    );
}


// ============================================================
// DEPURACIÓN EN PANTALLA
// ============================================================

void ACryptoTerminalActor::PrintVisibleAssets() const
{
    if (!bEnableDebugOutput || !GEngine || !IsValid(FinanceSubsystem))
    {
        return;
    }

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    GetFilteredAssetSnapshot(
        OrderedAssets,
        OrderedStatuses
    );

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    for (int32 SlotIndex = 0; SlotIndex < SafeDisplayCount; ++SlotIndex)
    {
        const int32 AssetIndex = GlobalScrollOffset + SlotIndex;

        if (!OrderedAssets.IsValidIndex(AssetIndex))
        {
            continue;
        }

        const FCryptoAssetData& Data = OrderedAssets[AssetIndex];

        const FString DebugMessage = FString::Printf(
            TEXT(
                "=== [SLOT %d] ===\n"
                "Símbolo: %s | Precio: $%.8f | Volumen: %.2f"
            ),
            SlotIndex,
            *Data.Symbol,
            Data.LastPrice,
            Data.Volume
        );

        GEngine->AddOnScreenDebugMessage(
            static_cast<uint64>(10 + SlotIndex),
            FMath::Max(PrintInterval, 0.1f) + 0.1f,
            FColor::Cyan,
            DebugMessage
        );
    }
}


// ============================================================
// SISTEMA DE DIAGNÓSTICO PERIÓDICO
// ============================================================

void ACryptoTerminalActor::StartDiagnosticTimer()
{
    StopDiagnosticTimer();

    if (!bEnableDiagnostics)
    {
        return;
    }

    UWorld* World = GetWorld();

    if (!IsValid(World))
    {
        return;
    }

    const float SafeInterval = FMath::Clamp(
        DiagnosticInterval,
        1.0f,
        60.0f
    );

    World->GetTimerManager().SetTimer(
        DiagnosticTimerHandle,
        this,
        &ACryptoTerminalActor::EmitPeriodicDiagnostics,
        SafeInterval,
        true
    );
}


void ACryptoTerminalActor::StopDiagnosticTimer()
{
    UWorld* World = GetWorld();

    if (IsValid(World) && DiagnosticTimerHandle.IsValid())
    {
        World->GetTimerManager().ClearTimer(DiagnosticTimerHandle);
    }

    DiagnosticTimerHandle.Invalidate();
}


void ACryptoTerminalActor::EmitPeriodicDiagnostics()
{
    if (!bEnableDiagnostics)
    {
        return;
    }

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage][Diagnostics] FinanceSubsystem inválido.")
        );

        return;
    }

    if (SpawnedSlots.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage][Diagnostics] No existen slots para diagnosticar.")
        );

        return;
    }

    int32 ValidSlots = 0;
    int32 RealDataCount = 0;
    int32 PlaceholderCount = 0;
    int32 MissingKeyCount = 0;
    int32 MissingTextureCount = 0;
    int32 InvalidSlotCount = 0;

    FString DetailedOutput;

    for (int32 SlotIndex = 0; SlotIndex < SpawnedSlots.Num(); ++SlotIndex)
    {
        ACryptoSlotActor* Slot = SpawnedSlots[SlotIndex];

        if (!IsValid(Slot))
        {
            ++InvalidSlotCount;

            if (bEnableDetailedDiagnostics)
            {
                DetailedOutput += FString::Printf(
                    TEXT("[Slot %d] Actor inválido.\n"),
                    SlotIndex
                );
            }

            continue;
        }

        if (Slot->IsHidden())
        {
            continue;
        }

        ++ValidSlots;

        const FCryptoAssetData SlotData = Slot->GetCurrentAssetData();
        const FString Symbol = SlotData.Symbol;

        FCryptoAssetData CachedAssetData;

        const bool bHasRealData =
            !Symbol.IsEmpty() &&
            FinanceSubsystem->GetAssetData(Symbol, CachedAssetData);

        if (bHasRealData)
        {
            ++RealDataCount;
        }
        else
        {
            ++PlaceholderCount;
        }

        FString ResolvedKey;
        UTexture2D* ResolvedTexture = nullptr;

        const bool bFoundKey = ResolveAssetPresentation(
            Symbol,
            ResolvedKey,
            ResolvedTexture
        );

        if (!bFoundKey)
        {
            ++MissingKeyCount;
        }
        else if (!IsValid(ResolvedTexture))
        {
            ++MissingTextureCount;
        }

        if (bEnableDetailedDiagnostics)
        {
            const FString DataState = bHasRealData
                ? TEXT("REAL")
                : TEXT("PLACEHOLDER");

            const FString KeyState = bFoundKey
                ? ResolvedKey
                : TEXT("SIN KEY");

            const FString TextureState = IsValid(ResolvedTexture)
                ? ResolvedTexture->GetName()
                : TEXT("SIN TEXTURA");

            DetailedOutput += FString::Printf(
                TEXT(
                    "[Slot %d] Actor: %s | Symbol: %s | "
                    "Datos: %s | Precio: %.8f | Volumen: %.4f | "
                    "KEY: %s | Textura: %s\n"
                ),
                SlotIndex,
                *GetNameSafe(Slot),
                *Symbol,
                *DataState,
                SlotData.LastPrice,
                SlotData.Volume,
                *KeyState,
                *TextureState
            );
        }
    }

    const FString Summary = FString::Printf(
        TEXT(
            "Slots visibles: %d | Datos reales: %d | Placeholders: %d | "
            "Sin KEY: %d | Sin textura: %d | Slots inválidos: %d | "
            "Página: %d/%d"
        ),
        ValidSlots,
        RealDataCount,
        PlaceholderCount,
        MissingKeyCount,
        MissingTextureCount,
        InvalidSlotCount,
        GetCurrentPageIndex() + 1,
        GetTotalPageCount()
    );

    if (!bLogOnlyChanges || Summary != LastDiagnosticSummary)
    {
        UE_LOG(
            LogTemp,
            Log,
            TEXT("[Vantage][Diagnostics] %s"),
            *Summary
        );

        LastDiagnosticSummary = Summary;
    }

    if (bEnableDetailedDiagnostics && !DetailedOutput.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Log,
            TEXT("[Vantage][Diagnostics][Detailed]\n%s"),
            *DetailedOutput
        );
    }
}


// ============================================================
// TICK
// ============================================================

void ACryptoTerminalActor::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    // Detectar cambios de página.
    if (GlobalScrollOffset != LastAppliedScrollOffset)
    {
        UpdateVisibleSlots();
    }

    // Depuración opcional en pantalla.
    if (!bEnableDebugOutput)
    {
        return;
    }

    TimeSinceLastPrint += DeltaTime;

    const float SafePrintInterval = FMath::Max(
        PrintInterval,
        0.1f
    );

    if (TimeSinceLastPrint < SafePrintInterval)
    {
        return;
    }

    TimeSinceLastPrint = 0.0f;

    PrintVisibleAssets();
}
