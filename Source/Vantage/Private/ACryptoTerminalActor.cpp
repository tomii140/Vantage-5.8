
#include "ACryptoTerminalActor.h"

// Actores visuales.
#include "ACryptoSlotActor.h"

// Componentes.
#include "Components/SceneComponent.h"

// Sistema financiero.
#include "CryptoFinanceSubsystem.h"

// Unreal Engine.
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "TimerManager.h"


// ============================================================
// ESTADO ESTÁTICO
// ============================================================

/*
 * El desplazamiento se comparte entre las instancias del terminal.
 * Se conserva el comportamiento de la implementación anterior.
 */
int32 ACryptoTerminalActor::GlobalScrollOffset = 0;


// ============================================================
// CONSTRUCTOR
// ============================================================

/**
 * Configura la jerarquía de componentes del terminal.
 *
 * ROOT:
 * - RootComponent.
 *
 * RAMA DE SLOTS:
 * - SlotsRootComponent.
 * - Actores SpawnedSlots adjuntados a este componente.
 *
 * La navegación se administra desde un ACryptoNavigationActor
 * independiente y no forma parte de esta jerarquía.
 */
ACryptoTerminalActor::ACryptoTerminalActor()
{
    PrimaryActorTick.bCanEverTick = true;

    // --------------------------------------------------------
    // 1. CREAR ROOT COMPONENT
    // --------------------------------------------------------

    USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(
        TEXT("SceneRoot")
    );

    RootComponent = SceneRoot;

    // --------------------------------------------------------
    // 2. CREAR ROOT INDEPENDIENTE PARA LOS SLOTS
    // --------------------------------------------------------

    SlotsRootComponent = CreateDefaultSubobject<USceneComponent>(
        TEXT("SlotsRootComponent")
    );

    SlotsRootComponent->SetupAttachment(RootComponent);
}


/**
 * Aplica la transformación editable del grupo de slots durante
 * la construcción del actor en el editor.
 */
void ACryptoTerminalActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);

    ApplySlotsRootTransform();
}


/**
 * Aplica posición, rotación y escala locales al grupo de slots.
 *
 * Se centraliza la operación para utilizar exactamente la misma
 * configuración tanto en el editor como al iniciar Play.
 */
void ACryptoTerminalActor::ApplySlotsRootTransform()
{
    if (!IsValid(SlotsRootComponent))
    {
        return;
    }

    SlotsRootComponent->SetRelativeLocation(SlotsRelativeLocation);
    SlotsRootComponent->SetRelativeRotation(SlotsRelativeRotation);
    SlotsRootComponent->SetRelativeScale3D(SlotsRelativeScale);
}


// ============================================================
// CICLO DE VIDA
// ============================================================

/**
 * Obtiene el Subsystem financiero, registra el delegado de datos,
 * crea los slots y activa el diagnóstico periódico.
 *
 * El temporizador de diagnóstico es independiente del flujo financiero:
 * nunca retrasa ni controla la actualización de los precios.
 */
