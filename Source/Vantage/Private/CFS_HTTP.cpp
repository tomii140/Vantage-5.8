#include "CryptoFinanceSubsystem.h"

// ------------------------------------------------------------
// MÓDULOS Y DEPENDENCIAS
// ------------------------------------------------------------

#include "HttpModule.h"
#include "Http.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Containers/Ticker.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"

// ============================================================
// VALIDACIONES AUXILIARES
// ============================================================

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
        bAllowedSetChanged ? TEXT("Si") : TEXT("No")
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