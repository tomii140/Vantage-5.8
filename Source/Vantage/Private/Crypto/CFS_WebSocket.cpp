#include "Core/CryptoFinanceSubsystem.h"

// ------------------------------------------------------------
// MÓDULOS Y DEPENDENCIAS
// ------------------------------------------------------------

#include "WebSocketsModule.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "Async/Async.h"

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
                bWasClean ? TEXT("Si") : TEXT("No")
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