void ACryptoTerminalActor::BeginPlay()
{
    Super::BeginPlay();

    // --------------------------------------------------------
    // 1. APLICAR TRANSFORMACIÓN DE SLOTS
    // --------------------------------------------------------

    ApplySlotsRootTransform();

    // --------------------------------------------------------
    // 2. OBTENER EL SUBSYSTEM FINANCIERO
    // --------------------------------------------------------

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

    // --------------------------------------------------------
    // 3. SUSCRIBIRSE A LAS ACTUALIZACIONES FINANCIERAS
    // --------------------------------------------------------

    FinanceSubsystem->OnCryptoDataUpdated.AddUniqueDynamic(
        this,
        &ACryptoTerminalActor::HandleCryptoDataUpdated
    );

    // --------------------------------------------------------
    // 4. CREAR LOS SLOTS VISUALES
    // --------------------------------------------------------

    if (bSpawnSlotActors)
    {
        CreateSlotActors();
    }

    // --------------------------------------------------------
    // 5. APLICAR LA PRIMERA ACTUALIZACIÓN
    // --------------------------------------------------------

    RefreshTerminal();

    // --------------------------------------------------------
    // 6. INICIAR DIAGNÓSTICO PERIÓDICO
    // --------------------------------------------------------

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


/**
 * Desregistra los eventos, detiene el temporizador y destruye
 * los actores de slot administrados por este terminal.
 *
 * El temporizador se limpia antes de liberar las referencias
 * para impedir que intente consultar objetos durante el cierre.
 */
void ACryptoTerminalActor::EndPlay(
    const EEndPlayReason::Type EndPlayReason
)
{
    // --------------------------------------------------------
    // 1. DETENER EL TEMPORIZADOR DE DIAGNÓSTICO
    // --------------------------------------------------------

    StopDiagnosticTimer();

    // --------------------------------------------------------
    // 2. DESREGISTRAR DELEGADO FINANCIERO
    // --------------------------------------------------------

    if (IsValid(FinanceSubsystem))
    {
        FinanceSubsystem->OnCryptoDataUpdated.RemoveDynamic(
            this,
            &ACryptoTerminalActor::HandleCryptoDataUpdated
        );
    }

    // --------------------------------------------------------
    // 3. DESTRUIR LOS SLOTS ADMINISTRADOS
    // --------------------------------------------------------

    for (ACryptoSlotActor* Slot : SpawnedSlots)
    {
        if (IsValid(Slot))
        {
            Slot->Destroy();
        }
    }

    SpawnedSlots.Empty();

    // --------------------------------------------------------
    // 4. LIBERAR REFERENCIA FINANCIERA
    // --------------------------------------------------------

    FinanceSubsystem = nullptr;

    LastDiagnosticSummary.Empty();

    Super::EndPlay(EndPlayReason);
}


// ============================================================
// OBTENCIÓN DEL SUBSYSTEM
// ============================================================

/**
 * Centraliza la obtención del Subsystem financiero.
 * Devuelve nullptr cuando no existe un GameInstance válido.
 */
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
// PAGINACIÓN
// ============================================================

/**
 * Modifica el desplazamiento global.
 *
 * El límite inferior se valida aquí. El límite superior y la alineación
 * con el inicio de una página se corrigen en ClampScrollOffset.
 */
void ACryptoTerminalActor::SetGlobalScrollOffset(int32 NewOffset)
{
    GlobalScrollOffset = FMath::Max(0, NewOffset);
}


/** Devuelve el desplazamiento global actual. */
int32 ACryptoTerminalActor::GetGlobalScrollOffset()
{
    return GlobalScrollOffset;
}


/**
 * Avanza o retrocede una cantidad determinada de páginas.
 *
 * @param PageDelta Cantidad de páginas que se desea recorrer.
 */
void ACryptoTerminalActor::NavigatePage(int32 PageDelta)
{
    if (PageDelta == 0)
    {
        return;
    }

    // --------------------------------------------------------
    // 1. OBTENER EL SUBSYSTEM
    // --------------------------------------------------------

    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage][Navigation] No se puede navegar: FinanceSubsystem inválido.")
        );

        OnTerminalNavigationUpdated.Broadcast();

        return;
    }

    // --------------------------------------------------------
    // 2. OBTENER EL CATÁLOGO ACTUAL
    // --------------------------------------------------------

    TArray<FCryptoAssetData> OrderedAssets;

    FinanceSubsystem->GetOrderedTargetAssets(OrderedAssets);

    if (OrderedAssets.IsEmpty())
    {
        GlobalScrollOffset = 0;
        RefreshTerminal();
        return;
    }

    // --------------------------------------------------------
    // 3. CALCULAR EL TAMAÑO DE CADA PÁGINA
    // --------------------------------------------------------

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    const int32 TotalPages = FMath::DivideAndRoundUp(
        OrderedAssets.Num(),
        SafeDisplayCount
    );

    // --------------------------------------------------------
    // 4. OBTENER LA PÁGINA ACTUAL
    // --------------------------------------------------------

    const int32 CurrentPage = FMath::Clamp(
        GlobalScrollOffset / SafeDisplayCount,
        0,
        TotalPages - 1
    );

    // --------------------------------------------------------
    // 5. CALCULAR LA NUEVA PÁGINA
    // --------------------------------------------------------

    const int32 NewPage = FMath::Clamp(
        CurrentPage + PageDelta,
        0,
        TotalPages - 1
    );

    if (NewPage == CurrentPage)
    {
        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    // --------------------------------------------------------
    // 6. CONVERTIR LA PÁGINA EN DESPLAZAMIENTO
    // --------------------------------------------------------

    const int32 NewOffset = NewPage * SafeDisplayCount;

    SetGlobalScrollOffset(NewOffset);

    UE_LOG(
        LogTemp,
        Log,
        TEXT(
            "[Vantage][Navigation] Navegación | "
            "Página anterior: %d | Página nueva: %d | "
            "Total páginas: %d | Offset: %d"
        ),
        CurrentPage + 1,
        NewPage + 1,
        TotalPages,
        NewOffset
    );

    // --------------------------------------------------------
    // 7. ACTUALIZAR LOS SLOTS
    // --------------------------------------------------------

    RefreshTerminal();
}


