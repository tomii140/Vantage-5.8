
#include "CryptoFinanceSubsystem.h"
#include <cstdlib>
// ------------------------------------------------------------
// MÓDULOS Y DEPENDENCIAS
// ------------------------------------------------------------

#include "WebSocketsModule.h"
#include "HttpModule.h"
#include "Http.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Async/Async.h"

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
// VALIDACIONES AUXILIARES
// ============================================================

/**
 * TryParseStrictDouble
 *
 * Convierte un FString a double y verifica que:
 *
 * - La cadena no esté vacía.
 * - La conversión haya comenzado correctamente.
 * - Toda la cadena haya sido procesada.
 * - El resultado sea un número finito.
 *
 * Evita aceptar conversiones parciales como:
 * "123.45ABC" -> 123.45
 */
static bool TryParseStrictDouble(const FString& Input, double& OutValue)
{
    const FString Trimmed = Input.TrimStartAndEnd();

    if (Trimmed.IsEmpty())
    {
        return false;
    }

    TCHAR* EndPointer = nullptr;

    // Conversión numérica mediante la función estándar de C.
    const double ParsedValue = std::wcstod(
        *Trimmed,
        &EndPointer
    );

    // Comprobar que se haya convertido al menos un carácter.
    if (EndPointer == *Trimmed)
    {
        return false;
    }

    // Comprobar que no queden caracteres sin procesar.
    if (*EndPointer != TEXT('\0'))
    {
        return false;
    }

    // Rechazar NaN e infinitos.
    if (!FMath::IsFinite(ParsedValue))
    {
        return false;
    }

    OutValue = ParsedValue;
    return true;
}

/**
 * ValidateExchangeInfoSnapshot
 *
 * Comprueba que exchangeInfo represente una respuesta estructuralmente
 * válida antes de permitir que modifique los estados del catálogo.
 *
 * Una respuesta incompleta nunca debe provocar que los activos
 * sean clasificados incorrectamente como INACTIVE.
 */
static bool ValidateExchangeInfoSnapshot(
    const TSharedPtr<FJsonObject>& RootObject,
    const TArray<FString>& TargetSymbols,
    FString& OutReason)
{
    OutReason.Empty();

    if (!RootObject.IsValid())
    {
        OutReason = TEXT("Objeto raíz JSON inválido.");
        return false;
    }

    const TArray<TSharedPtr<FJsonValue>>* JsonSymbols = nullptr;

    if (!RootObject->TryGetArrayField(TEXT("symbols"), JsonSymbols) ||
        !JsonSymbols)
    {
        OutReason = TEXT("No existe el array symbols.");
        return false;
    }

    if (JsonSymbols->IsEmpty())
    {
        OutReason = TEXT("El array symbols está vacío.");
        return false;
    }

    TSet<FString> TargetSymbolSet;

    for (const FString& Symbol : TargetSymbols)
    {
        TargetSymbolSet.Add(Symbol);
    }

    TSet<FString> ReceivedSymbols;

    int32 ValidMarketCount = 0;

    for (const TSharedPtr<FJsonValue>& Value : *JsonSymbols)
    {
        if (!Value.IsValid() ||
            Value->Type != EJson::Object)
        {
            OutReason = TEXT("Se encontró una entrada de mercado inválida.");
            return false;
        }

        const TSharedPtr<FJsonObject> MarketObject = Value->AsObject();

        if (!MarketObject.IsValid())
        {
            OutReason = TEXT("No se pudo interpretar un mercado.");
            return false;
        }

        FString Symbol;
        FString MarketState;

        if (!MarketObject->TryGetStringField(
            TEXT("symbol"),
            Symbol) ||
            !MarketObject->TryGetStringField(
                TEXT("status"),
                MarketState))
        {
            OutReason =
                TEXT("Un mercado no contiene los campos symbol/status.");

            return false;
        }

        Symbol = Symbol.ToUpper().TrimStartAndEnd();

        if (Symbol.IsEmpty())
        {
            OutReason = TEXT("Se encontró un símbolo vacío.");
            return false;
        }

        if (ReceivedSymbols.Contains(Symbol))
        {
            OutReason = FString::Printf(
                TEXT("Símbolo duplicado en exchangeInfo: %s."),
                *Symbol
            );

            return false;
        }

        ReceivedSymbols.Add(Symbol);

        // Los símbolos de nuestro catálogo necesitan permiso Spot
        // explícito para poder ser clasificados.
        if (TargetSymbolSet.Contains(Symbol))
        {
            bool bSpotTradingAllowed = false;

            if (!MarketObject->TryGetBoolField(
                TEXT("isSpotTradingAllowed"),
                bSpotTradingAllowed))
            {
                OutReason = FString::Printf(
                    TEXT("Falta isSpotTradingAllowed para %s."),
                    *Symbol
                );

                return false;
            }
        }

        ++ValidMarketCount;
    }

    if (ValidMarketCount <= 0)
    {
        OutReason = TEXT("No se encontraron mercados válidos.");
        return false;
    }

    return true;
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
    // 1. ASEGURAR EL MÓDULO WEBSOCKETS
    // --------------------------------------------------------

    if (!FModuleManager::Get().IsModuleLoaded(TEXT("WebSockets")))
    {
        FModuleManager::LoadModuleChecked<FWebSocketsModule>(
            TEXT("WebSockets")
        );
    }

    // --------------------------------------------------------
    // 2. ESTABLECER EL CATÁLOGO VISUAL DEFINITIVO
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
    // 3. NORMALIZAR Y DEDUPLICAR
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
    // 4. CREAR ESTADOS INICIALES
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
            InitialStatus.bHasValidData = false;

            MarketStatuses.Add(Symbol, InitialStatus);
        }
    }

    // --------------------------------------------------------
    // 5. CONFIGURAR INTERVALOS
    // --------------------------------------------------------

    UpdateInterval = FMath::Clamp(UpdateInterval, 0.2f, 0.3f);

    // --------------------------------------------------------
    // 6. ACTIVAR DISTRIBUCIÓN Y WATCHDOG
    // --------------------------------------------------------

    SetupTicker();
    SetupWatchdogTicker();

    // --------------------------------------------------------
    // 7. CONSULTAR BINANCE ANTES DE ABRIR EL WEBSOCKET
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

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Subsistema financiero detenido.")
    );

    Super::Deinitialize();
}

