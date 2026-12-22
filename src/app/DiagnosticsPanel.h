/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/Diagnostics.h"

namespace sonora
{

/** Pannello di diagnostica audio: scheda, latenza, carico e interruzioni con l'ora.
    I tasti che non usa passano sotto: si puo' suonare mentre lo si guarda.
*/
class DiagnosticsPanel final : public juce::Component
{
public:
    explicit DiagnosticsPanel (diagnostics::Monitor&);

    void show();
    void dismiss()                                  { setVisible (false); }

    /** Avanzamento o esito della prova di durata, vuoto se non c'e'. Mentre gira non si azzera niente. */
    void setTest (const juce::String& text, bool running);

    /** Il monitor ha una lettura nuova. */
    void refresh();

    std::function<void()> onShowSettings, onReopenDevice;
    std::function<void (const juce::String&)> onStatus;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<int> panelArea() const;

    diagnostics::Monitor& monitor;
    juce::String testText;
    FlatButton settingsButton { "Impostazioni audio", 12.5f }, reopenButton { "Riapri la scheda", 12.5f },
               copyButton { "Copia rapporto", 12.5f }, resetButton { "Azzera", 12.5f }, closeButton { "Chiudi", 12.5f };
};

} // namespace sonora