/** Devuelve el índice de la página actual, comenzando en cero. */
int32 ACryptoTerminalActor::GetCurrentPageIndex() const
{
    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    return FMath::Max(
        0,
        GlobalScrollOffset / SafeDisplayCount
    );
}


/** Calcula la cantidad de páginas necesarias para mostrar el catálogo. */
int32 ACryptoTerminalActor::GetTotalPageCount()
{
    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        return 1;
    }

    TArray<FCryptoAssetData> OrderedAssets;

    FinanceSubsystem->GetOrderedTargetAssets(OrderedAssets);

    if (OrderedAssets.IsEmpty())
    {
        return 1;
    }

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    return FMath::Max(
        1,
        FMath::DivideAndRoundUp(
            OrderedAssets.Num(),
            SafeDisplayCount
        )
    );
}


/** Alinea el desplazamiento con el comienzo de una página válida. */
void ACryptoTerminalActor::ClampScrollOffset(int32 TotalAssets)
{
    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    if (TotalAssets <= 0)
    {
        GlobalScrollOffset = 0;
        return;
    }

    const int32 TotalPages = FMath::DivideAndRoundUp(
        TotalAssets,
        SafeDisplayCount
    );

    const int32 MaximumPageIndex = FMath::Max(
        0,
        TotalPages - 1
    );

    const int32 CurrentPageIndex =
        GlobalScrollOffset / SafeDisplayCount;

    const int32 ClampedPageIndex = FMath::Clamp(
        CurrentPageIndex,
        0,
        MaximumPageIndex
    );

    GlobalScrollOffset = ClampedPageIndex * SafeDisplayCount;
}


// ============================================================
// DISTRIBUCIÓN ESPACIAL
// ============================================================

/** Calcula la posición relativa de un slot según el modo seleccionado. */
FVector ACryptoTerminalActor::CalculateSlotPosition(
    int32 Index,
    int32 TotalElements
) const
{
    const int32 SafeTotalElements = FMath::Max(TotalElements, 1);
    const float SafeSpacing = FMath::Max(SlotSpacing, 1.0f);
    const float SafeRadius = FMath::Max(CircularLayoutRadius, 1.0f);

    FVector Offset = FVector::ZeroVector;

    switch (CurrentLayoutMode)
    {
    case ETerminalMode::Mode3D_Horizontal:
    {
        const float CenterOffset =
            Index - (SafeTotalElements - 1) / 2.0f;

        Offset = FVector(
            0.0f,
            CenterOffset * SafeSpacing,
            0.0f
        );

        break;
    }

    case ETerminalMode::Mode3D_Vertical:
    {
        const float CenterOffset =
            (SafeTotalElements - 1) / 2.0f - Index;

        Offset = FVector(
            0.0f,
            0.0f,
            CenterOffset * SafeSpacing
        );

        break;
    }

    case ETerminalMode::Mode3D_Diagonal:
    {
        const float CenterOffset =
            Index - (SafeTotalElements - 1) / 2.0f;

        Offset = FVector(
            0.0f,
            CenterOffset * SafeSpacing,
            -CenterOffset * SafeSpacing
        );

        break;
    }

    case ETerminalMode::Mode3D_Circular:
    {
        const float Angle =
            (2.0f * PI * Index) / SafeTotalElements;

        Offset = FVector(
            0.0f,
            FMath::Cos(Angle) * SafeRadius,
            FMath::Sin(Angle) * SafeRadius
        );

        break;
    }

    default:
    {
        break;
    }
    }

    return Offset;
}


