/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "GroupUI.h"

namespace sonora::recording { class Recorder; }

namespace sonora
{

/** Session view: una colonna per traccia con gli slot delle clip e il mixer,
    una colonna per le scene e il master a destra.

    Nomi, mixer, scene e master restano sempre in vista: in orizzontale scorrono le tracce,
    in verticale solo gli slot (rotella, o la barra a destra).

    - Triangolo di una clip: la lancia. Clic sul resto: la seleziona.
    - Doppio clic su uno slot vuoto: crea una clip MIDI.
    - Trascina un file audio o MIDI su uno slot per creare una clip.
    - Trascina un device su una traccia per aggiungerlo, o accanto alle tracce per farne una.
    - "+ Ritorno" crea un effetto condiviso: ogni traccia ha la sua mandata nel mixer.
    - Invio fa quello che fa il pulsante dello slot scelto: lancia, registra o ferma.
      Maiusc+Invio lancia tutta la scena, Canc elimina la clip, frecce per muoversi.
*/
class SessionView final : public juce::Component,
                          private juce::Timer,
                          private juce::ScrollBar::Listener
{
public:
    SessionView();
    ~SessionView() override;

    void setEdit (tracktion::Edit*);

    /** Registrazione negli slot e armamento delle tracce (puo' essere nullptr). */
    void setRecorder (recording::Recorder*);

    /** Quello che si e' scelto: una traccia, un gruppo o il Master. */
    tracktion::Track* getSelection() const;

    /** La traccia scelta; nullptr quando e' scelto un gruppo o il Master. */
    tracktion::AudioTrack* getSelectedTrack() const;
    void selectTrack (tracktion::Track*);

    /** Clic su un'intestazione, qui o nell'arrangement: Ctrl ne aggiunge una, Maiusc tutte quelle in mezzo. */
    void clickTrack (tracktion::Track&, const juce::ModifierKeys&);
    bool isChosen (const tracktion::Track&) const;

    /** Le tracce scelte insieme, nell'ordine del progetto. */
    std::vector<tracktion::AudioTrack*> getChosenTracks() const;

    /** Mette in un gruppo le tracce scelte. False se non ne sono scelte almeno due. */
    bool groupChosenTracks();

    /** Separa il gruppo scelto. False se non e' scelto un gruppo. */
    bool ungroupSelection();

    /** Seleziona lo slot (e la sua clip) della traccia alla scena data. */
    void selectSlot (tracktion::Track*, int sceneIndex);

    /** Come premere il pulsante dello slot: lancia la clip, registra o ferma la traccia. */
    void triggerSlot (tracktion::AudioTrack&, int sceneIndex);

    /** Lancia la scena scelta, o quella che le sta direction posti piu' giu', che diventa la scelta. */
    void launchSelectedScene (int direction);

    /** Chiamata quando cambia la traccia selezionata. */
    std::function<void (tracktion::Track*)> onTrackSelected;

    /** Chiamata quando si seleziona uno slot (clip nullptr se e' vuoto). */
    std::function<void (tracktion::Clip*)> onClipSelected;

    /** Messaggi brevi per la barra di stato. */
    std::function<void (const juce::String&)> onStatus;
    std::function<void (const juce::String&)> onProblem;    ///< resta scritto finche' non lo si chiude
    std::function<void()> onManageInputs;       ///< dal menu Ingresso di una traccia

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Slot;
    class SlotComponent;
    class GroupSlot;
    class TrackColumn;
    class SceneColumn;
    class Content;

    void timerCallback() override;
    void rebuildIfNeeded (bool force = false);
    tracktion::ClipSlot* getSelectedSlot() const;

    /** Il pulsante a sinistra di uno slot: lancia la clip, registra o ferma la traccia. */
    void triggerSlot (tracktion::AudioTrack&, tracktion::ClipSlot&);
    bool canRecordInto (tracktion::AudioTrack&, tracktion::ClipSlot&) const;
    void status (const juce::String&);

    tracktion::Edit* edit = nullptr;
    recording::Recorder* recorder = nullptr;
    void setSelection (tracktion::Track*);
    void selectFirst();
    groupui::Actions groupActions();
    void toggleGroup (tracktion::FolderTrack&);

    tracktion::EditItemID selectedTrackID;
    std::vector<tracktion::EditItemID> chosen;      ///< selectedTrackID compreso
    int selectedScene = 0;
    juce::String gridSignature;

    // Le scene scorrono insieme agli slot
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void scrollScenes (float wheelDelta);
    void setSceneScroll (int);
    void updateSceneScroll();
    void showSelection();
    int mixerHeight() const;
    int slotHeight() const;
    int knobsHeight() const;        ///< mandate e pan in cima al mixer, 0 se non ci stanno
    int spaceBesidesMixer() const;  ///< altezza che slot e mixer si dividono
    juce::PopupMenu returnMenu();
    int numReturns = 0;
    int slotsTop() const;           ///< dalla cima di una colonna
    int slotsHeight() const;

    int sceneScroll = 0;
    juce::ScrollBar sceneScrollBar { true };
    juce::Viewport viewport;
    std::unique_ptr<Content> content;
    std::unique_ptr<SceneColumn> scenes;
};

} // namespace sonora