// ============================================================
// VALIDACIÓN DE MERCADOS: BINANCE EXCHANGE INFO
// ============================================================

/**
 * RequestExchangeInfo
 *
 * Consulta la API REST oficial de Binance.
 *
 * Un mercado solo se considera disponible cuando:
 * - El símbolo existe.
 * - Su estado es TRADING.
 * - isSpotTradingAllowed es true.
 *
 * Un error HTTP nunca convierte un activo en INACTIVE.
 */
void UCryptoFinanceSubsystem::RequestExchangeInfo()
{
    if (bIsShuttingDown || bExchangeInfoRequestInProgress)
    {
        return;
    }

    bExchangeInfoRequestInProgress = true;

    FHttpModule& HttpModule = FHttpModule::Get();

    ExchangeInfoRequest = HttpModule.CreateRequest();

    if (!ExchangeInfoRequest.IsValid())
    {
        bExchangeInfoRequestInProgress = false;

        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] No se pudo crear la solicitud HTTP exchangeInfo.")
        );

        ScheduleExchangeInfoRetry();
        return;
    }

    ExchangeInfoRequest->SetURL(
        TEXT("https://api.binance.com/api/v3/exchangeInfo")
    );

    ExchangeInfoRequest->SetVerb(TEXT("GET"));

    ExchangeInfoRequest->SetHeader(
        TEXT("User-Agent"),
        TEXT("Vantage-Unreal-Engine")
    );

    ExchangeInfoRequest->SetTimeout(20.0f);

    ExchangeInfoRequest->OnProcessRequestComplete().BindUObject(
        this,
        &UCryptoFinanceSubsystem::HandleExchangeInfoResponse
    );

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Consultando disponibilidad de mercados en Binance...")
    );

    if (!ExchangeInfoRequest->ProcessRequest())
    {
        bExchangeInfoRequestInProgress = false;
        ExchangeInfoRequest.Reset();

        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] No se pudo iniciar la solicitud exchangeInfo.")
        );

        ScheduleExchangeInfoRetry();
    }
}


/**
 * HandleExchangeInfoResponse
 *
 * Recibe y valida la respuesta HTTP de Binance.
 *
 * Solo considera válida una respuesta que:
 * - Tenga código HTTP 200.
 * - Contenga JSON correctamente formado.
 * - Incluya un array symbols válido y no vacío.
 * - Contenga información estructuralmente válida.
 *
 * Un error de consulta nunca convierte un mercado en INACTIVE.
 */
