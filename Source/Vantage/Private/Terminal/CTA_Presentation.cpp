
#include "Terminal/ACryptoTerminalActor.h"

#include "Terminal/ACryptoSlotActor.h"
#include "Core/CryptoFinanceSubsystem.h"
#include "Engine/Texture2D.h"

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

    // Buscar coincidencia utilizando el símbolo base sin USDT.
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
// ACTUALIZACIÓN DE SLOTS VISIBLES
// ============================================================

void ACryptoTerminalActor::UpdateVisibleSlots(
    const TArray<FCryptoAssetData>* UpdatedAssets
)
{
    // 1. VALIDAR SUBSYSTEM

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

        NotifyNavigationIfChanged(0);
        return;
    }

    // 2. VALIDAR SLOTS

    if (SpawnedSlots.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage][Terminal] UpdateVisibleSlots: no hay slots creados.")
        );

        NotifyNavigationIfChanged(0);
        return;
    }

    // 3. PREPARAR DATOS Y ESTADOS

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    if (UpdatedAssets != nullptr)
    {
        // Reutilizar el snapshot que ya construyó el Subsystem.
        OrderedAssets = *UpdatedAssets;

        // Obtener únicamente los estados del catálogo.
        // Mantienen el mismo orden que TargetSymbols.
        FinanceSubsystem->GetOrderedAssetStatuses(
            OrderedStatuses
        );

        // Aplicar el filtro sin reconstruir el snapshot financiero.
        if (bHideInactiveSlots)
        {
            TArray<FCryptoAssetData> FilteredAssets;
            TArray<FCryptoAssetStatus> FilteredStatuses;

            FilteredAssets.Reserve(OrderedAssets.Num());
            FilteredStatuses.Reserve(OrderedAssets.Num());

            for (int32 Index = 0; Index < OrderedAssets.Num(); ++Index)
            {
                const bool bHasStatus =
                    OrderedStatuses.IsValidIndex(Index);

                const bool bIsInactive =
                    bHasStatus &&
                    OrderedStatuses[Index].Status ==
                    ECryptoAssetStatus::Inactive;

                if (bIsInactive)
                {
                    continue;
                }

                FilteredAssets.Add(OrderedAssets[Index]);

                if (bHasStatus)
                {
                    FilteredStatuses.Add(OrderedStatuses[Index]);
                }
                else
                {
                    FCryptoAssetStatus DefaultStatus;

                    DefaultStatus.Status = ECryptoAssetStatus::NoData;
                    DefaultStatus.Reason =
                        TEXT("No se pudo obtener el estado del activo.");

                    DefaultStatus.bMarketAvailable = false;
                    DefaultStatus.bHasValidStatus = false;

                    FilteredStatuses.Add(MoveTemp(DefaultStatus));
                }
            }

            OrderedAssets = MoveTemp(FilteredAssets);
            OrderedStatuses = MoveTemp(FilteredStatuses);
        }
        else
        {
            // Completar estados faltantes para conservar arrays paralelos.
            while (OrderedStatuses.Num() < OrderedAssets.Num())
            {
                FCryptoAssetStatus DefaultStatus;

                DefaultStatus.Status = ECryptoAssetStatus::NoData;
                DefaultStatus.Reason =
                    TEXT("No se pudo obtener el estado del activo.");

                DefaultStatus.bMarketAvailable = false;
                DefaultStatus.bHasValidStatus = false;

                OrderedStatuses.Add(MoveTemp(DefaultStatus));
            }
        }
    }
    else
    {
        // Navegación, cambios de filtro y actualizaciones manuales.
        // En estos casos se obtiene el snapshot completo.
        GetFilteredAssetSnapshot(
            OrderedAssets,
            OrderedStatuses
        );
    }

    // 4. SI NO HAY ACTIVOS VISIBLES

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

        // Notificar solamente si cambió el estado de navegación.
        NotifyNavigationIfChanged(0);
        return;
    }

    // 5. VALIDAR DESPLAZAMIENTO

    ClampScrollOffset(OrderedAssets.Num());

    // 6. ACTUALIZAR SLOTS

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

        // Ocultar slots sin activos asignados.
        if (!OrderedAssets.IsValidIndex(AssetIndex))
        {
            Slot->SetActorHiddenInGame(true);
            Slot->SetActorEnableCollision(false);

            continue;
        }

        const FCryptoAssetData& AssetData =
            OrderedAssets[AssetIndex];

        // Obtener el estado correspondiente.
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

        // Resolver KEY y textura.
        FString AssetKey;
        UTexture2D* IconTexture = nullptr;

        ResolveAssetPresentation(
            AssetData.Symbol,
            AssetKey,
            IconTexture
        );

        // Actualizar visibilidad.
        Slot->SetActorHiddenInGame(false);
        Slot->SetActorEnableCollision(true);

        // Inicializar o actualizar el slot.
        Slot->InitSlot(
            AssetData,
            AssetStatus,
            IconTexture,
            AssetKey
        );

        // Actualizar posición.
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

    // 7. GUARDAR OFFSET

    LastAppliedScrollOffset = GlobalScrollOffset;

    // 8. NOTIFICAR SOLO SI CAMBIÓ LA NAVEGACIÓN

    NotifyNavigationIfChanged(OrderedAssets.Num());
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
        NotifyNavigationIfChanged(0);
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
    // Reutilizar directamente el snapshot recibido del Subsystem.
    UpdateVisibleSlots(&UpdatedAssets);
}
