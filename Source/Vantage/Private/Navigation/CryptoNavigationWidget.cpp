
#include ""Navigation/Navigation/CryptoNavigationWidget.h"

// Terminal.
#include "Terminal/Terminal/ACryptoTerminalActor.h"

// Componentes UMG.
#include "Components/Button.h"
#include "Components/TextBlock.h"


// ============================================================
// REFERENCIA AL TERMINAL
// ============================================================

void UCryptoNavigationWidget::SetTerminalReference(
    ACryptoTerminalActor* InTerminal
)
{
    TerminalReference = InTerminal;

    if (IsValid(TerminalReference))
    {
        bHideInactiveSlots =
            TerminalReference->GetHideInactiveSlots();
    }

    RefreshNavigationState();
}


// ============================================================
// CONSTRUCCIÓN DEL WIDGET
// ============================================================

void UCryptoNavigationWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (Previous_btn)
    {
        Previous_btn->OnClicked.AddUniqueDynamic(
            this,
            &UCryptoNavigationWidget::HandlePreviousClicked
        );
    }

    if (Next_btn)
    {
        Next_btn->OnClicked.AddUniqueDynamic(
            this,
            &UCryptoNavigationWidget::HandleNextClicked
        );
    }

    if (HiddenSlots_btn)
    {
        HiddenSlots_btn->OnClicked.AddUniqueDynamic(
            this,
            &UCryptoNavigationWidget::HandleHiddenSlots
        );
    }

    RefreshNavigationState();
}


// ============================================================
// DESTRUCCIÓN DEL WIDGET
// ============================================================

void UCryptoNavigationWidget::NativeDestruct()
{
    if (Previous_btn)
    {
        Previous_btn->OnClicked.RemoveDynamic(
            this,
            &UCryptoNavigationWidget::HandlePreviousClicked
        );
    }

    if (Next_btn)
    {
        Next_btn->OnClicked.RemoveDynamic(
            this,
            &UCryptoNavigationWidget::HandleNextClicked
        );
    }

    if (HiddenSlots_btn)
    {
        HiddenSlots_btn->OnClicked.RemoveDynamic(
            this,
            &UCryptoNavigationWidget::HandleHiddenSlots
        );
    }

    TerminalReference = nullptr;

    Super::NativeDestruct();
}


// ============================================================
// ACTUALIZACIÓN PÚBLICA
// ============================================================

void UCryptoNavigationWidget::RefreshNavigation()
{
    RefreshNavigationState();
}


// ============================================================
// ACTUALIZACIÓN INTERNA
// ============================================================

void UCryptoNavigationWidget::RefreshNavigationState()
{
    if (!IsValid(TerminalReference))
    {
        if (Page_txt)
        {
            Page_txt->SetText(
                FText::FromString(TEXT("1 / 1"))
            );
        }

        if (Previous_btn)
        {
            Previous_btn->SetIsEnabled(false);
        }

        if (Next_btn)
        {
            Next_btn->SetIsEnabled(false);
        }

        if (HiddenSlots_btn)
        {
            HiddenSlots_btn->SetIsEnabled(false);
        }

        return;
    }

    const int32 TotalPages = FMath::Max(
        1,
        TerminalReference->GetTotalPageCount()
    );

    const int32 CurrentPage = FMath::Clamp(
        TerminalReference->GetCurrentPageIndex() + 1,
        1,
        TotalPages
    );

    if (Page_txt)
    {
        const FText PageText = FText::Format(
            NSLOCTEXT(
                "VantageNavigation",
                "PageCounter",
                "{0} / {1}"
            ),
            FText::AsNumber(CurrentPage),
            FText::AsNumber(TotalPages)
        );

        Page_txt->SetText(PageText);
    }

    if (Previous_btn)
    {
        Previous_btn->SetIsEnabled(CurrentPage > 1);
    }

    if (Next_btn)
    {
        Next_btn->SetIsEnabled(CurrentPage < TotalPages);
    }

    if (HiddenSlots_btn)
    {
        HiddenSlots_btn->SetIsEnabled(true);
    }
}


// ============================================================
// EVENTO: PÁGINA ANTERIOR
// ============================================================

void UCryptoNavigationWidget::HandlePreviousClicked()
{
    if (!IsValid(TerminalReference))
    {
        return;
    }

    TerminalReference->NavigatePage(-1);

    RefreshNavigationState();
}


// ============================================================
// EVENTO: PÁGINA SIGUIENTE
// ============================================================

void UCryptoNavigationWidget::HandleNextClicked()
{
    if (!IsValid(TerminalReference))
    {
        return;
    }

    TerminalReference->NavigatePage(1);

    RefreshNavigationState();
}


// ============================================================
// EVENTO: OCULTAR / MOSTRAR INACTIVOS
// ============================================================

void UCryptoNavigationWidget::HandleHiddenSlots()
{
    if (!IsValid(TerminalReference))
    {
        return;
    }

    bHideInactiveSlots = !bHideInactiveSlots;

    TerminalReference->SetHideInactiveSlots(
        bHideInactiveSlots
    );

    RefreshNavigationState();
}