void UCryptoFinanceSubsystem::HandleExchangeInfoResponse(
    FHttpRequestPtr Request,
    FHttpResponsePtr Response,
    bool bWasSuccessful)
{
    if (bIsShuttingDown)
    {
        return;
    }

    // Evita que una respuesta vieja interfiera con otra solicitud.
    if (ExchangeInfoRequest.IsValid() &&
        Request.Get() != ExchangeInfoRequest.Get())
    {
        return;
    }

    bExchangeInfoRequestInProgress = false;
    ExchangeInfoRequest.Reset();

    // --------------------------------------------------------
    // 1. VALIDAR RESPUESTA HTTP
    // --------------------------------------------------------

    const bool bValidHttpResponse =
        bWasSuccessful &&
        Response.IsValid() &&
        EHttpResponseCodes::IsOk(Response->GetResponseCode());

    if (!bValidHttpResponse)
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] Falló exchangeInfo. No se puede confirmar disponibilidad.")
        );

        if (!bExchangeInfoValidated)
        {
            {
                FScopeLock Lock(&Mutex);

                for (const FString& Symbol : TargetSymbols)
                {
                    FCryptoAssetStatus& Status =
                        MarketStatuses.FindOrAdd(Symbol);

                    Status.Status = ECryptoAssetStatus::NoData;

                    Status.Reason =
                        TEXT("No se pudo verificar el mercado en Binance. Reintentando.");

                    Status.bMarketAvailable = false;
                    Status.bHasValidData = false;
                }
            }

            NotifyDataChanged();
        }

        ScheduleExchangeInfoRetry();
        return;
    }

    // --------------------------------------------------------
    // 2. DESERIALIZAR JSON
    // --------------------------------------------------------

    TSharedPtr<FJsonObject> RootObject;

    const FString ResponseString = Response->GetContentAsString();

    const TSharedRef<TJsonReader<>> Reader =
        TJsonReaderFactory<>::Create(ResponseString);

    if (!FJsonSerializer::Deserialize(Reader, RootObject) ||
        !RootObject.IsValid())
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] La respuesta exchangeInfo no contiene JSON válido.")
        );

        ScheduleExchangeInfoRetry();
        return;
    }

    // --------------------------------------------------------
    // 3. VALIDAR INTEGRIDAD DEL SNAPSHOT
    // --------------------------------------------------------

    FString ValidationReason;

    if (!ValidateExchangeInfoSnapshot(
        RootObject,
        TargetSymbols,
        ValidationReason))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] exchangeInfo rechazado: %s"),
            *ValidationReason
        );

        // No se modifican los estados actuales.
        ScheduleExchangeInfoRetry();
        return;
    }

    // --------------------------------------------------------
    // 4. PROCESAR DISPONIBILIDAD
    // --------------------------------------------------------

    ApplyExchangeInfo(RootObject);

    // La validación debe quedar activa ANTES de conectar.
    bExchangeInfoValidated = true;

    // --------------------------------------------------------
    // 5. CONECTAR O MANTENER EL WEBSOCKET
    // --------------------------------------------------------

    /*
     * ApplyExchangeInfo invalida el socket anterior únicamente
     * cuando cambió el conjunto de mercados permitidos.
     *
     * Si no hubo cambios y ya estamos conectados, ConnectWebSocket
     * detectará ese estado y no abrirá otra conexión.
     */
    ConnectWebSocket();

    // --------------------------------------------------------
    // 6. PROGRAMAR REVALIDACIÓN CADA 5 MINUTOS
    // --------------------------------------------------------

    if (ExchangeInfoRetryTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(
            ExchangeInfoRetryTickerHandle
        );

        ExchangeInfoRetryTickerHandle.Reset();
    }

    ExchangeInfoRetryTickerHandle =
        FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(
                this,
                &UCryptoFinanceSubsystem::HandleExchangeInfoRetry
            ),
            300.0f
        );

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] exchangeInfo validado correctamente. Próxima revisión en 300 segundos.")
    );
}


/**
 * ApplyExchangeInfo
 *
 * Compara el catálogo visual completo con los mercados devueltos
 * por Binance y construye los estados individuales.
 *
 * IMPORTANTE:
 * - No elimina activos del catálogo visual.
 * - Elimina datos de mercados que dejaron de estar permitidos.
 * - Conserva datos anteriores si el mercado sigue permitido y
 *   la lista de suscripciones no cambió.
 * - Si cambia la lista de suscripciones, invalida los datos
 *   anteriores y reinicia el WebSocket.
 */