// ============================================================
// CREACIÓN DE SLOTS
// ============================================================

/**
 * Crea una cantidad fija de actores visuales según DisplaySlotCount.
 *
 * Los slots se reutilizan durante las actualizaciones financieras.
 * No se crean actores nuevos por cada mensaje recibido.
 */
void ACryptoTerminalActor::CreateSlotActors()
{
    if (!SpawnedSlots.IsEmpty())
    {
        return;
    }

    if (!GetWorld())
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("[Vantage] Terminal: no existe un World válido para crear slots.")
        );

        return;
    }

    if (!BaseSlotClass)
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("[Vantage] Terminal: BaseSlotClass no está configurada.")
        );

        return;
    }

    const int32 SafeDisplayCount = FMath::Clamp(
        DisplaySlotCount,
        1,
        25
    );

    SpawnedSlots.Reserve(SafeDisplayCount);

    for (int32 Index = 0; Index < SafeDisplayCount; ++Index)
    {
        FActorSpawnParameters SpawnParameters;

        SpawnParameters.Owner = this;

        SpawnParameters.SpawnCollisionHandlingOverride =
            ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

        const FTransform SlotSpawnTransform = IsValid(SlotsRootComponent)
            ? SlotsRootComponent->GetComponentTransform()
            : GetActorTransform();

        ACryptoSlotActor* NewSlot = GetWorld()->SpawnActor<ACryptoSlotActor>(
            BaseSlotClass,
            SlotSpawnTransform,
            SpawnParameters
        );

        if (!NewSlot)
        {
            UE_LOG(
                LogTemp,
                Warning,
                TEXT("[Vantage] Terminal: no se pudo crear el slot %d."),
                Index
            );

            continue;
        }

        if (IsValid(SlotsRootComponent))
        {
            NewSlot->AttachToComponent(
                SlotsRootComponent.Get(),
                FAttachmentTransformRules::KeepWorldTransform
            );
        }
        else
        {
            NewSlot->AttachToActor(
                this,
                FAttachmentTransformRules::KeepWorldTransform
            );
        }

        NewSlot->SetActorRelativeLocation(
            CalculateSlotPosition(Index, SafeDisplayCount)
        );

        NewSlot->SetActorRelativeRotation(FRotator::ZeroRotator);

        SpawnedSlots.Add(NewSlot);
    }

    UE_LOG(
        LogTemp,
        Log,
        TEXT("[Vantage] Terminal: %d de %d slots creados."),
        SpawnedSlots.Num(),
        SafeDisplayCount
    );
}


// ============================================================
// RESOLUCIÓN DE PRESENTACIÓN: KEY + TEXTURA
// ============================================================

/**
 * Resuelve la KEY y la textura asociadas a un símbolo financiero.
 *
 * Primero busca coincidencia exacta y después intenta resolver
 * el símbolo base eliminando el sufijo USDT.
 *
 * La función devuelve true si encontró una KEY compatible.
 * Una KEY encontrada no garantiza que su textura sea válida.
 */
bool ACryptoTerminalActor::ResolveAssetPresentation(
    const FString& AssetSymbol,
    FString& OutAssetKey,
    UTexture2D*& OutIconTexture
) const
{
    OutAssetKey.Empty();
    OutIconTexture = nullptr;

    // --------------------------------------------------------
    // 1. NORMALIZAR EL SÍMBOLO
    // --------------------------------------------------------

    const FString NormalizedSymbol =
        AssetSymbol.ToUpper().TrimStartAndEnd();

    if (NormalizedSymbol.IsEmpty())
    {
        return false;
    }

    // --------------------------------------------------------
    // 2. BUSCAR COINCIDENCIA EXACTA
    // --------------------------------------------------------

    for (const TPair<FString, TObjectPtr<UTexture2D>>& Entry : CoinTextureMap)
    {
        const FString NormalizedKey =
            Entry.Key.ToUpper().TrimStartAndEnd();

        if (NormalizedKey == NormalizedSymbol)
        {
            OutAssetKey = NormalizedKey;
            OutIconTexture = Entry.Value.Get();

            return true;
        }
    }

    // --------------------------------------------------------
    // 3. COMPROBAR SUFIJO USDT
    // --------------------------------------------------------

    const FString MarketSuffix = TEXT("USDT");

    if (!NormalizedSymbol.EndsWith(
        MarketSuffix,
        ESearchCase::CaseSensitive
    ))
    {
        return false;
    }

    if (NormalizedSymbol.Len() <= MarketSuffix.Len())
    {
        return false;
    }

    // --------------------------------------------------------
    // 4. OBTENER SÍMBOLO BASE
    // --------------------------------------------------------

    const FString BaseSymbol = NormalizedSymbol.LeftChop(
        MarketSuffix.Len()
    );

    // --------------------------------------------------------
    // 5. BUSCAR CLAVE BASE
    // --------------------------------------------------------

    for (const TPair<FString, TObjectPtr<UTexture2D>>& Entry : CoinTextureMap)
    {
        const FString NormalizedKey =
            Entry.Key.ToUpper().TrimStartAndEnd();

        if (NormalizedKey == BaseSymbol)
        {
            OutAssetKey = NormalizedKey;
            OutIconTexture = Entry.Value.Get();

            return true;
        }
    }

    return false;
}


