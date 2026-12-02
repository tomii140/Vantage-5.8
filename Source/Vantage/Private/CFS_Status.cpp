
#include "CryptoFinanceSubsystem.h"

// ============================================================
// CONSULTAS PÚBLICAS
// ============================================================

/**
 * GetAssetData
 *
 * Devuelve una copia de los datos financieros disponibles.
 */
bool UCryptoFinanceSubsystem::GetAssetData(
    const FString& Symbol,
    FCryptoAssetData& OutData)
{
    const FString NormalizedSymbol =
        Symbol.ToUpper().TrimStartAndEnd();

    if (NormalizedSymbol.IsEmpty())
    {
        return false;
    }

    FScopeLock Lock(&Mutex);

    if (const FCryptoAssetData* Found =
        AssetCache.Find(NormalizedSymbol))
    {
        OutData = *Found;
        return true;
    }

    return false;
}


/**
 * GetAllAssets
 *
 * Devuelve únicamente activos con datos recibidos.
 */
void UCryptoFinanceSubsystem::GetAllAssets(
    TArray<FCryptoAssetData>& OutAssets)
{
    FScopeLock Lock(&Mutex);

    BuildOrderedSnapshot(OutAssets, false);
}


/**
 * GetOrderedTargetAssets
 *
 * Devuelve el catálogo completo.
 * Los activos sin datos se representan mediante placeholders.
 */
void UCryptoFinanceSubsystem::GetOrderedTargetAssets(
    TArray<FCryptoAssetData>& OutOrderedAssets)
{
    FScopeLock Lock(&Mutex);

    BuildOrderedSnapshot(OutOrderedAssets, true);
}


/**
 * GetAssetStatus
 *
 * Obtiene el estado individual de un símbolo.
 */
bool UCryptoFinanceSubsystem::GetAssetStatus(
    const FString& Symbol,
    FCryptoAssetStatus& OutStatus)
{
    const FString NormalizedSymbol =
        Symbol.ToUpper().TrimStartAndEnd();

    if (NormalizedSymbol.IsEmpty())
    {
        return false;
    }

    FScopeLock Lock(&Mutex);

    if (const FCryptoAssetStatus* Found =
        MarketStatuses.Find(NormalizedSymbol))
    {
        OutStatus = *Found;
        return true;
    }

    return false;
}


/**
 * GetOrderedAssetStatuses
 *
 * Devuelve los estados en el mismo orden del catálogo visual.
 */
void UCryptoFinanceSubsystem::GetOrderedAssetStatuses(
    TArray<FCryptoAssetStatus>& OutStatuses)
{
    FScopeLock Lock(&Mutex);

    OutStatuses.Reset();
    OutStatuses.Reserve(TargetSymbols.Num());

    for (const FString& Symbol : TargetSymbols)
    {
        if (const FCryptoAssetStatus* Found =
            MarketStatuses.Find(Symbol))
        {
            OutStatuses.Add(*Found);
        }
        else
        {
            FCryptoAssetStatus PlaceholderStatus;

            PlaceholderStatus.Status =
                ECryptoAssetStatus::NoData;

            PlaceholderStatus.Reason =
                TEXT("Estado todavía no disponible.");

            PlaceholderStatus.bMarketAvailable = false;
            PlaceholderStatus.bHasValidData = false;

            OutStatuses.Add(MoveTemp(PlaceholderStatus));
        }
    }
}


/**
 * GetOrderedTargetAssetsWithStatuses
 *
 * Devuelve los datos financieros y sus estados
 * respetando el orden del catálogo.
 *
 * Ambos arrays se construyen bajo el mismo bloqueo.
 */
void UCryptoFinanceSubsystem::GetOrderedTargetAssetsWithStatuses(
    TArray<FCryptoAssetData>& OutOrderedAssets,
    TArray<FCryptoAssetStatus>& OutStatuses)
{
    FScopeLock Lock(&Mutex);

    // --------------------------------------------------------
    // DATOS FINANCIEROS
    // --------------------------------------------------------

    BuildOrderedSnapshot(OutOrderedAssets, true);

    // --------------------------------------------------------
    // ESTADOS DEL CATÁLOGO
    // --------------------------------------------------------

    OutStatuses.Reset();
    OutStatuses.Reserve(TargetSymbols.Num());

    for (const FString& Symbol : TargetSymbols)
    {
        if (const FCryptoAssetStatus* FoundStatus =
            MarketStatuses.Find(Symbol))
        {
            OutStatuses.Add(*FoundStatus);
        }
        else
        {
            FCryptoAssetStatus PlaceholderStatus;

            PlaceholderStatus.Status =
                ECryptoAssetStatus::NoData;

            PlaceholderStatus.Reason =
                TEXT("Estado todavía no disponible.");

            PlaceholderStatus.bMarketAvailable = false;
            PlaceholderStatus.bHasValidData = false;

            OutStatuses.Add(MoveTemp(PlaceholderStatus));
        }
    }
}