void UCryptoFinanceSubsystem::ApplyExchangeInfo(
    const TSharedPtr<FJsonObject>& RootObject)
{
    if (!RootObject.IsValid())
    {
        return;
    }

    const TArray<TSharedPtr<FJsonValue>>* JsonSymbols = nullptr;

    if (!RootObject->TryGetArrayField(TEXT("symbols"), JsonSymbols) ||
        !JsonSymbols ||
        JsonSymbols->IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] exchangeInfo no contiene mercados válidos.")
        );

        return;
    }

    // --------------------------------------------------------
    // 1. INDEXAR LOS MERCADOS DEVUELTOS POR BINANCE
    // --------------------------------------------------------

    TMap<FString, TSharedPtr<FJsonObject>> BinanceMarkets;

    for (const TSharedPtr<FJsonValue>& Value : *JsonSymbols)
    {
        if (!Value.IsValid())
        {
            continue;
        }

        const TSharedPtr<FJsonObject> MarketObject = Value->AsObject();

        if (!MarketObject.IsValid())
        {
            continue;
        }

        FString Symbol;

        if (!MarketObject->TryGetStringField(TEXT("symbol"), Symbol))
        {
            continue;
        }

        Symbol = Symbol.ToUpper().TrimStartAndEnd();

        if (!Symbol.IsEmpty())
        {
            BinanceMarkets.Add(Symbol, MarketObject);
        }
    }

    // --------------------------------------------------------
    // 2. CONSTRUIR EL NUEVO CONJUNTO DE MERCADOS PERMITIDOS
    // --------------------------------------------------------

    TSet<FString> NewAllowedSymbols;

    TMap<FString, FCryptoAssetStatus> NewStatuses;

    int32 ActiveCount = 0;
    int32 InactiveCount = 0;

    for (const FString& Symbol : TargetSymbols)
    {
        FCryptoAssetStatus NewStatus;

        const TSharedPtr<FJsonObject>* FoundMarket =
            BinanceMarkets.Find(Symbol);

        if (!FoundMarket || !FoundMarket->IsValid())
        {
            NewStatus.Status = ECryptoAssetStatus::Inactive;

            NewStatus.Reason =
                TEXT("Binance no reconoce este par de trading Spot.");

            NewStatus.bMarketAvailable = false;
            NewStatus.bHasValidData = false;

            ++InactiveCount;
        }
        else
        {
            FString MarketState;
            bool bSpotTradingAllowed = false;

            (*FoundMarket)->TryGetStringField(
                TEXT("status"),
                MarketState
            );

            const bool bHasSpotPermission =
                (*FoundMarket)->TryGetBoolField(
                    TEXT("isSpotTradingAllowed"),
                    bSpotTradingAllowed
                );

            if (MarketState == TEXT("TRADING") &&
                bHasSpotPermission &&
                bSpotTradingAllowed)
            {
                NewStatus.Status = ECryptoAssetStatus::NoData;

                NewStatus.Reason =
                    TEXT("Mercado Spot activo. Esperando datos de Binance.");

                NewStatus.bMarketAvailable = true;
                NewStatus.bHasValidData = false;

                NewAllowedSymbols.Add(Symbol);

                ++ActiveCount;
            }
            else
            {
                NewStatus.Status = ECryptoAssetStatus::Inactive;

                if (MarketState != TEXT("TRADING"))
                {
                    NewStatus.Reason = FString::Printf(
                        TEXT("Mercado no habilitado para trading. Estado Binance: %s."),
                        *MarketState
                    );
                }
                else
                {
                    NewStatus.Reason =
                        TEXT("El mercado no permite trading Spot.");
                }

                NewStatus.bMarketAvailable = false;
                NewStatus.bHasValidData = false;

                ++InactiveCount;
            }
        }

        NewStatuses.Add(Symbol, NewStatus);
    }

    // --------------------------------------------------------
    // 3. COMPARAR Y APLICAR LOS NUEVOS ESTADOS
    // --------------------------------------------------------

    bool bAllowedSetChanged = false;

    {
        FScopeLock Lock(&Mutex);

        // Comparar el conjunto anterior con el nuevo.
        if (AllowedSymbols.Num() != NewAllowedSymbols.Num())
        {
            bAllowedSetChanged = true;
        }
        else
        {
            for (const FString& OldSymbol : AllowedSymbols)
            {
                if (!NewAllowedSymbols.Contains(OldSymbol))
                {
                    bAllowedSetChanged = true;
                    break;
                }
            }
        }

        for (const FString& Symbol : TargetSymbols)
        {
            FCryptoAssetStatus* NewStatus = NewStatuses.Find(Symbol);

            if (!NewStatus)
            {
                continue;
            }

            /*
             * Si el mercado sigue permitido y ya teníamos datos
             * válidos, conservarlos durante una revalidación normal.
             */
            if (NewAllowedSymbols.Contains(Symbol) &&
                AllowedSymbols.Contains(Symbol))
            {
                FCryptoAssetStatus* PreviousStatus =
                    MarketStatuses.Find(Symbol);

                FCryptoAssetData* PreviousData =
                    AssetCache.Find(Symbol);

                if (PreviousStatus &&
                    PreviousData &&
                    PreviousStatus->bHasValidData)
                {
                    *NewStatus = *PreviousStatus;
                }
            }
            else
            {
                // Si el mercado dejó de estar permitido, limpiar su caché.
                AssetCache.Remove(Symbol);
            }

            MarketStatuses.Add(Symbol, *NewStatus);
        }

        // Reemplazar el conjunto de mercados permitidos.
        AllowedSymbols = NewAllowedSymbols;

        // Si cambió la lista de suscripciones, los datos anteriores
        // ya no deben mostrarse como datos actuales.
        if (bAllowedSetChanged)
        {
            for (const FString& Symbol : AllowedSymbols)
            {
                AssetCache.Remove(Symbol);

                FCryptoAssetStatus* Status =
                    MarketStatuses.Find(Symbol);

                if (Status)
                {
                    Status->Status = ECryptoAssetStatus::NoData;

                    Status->Reason =
                        TEXT("Suscripciones actualizadas. Esperando nuevos datos de Binance.");

                    Status->bMarketAvailable = true;
                    Status->bHasValidData = false;
                }
            }
        }

        bNewDataReceived = true;
    }

    // --------------------------------------------------------
    // 4. INVALIDAR EL SOCKET SI CAMBIARON LAS SUSCRIPCIONES
    // --------------------------------------------------------

    if (bAllowedSetChanged &&
        (WebSocket.IsValid() ||
            ConnectionState != EConnectionState::Disconnected))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Cambió la lista de mercados Spot. Reiniciando WebSocket.")
        );

        // Invalida los callbacks del socket anterior.
        ++ConnectionGeneration;

        // Elimina cualquier reconexión pendiente.
        if (ReconnectTickerHandle.IsValid())
        {
            FTSTicker::GetCoreTicker().RemoveTicker(
                ReconnectTickerHandle
            );

            ReconnectTickerHandle.Reset();
        }

        // Reiniciar tiempos de conexión.
        LastMessageTimeSeconds = 0.0;
        ConnectionStartedAtSeconds = 0.0;

        ConnectionState = EConnectionState::Disconnected;

        if (WebSocket.IsValid())
        {
            TSharedPtr<IWebSocket> PreviousSocket = WebSocket;
            WebSocket.Reset();

            if (PreviousSocket->IsConnected())
            {
                PreviousSocket->Close();
            }
        }
    }

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] exchangeInfo validado. Activos: %d | Inactivos: %d | Catálogo: %d | Cambió suscripción: %s"),
        ActiveCount,
        InactiveCount,
        TargetSymbols.Num(),
        bAllowedSetChanged ? TEXT("Sí") : TEXT("No")
    );

    NotifyDataChanged();
}


