
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "IWebSocket.h"
#include "Containers/Ticker.h"
#include "Containers/Queue.h"
#include "Crypto/FCryptoAssetStatus.h"
#include "HttpFwd.h"
#include "Dom/JsonObject.h"
#include "CryptoFinanceSubsystem.generated.h"

// ------------------------------------------------------------
// INFORMACIÓN FINANCIERA DE UN ACTIVO
// ------------------------------------------------------------

USTRUCT(BlueprintType)
struct FCryptoAssetData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    FString Symbol;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    double LastPrice = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    double PriceChange = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    double PriceChangePercent = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    double HighPrice = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    double LowPrice = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    double Volume = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto")
    bool bHasValidData = false;
};

// ------------------------------------------------------------
// DELEGADOS DE ACTUALIZACIÓN
// ------------------------------------------------------------

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FOnCryptoDataUpdated,
    const TArray<FCryptoAssetData>&,
    UpdatedAssets
);

DECLARE_DYNAMIC_MULTICAST_DELEGATE(
    FOnCryptoStatusUpdated
);

// ============================================================
// SUBSISTEMA FINANCIERO
// ============================================================

UCLASS()
class VANTAGE_API UCryptoFinanceSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:

    // --------------------------------------------------------
    // CICLO DE VIDA
    // --------------------------------------------------------

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    // --------------------------------------------------------
    // EVENTOS
    // --------------------------------------------------------

    UPROPERTY(BlueprintAssignable, Category = "Vantage|Crypto")
    FOnCryptoDataUpdated OnCryptoDataUpdated;

    UPROPERTY(BlueprintAssignable, Category = "Vantage|Crypto|Status")
    FOnCryptoStatusUpdated OnCryptoStatusUpdated;

    // --------------------------------------------------------
    // CONFIGURACIÓN DEL CATÁLOGO
    // --------------------------------------------------------

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Vantage|Crypto")
    TArray<FString> TargetSymbols;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vantage|Crypto",
        meta = (ClampMin = "0.2", ClampMax = "0.3"))
    float UpdateInterval = 0.25f;

    // --------------------------------------------------------
    // CONSULTAS PÚBLICAS
    // --------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category = "Vantage|Crypto")
    bool GetAssetData(const FString& Symbol, FCryptoAssetData& OutData);

    UFUNCTION(BlueprintCallable, Category = "Vantage|Crypto")
    void GetAllAssets(TArray<FCryptoAssetData>& OutAssets);

    UFUNCTION(BlueprintCallable, Category = "Vantage|Crypto")
    void GetOrderedTargetAssets(TArray<FCryptoAssetData>& OutOrderedAssets);

    UFUNCTION(BlueprintCallable, Category = "Vantage|Crypto|Status")
    bool GetAssetStatus(const FString& Symbol, FCryptoAssetStatus& OutStatus);

    UFUNCTION(BlueprintCallable, Category = "Vantage|Crypto|Status")
    void GetOrderedAssetStatuses(TArray<FCryptoAssetStatus>& OutStatuses);

    UFUNCTION(BlueprintCallable, Category = "Vantage|Crypto|Status")
    void GetOrderedTargetAssetsWithStatuses(
        TArray<FCryptoAssetData>& OutOrderedAssets,
        TArray<FCryptoAssetStatus>& OutStatuses
    );

private:

    // ========================================================
    // MENSAJES PENDIENTES DEL WEBSOCKET
    // ========================================================

    struct FPendingWebSocketMessage
    {
        uint64 ConnectionGeneration = 0;
        FString Message;
    };

    // Cola MPSC: varios productores y un consumidor.
    // El productor es el callback del WebSocket.
    // El consumidor es el ticker del Game Thread.
    TSharedPtr<
        TQueue<FPendingWebSocketMessage, EQueueMode::Mpsc>,
        ESPMode::ThreadSafe
    > PendingWebSocketMessages;

    // Límite de mensajes procesados por actualización.
    static constexpr int32 MaxMessagesPerTick = 100;

    // ========================================================
    // ESTADO DE CONEXIÓN
    // ========================================================

    enum class EConnectionState : uint8
    {
        Disconnected,
        Connecting,
        Connected,
        Reconnecting,
        ShuttingDown
    };

    EConnectionState ConnectionState = EConnectionState::Disconnected;

    uint64 ConnectionGeneration = 0;
    int32 ReconnectAttempt = 0;

    float ReconnectBaseDelay = 1.0f;
    float ReconnectMaxDelay = 30.0f;

    float WatchdogCheckInterval = 2.0f;
    float MessageTimeoutSeconds = 15.0f;
    float ConnectionTimeoutSeconds = 15.0f;

    double LastMessageTimeSeconds = 0.0;
    double ConnectionStartedAtSeconds = 0.0;

    // ========================================================
    // VALIDACIÓN DE MERCADOS
    // ========================================================

    void RequestExchangeInfo();

    void HandleExchangeInfoResponse(
        FHttpRequestPtr Request,
        FHttpResponsePtr Response,
        bool bWasSuccessful
    );

    void ApplyExchangeInfo(const TSharedPtr<FJsonObject>& RootObject);

    void ScheduleExchangeInfoRetry();

    bool HandleExchangeInfoRetry(float DeltaTime);

    void MarkAllowedMarketsAsNoData(const FString& Reason);

    // ========================================================
    // NOTIFICACIONES
    // ========================================================

    void NotifyDataChanged();

    void NotifyStatusChanged();

    // ========================================================
    // CONEXIÓN WEBSOCKET
    // ========================================================

    void ConnectWebSocket();

    FString BuildCombinedStreamUrl() const;

    void ScheduleReconnect();

    bool HandleReconnectTimer(float DeltaTime);

    void HandleConnectionFailure(
        uint64 FailedGeneration,
        const FString& Reason
    );

    void HandleSocketConnected(uint64 ConnectedGeneration);

    bool IsCurrentConnection(uint64 CandidateGeneration) const;

    void ProcessWebSocketMessage(const FString& MessageString);

    // ========================================================
    // WATCHDOG
    // ========================================================

    void SetupWatchdogTicker();

    bool HandleWatchdogTicker(float DeltaTime);

    // ========================================================
    // DISTRIBUCIÓN DE DATOS
    // ========================================================

    void SetupTicker();

    bool HandleTicker(float DeltaTime);

    void BuildOrderedSnapshot(
        TArray<FCryptoAssetData>& OutAssets,
        bool bIncludePlaceholders
    ) const;

    // ========================================================
    // CACHÉ Y ESTADOS
    // ========================================================

    TMap<FString, FCryptoAssetData> AssetCache;

    TMap<FString, FCryptoAssetStatus> MarketStatuses;

    TSet<FString> AllowedSymbols;

    // ========================================================
    // CONEXIONES Y SOLICITUDES
    // ========================================================

    TSharedPtr<IWebSocket> WebSocket;

    TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> ExchangeInfoRequest;

    // ========================================================
    // SINCRONIZACIÓN
    // ========================================================

    mutable FCriticalSection Mutex;

    // ========================================================
    // TICKERS
    // ========================================================

    FTSTicker::FDelegateHandle TickerHandle;
    FTSTicker::FDelegateHandle ReconnectTickerHandle;
    FTSTicker::FDelegateHandle WatchdogTickerHandle;
    FTSTicker::FDelegateHandle ExchangeInfoRetryTickerHandle;

    // ========================================================
    // FLAGS INTERNOS
    // ========================================================

    bool bNewDataReceived = false;
    bool bIsShuttingDown = false;

    bool bExchangeInfoValidated = false;
    bool bExchangeInfoRequestInProgress = false;
};
