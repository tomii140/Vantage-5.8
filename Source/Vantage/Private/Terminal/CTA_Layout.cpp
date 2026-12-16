#include "Terminal/Terminal/ACryptoTerminalActor.h"

#include "Terminal/Terminal/ACryptoSlotActor.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"

// ============================================================
// TRANSFORMACIÓN DEL ROOT DE SLOTS
// ============================================================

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
// DISTRIBUCIÓN ESPACIAL
// ============================================================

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
        break;
    }

    return Offset;
}

// ============================================================
// CREACIÓN DE SLOTS
// ============================================================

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