/**
 * ScheduleExchangeInfoRetry
 *
 * Reintenta la validación sin modificar activos a INACTIVE.
 */
void UCryptoFinanceSubsystem::ScheduleExchangeInfoRetry()
{
    if (bIsShuttingDown || ExchangeInfoRetryTickerHandle.IsValid())
    {
        return;
    }

    ExchangeInfoRetryTickerHandle =
        FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(
                this,
                &UCryptoFinanceSubsystem::HandleExchangeInfoRetry
            ),
            30.0f
        );
}


/**
 * HandleExchangeInfoRetry
 *
 * Reutilizado tanto para reintentos de error como para revalidaciones
 * periódicas. Devuelve false porque cada ejecución es independiente.
 */
bool UCryptoFinanceSubsystem::HandleExchangeInfoRetry(float DeltaTime)
{
    ExchangeInfoRetryTickerHandle.Reset();

    if (bIsShuttingDown)
    {
        return false;
    }

    RequestExchangeInfo();

    return false;
}


/**
 * MarkAllowedMarketsAsNoData
 *
 * Una caída de WebSocket no significa que un mercado esté deslistado.
 * Por eso se conserva bMarketAvailable y se cambia el estado a NoData.
 */
void UCryptoFinanceSubsystem::MarkAllowedMarketsAsNoData(
    const FString& Reason)
{
    {
        FScopeLock Lock(&Mutex);

        for (const FString& Symbol : AllowedSymbols)
        {
            FCryptoAssetStatus* Status = MarketStatuses.Find(Symbol);

            if (!Status)
            {
                continue;
            }

            Status->Status = ECryptoAssetStatus::NoData;
            Status->Reason = Reason;

            Status->bMarketAvailable = true;
            Status->bHasValidData = false;

            // Elimina datos viejos para no mostrarlos como actuales.
            AssetCache.Remove(Symbol);
        }
    }

    NotifyDataChanged();
}


/**
 * NotifyDataChanged
 *
 * Activa la distribución de una nueva instantánea.
 */
void UCryptoFinanceSubsystem::NotifyDataChanged()
{
    FScopeLock Lock(&Mutex);

    bNewDataReceived = true;
}

// ============================================================
// CONEXIÓN WEBSOCKET: COMBINED STREAMS
// ============================================================

/**
 * BuildCombinedStreamUrl
 *
 * Construye una URL con un stream individual por mercado válido.
 * Los símbolos se convierten a minúsculas, como exige Binance.
 */
FString UCryptoFinanceSubsystem::BuildCombinedStreamUrl() const
{
    FString Streams;

    {
        FScopeLock Lock(&Mutex);

        for (const FString& Symbol : TargetSymbols)
        {
            if (!AllowedSymbols.Contains(Symbol))
            {
                continue;
            }

            if (!Streams.IsEmpty())
            {
                Streams += TEXT("/");
            }

            Streams += Symbol.ToLower();
            Streams += TEXT("@miniTicker");
        }
    }

    if (Streams.IsEmpty())
    {
        return FString();
    }

    return FString::Printf(
        TEXT("wss://stream.binance.com:9443/stream?streams=%s"),
        *Streams
    );
}


