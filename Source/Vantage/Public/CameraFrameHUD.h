
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "CameraFrameHUD.generated.h"

UCLASS()
class VANTAGE_API ACameraFrameHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame")
	float FrameWidth = 220.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame")
	float FrameHeight = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame")
	float LineThickness = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame")
	FLinearColor IdleColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame")
	FLinearColor GrabbingColor = FLinearColor::Green;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame|Detection")
	float TraceDistance = 1000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame|Detection")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera Frame|Detection")
	FName RequiredActorTag = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Camera Frame|Detection")
	bool bIsGrabbingTarget = false;

private:
	bool CheckCameraTarget(const FHitResult& OutHit) const;

	void DrawStaticFrame(const FLinearColor& FrameColor);
};
