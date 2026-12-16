#include "Terminal/Terminal/ACryptoTerminalActor.h"

#include "Terminal/Terminal/ACryptoSlotActor.h"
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

    // Coincidencia exacta.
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

    // Coincidencia por símbolo base, eliminando USDT.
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

void ACryptoTerminalActor::UpdateVisibleSlots()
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

        OnTerminalNavigationUpdated.Broadcast();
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

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    // 3. OBTENER SNAPSHOT FILTRADA

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    GetFilteredAssetSnapshot(
        OrderedAssets,
        OrderedStatuses
    );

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

        OnTerminalNavigationUpdated.Broadcast();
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

        // Slot sin activo asignado.

        if (!OrderedAssets.IsValidIndex(AssetIndex))
        {
            Slot->SetActorHiddenInGame(true);
            Slot->SetActorEnableCollision(false);

            continue;
        }

        const FCryptoAssetData& AssetData =
            OrderedAssets[AssetIndex];

        // Obtener estado del mercado.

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

        // Actualizar actor.

        Slot->SetActorHiddenInGame(false);
        Slot->SetActorEnableCollision(true);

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

    // 8. NOTIFICAR NAVEGACIÓN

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