/**
 * ConnectWebSocket
 *
 * Solo se ejecuta después de validar exchangeInfo.
 * Nunca intenta suscribirse a mercados que Binance no habilitó.
 */
void UCryptoFinanceSubsystem::ConnectWebSocket()
{
    if (bIsShuttingDown || !bExchangeInfoValidated)
    {
        return;
    }

    if (ConnectionState == EConnectionState::Connecting ||
        ConnectionState == EConnectionState::Connected)
    {
        return;
    }

    const FString ServerUrl = BuildCombinedStreamUrl();

    if (ServerUrl.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] No hay streams válidos para abrir WebSocket.")
        );

        return;
    }

    if (ReconnectTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReconnectTickerHandle);
        ReconnectTickerHandle.Reset();
    }

    const uint64 ThisGeneration = ++ConnectionGeneration;

    ConnectionState = EConnectionState::Connecting;

    ConnectionStartedAtSeconds = FPlatformTime::Seconds();
    LastMessageTimeSeconds = 0.0;

    WebSocket = FWebSocketsModule::Get().CreateWebSocket(ServerUrl);

    if (!WebSocket.IsValid())
    {
        HandleConnectionFailure(
            ThisGeneration,
            TEXT("No se pudo crear el cliente WebSocket.")
        );

        return;
    }

    const TWeakObjectPtr<UCryptoFinanceSubsystem> WeakThis(this);

    // --------------------------------------------------------
    // CONEXIÓN EXITOSA
    // --------------------------------------------------------

    WebSocket->OnConnected().AddLambda(
        [WeakThis, ThisGeneration]()
        {
            AsyncTask(
                ENamedThreads::GameThread,
                [WeakThis, ThisGeneration]()
                {
                    if (!WeakThis.IsValid())
                    {
                        return;
                    }

                    UCryptoFinanceSubsystem* Subsystem = WeakThis.Get();

                    if (!Subsystem || Subsystem->bIsShuttingDown)
                    {
                        return;
                    }

                    Subsystem->HandleSocketConnected(ThisGeneration);
                }
            );
        }
    );

    // --------------------------------------------------------
    // ERROR DE CONEXIÓN
    // --------------------------------------------------------

    WebSocket->OnConnectionError().AddLambda(
        [WeakThis, ThisGeneration](const FString& Error)
        {
            AsyncTask(
                ENamedThreads::GameThread,
                [WeakThis, ThisGeneration, Error]()
                {
                    if (!WeakThis.IsValid())
                    {
                        return;
                    }

                    UCryptoFinanceSubsystem* Subsystem = WeakThis.Get();

                    if (!Subsystem || Subsystem->bIsShuttingDown)
                    {
                        return;
                    }

                    Subsystem->HandleConnectionFailure(
                        ThisGeneration,
                        FString::Printf(
                            TEXT("Error de conexión: %s"),
                            *Error
                        )
                    );
                }
            );
        }
    );

    // --------------------------------------------------------
    // CONEXIÓN CERRADA
    // --------------------------------------------------------

    WebSocket->OnClosed().AddLambda(
        [WeakThis, ThisGeneration](
            int32 StatusCode,
            const FString& Reason,
            bool bWasClean)
        {
            const FString CloseDescription = FString::Printf(
                TEXT("WebSocket cerrado. Código: %d. Razón: %s. Cierre limpio: %s"),
                StatusCode,
                *Reason,
                bWasClean ? TEXT("Sí") : TEXT("No")
            );

            AsyncTask(
                ENamedThreads::GameThread,
                [WeakThis, ThisGeneration, CloseDescription]()
                {
                    if (!WeakThis.IsValid())
                    {
                        return;
                    }

                    UCryptoFinanceSubsystem* Subsystem = WeakThis.Get();

                    if (!Subsystem || Subsystem->bIsShuttingDown)
                    {
                        return;
                    }

                    Subsystem->HandleConnectionFailure(
                        ThisGeneration,
                        CloseDescription
                    );
                }
            );
        }
    );

    // --------------------------------------------------------
    // RECEPCIÓN DE MENSAJES
    // --------------------------------------------------------

    WebSocket->OnMessage().AddLambda(
        [WeakThis, ThisGeneration](const FString& MessageString)
        {
            AsyncTask(
                ENamedThreads::GameThread,
                [WeakThis, ThisGeneration, MessageString]()
                {
                    if (!WeakThis.IsValid())
                    {
                        return;
                    }

                    UCryptoFinanceSubsystem* Subsystem = WeakThis.Get();

                    if (!Subsystem ||
                        Subsystem->bIsShuttingDown ||
                        !Subsystem->IsCurrentConnection(ThisGeneration) ||
                        Subsystem->ConnectionState != EConnectionState::Connected)
                    {
                        return;
                    }

                    Subsystem->LastMessageTimeSeconds =
                        FPlatformTime::Seconds();

                    Subsystem->ProcessWebSocketMessage(MessageString);
                }
            );
        }
    );

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Conectando Combined Streams. Generación: %llu"),
        ThisGeneration
    );

    WebSocket->Connect();
}


