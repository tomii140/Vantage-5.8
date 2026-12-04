
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CryptoNavigationWidget.generated.h"

class ACryptoTerminalActor;
class UButton;
class UTextBlock;

/**
 * UCryptoNavigationWidget
 *
 * Gestiona la navegación y el filtro visual de slots.
 */
UCLASS()
class VANTAGE_API UCryptoNavigationWidget : public UUserWidget
{
    GENERATED_BODY()

public:

    // ------------------------------------------------------------
    // REFERENCIA AL TERMINAL
    // ------------------------------------------------------------

    void SetTerminalReference(ACryptoTerminalActor* InTerminal);

    // ------------------------------------------------------------
    // ACTUALIZACIÓN PÚBLICA
    // ------------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category = "Vantage|Navigation")
    void RefreshNavigation();

protected:

    // ------------------------------------------------------------
    // COMPONENTES UMG
    // ------------------------------------------------------------

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> Previous_btn;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> Page_txt;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> Next_btn;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UButton> HiddenSlots_btn;

    // ------------------------------------------------------------
    // CICLO DE VIDA
    // ------------------------------------------------------------

    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

private:

    // ------------------------------------------------------------
    // REFERENCIA AL TERMINAL
    // ------------------------------------------------------------

    UPROPERTY(Transient)
    TObjectPtr<ACryptoTerminalActor> TerminalReference;

    // ------------------------------------------------------------
    // ESTADO DEL FILTRO
    // ------------------------------------------------------------

    bool bHideInactiveSlots = false;

    // ------------------------------------------------------------
    // EVENTOS DE LOS BOTONES
    // ------------------------------------------------------------

    UFUNCTION()
    void HandlePreviousClicked();

    UFUNCTION()
    void HandleNextClicked();

    UFUNCTION()
    void HandleHiddenSlots();

    // ------------------------------------------------------------
    // ACTUALIZACIÓN INTERNA
    // ------------------------------------------------------------

    void RefreshNavigationState();
};