// ============================================================
// ACTUALIZACIÓN DE SLOTS
// ============================================================

/**
 * Obtiene el catálogo ordenado del Subsystem y actualiza cada slot.
 *
 * Cada slot recibe:
 * - AssetData.
 * - IconTexture.
 * - AssetKey.
 *
 * Esta función se ejecuta ante actualizaciones financieras o cambios
 * de página. No contiene diagnósticos detallados por slot para evitar
 * saturar el Output Log.
 */
 // ============================================================
 // ACTUALIZACIÓN DE SLOTS
 // ============================================================

 /**
  * Obtiene una snapshot conjunta del Subsystem y actualiza
  * los slots visibles.
  *
  * Cada slot recibe:
  * - FCryptoAssetData.
  * - FCryptoAssetStatus.
  * - IconTexture.
  * - AssetKey.
  */
  void ACryptoTerminalActor::UpdateVisibleSlots()
  {
      // --------------------------------------------------------
      // 1. VALIDAR SUBSYSTEM
      // --------------------------------------------------------

      if (!IsValid(FinanceSubsystem))
      {
          FinanceSubsystem = ResolveFinanceSubsystem();
      }

      if (!IsValid(FinanceSubsystem))
      {
          UE_LOG(
              LogTemp,
              Error,
              TEXT("[Vantage][Terminal] UpdateVisibleSlots: FinanceSubsystem invalido.")
          );

          OnTerminalNavigationUpdated.Broadcast();

          return;
      }

      // --------------------------------------------------------
      // 2. VALIDAR SLOTS
      // --------------------------------------------------------

      if (SpawnedSlots.IsEmpty())
      {
          UE_LOG(
              LogTemp,
              Warning,
              TEXT("[Vantage][Terminal] UpdateVisibleSlots: no hay slots creados.")
          );

          OnTerminalNavigationUpdated.Broadcast();

          return;
      }

      // --------------------------------------------------------
      // 3. OBTENER SNAPSHOT CONJUNTA
      // --------------------------------------------------------

      TArray<FCryptoAssetData> OrderedAssets;
      TArray<FCryptoAssetStatus> OrderedStatuses;

      FinanceSubsystem->GetOrderedTargetAssetsWithStatuses(
          OrderedAssets,
          OrderedStatuses
      );

      if (OrderedAssets.IsEmpty())
      {
          GlobalScrollOffset = 0;

          OnTerminalNavigationUpdated.Broadcast();

          return;
      }

      // --------------------------------------------------------
      // 4. VALIDAR DESPLAZAMIENTO
      // --------------------------------------------------------

      ClampScrollOffset(OrderedAssets.Num());

      // --------------------------------------------------------
      // 5. ACTUALIZAR SLOTS VISIBLES
      // --------------------------------------------------------

      for (int32 SlotIndex = 0;
          SlotIndex < SpawnedSlots.Num();
          ++SlotIndex)
      {
          ACryptoSlotActor* Slot = SpawnedSlots[SlotIndex];

          if (!IsValid(Slot))
          {
              continue;
          }

          const int32 AssetIndex =
              GlobalScrollOffset + SlotIndex;

          // ----------------------------------------------------
          // SLOT SIN ACTIVO ASIGNADO
          // ----------------------------------------------------

          if (!OrderedAssets.IsValidIndex(AssetIndex))
          {
              FCryptoAssetData EmptyAsset;

              FCryptoAssetStatus EmptyStatus;

              EmptyStatus.Status =
                  ECryptoAssetStatus::NoData;

              EmptyStatus.Reason =
                  TEXT("Slot sin activo asignado.");

              EmptyStatus.bMarketAvailable = false;
              EmptyStatus.bHasValidStatus = false;

              Slot->InitSlot(
                  EmptyAsset,
                  EmptyStatus,
                  nullptr,
                  FString()
              );

              Slot->SetActorHiddenInGame(true);
              Slot->SetActorEnableCollision(false);

              continue;
          }

          // ----------------------------------------------------
          // OBTENER DATOS FINANCIEROS
          // ----------------------------------------------------

          const FCryptoAssetData& AssetData =
              OrderedAssets[AssetIndex];

          // ----------------------------------------------------
          // OBTENER ESTADO DEL MERCADO
          // ----------------------------------------------------

          FCryptoAssetStatus AssetStatus;

          if (OrderedStatuses.IsValidIndex(AssetIndex))
          {
              AssetStatus = OrderedStatuses[AssetIndex];
          }
          else
          {
              // Protección ante cualquier inconsistencia.
              AssetStatus.Status =
                  ECryptoAssetStatus::NoData;

              AssetStatus.Reason =
                  TEXT("No se pudo obtener el estado del activo.");

              AssetStatus.bMarketAvailable = false;
              AssetStatus.bHasValidStatus = false;

              UE_LOG(
                  LogTemp,
                  Error,
                  TEXT(
                      "[Vantage][Terminal] Estado faltante. "
                      "Indice: %d | Simbolo: %s"
                  ),
                  AssetIndex,
                  *AssetData.Symbol
              );
          }

          // ----------------------------------------------------
          // RESOLVER KEY Y TEXTURA
          // ----------------------------------------------------

          FString AssetKey;
          UTexture2D* IconTexture = nullptr;

          ResolveAssetPresentation(
              AssetData.Symbol,
              AssetKey,
              IconTexture
          );

          // ----------------------------------------------------
          // ACTUALIZAR ACTOR
          // ----------------------------------------------------

          Slot->SetActorHiddenInGame(false);
          Slot->SetActorEnableCollision(true);

          Slot->InitSlot(
              AssetData,
              AssetStatus,
              IconTexture,
              AssetKey
          );

          // ----------------------------------------------------
          // ACTUALIZAR POSICIÓN
          // ----------------------------------------------------

          Slot->SetActorRelativeLocation(
              CalculateSlotPosition(
                  SlotIndex,
                  SpawnedSlots.Num()
              )
          );

          Slot->SetActorRelativeRotation(
              FRotator::ZeroRotator
          );
      }

      // --------------------------------------------------------
      // 6. GUARDAR DESPLAZAMIENTO APLICADO
      // --------------------------------------------------------

      LastAppliedScrollOffset = GlobalScrollOffset;

      // --------------------------------------------------------
      // 7. NOTIFICAR NAVEGACIÓN
      // --------------------------------------------------------

      OnTerminalNavigationUpdated.Broadcast();
  }


