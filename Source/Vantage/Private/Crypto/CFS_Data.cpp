
#include "Core/CryptoFinanceSubsystem.h"

// ------------------------------------------------------------
// MÓDULOS Y DEPENDENCIAS
// ------------------------------------------------------------

#include "Containers/Ticker.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include <cstdlib>

// ============================================================
// VALIDACIONES AUXILIARES
// ============================================================

/**
 * TryParseStrictDouble
 *
 * Convierte un FString a double y verifica que:
 * - La cadena no esté vacía.
 * - La conversión haya comenzado correctamente.
 * - Toda la cadena haya sido procesada.
 * - El resultado sea un número finito.
 *
 * Evita aceptar conversiones parciales.
 */
static bool TryParseStrictDouble(const FString& Input, double& OutValue)
{
    const FString Trimmed = Input.TrimStartAndEnd();

    if (Trimmed.IsEmpty())
    {
        return false;
    }

    TCHAR* EndPointer = nullptr;

    const double ParsedValue = std::wcstod(
        *Trimmed,
        &EndPointer
    );

    if (EndPointer == *Trimmed || *EndPointer != TEXT('\0'))
    {
        return false;
    }

    if (!FMath::IsFinite(ParsedValue))
    {
        return false;
    }

    OutValue = ParsedValue;
    return true;
}

// ============================================================
// PROCESAMIENTO DE MENSAJES COMBINED STREAMS
// ============================================================

/**
 * ProcessWebSocketMessage
 *
 * Procesa los mensajes Combined Streams de Binance.
 * Actualiza exclusivamente la caché de datos financieros.
 */
void UCryptoFinanceSubsystem::ProcessWebSocketMessage(
    const FString& MessageString)
{
    // --------------------------------------------------------
    // 1. DESERIALIZAR EL MENSAJE
    // --------------------------------------------------------

    TSharedPtr<FJsonObject> RootObject;

    const TSharedRef<TJsonReader<>> Reader =
        TJsonReaderFactory<>::Create(MessageString);

    if (!FJsonSerializer::Deserialize(Reader, RootObject) ||
        !RootObject.IsValid())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Mensaje Combined Stream con JSON inválido.")
        );

        return;
    }

    // --------------------------------------------------------
    // 2. EXTRAER EL OBJETO DATA
    // --------------------------------------------------------

    const TSharedPtr<FJsonObject>* DataObjectPointer = nullptr;

    if (!RootObject->TryGetObjectField(TEXT("data"), DataObjectPointer) ||
        !DataObjectPointer ||
        !DataObjectPointer->IsValid())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Combined Stream sin objeto data.")
        );

        return;
    }

    const TSharedPtr<FJsonObject> DataObject = *DataObjectPointer;

    // --------------------------------------------------------
    // 3. EXTRAER Y NORMALIZAR EL SÍMBOLO
    // --------------------------------------------------------

    FString Symbol;

    if (!DataObject->TryGetStringField(TEXT("s"), Symbol))
    {
        return;
    }

    Symbol = Symbol.ToUpper().TrimStartAndEnd();

    if (Symbol.IsEmpty())
    {
        return;
    }

    // --------------------------------------------------------
    // 4. LEER LOS CAMPOS DEL MINI TICKER
    // --------------------------------------------------------

    FString LastPriceString;
    FString OpenPriceString;
    FString HighPriceString;
    FString LowPriceString;
    FString VolumeString;

    const bool bHasLastPrice =
        DataObject->TryGetStringField(TEXT("c"), LastPriceString);

    const bool bHasOpenPrice =
        DataObject->TryGetStringField(TEXT("o"), OpenPriceString);

    const bool bHasHighPrice =
        DataObject->TryGetStringField(TEXT("h"), HighPriceString);

    const bool bHasLowPrice =
        DataObject->TryGetStringField(TEXT("l"), LowPriceString);

    const bool bHasVolume =
        DataObject->TryGetStringField(TEXT("v"), VolumeString);

    if (!bHasLastPrice ||
        !bHasOpenPrice ||
        !bHasHighPrice ||
        !bHasLowPrice ||
        !bHasVolume)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Faltan campos financieros para %s."),
            *Symbol
        );

        return;
    }

    // --------------------------------------------------------
    // 5. CONVERTIR Y VALIDAR LOS VALORES
    // --------------------------------------------------------

    double LastPrice = 0.0;
    double OpenPrice = 0.0;
    double HighPrice = 0.0;
    double LowPrice = 0.0;
    double Volume = 0.0;

    const bool bValidNumbers =
        TryParseStrictDouble(LastPriceString, LastPrice) &&
        TryParseStrictDouble(OpenPriceString, OpenPrice) &&
        TryParseStrictDouble(HighPriceString, HighPrice) &&
        TryParseStrictDouble(LowPriceString, LowPrice) &&
        TryParseStrictDouble(VolumeString, Volume) &&
        LastPrice > 0.0 &&
        OpenPrice > 0.0 &&
        HighPrice > 0.0 &&
        LowPrice > 0.0 &&
        Volume >= 0.0 &&
        HighPrice >= LowPrice &&
        LastPrice >= LowPrice &&
        LastPrice <= HighPrice;

    if (!bValidNumbers)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Datos numéricos inválidos para %s. c=%s o=%s h=%s l=%s v=%s"),
            *Symbol,
            *LastPriceString,
            *OpenPriceString,
            *HighPriceString,
            *LowPriceString,
            *VolumeString
        );

        return;
    }

    // --------------------------------------------------------
    // 6. CONSTRUIR EL REGISTRO FINANCIERO
    // --------------------------------------------------------

    FCryptoAssetData AssetData;

    AssetData.Symbol = Symbol;
    AssetData.LastPrice = LastPrice;
    AssetData.HighPrice = HighPrice;
    AssetData.LowPrice = LowPrice;
    AssetData.Volume = Volume;
    AssetData.bHasValidData = true;

    AssetData.PriceChange = LastPrice - OpenPrice;

    AssetData.PriceChangePercent =
        ((LastPrice - OpenPrice) / OpenPrice) * 100.0;

    // --------------------------------------------------------
    // 7. ACTUALIZAR CACHÉ Y ESTADO
    // --------------------------------------------------------

    {
        FScopeLock Lock(&Mutex);

        // Validar el mercado y actualizar la caché bajo un único bloqueo.
        if (!AllowedSymbols.Contains(Symbol))
        {
            return;
        }

        // Este módulo administra exclusivamente datos financieros.
        // El estado del mercado pertenece al módulo exchangeInfo.
        AssetCache.Add(Symbol, MoveTemp(AssetData));

        bNewDataReceived = true;
    }
}