/**
 * HandleSocketConnected
 *
 * Confirma la conexión vigente y reinicia el backoff.
 */
void UCryptoFinanceSubsystem::HandleSocketConnected(
    uint64 ConnectedGeneration)
{
    if (bIsShuttingDown ||
        !IsCurrentConnection(ConnectedGeneration))
    {
        return;
    }

    ConnectionState = EConnectionState::Connected;
    ReconnectAttempt = 0;

    const double CurrentTime = FPlatformTime::Seconds();

    LastMessageTimeSeconds = CurrentTime;
    ConnectionStartedAtSeconds = CurrentTime;

    if (ReconnectTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReconnectTickerHandle);
        ReconnectTickerHandle.Reset();
    }

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] WebSocket conectado a Binance. Generación: %llu"),
        ConnectedGeneration
    );
}


/**
 * HandleConnectionFailure
 *
 * Centraliza errores, cierres y timeouts.
 * Una desconexión nunca convierte un mercado en INACTIVE.
 */
void UCryptoFinanceSubsystem::HandleConnectionFailure(
    uint64 FailedGeneration,
    const FString& Reason)
{
    if (bIsShuttingDown ||
        !IsCurrentConnection(FailedGeneration))
    {
        return;
    }

    UE_LOG(
        LogTemp,
        Warning,
        TEXT("[Vantage] Conexión perdida: %s"),
        *Reason
    );

    // Invalida los callbacks del socket anterior.
    ++ConnectionGeneration;

    ConnectionState = EConnectionState::Disconnected;

    LastMessageTimeSeconds = 0.0;
    ConnectionStartedAtSeconds = 0.0;

    if (WebSocket.IsValid())
    {
        TSharedPtr<IWebSocket> FailedSocket = WebSocket;
        WebSocket.Reset();

        if (FailedSocket->IsConnected())
        {
            FailedSocket->Close();
        }
    }

    MarkAllowedMarketsAsNoData(
        TEXT("Mercado Spot confirmado. Sin datos por desconexión de Binance.")
    );

    ScheduleReconnect();
}


/**
 * IsCurrentConnection
 *
 * Impide que callbacks de sockets anteriores modifiquen el subsistema.
 */
bool UCryptoFinanceSubsystem::IsCurrentConnection(
    uint64 CandidateGeneration) const
{
    return CandidateGeneration == ConnectionGeneration;
}


/**
 * ScheduleReconnect
 *
 * Backoff exponencial:
 * 1, 2, 4, 8, 16 y 30 segundos como máximo.
 */
void UCryptoFinanceSubsystem::ScheduleReconnect()
{
    bool bHasAllowedMarkets = false;

    {
        FScopeLock Lock(&Mutex);

        bHasAllowedMarkets = !AllowedSymbols.IsEmpty();
    }

    if (bIsShuttingDown ||
        ConnectionState == EConnectionState::ShuttingDown ||
        ReconnectTickerHandle.IsValid() ||
        !bHasAllowedMarkets)
    {
        return;
    }

    const float ExponentialDelay =
        ReconnectBaseDelay *
        FMath::Pow(2.0f, static_cast<float>(ReconnectAttempt));

    const float Delay = FMath::Min(
        ExponentialDelay,
        ReconnectMaxDelay
    );

    ++ReconnectAttempt;

    ConnectionState = EConnectionState::Reconnecting;

    UE_LOG(
        LogTemp,
        Warning,
        TEXT("[Vantage] Reconexión en %.1f segundos. Intento: %d"),
        Delay,
        ReconnectAttempt
    );

    ReconnectTickerHandle =
        FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(
                this,
                &UCryptoFinanceSubsystem::HandleReconnectTimer
            ),
            Delay
        );
}


/**
 * HandleReconnectTimer
 *
 * Ejecuta un único intento de reconexión.
 */
bool UCryptoFinanceSubsystem::HandleReconnectTimer(float DeltaTime)
{
    ReconnectTickerHandle.Reset();

    if (bIsShuttingDown ||
        ConnectionState == EConnectionState::ShuttingDown)
    {
        return false;
    }

    ConnectWebSocket();

    return false;
}

// ============================================================
// WATCHDOG
// ============================================================