// ============================================================
// ACTUALIZACIÓN PÚBLICA DEL TERMINAL
// ============================================================

/** Punto de entrada público para solicitar una actualización visual. */
void ACryptoTerminalActor::RefreshTerminal()
{
    if (!IsValid(FinanceSubsystem))
    {
        FinanceSubsystem = ResolveFinanceSubsystem();
    }

    if (!IsValid(FinanceSubsystem))
    {
        OnTerminalNavigationUpdated.Broadcast();
        return;
    }

    UpdateVisibleSlots();
}


// ============================================================
// EVENTO DE DATOS FINANCIEROS
// ============================================================

/**
 * Recibe la notificación del Subsystem cuando hay datos nuevos.
 *
 * El terminal vuelve a consultar el catálogo ordenado para mantener
 * la paginación estable.
 *
 * UpdatedAssets se conserva en la firma del delegado por compatibilidad.
 */
void ACryptoTerminalActor::HandleCryptoDataUpdated(
    const TArray<FCryptoAssetData>& UpdatedAssets
)
{
    UpdateVisibleSlots();
}


// ============================================================
// INTERACCIÓN CON ACTIVOS
// ============================================================

/** Busca el activo directamente en el Subsystem mediante su símbolo. */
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
// DEPURACIÓN EN PANTALLA
// ============================================================