// ============================================================
// DISTRIBUCIÓN PERIÓDICA
// ============================================================

/**
 * SetupTicker
 *
 * Registra el ticker que distribuye snapshots al terminal.
 */
void UCryptoFinanceSubsystem::SetupTicker()
{
    if (TickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
        TickerHandle.Reset();
    }

    const float ClampedInterval =
        FMath::Clamp(UpdateInterval, 0.2f, 0.3f);

    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(
            this,
            &UCryptoFinanceSubsystem::HandleTicker
        ),
        ClampedInterval
    );
}


/**
 * HandleTicker
 *
 * Consume los mensajes pendientes del WebSocket en bloques.
 * Después construye y distribuye un único snapshot con los cambios.
 */
bool UCryptoFinanceSubsystem::HandleTicker(float DeltaTime)
{
    if (bIsShuttingDown)
    {
        return false;
    }

    // --------------------------------------------------------
    // 1. CONSUMIR MENSAJES PENDIENTES
    // --------------------------------------------------------

    TSharedPtr<
        TQueue<FPendingWebSocketMessage, EQueueMode::Mpsc>,
        ESPMode::ThreadSafe
    > MessageQueue = PendingWebSocketMessages;

    if (MessageQueue.IsValid())
    {
        FPendingWebSocketMessage PendingMessage;

        int32 ProcessedMessages = 0;

        while (ProcessedMessages < MaxMessagesPerTick &&
            MessageQueue->Dequeue(PendingMessage))
        {
            ++ProcessedMessages;

            // Ignorar mensajes de conexiones anteriores.
            if (PendingMessage.ConnectionGeneration != ConnectionGeneration ||
                ConnectionState != EConnectionState::Connected)
            {
                continue;
            }

            LastMessageTimeSeconds = FPlatformTime::Seconds();

            ProcessWebSocketMessage(PendingMessage.Message);
        }
    }

    // --------------------------------------------------------
    // 2. CONSTRUIR SNAPSHOT SI HUBO CAMBIOS
    // --------------------------------------------------------

    bool bShouldBroadcast = false;

    TArray<FCryptoAssetData> SnapshotList;

    {
        FScopeLock Lock(&Mutex);

        if (bNewDataReceived)
        {
            bNewDataReceived = false;
            bShouldBroadcast = true;

            BuildOrderedSnapshot(SnapshotList, true);
        }
    }

    // --------------------------------------------------------
    // 3. DISTRIBUIR FUERA DEL BLOQUEO
    // --------------------------------------------------------

    if (bShouldBroadcast)
    {
        OnCryptoDataUpdated.Broadcast(SnapshotList);
    }

    return true;
}


/**
 * BuildOrderedSnapshot
 *
 * Construye una lista siguiendo exactamente TargetSymbols.
 * El llamador debe mantener Mutex adquirido.
 */
void UCryptoFinanceSubsystem::BuildOrderedSnapshot(
    TArray<FCryptoAssetData>& OutAssets,
    bool bIncludePlaceholders) const
{
    OutAssets.Reset();
    OutAssets.Reserve(TargetSymbols.Num());

    for (const FString& Symbol : TargetSymbols)
    {
        if (Symbol.IsEmpty())
        {
            continue;
        }

        if (const FCryptoAssetData* Found = AssetCache.Find(Symbol))
        {
            OutAssets.Add(*Found);
        }
        else if (bIncludePlaceholders)
        {
            FCryptoAssetData Placeholder;

            Placeholder.Symbol = Symbol;

            OutAssets.Add(MoveTemp(Placeholder));
        }
    }
}
