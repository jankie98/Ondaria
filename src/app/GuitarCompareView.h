/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "ExportPanel.h"
#include "GuitarTakeLane.h"
#include "Widgets.h"
#include "session/GuitarTakes.h"

namespace sonora
{

struct GuitarRemote;

/** La pagina Reamping in fondo a Guitar Studio: la chitarra pulita di una presa, e una scheda per
    ogni suono con cui la si puo' sentire. Un clic passa dall'una all'altra senza fermare il brano. */
class GuitarCompareBar final : public juce::Component
{
public:
    explicit GuitarCompareBar (GuitarRemote&);
    ~GuitarCompareBar() override;

    /** Dal timer della vista. */
    void refresh();
    void trackChanged();

    /** Passa alla presa con questa DI. */
    void show (tracktion::EditItemID di);

    /** Suona la presa con questi preset: ognuno diventa una scheda. */
    void playThrough (const std::vector<guitar::Sound>&);

    /** Riascolta dall'inizio, o ferma. */
    void replay();

    /** Passa al suono successivo; dopo l'ultimo torna al primo. */
    void step();

    std::function<bool()> canEdit;
    std::function<void()> onChooseSounds;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Card;

    tracktion::WaveAudioClip* getDi() const;
    void listenTo (const guitar::Version&);
    void keep();
    void showMenu (const guitar::Version&, juce::Component&);
    void finish (const juce::Result&, int made, const juce::String& message);
    void updateReplay();
    void layOutCards();

    GuitarRemote& remote;
    std::vector<tracktion::EditItemID> takes;       ///< le DI, dalla prima all'ultima
    std::vector<guitar::Version> versions;
    tracktion::EditItemID di;
    std::vector<std::unique_ptr<Card>> cards;
    juce::Viewport viewport;
    juce::Component row;
    TakeLane lane;
    FlatButton replayButton { "Riascolta", 12.0f }, volumeButton { "Stesso volume", 12.0f }, soundsButton { {}, 12.0f }, keepButton { "Tieni questo suono", 12.0f };
    IconButton previousTake { "Presa precedente", icons::chevron (-1) }, nextTake { "Presa successiva", icons::chevron (1) }, repeatButton { "Ripeti la presa", icons::loop() };
    juce::Rectangle<int> timeArea, noteArea, labelArea;
    juce::String timeText { "00:00.0" }, noteText;
    bool replaying = false;
};

/** I preset con cui risuonare la presa, anche tanti insieme. Sopra a Guitar Studio. */
class SoundPicker final : public juce::Component
{
public:
    explicit SoundPicker (GuitarRemote&);
    ~SoundPicker() override;

    void show();
    std::function<void (const std::vector<guitar::Sound>&)> onChosen;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Row;

    void update();
    juce::Rectangle<int> panelArea() const;

    GuitarRemote& remote;
    std::vector<std::unique_ptr<Row>> rows;
    juce::Viewport viewport;
    juce::Component list;
    Switch sameVolume { "Porta tutte allo stesso volume" };
    FlatButton cancelButton { "Annulla", 13.0f }, createButton { {}, 13.0f };
    IconButton closeButton;
};

} // namespace sonora
