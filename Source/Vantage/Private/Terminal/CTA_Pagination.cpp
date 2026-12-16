
#include "Terminal/ACryptoTerminalActor.h"

#include "Core/CryptoFinanceSubsystem.h"

// ============================================================
// SNAPSHOT FILTRADO: DATA + STATUS
// ============================================================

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

            OutStatuses.Add(MoveTemp(DefaultStatus));
        }
    }
}

// ============================================================
// NOTIFICACIÓN DE CAMBIOS DE NAVEGACIÓN
// ============================================================

void ACryptoTerminalActor::NotifyNavigationIfChanged(
    int32 TotalAssets
)
{
    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    const bool bNavigationChanged =
        LastNotifiedAssetCount != TotalAssets ||
        LastNotifiedDisplaySlotCount != SafeDisplayCount ||
        LastNotifiedScrollOffset != GlobalScrollOffset ||
        bLastNotifiedHideInactiveSlots != bHideInactiveSlots;

    if (!bNavigationChanged)
    {
        return;
    }

    LastNotifiedAssetCount = TotalAssets;
    LastNotifiedDisplaySlotCount = SafeDisplayCount;
    LastNotifiedScrollOffset = GlobalScrollOffset;
    bLastNotifiedHideInactiveSlots = bHideInactiveSlots;

    OnTerminalNavigationUpdated.Broadcast();
}

// ============================================================
// OFFSET GLOBAL
// ============================================================

void ACryptoTerminalActor::SetGlobalScrollOffset(int32 NewOffset)
{
    GlobalScrollOffset = FMath::Max(0, NewOffset);
}

int32 ACryptoTerminalActor::GetGlobalScrollOffset()
{
    return GlobalScrollOffset;
}

// ============================================================
// FILTRO DE ACTIVOS INACTIVOS
// ============================================================

void ACryptoTerminalActor::SetHideInactiveSlots(bool bHide)
{
    if (bHideInactiveSlots == bHide)
    {
        return;
    }

    bHideInactiveSlots = bHide;
    GlobalScrollOffset = 0;

    LastAppliedScrollOffset = INDEX_NONE;

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage][Filter] Ocultar inactivos: %s"),
        bHideInactiveSlots ? TEXT("ACTIVADO") : TEXT("DESACTIVADO")
    );

    UpdateVisibleSlots();
}

// ============================================================
// NAVEGACIÓN
// ============================================================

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

    // Si la página no cambia, no hace falta notificar.
    if (NewPage == CurrentPage)
    {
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

// ============================================================
// PÁGINA ACTUAL
// ============================================================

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

// ============================================================
// TOTAL DE PÁGINAS
// ============================================================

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

// ============================================================
// VALIDACIÓN DEL OFFSET
// ============================================================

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
