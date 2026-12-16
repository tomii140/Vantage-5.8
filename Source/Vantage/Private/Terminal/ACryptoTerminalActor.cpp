#include "Terminal/Terminal/ACryptoTerminalActor.h"

#include "Terminal/Terminal/ACryptoSlotActor.h"
#include "Components/SceneComponent.h"
#include "Core/CryptoFinanceSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

// ============================================================
// ESTADO ESTÁTICO
// ============================================================

int32 ACryptoTerminalActor::GlobalScrollOffset = 0;

// ============================================================
// CONSTRUCTOR
// ============================================================

ACryptoTerminalActor::ACryptoTerminalActor()
{
    PrimaryActorTick.bCanEverTick = true;

    USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(
        TEXT("SceneRoot")
    );

    RootComponent = SceneRoot;

    SlotsRootComponent = CreateDefaultSubobject<USceneComponent>(
        TEXT("SlotsRootComponent")
    );

    SlotsRootComponent->SetupAttachment(RootComponent);
}

// ============================================================
// CICLO DE VIDA
// ============================================================

void ACryptoTerminalActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);

    ApplySlotsRootTransform();
}

void ACryptoTerminalActor::BeginPlay()
{
    Super::BeginPlay();

    ApplySlotsRootTransform();

    FinanceSubsystem = ResolveFinanceSubsystem();

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] Terminal: no se pudo obtener CryptoFinanceSubsystem.")
        );

        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    FinanceSubsystem->OnCryptoDataUpdated.AddUniqueDynamic(
        this,
        &ACryptoTerminalActor::HandleCryptoDataUpdated
    );

    if (bSpawnSlotActors)
    {
        CreateSlotActors();
    }

    RefreshTerminal();

    StartDiagnosticTimer();

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage] Terminal inicializado. "
            "Slots: %d | Modo: %d | Diagnóstico: %s"
        ),
        SpawnedSlots.Num(),
        static_cast<int32>(CurrentLayoutMode),
        bEnableDiagnostics ? TEXT("ACTIVO") : TEXT("INACTIVO")
    );
}

void ACryptoTerminalActor::EndPlay(
    const EEndPlayReason::Type EndPlayReason
)
{
    StopDiagnosticTimer();

    if (IsValid(FinanceSubsystem))
    {
        FinanceSubsystem->OnCryptoDataUpdated.RemoveDynamic(
            this,
            &ACryptoTerminalActor::HandleCryptoDataUpdated
        );
    }

    for (ACryptoSlotActor* Slot : SpawnedSlots)
    {
        if (IsValid(Slot))
        {
            Slot->Destroy();
        }
    }

    SpawnedSlots.Empty();

    FinanceSubsystem = nullptr;

    LastDiagnosticSummary.Empty();

    Super::EndPlay(EndPlayReason);
}

// ============================================================
// SUBSYSTEM
// ============================================================

UCryptoFinanceSubsystem* ACryptoTerminalActor::ResolveFinanceSubsystem()
{
    UGameInstance* GameInstance = GetGameInstance();

    if (!GameInstance)
    {
        return nullptr;
    }

    return GameInstance->GetSubsystem<UCryptoFinanceSubsystem>();
}

// ============================================================
// INTERACCIÓN CON ACTIVOS
// ============================================================

void ACryptoTerminalActor::HandleSlotTap(const FString& AssetSymbol)
{
    const FString NormalizedSymbol =
        AssetSymbol.ToUpper().TrimStartAndEnd();

    if (NormalizedSymbol.IsEmpty())
    {
        return;
    }

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        return;
    }

    FCryptoAssetData AssetData;

    if (!FinanceSubsystem->GetAssetData(NormalizedSymbol, AssetData))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Terminal: no hay datos disponibles para el activo %s."),
            *NormalizedSymbol
        );

        return;
    }

    OnCryptoAssetSelected.Broadcast(AssetData.Symbol);

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Activo seleccionado: %s | Precio: $%.8f"),
        *AssetData.Symbol,
        AssetData.LastPrice
    );
}

// ============================================================
// TICK
// ============================================================

void ACryptoTerminalActor::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (GlobalScrollOffset != LastAppliedScrollOffset)
    {
        UpdateVisibleSlots();
    }

    if (!bEnableDebugOutput)
    {
        return;
    }

    TimeSinceLastPrint += DeltaTime;

    const float SafePrintInterval = FMath::Max(
        PrintInterval,
        0.1f
    );

    if (TimeSinceLastPrint < SafePrintInterval)
    {
        return;
    }

    TimeSinceLastPrint = 0.0f;

    PrintVisibleAssets();
}