void UCryptoFinanceSubsystem::SetupWatchdogTicker()
{
    if (WatchdogTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(WatchdogTickerHandle);
        WatchdogTickerHandle.Reset();
    }

    WatchdogTickerHandle =
        FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(
                this,
                &UCryptoFinanceSubsystem::HandleWatchdogTicker
            ),
            WatchdogCheckInterval
        );

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Watchdog activo. Intervalo: %.1f s."),
        WatchdogCheckInterval
    );
}


/**
 * HandleWatchdogTicker
 *
 * Supervisa handshakes y recepción de mensajes.
 */
bool UCryptoFinanceSubsystem::HandleWatchdogTicker(float DeltaTime)
{
    if (bIsShuttingDown)
    {
        return false;
    }

    const double CurrentTime = FPlatformTime::Seconds();

    // --------------------------------------------------------
    // TIMEOUT DE HANDSHAKE
    // --------------------------------------------------------

    if (ConnectionState == EConnectionState::Connecting)
    {
        const double Elapsed =
            CurrentTime - ConnectionStartedAtSeconds;

        if (ConnectionStartedAtSeconds > 0.0 &&
            Elapsed >= ConnectionTimeoutSeconds)
        {
            HandleConnectionFailure(
                ConnectionGeneration,
                TEXT("Timeout durante el handshake WebSocket.")
            );
        }

        return true;
    }

    // --------------------------------------------------------
    // TIMEOUT DE RECEPCIÓN
    // --------------------------------------------------------

    if (ConnectionState == EConnectionState::Connected)
    {
        const double InactiveTime =
            CurrentTime - LastMessageTimeSeconds;

        if (LastMessageTimeSeconds > 0.0 &&
            InactiveTime >= MessageTimeoutSeconds)
        {
            HandleConnectionFailure(
                ConnectionGeneration,
                FString::Printf(
                    TEXT("Watchdog: sin mensajes durante %.1f segundos."),
                    InactiveTime
                )
            );
        }
    }

    return true;
}

// ============================================================
// PROCESAMIENTO DE MENSAJES COMBINED STREAMS
// ============================================================

/**
 * ProcessWebSocketMessage
 *
 * Binance Combined Streams envía un objeto envoltorio:
 *
 * {
 *     "stream": "btcusdt@miniTicker",
 *     "data": {
 *         "s": "BTCUSDT",
 *         "c": "...",
 *         "o": "...",
 *         "h": "...",
 *         "l": "...",
 *         "v": "..."
 *     }
 * }
 *
 * Procesamos exclusivamente el objeto data.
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
    // 4. FILTRAR MERCADOS NO AUTORIZADOS
    // --------------------------------------------------------

    {
        FScopeLock Lock(&Mutex);

        if (!AllowedSymbols.Contains(Symbol))
        {
            return;
        }
    }

    // --------------------------------------------------------
    // 5. LEER LOS CAMPOS DEL MINI TICKER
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
    // 6. CONVERTIR Y VALIDAR LOS VALORES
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
    // 7. CONSTRUIR EL REGISTRO FINANCIERO
    // --------------------------------------------------------

    FCryptoAssetData AssetData;

    AssetData.Symbol = Symbol;
    AssetData.LastPrice = LastPrice;
    AssetData.HighPrice = HighPrice;
    AssetData.LowPrice = LowPrice;
    AssetData.Volume = Volume;

    AssetData.PriceChange = LastPrice - OpenPrice;

    AssetData.PriceChangePercent =
        ((LastPrice - OpenPrice) / OpenPrice) * 100.0;

    // --------------------------------------------------------
    // 8. ACTUALIZAR CACHÉ Y ESTADO
    // --------------------------------------------------------

    {
        FScopeLock Lock(&Mutex);

        /*
         * Volvemos a comprobar el mercado dentro del bloqueo.
         * Así evitamos insertar datos si cambió la disponibilidad.
         */
        if (!AllowedSymbols.Contains(Symbol))
        {
            return;
        }

        AssetCache.Add(Symbol, AssetData);

        FCryptoAssetStatus& Status =
            MarketStatuses.FindOrAdd(Symbol);

        Status.Status = ECryptoAssetStatus::Active;

        Status.Reason =
            TEXT("Mercado activo. Recibiendo datos válidos de Binance.");

        Status.bMarketAvailable = true;
        Status.bHasValidData = true;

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
 * Emite una instantánea completa del catálogo cuando hay cambios.
 * Incluye placeholders para conservar los 25 activos.
 */
bool UCryptoFinanceSubsystem::HandleTicker(float DeltaTime)
{
    if (bIsShuttingDown)
    {
        return false;
    }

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

    // El delegado se ejecuta fuera del bloqueo.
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

            PlaceholderStatus.Status = ECryptoAssetStatus::NoData;

            PlaceholderStatus.Reason =
                TEXT("Estado todavía no disponible.");

            PlaceholderStatus.bMarketAvailable = false;
            PlaceholderStatus.bHasValidData = false;

            OutStatuses.Add(MoveTemp(PlaceholderStatus));
        }
    }
}
