
#pragma once

#include "CoreMinimal.h"
#include "FCryptoAssetStatus.generated.h"

// ------------------------------------------------------------
// ESTADOS POSIBLES DE UN ACTIVO CRIPTO
// ------------------------------------------------------------

UENUM(BlueprintType)
enum class ECryptoAssetStatus : uint8
{
    Active UMETA(DisplayName = "ACTIVE"),
    NoData UMETA(DisplayName = "SIN-DATA"),
    Inactive UMETA(DisplayName = "INACTIVO")
};

// ------------------------------------------------------------
// INFORMACIÓN DEL ESTADO DE UN ACTIVO
// ------------------------------------------------------------

USTRUCT(BlueprintType)
struct FCryptoAssetStatus
{
    GENERATED_BODY()

    // Estado actual del activo
    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto|Status")
    ECryptoAssetStatus Status = ECryptoAssetStatus::NoData;

    // Motivo del estado actual
    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto|Status")
    FString Reason;

    // Indica si Binance reconoce el mercado Spot como disponible
    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto|Status")
    bool bMarketAvailable = false;

    // Indica si el estado del mercado fue validado correctamente
    UPROPERTY(BlueprintReadOnly, Category = "Vantage|Crypto|Status")
    bool bHasValidStatus = false;
};
