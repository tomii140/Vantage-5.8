
#include "Core/CryptoFinanceSubsystem.h"
#include "WebSocketsModule.h"
#include "HttpModule.h"
#include "Http.h"
#include "HttpFwd.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"

// ============================================================
// CATÁLOGO
// ============================================================

/**
 * El catálogo visual es independiente de los mercados disponibles.
 *
 * No se eliminan activos del catálogo cuando Binance los deslista.
 * La disponibilidad se determina mediante exchangeInfo.
 */
static TArray<FString> BuildVantageDefaultCatalog()
{
    return
    {
        TEXT("GHSTUSDT"),
        TEXT("AVAXUSDT"),
        TEXT("BNBUSDT"),
        TEXT("BTCUSDT"),
        TEXT("BCHUSDT"),
        TEXT("ADAUSDT"),
        TEXT("LINKUSDT"),
        TEXT("ATOMUSDT"),
        TEXT("DAIUSDT"),
        TEXT("DOGEUSDT"),
        TEXT("ETHUSDT"),
        TEXT("LTCUSDT"),
        TEXT("XMRUSDT"),
        TEXT("DOTUSDT"),
        TEXT("POLUSDT"),
        TEXT("RENDERUSDT"),
        TEXT("SHIBUSDT"),
        TEXT("SOLUSDT"),
        TEXT("SUIUSDT"),
        TEXT("USDTUSDT"),
        TEXT("TONUSDT"),
        TEXT("TRXUSDT"),
        TEXT("UNIUSDT"),
        TEXT("USDCUSDT"),
        TEXT("XRPUSDT")
    };
}

// ============================================================
// CICLO DE VIDA
// ============================================================

void UCryptoFinanceSubsystem::Initialize(
    FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    bIsShuttingDown = false;
    bNewDataReceived = false;
    bExchangeInfoValidated = false;
    bExchangeInfoRequestInProgress = false;

    ConnectionState = EConnectionState::Disconnected;

    ConnectionGeneration = 0;
    ReconnectAttempt = 0;

    LastMessageTimeSeconds = 0.0;
    ConnectionStartedAtSeconds = 0.0;

    // --------------------------------------------------------
    // 1. CREAR LA COLA DE MENSAJES DEL WEBSOCKET
    // --------------------------------------------------------

    PendingWebSocketMessages =
        MakeShared<
        TQueue<FPendingWebSocketMessage, EQueueMode::Mpsc>,
        ESPMode::ThreadSafe
        >();

    // --------------------------------------------------------
    // 2. ASEGURAR EL MÓDULO WEBSOCKETS
    // --------------------------------------------------------

    if (!FModuleManager::Get().IsModuleLoaded(TEXT("WebSockets")))
    {
        FModuleManager::LoadModuleChecked<FWebSocketsModule>(
            TEXT("WebSockets")
        );
    }

    // --------------------------------------------------------
    // 3. ESTABLECER EL CATÁLOGO VISUAL DEFINITIVO
    // --------------------------------------------------------

    /*
     * Se fija el catálogo acordado para Vantage.
     *
     * Esto también evita que una configuración antigua guardada
     * en el proyecto mantenga símbolos que ya no corresponden.
     *
     * La disponibilidad de cada mercado NO se decide aquí.
     */
    TargetSymbols = BuildVantageDefaultCatalog();

    // --------------------------------------------------------
    // 4. NORMALIZAR Y DEDUPLICAR
    // --------------------------------------------------------

    TSet<FString> UniqueSymbols;
    TArray<FString> NormalizedSymbols;

    for (FString Symbol : TargetSymbols)
    {
        Symbol = Symbol.ToUpper().TrimStartAndEnd();

        if (Symbol.IsEmpty() || UniqueSymbols.Contains(Symbol))
        {
            continue;
        }

        UniqueSymbols.Add(Symbol);
        NormalizedSymbols.Add(MoveTemp(Symbol));
    }

    TargetSymbols = MoveTemp(NormalizedSymbols);

    // --------------------------------------------------------
    // 5. CREAR ESTADOS INICIALES
    // --------------------------------------------------------

    {
        FScopeLock Lock(&Mutex);

        AssetCache.Reset();
        AllowedSymbols.Reset();
        MarketStatuses.Reset();

        for (const FString& Symbol : TargetSymbols)
        {
            FCryptoAssetStatus InitialStatus;

            InitialStatus.Status = ECryptoAssetStatus::NoData;

            InitialStatus.Reason =
                TEXT("Esperando validación de disponibilidad en Binance.");

            InitialStatus.bMarketAvailable = false;
            InitialStatus.bHasValidStatus = false;

            MarketStatuses.Add(Symbol, InitialStatus);
        }
    }

    // --------------------------------------------------------
    // 6. CONFIGURAR INTERVALOS
    // --------------------------------------------------------

    UpdateInterval = FMath::Clamp(UpdateInterval, 0.2f, 0.3f);

    // --------------------------------------------------------
    // 7. ACTIVAR DISTRIBUCIÓN Y WATCHDOG
    // --------------------------------------------------------

    SetupTicker();
    SetupWatchdogTicker();

    // --------------------------------------------------------
    // 8. CONSULTAR BINANCE ANTES DE ABRIR EL WEBSOCKET
    // --------------------------------------------------------

    RequestExchangeInfo();

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Subsistema financiero inicializado. Catálogo: %d activos."),
        TargetSymbols.Num()
    );
}


void UCryptoFinanceSubsystem::Deinitialize()
{
    bIsShuttingDown = true;
    ConnectionState = EConnectionState::ShuttingDown;

    // Invalida callbacks de conexiones anteriores.
    ++ConnectionGeneration;

    // --------------------------------------------------------
    // RETIRAR TICKERS
    // --------------------------------------------------------

    if (TickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
        TickerHandle.Reset();
    }

    if (WatchdogTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(WatchdogTickerHandle);
        WatchdogTickerHandle.Reset();
    }

    if (ReconnectTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReconnectTickerHandle);
        ReconnectTickerHandle.Reset();
    }

    if (ExchangeInfoRetryTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(
            ExchangeInfoRetryTickerHandle
        );

        ExchangeInfoRetryTickerHandle.Reset();
    }

    // --------------------------------------------------------
    // CANCELAR SOLICITUD HTTP
    // --------------------------------------------------------

    if (ExchangeInfoRequest.IsValid())
    {
        ExchangeInfoRequest->CancelRequest();
        ExchangeInfoRequest.Reset();
    }

    bExchangeInfoRequestInProgress = false;

    // --------------------------------------------------------
    // CERRAR WEBSOCKET
    // --------------------------------------------------------

    if (WebSocket.IsValid())
    {
        TSharedPtr<IWebSocket> SocketToClose = WebSocket;
        WebSocket.Reset();

        if (SocketToClose->IsConnected())
        {
            SocketToClose->Close();
        }
    }

    // Los callbacks que aún estén activos conservan su propia
    // referencia a la cola. El subsistema deja de consumirla.
    PendingWebSocketMessages.Reset();

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Subsistema financiero detenido.")
    );

    Super::Deinitialize();
}
