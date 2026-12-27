/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "GroupUI.h"
#include "MidiMapView.h"
#include "Widgets.h"
#include "session/Arrangement.h"
#include "session/Sections.h"

namespace sonora::recording { class Recorder; }
namespace sonora::anim { class PlayheadOverlay; }

namespace sonora
{

struct DeviceDrag;

/** Arrangement: le tracce sulla linea del tempo.

    - Righello: clic per spostare la testina, Shift+trascina per il loop.
    - Doppio clic su una corsia vuota: nuova clip MIDI di una battuta.
    - Trascina una clip per spostarla (anche su un'altra traccia), da un bordo per
      accorciarla, dagli angoli in alto per le dissolvenze (audio). Ctrl+trascina copia.
    - Piu' clip insieme: trascina un riquadro nel vuoto, oppure Shift o Ctrl+clic.
    - Clic nel vuoto: sposta la testina, che e' anche il punto dove si incolla e si divide.
    - Taglia, copia, incolla, duplica, dividi, unisci, silenzia: tasti, barra in alto,
      menu e palette passano tutti da perform().
    - Intestazione: nome (doppio clic lo cambia), ingresso o tipo, M, S, arma e volume.
      In basso resta sempre in vista il Master.
    - Trascina file audio o MIDI su una corsia per importarli.
    - Rotella: scorre le tracce. Shift+rotella: scorre il tempo. Ctrl+rotella: zoom.
      Le stesse posizioni si cambiano con le barre in basso e a destra.
    - Corsie di automazione sotto le tracce: clic per aggiungere un punto e trascinarlo,
      doppio clic per toglierlo, Alt+trascina un tratto per curvarlo, Ctrl per non
      agganciarsi alla griglia. Il pulsante con la spezzata nell'intestazione sceglie
      quali parametri mostrare.
*/
class ArrangementView final : public juce::Component,
                              public HintProvider,
                              public midiui::ZoneProvider,
                              public juce::FileDragAndDropTarget,
                              public juce::DragAndDropTarget,
                              private juce::ScrollBar::Listener,
                              private juce::Timer
{
public:
    ArrangementView();
    ~ArrangementView() override;

    void setEdit (tracktion::Edit*);

    /** Armamento delle tracce e registrazione in corso (puo' essere nullptr). */
    void setRecorder (recording::Recorder* r)      { recorder = r; repaint(); }

    std::function<tracktion::Track*()> getSelection;                ///< traccia, gruppo o Master
    std::function<void (tracktion::Track*)> onTrackSelected;

    /** Clic su un'intestazione, coi tasti: se ne possono scegliere piu' di una. */
    std::function<void (tracktion::Track&, const juce::ModifierKeys&)> onTrackClicked;
    std::function<bool (const tracktion::Track&)> isTrackChosen;
    std::function<std::vector<tracktion::AudioTrack*>()> getChosenTracks;
    std::function<void (tracktion::Clip*)> onClipSelected;
    std::function<void()> onClipOpened;         ///< doppio clic sulla clip scelta
    std::function<void (const juce::String&)> onStatus;
    std::function<void()> onManageInputs;       ///< dal menu Ingresso di una traccia

    /** Le operazioni sulle clip selezionate. */
    enum class Command { split, copy, cut, paste, duplicate, join, mute, remove, selectAll };

    void perform (Command);

    /** "Dividi", "Ctrl+E"... */
    static juce::String commandName (Command);
    static juce::String commandShortcut (Command);

    juce::String getHintAt (juce::Point<int>) override;
    std::vector<midiui::Zone> getMidiZones() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    enum class Drag { none, move, trimStart, resize, fadeIn, fadeOut, marquee, volume, ruler, loop, point, curve,
                      sectionNew, sectionMove, sectionStart, sectionEnd, overview };

    /** Una corsia di automazione visibile sotto una traccia. */
    struct AutomationLane
    {
        tracktion::Track* track = nullptr;
        juce::String key;
        tracktion::AutomatableParameter::Ptr param;   ///< nullptr se il device non c'e' piu'
        juce::Rectangle<int> header, lane;
    };

    class CommandButton;

    /** Dove prende il mouse su una clip. */
    enum class Zone { body, startEdge, endEdge, fadeIn, fadeOut };
    Zone zoneAt (tracktion::Clip&, juce::Point<int>) const;
    juce::Rectangle<int> fadeHandle (tracktion::AudioClipBase&, arrangement::FadeEdge) const;

    /** Una clip del gruppo che si sta spostando, com'era all'inizio del gesto. */
    struct Dragged
    {
        tracktion::Clip::Ptr clip;
        tracktion::BeatPosition start;
        int track = 0;
    };

    void beginMove();
    void moveSelection (double beat, int y);
    void finishMarquee (bool add);
    bool isSelected (const tracktion::Clip&) const;
    void setSelection (const juce::Array<tracktion::Clip*>&);
    void toggleSelected (tracktion::Clip&);
    juce::Array<tracktion::Clip*> selectedClips() const;
    juce::Array<tracktion::Clip*> editableClips();
    void splitAt (const juce::Array<tracktion::Clip*>&, tracktion::BeatPosition);
    void updateCommandBar();
    void showCommandMenu();
    void updateMeters();
    juce::Array<tracktion::Clip*> clipsAtPlayhead();     ///< sulla traccia scelta, quando non c'e' una selezione
    void say (const juce::String&);

    void timerCallback() override;
    void showSnapMenu();
    void showClipMenu (tracktion::Clip&, juce::Point<int>);
    void showLaneAreaMenu (juce::Point<int>);
    void drawGrid (juce::Graphics&, juce::Rectangle<int> area) const;
    void drawRulerMarks (juce::Graphics&, juce::Rectangle<int> ruler) const;
    int barLabelStep() const;
    void drawFades (juce::Graphics&, tracktion::AudioClipBase&, juce::Rectangle<float> body);
    void dropFile (const juce::File&, juce::Point<int>);
    void dropDevice (const DeviceDrag&, juce::Point<int>);
    void itemDragEnter (const SourceDetails& d) override    { itemDragMove (d); }
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void paintOverChildren (juce::Graphics&) override;
    int trackIndexAtY (int y) const;            ///< comprese le corsie di automazione, -1 se nessuna
    static constexpr int masterDrop = -2;
    int deviceDropTrack = -1;                   ///< riga su cui sta per cadere un device, o masterDrop
    bool isOnMaster (juce::Point<int> p) const  { return masterRow().contains (p); }
    void selectClip (tracktion::Clip*);
    void fitToContent();

    /** Barre di scorrimento: seguono viewStart e scrollY, e li cambiano se trascinate. */
    void updateScrollBars();
    void scrollBarMoved (juce::ScrollBar*, double newStart) override;
    void scrollTime (double newStart);      ///< spostamento a mano: smette di seguire la testina finche' non torna in vista
    int tracksHeight() const;

    // Sezioni del brano, sopra il righello
    juce::Rectangle<int> sectionsArea() const;
    juce::Rectangle<int> sectionRect (const sections::Section&) const;
    std::optional<sections::Section> sectionAtX (int x) const;
    void drawSections (juce::Graphics&);
    void drawDraggedSection (juce::Graphics&);
    void addSection (tracktion::BeatPosition);
    void renameSection (int id);
    void showSectionMenu (int id);
    void sectionMouseDown (const juce::MouseEvent&);
    void sectionMouseDrag (const juce::MouseEvent&);
    void sectionMouseUp();
    void moveOrDuplicateSection (int id, std::optional<tracktion::BeatPosition> newPosition);
    int dragSection = 0;
    tracktion::BeatPosition dropPosition;

    // Tutto il brano in piccolo, accanto al Master
    juce::Rectangle<int> overviewArea() const;
    double overviewLength() const;              ///< in beat
    void drawOverview (juce::Graphics&);
    void scrollToOverview (int x);

    juce::Rectangle<int> rulerArea() const;
    juce::Rectangle<int> lanesArea() const;
    int xForBeat (double beat) const;
    double beatForX (int x) const;
    /** Tracce e gruppi, dall'alto in basso; quelle di un gruppo chiuso non ci sono. */
    std::vector<tracktion::Track*> getRows() const;
    juce::Array<tracktion::AudioTrack*> visibleTracks() const;
    int rowOf (const tracktion::Track*) const;       ///< -1 se non si vede
    tracktion::Track* rowAtY (int y) const;
    tracktion::AudioTrack* trackAtY (int y) const;   ///< nullptr anche su un gruppo
    tracktion::AudioTrack* selectedTrack() const;
    void toggleGroup (tracktion::FolderTrack&);
    void drawBands (juce::Graphics&);
    void drawGroupLane (juce::Graphics&, tracktion::FolderTrack&, juce::Rectangle<int> lane);
    groupui::Actions groupActions();
    int laneTop (int index) const;
    juce::Rectangle<int> clipRect (tracktion::Clip&) const;
    tracktion::Clip* clipAt (juce::Point<int>) const;
    tracktion::BeatPosition snap (double beat) const;
    void drawClip (juce::Graphics&, tracktion::Clip&, juce::Rectangle<int>);
    tracktion::SmartThumbnail* getThumbnail (tracktion::WaveAudioClip&);

    // Automazioni
    int trackBlockHeight (const tracktion::Track&) const;
    std::vector<AutomationLane> automationLanes (tracktion::Track&, int trackIndex) const;
    std::optional<AutomationLane> automationLaneAt (juce::Point<int>) const;
    int automationPointAt (const AutomationLane&, juce::Point<int>) const;
    int xForTime (tracktion::TimePosition) const;
    tracktion::TimePosition timeForX (int x, bool snapToGrid) const;
    float yForValue (juce::Rectangle<int> lane, float normalised) const;
    float valueForY (juce::Rectangle<int> lane, int y) const;
    juce::Rectangle<int> hideButtonArea (const AutomationLane&) const;
    void drawAutomationLane (juce::Graphics&, const AutomationLane&, juce::Colour, bool selected);
    juce::PopupMenu automationMenu (tracktion::Track&);
    void showLaneMenu (const AutomationLane&, int pointIndex);

    tracktion::Edit* edit = nullptr;
    tracktion::Clip::Ptr selectedClip;              ///< quella aperta nel pannello dettaglio
    std::vector<tracktion::Clip::Ptr> selection;    ///< tutte, selectedClip compresa
    arrangement::Clipboard clipboard;
    std::map<tracktion::EditItemID, std::unique_ptr<tracktion::SmartThumbnail>> thumbnails;

    /** Le parti di un'intestazione: nome in alto, controlli in basso. */
    struct HeaderParts
    {
        juce::Rectangle<int> all, fold, tile, name, automation, mute, solo, arm, volume, meter, db;
    };

    HeaderParts headerParts (int laneIndex) const;
    HeaderParts masterParts() const;
    juce::Rectangle<int> masterRow() const;
    void drawHeader (juce::Graphics&, tracktion::Track&, int laneIndex, bool selected);
    void drawMaster (juce::Graphics&);
    void drawVolume (juce::Graphics&, const HeaderParts&, tracktion::VolumeAndPanPlugin*, juce::Colour);
    void setVolumeFromMouse (int x);
    void renameTrack (tracktion::Track&);
    tracktion::VolumeAndPanPlugin::Ptr dragVolume;
    juce::Rectangle<int> dragVolumeArea;
    void showHeaderMenu (tracktion::Track&);

    recording::Recorder* recorder = nullptr;
    std::unique_ptr<anim::PlayheadOverlay> playhead;
    double pixelsPerBeat = 24.0, viewStart = 0.0;
    juce::ScrollBar timeBar { false }, tracksBar { true };
    bool followPaused = false;
    bool needsFit = true; // l'adattamento aspetta di conoscere la larghezza vera
    int scrollY = 0, laneHeight = 64;
    double snapBeats = 1.0;
    bool adaptiveGrid = true;       ///< la griglia segue lo zoom (default)

    /** Passo della griglia attuale in beat (adattivo o fisso). */
    double gridBeats() const;
    void updateSnapButton();

    Drag drag = Drag::none;
    tracktion::BeatPosition dragClipStart;
    tracktion::BeatDuration dragClipLength;
    double dragStartBeat = 0.0;
    tracktion::Clip::Ptr dragClip;                  ///< quella presa col mouse
    std::vector<Dragged> dragged;
    juce::Point<int> dragStart;
    juce::Rectangle<int> marquee;
    bool dragMoved = false, dragCopies = false;
    int dragTrack = 0;

    tracktion::AutomatableParameter::Ptr dragParam;
    juce::Rectangle<int> dragLane;
    int dragPoint = -1, dragStartY = 0;
    float dragCurveStart = 0.0f;

    FlatButton backButton { "Torna all'arrangement", 12.0f }, snapButton { "Griglia: auto", 12.0f },
               fitButton { "Adatta", 12.0f }, addTrackButton { "+ Traccia", 12.0f }, addSectionButton { "+ Sezione", 12.0f };
    std::vector<std::unique_ptr<CommandButton>> commandButtons;
    IconButton moreButton { "Altri comandi", icons::more() };

    /** Livelli nelle intestazioni. Il contenitore li taglia dove finiscono le corsie. */
    struct HeaderMeter
    {
        juce::ReferenceCountedObjectPtr<tracktion::LevelMeterPlugin> plugin;
        LevelMeter meter;
    };

    juce::Component meterArea;
    std::map<tracktion::EditItemID, std::unique_ptr<HeaderMeter>> meters;
    juce::Rectangle<int> commandLabel;
    juce::String commandText;
};

} // namespace sonora
