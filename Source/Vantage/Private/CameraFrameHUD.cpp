
#include "CameraFrameHUD.h"

#include "Camera/CameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

bool ACameraFrameHUD::CheckCameraTarget(const FHitResult& OutHit) const
{
	if (!OutHit.bBlockingHit || !OutHit.GetActor())
	{
		return false;
	}

	if (!RequiredActorTag.IsNone() &&
		!OutHit.GetActor()->ActorHasTag(RequiredActorTag))
	{
		return false;
	}

	return true;
}

void ACameraFrameHUD::DrawStaticFrame(const FLinearColor& FrameColor)
{
	if (!Canvas)
	{
		return;
	}

	const float CenterX = Canvas->SizeX * 0.5f;
	const float CenterY = Canvas->SizeY * 0.5f;

	const float HalfW = FrameWidth * 0.5f;
	const float HalfH = FrameHeight * 0.5f;

	const float Left = CenterX - HalfW;
	const float Right = CenterX + HalfW;
	const float Top = CenterY - HalfH;
	const float Bottom = CenterY + HalfH;

	DrawLine(Left, Top, Right, Top, FrameColor, LineThickness);
	DrawLine(Left, Bottom, Right, Bottom, FrameColor, LineThickness);
	DrawLine(Left, Top, Left, Bottom, FrameColor, LineThickness);
	DrawLine(Right, Top, Right, Bottom, FrameColor, LineThickness);
}

void ACameraFrameHUD::DrawHUD()
{
	Super::DrawHUD();

	bIsGrabbingTarget = false;

	APawn* OwnerPawn = GetOwningPawn();
	UWorld* World = GetWorld();

	if (OwnerPawn && World)
	{
		UCameraComponent* CameraComp =
			OwnerPawn->FindComponentByClass<UCameraComponent>();

		if (CameraComp)
		{
			const FVector Start = CameraComp->GetComponentLocation();

			const FVector End =
				Start + CameraComp->GetForwardVector() * TraceDistance;

			FHitResult HitResult;

			FCollisionQueryParams Params;
			Params.AddIgnoredActor(OwnerPawn);

			if (World->LineTraceSingleByChannel(
				HitResult,
				Start,
				End,
				TraceChannel,
				Params))
			{
				bIsGrabbingTarget = CheckCameraTarget(HitResult);
			}
		}
	}

	const FLinearColor ActiveColor =
		bIsGrabbingTarget ? GrabbingColor : IdleColor;

	DrawStaticFrame(ActiveColor);
}
