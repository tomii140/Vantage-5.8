#include "Terminal/Terminal/ACryptoTerminalActor.h"

#include "Terminal/Terminal/ACryptoSlotActor.h"
#include "Core/CryptoFinanceSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "TimerManager.h"

// ============================================================
// DEPURACIÓN EN PANTALLA
// ============================================================

void ACryptoTerminalActor::PrintVisibleAssets() const
{
    if (!bEnableDebugOutput || !GEngine || !IsValid(FinanceSubsystem))
    {
        return;
    }

    TArray<FCryptoAssetData> OrderedAssets;
    TArray<FCryptoAssetStatus> OrderedStatuses;

    GetFilteredAssetSnapshot(
        OrderedAssets,
        OrderedStatuses
    );

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    for (int32 SlotIndex = 0; SlotIndex < SafeDisplayCount; ++SlotIndex)
    {
        const int32 AssetIndex = GlobalScrollOffset + SlotIndex;

        if (!OrderedAssets.IsValidIndex(AssetIndex))
        {
            continue;
        }

        const FCryptoAssetData& Data = OrderedAssets[AssetIndex];

        const FString DebugMessage = FString::Printf(
            TEXT(
                "=== [SLOT %d] ===\n"
                "Símbolo: %s | Precio: $%.8f | Volumen: %.2f"
            ),
            SlotIndex,
            *Data.Symbol,
            Data.LastPrice,
            Data.Volume
        );

        GEngine->AddOnScreenDebugMessage(
            static_cast<uint64>(10 + SlotIndex),
            FMath::Max(PrintInterval, 0.1f) + 0.1f,
            FColor::Cyan,
            DebugMessage
        );
    }
}

// ============================================================
// INICIO DEL TEMPORIZADOR
// ============================================================

void ACryptoTerminalActor::StartDiagnosticTimer()
{
    StopDiagnosticTimer();

    if (!bEnableDiagnostics)
    {
        return;
    }

    UWorld* World = GetWorld();

    if (!IsValid(World))
    {
        return;
    }

    const float SafeInterval = FMath::Clamp(
        DiagnosticInterval,
        1.0f,
        60.0f
    );

    World->GetTimerManager().SetTimer(
        DiagnosticTimerHandle,
        this,
        &ACryptoTerminalActor::EmitPeriodicDiagnostics,
        SafeInterval,
        true
    );
}

// ============================================================
// DETENER TEMPORIZADOR
// ============================================================

void ACryptoTerminalActor::StopDiagnosticTimer()
{
    UWorld* World = GetWorld();

    if (IsValid(World) && DiagnosticTimerHandle.IsValid())
    {
        World->GetTimerManager().ClearTimer(DiagnosticTimerHandle);
    }

    DiagnosticTimerHandle.Invalidate();
}

// ============================================================
// DIAGNÓSTICO PERIÓDICO
// ============================================================

void ACryptoTerminalActor::EmitPeriodicDiagnostics()
{
    if (!bEnableDiagnostics)
    {
        return;
    }

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage][Diagnostics] FinanceSubsystem inválido.")
        );

        return;
    }

    if (SpawnedSlots.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage][Diagnostics] No existen slots para diagnosticar.")
        );

        return;
    }

    int32 ValidSlots = 0;
    int32 RealDataCount = 0;
    int32 PlaceholderCount = 0;
    int32 MissingKeyCount = 0;
    int32 MissingTextureCount = 0;
    int32 InvalidSlotCount = 0;

    FString DetailedOutput;

    for (int32 SlotIndex = 0; SlotIndex < SpawnedSlots.Num(); ++SlotIndex)
    {
        ACryptoSlotActor* Slot = SpawnedSlots[SlotIndex];

        if (!IsValid(Slot))
        {
            ++InvalidSlotCount;

            if (bEnableDetailedDiagnostics)
            {
                DetailedOutput += FString::Printf(
                    TEXT("[Slot %d] Actor inválido.\n"),
                    SlotIndex
                );
            }

            continue;
        }

        if (Slot->IsHidden())
        {
            continue;
        }

        ++ValidSlots;

        const FCryptoAssetData SlotData = Slot->GetCurrentAssetData();
        const FString Symbol = SlotData.Symbol;

        FCryptoAssetData CachedAssetData;

        const bool bHasRealData =
            !Symbol.IsEmpty() &&
            FinanceSubsystem->GetAssetData(Symbol, CachedAssetData);

        if (bHasRealData)
        {
            ++RealDataCount;
        }
        else
        {
            ++PlaceholderCount;
        }

        FString ResolvedKey;
        UTexture2D* ResolvedTexture = nullptr;

        const bool bFoundKey = ResolveAssetPresentation(
            Symbol,
            ResolvedKey,
            ResolvedTexture
        );

        if (!bFoundKey)
        {
            ++MissingKeyCount;
        }
        else if (!IsValid(ResolvedTexture))
        {
            ++MissingTextureCount;
        }

        if (bEnableDetailedDiagnostics)
        {
            const FString DataState = bHasRealData
                ? TEXT("REAL")
                : TEXT("PLACEHOLDER");

            const FString KeyState = bFoundKey
                ? ResolvedKey
                : TEXT("SIN KEY");

            const FString TextureState = IsValid(ResolvedTexture)
                ? ResolvedTexture->GetName()
                : TEXT("SIN TEXTURA");

            DetailedOutput += FString::Printf(
                TEXT(
                    "[Slot %d] Actor: %s | Symbol: %s | "
                    "Datos: %s | Precio: %.8f | Volumen: %.4f | "
                    "KEY: %s | Textura: %s\n"
                ),
                SlotIndex,
                *GetNameSafe(Slot),
                *Symbol,
                *DataState,
                SlotData.LastPrice,
                SlotData.Volume,
                *KeyState,
                *TextureState
            );
        }
    }

    const FString Summary = FString::Printf(
        TEXT(
            "Slots visibles: %d | Datos reales: %d | Placeholders: %d | "
            "Sin KEY: %d | Sin textura: %d | Slots inválidos: %d | "
            "Página: %d/%d"
        ),
        ValidSlots,
        RealDataCount,
        PlaceholderCount,
        MissingKeyCount,
        MissingTextureCount,
        InvalidSlotCount,
        GetCurrentPageIndex() + 1,
        GetTotalPageCount()
    );

    if (!bLogOnlyChanges || Summary != LastDiagnosticSummary)
    {
        UE_LOG(
            LogTemp,
            Log,
            TEXT("[Vantage][Diagnostics] %s"),
            *Summary
        );

        LastDiagnosticSummary = Summary;
    }

    if (bEnableDetailedDiagnostics && !DetailedOutput.IsEmpty())
    {
        UE_LOG(
            LogTemp,
            Log,
            TEXT("[Vantage][Diagnostics][Detailed]\n%s"),
            *DetailedOutput
        );
    }
}