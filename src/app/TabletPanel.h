/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/TabletLink.h"

namespace sonora
{

/** Pannello "Collega un tablet": il codice da inquadrare, la rete da usare, chi e' collegato
    e il ritardo misurato dal tablet. Chiuderlo non scollega; "Spegni" si'. */
class TabletPanel final : public juce::Component,
                          private juce::Timer
{
public:
    explicit TabletPanel (tablet::Server&);

    void show();
    void dismiss();

    std::function<void (const juce::String&)> onStatus;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<int> panelArea() const;
    juce::Rectangle<int> codeArea() const;
    void timerCallback() override;
    void setAddresses (std::vector<tablet::Address>);
    void choose (const juce::String& ip);

    tablet::Server& server;
    std::vector<tablet::Address> addresses;
    juce::String chosen;                        ///< l'indirizzo mostrato nel codice
    juce::Path code;                            ///< un'unita' per quadretto
    int codeSize = 0;

    juce::OwnedArray<FlatButton> addressButtons;
    FlatButton copyButton { "Copia l'indirizzo", 12.5f }, offButton { "Spegni il collegamento", 12.5f };
    IconButton closeButton { "Chiudi", icons::close() };
};

} // namespace sonora
