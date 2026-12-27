/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "UpdatePanel.h"
#include "Animation.h"
#include "Surface.h"

namespace sonora
{

namespace
{
    using Step = updater::Updater::Step;

    constexpr int panelWidth = 460, panelHeight = 218, headerHeight = 62, margin = 24;

    juce::String utf8 (const char* s)       { return juce::String::fromUTF8 (s); }

    juce::String titleOf (const updater::Updater::State& s)
    {
        switch (s.step)
        {
            case Step::searching:       return "Cerco una versione nuova...";
            case Step::downloading:     return "Scarico la versione nuova...";
            case Step::installing:      return "La controllo e la installo...";
            case Step::upToDate:        return utf8 ("Hai gi\xc3\xa0 l'ultima versione");
            case Step::installed:       return utf8 ("La versione nuova \xc3\xa8 installata");
            case Step::failed:          return utf8 ("Ondaria non si \xc3\xa8 aggiornata");
            case Step::idle:            break;
        }

        return "Aggiornamento annullato";
    }

    juce::String detailOf (const updater::Updater::State& s)
    {
        const auto coming = s.newerComing ? utf8 (" C'\xc3\xa8 una modifica pi\xc3\xb9 recente non ancora pronta: riprova pi\xc3\xb9 tardi.") : juce::String();

        switch (s.step)
        {
            case Step::searching:
            case Step::downloading:
            case Step::installing:      return "Puoi chiudere questa finestra e continuare a lavorare.";
            case Step::upToDate:        return "Versione " + s.version.commit + "." + coming;
            case Step::installed:       return "Versione " + s.version.commit + ". Per usarla riavvia Ondaria: il progetto si salva e si riapre da solo." + coming;
            case Step::failed:          return s.error + ". Resta la versione che avevi.";
            case Step::idle:            break;
        }

        return "Resta la versione che avevi.";
    }
}

UpdatePanel::UpdatePanel (updater::Updater& u) : job (u)
{
    setWantsKeyboardFocus (true);

    for (auto* b : { &mainButton, &otherButton })
    {
        b->setBaseColour (colours::panelLight);
        addAndMakeVisible (b);
    }

    mainButton.onClick = [this]
    {
        if (state.step == Step::installed)
        {
            dismiss();

            if (onRestart)
                onRestart();
        }
        else if (job.isWorking())
        {
            job.cancel();
        }
        else if (state.step == Step::upToDate)
        {
            dismiss();
        }
        else
        {
            job.start();
            startTimerHz (15);
        }
    };

    otherButton.setButtonText (utf8 ("Pi\xc3\xb9 tardi"));
    otherButton.onClick = [this] { dismiss(); };

    closeButton.setIconColour (colours::textMid);
    closeButton.onClick = [this] { dismiss(); };
    addAndMakeVisible (closeButton);
}

void UpdatePanel::show()
{
    refresh();
    startTimerHz (15);
    anim::fadeIn (*this, 120);
    toFront (true);
    grabKeyboardFocus();
}

void UpdatePanel::dismiss()
{
    setVisible (false);
}

void UpdatePanel::timerCallback()
{
    refresh();

    if (job.isWorking())
        return;

    stopTimer();

    if (isVisible())
        return;

    if (state.step == Step::failed && onProblem)
        onProblem (titleOf (state) + ". " + state.error);
    else if (state.step == Step::installed && onStatus)
        onStatus (titleOf (state) + utf8 (": vale dalla prossima apertura di Ondaria"));
    else if (state.step == Step::upToDate && onStatus)
        onStatus (titleOf (state) + " di Ondaria");
}

void UpdatePanel::refresh()
{
    state = job.getState();
    const bool installed = state.step == Step::installed;

    mainButton.setButtonText (installed                       ? "Riavvia ora"
                              : job.isWorking()               ? "Annulla"
                              : state.step == Step::upToDate  ? "Chiudi" : "Riprova");
    mainButton.setEnabled (state.step != Step::installing);
    mainButton.setOnColours (colours::accent, colours::ink);
    mainButton.setToggleState (installed, juce::dontSendNotification);
    otherButton.setVisible (installed);
    repaint();
}

//==============================================================================
juce::Rectangle<int> UpdatePanel::panelArea() const
{
    const auto r = getLocalBounds();
    return { r.getCentreX() - panelWidth / 2, juce::jmax (16, (r.getHeight() - panelHeight) / 3), panelWidth, panelHeight };
}

void UpdatePanel::resized()
{
    closeButton.setBounds (panelArea().removeFromTop (headerHeight).removeFromRight (56).withSizeKeepingCentre (28, 28));

    auto footer = panelArea().reduced (margin, 0).removeFromBottom (54).withTrimmedBottom (22);
    mainButton.setBounds (footer.removeFromRight (120));
    footer.removeFromRight (8);
    otherButton.setBounds (footer.removeFromRight (110));
}

void UpdatePanel::paint (juce::Graphics& g)
{
    surface::veil (g);

    const auto area = panelArea();
    surface::sheet (g, area.toFloat());

    auto r = area.reduced (margin, 0).withTrimmedBottom (62);
    g.setColour (colours::text);
    g.setFont (fonts::ui (16.0f, fonts::Weight::semibold));
    g.drawText ("Aggiorna Ondaria", r.removeFromTop (headerHeight), juce::Justification::centredLeft);

    g.setFont (fonts::ui (13.5f, fonts::Weight::semibold));
    g.drawText (titleOf (state), r.removeFromTop (22), juce::Justification::centredLeft);
    r.removeFromTop (4);

    if (state.step == Step::downloading)
    {
        auto bar = r.removeFromBottom (12).removeFromTop (6).toFloat();
        surface::well (g, bar, 3.0f);
        g.setColour (colours::accent);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * (float) state.progress)), 3.0f);
    }

    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.5f));
    g.drawFittedText (detailOf (state), r, juce::Justification::topLeft, 4, 1.0f);
}

void UpdatePanel::mouseDown (const juce::MouseEvent& e)
{
    if (! panelArea().contains (e.getPosition()))
        dismiss();
}

bool UpdatePanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        dismiss();

    return true;   // il pannello e' modale: i tasti non passano sotto
}

} // namespace sonora