/**
 * Muestra información de los activos de la página actual.
 *
 * Es una función de consulta y no modifica el estado del terminal.
 * Esta salida se controla mediante bEnableDebugOutput y PrintInterval.
 */
void ACryptoTerminalActor::PrintVisibleAssets() const
{
    if (!bEnableDebugOutput || !GEngine || !IsValid(FinanceSubsystem))
    {
        return;
    }

    TArray<FCryptoAssetData> OrderedAssets;

    FinanceSubsystem->GetOrderedTargetAssets(OrderedAssets);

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
// SISTEMA DE DIAGNÓSTICO PERIÓDICO
// ============================================================

/**
 * StartDiagnosticTimer
 *
 * Registra un temporizador del World Timer Manager.
 *
 * El temporizador no interviene en la actualización financiera.
 * Solo consulta el estado de los activos visibles para generar
 * un resumen de diagnóstico cada DiagnosticInterval segundos.
 */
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


/** Detiene y libera el temporizador de diagnóstico. */
void ACryptoTerminalActor::StopDiagnosticTimer()
{
    UWorld* World = GetWorld();

    if (IsValid(World) && DiagnosticTimerHandle.IsValid())
    {
        World->GetTimerManager().ClearTimer(DiagnosticTimerHandle);
    }

    DiagnosticTimerHandle.Invalidate();
}


/**
 * EmitPeriodicDiagnostics
 *
 * Construye un resumen del estado de los activos visibles.
 *
 * CLASIFICACIONES:
 * - Con datos: el símbolo existe en AssetCache del Subsystem.
 * - Placeholder: el símbolo todavía no existe en AssetCache.
 * - Sin KEY: no existe una entrada compatible en CoinTextureMap.
 * - Sin textura: existe una KEY, pero no hay textura válida.
 *
 * GetAssetData consulta directamente el caché. No se interpreta
 * LastPrice == 0 como sin datos, porque un valor numérico por sí solo
 * no permite distinguir un placeholder de un dato real.
 *
 * El máximo de consultas está limitado a los activos visibles
 * de la página actual, con un máximo de 25 slots.
 */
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

    // --------------------------------------------------------
    // RECORRER EXCLUSIVAMENTE LOS SLOTS ADMINISTRADOS
    // --------------------------------------------------------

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

        // ----------------------------------------------------
        // 1. COMPROBAR SI EXISTEN DATOS REALES EN EL CACHÉ
        // ----------------------------------------------------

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

        // ----------------------------------------------------
        // 2. COMPROBAR LA RESOLUCIÓN DE PRESENTACIÓN
        // ----------------------------------------------------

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

        // ----------------------------------------------------
        // 3. DIAGNÓSTICO INDIVIDUAL OPCIONAL
        // ----------------------------------------------------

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

    // --------------------------------------------------------
    // CONSTRUIR RESUMEN
    // --------------------------------------------------------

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

    // --------------------------------------------------------
    // EMITIR SOLO SI CAMBIÓ EL RESUMEN
    // --------------------------------------------------------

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

    // --------------------------------------------------------
    // EMITIR DETALLE SOLO CUANDO ESTÁ HABILITADO
    // --------------------------------------------------------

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


// ============================================================
// TICK
// ============================================================

/**
 * No consulta ni procesa datos financieros en cada frame.
 *
 * Solo realiza dos tareas:
 * - Detectar si cambió el desplazamiento global.
 * - Ejecutar la salida de depuración en pantalla cuando corresponde.
 *
 * El diagnóstico detallado no se ejecuta desde Tick.
 */
void ACryptoTerminalActor::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    // --------------------------------------------------------
    // 1. DETECTAR CAMBIOS DE PÁGINA
    // --------------------------------------------------------

    if (GlobalScrollOffset != LastAppliedScrollOffset)
    {
        UpdateVisibleSlots();
    }

    // --------------------------------------------------------
    // 2. SALIDA DE DEPURACIÓN OPCIONAL EN PANTALLA
    // --------------------------------------------------------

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
