/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Widgets.h"
#include "session/Chain.h"

namespace sonora
{

struct DeviceDrag;

/** Catena di device della traccia selezionata, da sinistra a destra come il
    segnale: ogni device si puo' aprire, bypassare o rimuovere.

    I rack si aprono sul posto: la scheda del rack mostra le catene e le macro, e
    subito dopo vengono i device della catena scelta. Cliccando una catena, i device
    aggiunti dal browser vanno li' invece che sulla traccia.

    - Clic sul titolo di un device: lo seleziona (Maiusc o Ctrl: piu' di uno).
    - Ctrl+G: mette i device selezionati (o tutti) in un rack; Ctrl+Maiusc+G lo separa.
    - Trascina un device per spostarlo, anche dentro o fuori da un rack; dal browser per
      metterne uno nuovo in un punto preciso.
    - Clic destro su una manopola di un device in un rack: assegnala a una macro.
*/
class DeviceChainComponent final : public juce::Component,
                                   public HintProvider,
                                   public juce::DragAndDropTarget,
                                   private juce::Timer
{
public:
    DeviceChainComponent();
    ~DeviceChainComponent() override;

    void setTrack (tracktion::Track*);

    /** C'e' un device o un rack scelto: Ctrl+G parla di loro e non delle tracce. */
    bool hasSelection() const       { return ! selection.isEmpty() || targetRack != nullptr; }

    /** Se e' scelta una catena di un rack, ci mette il device e restituisce true
        (va chiamata dentro una transazione dell'undo). */
    bool insertIntoTarget (const tracktion::Plugin::Ptr&);

    /** Dove vanno i device aggiunti dal browser, per i messaggi ("Rack > Catena 1"). */
    juce::String getInsertTargetName() const;

    /** Ctrl+G: i device selezionati (o tutti quelli della traccia) in un nuovo rack. */
    void groupSelection();

    /** Ctrl+Maiusc+G: separa il rack selezionato (o quello aperto). */
    void ungroupSelection();

    /** Un rack vuoto in fondo alla catena (prima del volume della traccia). */
    void addEmptyRack();

    /** Messaggi per la barra di stato. */
    std::function<void (const juce::String&)> onStatus;
    std::function<void()> onAddDevice;          ///< dalla catena vuota

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getHintAt (juce::Point<int>) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails& d) override    { itemDragMove (d); }
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    class DeviceBox;
    class RackBox;
    class EmptyChainBox;
    class Content;

    struct Item
    {
        std::unique_ptr<juce::Component> component;
        int width = 0;
        tracktion::RackType* rack = nullptr;   ///< per i device dentro un rack e per la scheda del rack
    };

    /** Uno spazio fra due schede dove si puo' lasciare un device (x nel contenuto). */
    struct Gap
    {
        int x = 0;
        chain::Place place;
    };

    std::vector<Gap> getGaps (const DeviceDrag&) const;
    const Gap* gapAt (const std::vector<Gap>&, juce::Point<int>) const;
    void shift (tracktion::Plugin&, int by);

    void timerCallback() override;
    void rebuild();
    void layoutItems();
    juce::String signature() const;
    tracktion::Plugin::Array getUserPlugins() const;
    juce::Colour trackColour() const;
    bool isTrackFrozen() const;
    bool canEdit();
    int insertionIndex() const;
    void status (const juce::String&);

    void deviceClicked (tracktion::Plugin&, const juce::ModifierKeys&);
    void chainClicked (tracktion::RackType&, int chain);
    void showDeviceMenu (tracktion::Plugin&);
    void showRackMenu (tracktion::Plugin&);
    juce::PopupMenu presetMenu (tracktion::Plugin&);
    void askPresetName (tracktion::Plugin::Ptr, const juce::String& initialName = {});
    void savePreset (tracktion::Plugin::Ptr, const juce::String& name, bool replace);
    void ask (const juce::String& title, const juce::String& message, const juce::String& action, std::function<void()>);
    void clearTarget();
    tracktion::Plugin* targetRackInstance() const;

    tracktion::Track::Ptr track;
    std::vector<Item> items;
    juce::String shownSignature;
    juce::Array<tracktion::EditItemID> selection;
    tracktion::RackType::Ptr targetRack;
    FlatButton unfreezeButton { "Scongela", 12.0f };
    FlatButton addButton { "Aggiungi device", 13.0f };          ///< al centro di una catena vuota
    juce::Rectangle<int> emptyArea() const;
    juce::Viewport viewport;
    std::unique_ptr<Content> content;
};

} // namespace sonora
