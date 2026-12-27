/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "SessionView.h"
#include "Animation.h"
#include "AudioClipEditor.h"
#include "DeviceDrag.h"
#include "Dots.h"
#include "FreezeUI.h"
#include "GuitarGear.h"
#include "MidiMapView.h"
#include "NotePreview.h"
#include "ParameterControl.h"
#include "RecordingUI.h"
#include "TrackUI.h"
#include "Surface.h"
#include "Theme.h"
#include "Widgets.h"
#include "session/GuitarRig.h"
#include "session/Arrangement.h"
#include "session/Chain.h"
#include "session/ParameterEdit.h"
#include "session/Session.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr int sceneColumnWidth = 158;
    constexpr int columnGap = 10;
    constexpr int headerHeight = 36;
    constexpr int stopRowHeight = 22;
    constexpr int baseMixerHeight = 176;        // livello, fader, volume e pulsanti, senza manopole
    constexpr int smallMixerHeight = 128;
    constexpr int maxMixerHeight = 370;         // quando le scene lasciano posto, il fader si allunga
    constexpr int maxExtraSlotHeight = 18;
    constexpr int knobRowHeight = 50;
    constexpr int knobsPerRow = 3;
    constexpr int maxSends = 2 * knobsPerRow - 1;   // le altre restano nel menu della traccia
    constexpr int minSlotsHeight = 146;         // quattro slot
    constexpr int padding = 16;
    constexpr int bottomPadding = 8;
    constexpr int scrollBarSize = 8;
    constexpr int launchZone = 28;

    juce::Colour trackColour (te::Track& t)     { return trackui::colourOf (t); }

    juce::Colour clipColour (te::Clip& c)
    {
        // Senza un colore scelto, la clip prende quello della traccia.
        if (! c.state.hasProperty (te::IDs::colour))
            if (auto slot = c.getClipSlot())
                return trackColour (slot->track);

        return c.getColour();
    }

    juce::String sceneName (te::Scene& s, int index)
    {
        auto n = s.name.get();
        return n.isNotEmpty() ? n : "Scena " + juce::String (index + 1);
    }

    using trackui::colourMenu;

    /** Contorno tratteggiato: in attesa di partire. */
    void drawDashed (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
    {
        juce::Path outline, dashed;
        outline.addRoundedRectangle (r.reduced (1.0f), metrics::radius);
        const float dashes[] { 5.0f, 4.0f };
        juce::PathStrokeType (1.6f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (colour);
        g.fillPath (dashed);
    }

    void addReturnItems (juce::PopupMenu& m, te::Edit& e, std::function<void (te::AudioTrack&)> onAdded)
    {
        auto add = [&] (const char* name, chain::ReturnKind kind)
        {
            m.addItem (name, [&e, kind, onAdded]
            {
                e.getUndoManager().beginNewTransaction ("Nuovo ritorno");

                if (auto t = chain::addReturn (e, kind))
                    onAdded (*t);
            });
        };

        add ("Riverbero condiviso", chain::ReturnKind::reverb);
        add ("Delay condiviso", chain::ReturnKind::delay);
        add ("Ritorno vuoto", chain::ReturnKind::empty);
    }

    juce::String dbText (double db)     { return trackui::dbText (db) + (db <= -59.95 ? "" : " dB"); }

    //==============================================================================
    /** Manopola del mixer con il nome sotto; col mouse sopra il nome diventa il valore. */
    class MixerKnob : public juce::Component,
                      public juce::SettableTooltipClient
    {
    public:
        explicit MixerKnob (const juce::String& nameToShow) : name (nameToShow)
        {
            slider.setRange (0.0, 1.0);
            slider.addMouseListener (this, false);
            slider.onValueChange = [this] { repaint(); };
            addAndMakeVisible (slider);
        }

        ~MixerKnob() override       { slider.removeMouseListener (this); }

        std::function<juce::String()> valueText;
        KnobSlider slider;

        void paint (juce::Graphics& g) override
        {
            const bool active = slider.isMouseOverOrDragging() || slider.isMouseButtonDown();
            g.setColour (active ? colours::text : colours::textMid);
            g.setFont (active ? fonts::mono (10.5f) : fonts::ui (11.0f, fonts::Weight::medium));
            g.drawText (active && valueText != nullptr ? valueText() : name, getLocalBounds().withTop (slider.getBottom()),
                        juce::Justification::centred, false);
        }

        void resized() override
        {
            slider.setBounds (getLocalBounds().removeFromTop (getHeight() - 14).withSizeKeepingCentre (34, 34));
        }

        void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    private:
        juce::String name;
    };

    /** Mandata verso un ritorno. Chiusa e' grigia: si vede subito dove la traccia va davvero. */
    class SendKnob final : public MixerKnob
    {
    public:
        SendKnob (te::Track& t, int busToUse, const juce::String& nameToShow)
            : MixerKnob (session::busName (busToUse)), track (&t), bus (busToUse), returnName (nameToShow)
        {
            slider.setRange (chain::silentSendDb, 6.0, 0.1);
            slider.setSkewFactorFromMidPoint (-15.0);
            slider.getProperties().set (bipolarKnob, false);
            slider.setTitle ("Mandata " + session::busName (bus) + ", " + returnName);
            slider.onReset = [this] { gesture ([this] { chain::setSendDb (*track, bus, (float) chain::silentSendDb); }); };
            slider.onDragStart = [this] { begin(); };
            slider.onDragEnd = [this] { end(); };
            slider.onValueChange = [this]
            {
                chain::setSendDb (*track, bus, (float) slider.getValue());
                showState();
            };
            valueText = [this] { return slider.getValue() > chain::silentSendDb ? juce::String (slider.getValue(), 1) : juce::String ("chiusa"); };
            refresh();
        }

        void refresh()
        {
            if (! slider.isMouseButtonDown())
                slider.setValue (chain::getSendDb (*track, bus), juce::dontSendNotification);

            showState();
        }

    private:
        void gesture (const std::function<void()>& change)
        {
            begin();
            change();
            end();
            refresh();
        }

        void begin()
        {
            track->edit.getUndoManager().beginNewTransaction ("Mandata " + session::busName (bus));
            before = position();
        }

        void end()
        {
            if (auto send = chain::getSend (*track, bus))
                parameters::recordChange (*send->gain, before);
        }

        void showState()
        {
            const bool open = slider.getValue() > chain::silentSendDb;
            slider.setColour (juce::Slider::rotarySliderFillColourId, open ? gear::knobColour (trackColour (*track), bus + 1) : colours::textDim);
            slider.setTooltip ("Mandata a " + session::busName (bus) + " " + returnName + ": " + (open ? valueText() + " dB" : "chiusa")
                                 + ". Trascina, doppio clic per chiuderla");
            repaint();
        }

        float position() const
        {
            auto send = chain::getSend (*track, bus);
            return send != nullptr ? send->gain->getCurrentExplicitValue() : te::decibelsToVolumeFaderPosition (-100.0f);
        }

        te::Track::Ptr track;
        const int bus;
        juce::String returnName;
        float before = 0.0f;
    };

    /** Livello, fader e, se c'e' posto, la scala in dB alla sua destra. */
    void placeFader (juce::Rectangle<int> area, LevelMeter& meter, juce::Slider& fader)
    {
        const bool scale = area.getHeight() >= 74 && area.getWidth() >= 92;
        area = area.withSizeKeepingCentre (juce::jmin (scale ? 92 : 68, area.getWidth()), area.getHeight());
        meter.setBounds (area.removeFromLeft (14));
        area.removeFromLeft (scale ? 8 : 16);
        fader.setBounds (scale ? area.removeFromLeft (36) : area);
        fader.getProperties().set ("scala", scale);
    }

    void drawFaderScale (juce::Graphics& g, juce::Slider& fader)
    {
        if (! (bool) fader.getProperties()["scala"])
            return;

        g.setFont (fonts::mono (10.5f));
        float last = -100.0f;

        for (int db : { 6, 0, -6, -12, -24, -48 })
        {
            // Se la corsa e' corta qualche numero si salta, invece di toccare il vicino
            const float y = (float) fader.getY() + (float) fader.getPositionOfValue (db);

            if (y - last < 13.0f)
                continue;

            last = y;
            g.setColour (colours::textDim);
            g.fillRect ((float) fader.getRight() + 1.0f, std::round (y), 5.0f, 1.0f);
            g.setColour (colours::textMid);
            g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> ((float) fader.getRight() + 8.0f, y - 7.0f, 25.0f, 14.0f), juce::Justification::centredRight, false);
        }
    }

    /** Il volume su un piccolo display a puntini. */
    class Readout final : public juce::Component
    {
    public:
        Readout()        { setInterceptsMouseClicks (false, false); }

        void setText (const juce::String& s)
        {
            if (std::exchange (text, s) != s)
                repaint();
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            const auto box = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 92.0f), area.getHeight());
            surface::display (g, box, 5.0f);

            // In una colonna stretta si toglie l'unita', mai una cifra
            const auto shown = dots::textWidth (text, 2.0f) <= box.getWidth() - 8.0f ? text : text.upToFirstOccurrenceOf (" ", false, false);
            dots::text (g, shown, box, 2.0f, colours::displayWarm, juce::Justification::centred, juce::Colour());
        }

    private:
        juce::String text;
    };
}

//==============================================================================
/** Una casella della griglia: la clip di una traccia, o il riassunto di un gruppo. */
class SessionView::Slot : public juce::Component,
                          public HintProvider
{
public:
    /** Dal timer della vista: si ridisegna solo quando cambia qualcosa o qualcosa si muove. */
    virtual void refresh() = 0;
};

class SessionView::SlotComponent final : public SessionView::Slot,
                                         public juce::FileDragAndDropTarget,
                                         public juce::DragAndDropTarget
{
public:
    SlotComponent (SessionView& v, te::AudioTrack& t, int index)
        : view (v), track (t), sceneIndex (index)
    {
        midiui::mark (*this, midimap::targets::slot (t, index));
    }

    te::ClipSlot* getSlot() const       { return session::getSlot (track, sceneIndex); }

    juce::String getHintAt (juce::Point<int> pos) override
    {
        auto slot = getSlot();

        if (slot == nullptr)
            return {};

        if (freeze::isFrozen (track))
            return freezeui::frozenNotice (track);

        const bool inLaunch = pos.x < launchZone;
        const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");

        if (view.recorder != nullptr && view.recorder->getSlotRecordState (*slot) != recording::Recorder::SlotRecordState::none)
            return "Registrazione in corso: clic sul cerchio per fermarla a tempo";

        if (slot->getClip() != nullptr)
            return inLaunch ? "Lancia la clip (Invio)" + dot + "Maiusc+Invio lancia tutta la scena"
                            : "Clip: doppio clic per lanciarla" + dot + "le note sono nel pannello sotto" + dot
                                + "Canc elimina" + dot + "clic destro per il menu";

        if (view.canRecordInto (track, *slot))
            return inLaunch ? "Registra in questo slot, a tempo" : "Slot vuoto: il cerchio registra" + dot + "doppio clic per una clip MIDI";

        return inLaunch ? "Ferma la traccia"
                        : "Slot vuoto: doppio clic per una clip MIDI" + dot + "trascina qui un campione" + dot + "frecce per muoverti";
    }

    void refresh() override
    {
        auto slot = getSlot();
        auto clip = slot != nullptr ? slot->getClip() : nullptr;
        auto recState = recording::Recorder::SlotRecordState::none;

        if (view.recorder != nullptr && slot != nullptr)
            recState = view.recorder->getSlotRecordState (*slot);

        // Una registrazione finita senza niente dentro non lascia traccia: meglio dirlo
        if (std::exchange (lastRecState, recState) != recState && recState == recording::Recorder::SlotRecordState::none && clip == nullptr)
            view.status (recording::getInput (track) == recording::midiInputID
                           ? "Nessuna nota suonata su " + track.getName() + juce::String::fromUTF8 (": la clip non \xc3\xa8 stata creata")
                           : juce::String::fromUTF8 ("Non \xc3\xa8 arrivato niente su ") + track.getName());

        const auto state = slot != nullptr ? session::getSlotState (*slot) : session::SlotState::empty;
        juce::String now;
        now << (int) state << (int) recState << (view.getSelectedSlot() == slot ? "s" : "-") << (freeze::isFrozen (track) ? "f" : "-")
            << (int) theme::current() << (int) trackColour (track).getARGB();

        if (clip != nullptr)
            now << clip->getName() << previewKey (*clip) << (waveIsReady() ? "" : "...");
        else if (view.recorder != nullptr && slot != nullptr)
            now << (view.canRecordInto (track, *slot) ? "r" : "-");

        const bool moving = state == session::SlotState::playing || state == session::SlotState::playQueued || state == session::SlotState::stopQueued
                             || recState != recording::Recorder::SlotRecordState::none;

        if (std::exchange (shown, now) != now || moving)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        paintSlot (g);

        if (auto slot = getSlot(); slot != nullptr && slot->getClip() != nullptr && freeze::isFrozen (track))
            freezeui::drawFrozenVeil (g, getLocalBounds().toFloat(), metrics::radius);
    }

    void paintSlot (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        auto slot = getSlot();
        auto clip = slot != nullptr ? slot->getClip() : nullptr;
        const bool selected = view.getSelectedSlot() == slot && slot != nullptr;

        auto recState = recording::Recorder::SlotRecordState::none;

        if (view.recorder != nullptr && slot != nullptr)
            recState = view.recorder->getSlotRecordState (*slot);

        if (clip == nullptr && recState != recording::Recorder::SlotRecordState::none)
        {
            // Registrazione in corso: lampeggia quando aspetta di fermarsi a tempo.
            const bool stopping = recState == recording::Recorder::SlotRecordState::stopping;
            const bool on = ! stopping || (juce::Time::getMillisecondCounter() / 250) % 2 == 0;

            g.setColour (colours::record.withAlpha (0.28f));
            g.fillRoundedRectangle (r, metrics::radius);

            g.setColour (colours::record.withAlpha (on ? 1.0f : 0.35f));
            g.fillEllipse (r.removeFromLeft ((float) launchZone).withSizeKeepingCentre (10.0f, 10.0f));

            // Quello che sta arrivando, compresso nello slot dall'inizio a adesso
            if (auto take = view.recorder->getLiveTake (track))
            {
                const auto now = track.edit.getTransport().getPosition();
                const auto body = r.reduced (2.0f, 4.0f);
                const auto length = std::max (0.25, (now - take->start).inSeconds());

                recordingui::drawLiveTake (g, *take, body, now, [body, take, length] (te::TimePosition time)
                {
                    return body.getX() + body.getWidth() * (float) ((time - take->start).inSeconds() / length);
                }, colours::record.brighter (0.2f).withAlpha (0.7f));
            }

            // Contorno pieno e battuta: si distingue da uno slot solo pronto a registrare
            surface::ring (g, getLocalBounds().toFloat().reduced (1.0f), metrics::radius, theme::fill (colours::record).withAlpha (on ? 1.0f : 0.5f), 2.0f);
            g.setColour (colours::text);

            if (auto take = view.recorder->getLiveTake (track); take != nullptr && ! stopping)
            {
                auto& tempo = track.edit.tempoSequence;
                const double beats = (tempo.toBeats (track.edit.getTransport().getPosition()) - tempo.toBeats (take->start)).inBeats();
                g.setFont (fonts::mono (10.5f));
                g.drawText (juce::String (1 + (int) (juce::jmax (0.0, beats) / juce::jmax (1.0, arrangement::barLength (track.edit).inBeats()))),
                            r.removeFromRight (26.0f).withTrimmedRight (8.0f), juce::Justification::centredRight, false);
            }

            g.setFont (fonts::ui (11.5f, fonts::Weight::medium));
            g.drawText (stopping ? "Chiusura..." : "Registra", r.reduced (2.0f, 0.0f), juce::Justification::centredLeft, true);
        }
        else if (clip == nullptr)
        {
            surface::well (g, r, metrics::radius, dragOver ? colours::hover : juce::Colour());

            const bool canRecord = slot != nullptr && view.canRecordInto (track, *slot);
            auto zone = r.removeFromLeft ((float) launchZone);

            if (canRecord && ! dragOver)
            {
                // Traccia armata: ogni slot vuoto mostra il pulsante di registrazione.
                const bool hoverZone = isMouseOver() && getMouseXYRelative().x < launchZone;
                g.setColour (hoverZone ? colours::record : colours::record.withAlpha (0.6f));
                g.drawEllipse (zone.withSizeKeepingCentre (10.0f, 10.0f), 1.5f);
            }
            else if (isMouseOver() && ! dragOver)
            {
                // Quadratino di stop, come negli slot vuoti di un clip launcher.
                g.setColour (colours::textDim);
                g.fillRoundedRectangle (zone.withSizeKeepingCentre (7.0f, 7.0f), 1.0f);
            }
        }
        else
        {
            const auto state = session::getSlotState (*slot);
            const bool playing = state == session::SlotState::playing || state == session::SlotState::stopQueued;
            const bool queued = state == session::SlotState::playQueued;
            const auto colour = clipColour (*clip);

            // Lampo quando la clip parte davvero (al punto di quantizzazione)
            const auto now = juce::Time::getMillisecondCounter();

            if (playing && ! wasPlaying)
                launchFlashStart = now;

            wasPlaying = playing;

            // Piena quando suona, velata quando e' ferma: si legge da lontano
            const auto fill = playing ? colour : colours::background.interpolatedWith (colour, theme::current() == theme::Kind::dark ? 0.46f : 0.62f);
            const auto ink = theme::textOn (fill);
            g.setColour (fill);
            g.fillRoundedRectangle (r, metrics::radius);
            drawPreview (g, *clip, r, playing ? colours::ink.withAlpha (0.2f)
                                              : theme::current() == theme::Kind::dark ? colour.withAlpha (0.42f) : colour.darker (0.5f).withAlpha (0.4f));

            const auto progress = session::getPlayProgress (*clip);
            const double beatsPerBar = juce::jmax (1.0, arrangement::barLength (clip->edit).inBeats());
            const double beats = clip->getLengthInBeats().inBeats();

            if (progress)
            {
                // Pulsazione morbida a ogni beat (non in modalita' performance: distrae)
                if (! performance::enabled)
                {
                    const double played = *progress * beats;
                    const float phase = (float) (played - std::floor (played));
                    g.setColour (juce::Colours::white.withAlpha (0.10f * (1.0f - phase) * (1.0f - phase)));
                    g.fillRoundedRectangle (r, metrics::radius);
                }
            }

            if (const auto elapsed = now - launchFlashStart; playing && elapsed < flashMs)
            {
                const float k = 1.0f - anim::easeOut ((float) elapsed / (float) flashMs);
                g.setColour (juce::Colours::white.withAlpha (0.45f * k));
                g.fillRoundedRectangle (r, metrics::radius);
                g.setColour (colour.brighter (0.8f).withAlpha (k));
                g.drawRoundedRectangle (r.reduced (0.75f), metrics::radius, 1.5f);
            }

            const auto zone = r.removeFromLeft ((float) launchZone);

            // Mentre suona, il triangolo diventa l'avanzamento
            if (state == session::SlotState::stopQueued)
                icons::draw (g, icons::stop(), zone.withSizeKeepingCentre (9.0f, 9.0f), ink.withAlpha ((now / 250) % 2 == 0 ? 1.0f : 0.35f));
            else if (progress)
                dots::progress (g, zone.withSizeKeepingCentre (18.0f, 18.0f), *progress, ink);
            else
                icons::draw (g, icons::play(), zone.withSizeKeepingCentre (9.0f, 10.0f), ink.withAlpha (queued && (now / 250) % 2 != 0 ? 0.35f : 0.9f));

            // A destra: a che battuta e', o fra quanti beat parte
            juce::String side;

            if (progress && beats > beatsPerBar)
                side = juce::String (1 + (int) (*progress * beats / beatsPerBar)) + "/" + juce::String (juce::roundToInt (std::ceil (beats / beatsPerBar - 0.01)));
            else if (queued)
                if (const auto wait = session::getBeatsToLaunch (*clip))
                    side = "tra " + juce::String (juce::jmax (1, (int) std::ceil (*wait)));

            r.removeFromRight (8.0f);

            if (side.isNotEmpty())
            {
                g.setColour (ink.withAlpha (0.85f));
                g.setFont (fonts::mono (10.5f));
                g.drawText (side, r.removeFromRight (queued ? 42.0f : 30.0f), juce::Justification::centredRight, false);
            }

            g.setColour (ink);
            g.setFont (fonts::ui (performance::enabled ? 14.5f : 12.0f, fonts::Weight::medium));
            g.drawText (clip->getName(), r.reduced (1.0f, 0.0f), juce::Justification::centredLeft, true);

            if (queued)
                drawDashed (g, getLocalBounds().toFloat(), colours::text);
        }

        if (selected)
        {
            g.setColour (colours::text);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), metrics::radius, 1.5f);
        }
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto slot = getSlot();

        if (slot == nullptr)
            return;

        view.selectSlot (&track, sceneIndex);

        if (e.mods.isPopupMenu())
        {
            showMenu();
            return;
        }

        if (e.x < launchZone)
            view.triggerSlot (track, *slot);
    }

    void mouseMove (const juce::MouseEvent&) override   { repaint(); }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto slot = getSlot();

        if (slot == nullptr || e.x < launchZone)
            return;

        if (freeze::isFrozen (track))
        {
            view.status (freezeui::frozenNotice (track));
        }
        else if (slot->getClip() == nullptr)
        {
            session::createMidiClip (*slot, 1);
            view.status ("Creata una clip MIDI di una battuta su " + track.getName());
            view.selectSlot (&track, sceneIndex);
        }
        else
        {
            session::launchClip (*slot->getClip());
        }
    }

    void showMenu()
    {
        auto slot = getSlot();

        if (slot == nullptr)
            return;

        juce::PopupMenu m;
        juce::Component::SafePointer<SlotComponent> safe (this);

        if (auto clip = slot->getClip())
        {
            te::Clip::Ptr clipPtr (clip);
            m.addItem ("Lancia", [clipPtr] { session::launchClip (*clipPtr); });
            m.addItem ("Rinomina", [safe, clipPtr]
            {
                if (safe != nullptr)
                    showRenameBox (*safe, safe->getLocalBounds(), clipPtr->getName(), [clipPtr] (const juce::String& n)
                    {
                        clipPtr->edit.getUndoManager().beginNewTransaction ("Rinomina clip");
                        clipPtr->setName (n);
                    });
            });
            m.addSubMenu ("Colore", colourMenu ([clipPtr] (juce::Colour c)
            {
                clipPtr->edit.getUndoManager().beginNewTransaction ("Colore clip");
                clipPtr->setColour (c);
            }));
            m.addSeparator();
            m.addItem ("Elimina", [safe]
            {
                if (safe != nullptr)
                    if (auto s = safe->getSlot())
                    {
                        s->edit.getUndoManager().beginNewTransaction ("Elimina clip");
                        session::deleteClip (*s);
                    }
            });
        }
        else
        {
            for (int bars : { 1, 2, 4, 8 })
                m.addItem ("Crea clip MIDI (" + juce::String (bars) + (bars == 1 ? " battuta)" : " battute)"), [safe, bars]
                {
                    if (safe != nullptr)
                        if (auto s = safe->getSlot())
                        {
                            session::createMidiClip (*s, bars);
                            safe->view.selectSlot (&safe->track, safe->sceneIndex);
                        }
                });
        }

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    // Trascinamento di file dal sistema
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return isSupported (juce::File (files[0]));
    }

    void fileDragEnter (const juce::StringArray&, int, int) override   { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override              { dragOver = false; repaint(); }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        dropFile (juce::File (files[0]));
    }

    // Trascinamento dal browser di Sonora
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return d.description.toString().startsWith ("file:");
    }

    void itemDragEnter (const SourceDetails&) override     { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override      { dragOver = false; repaint(); }

    void itemDropped (const SourceDetails& d) override
    {
        dragOver = false;
        dropFile (juce::File (d.description.toString().fromFirstOccurrenceOf ("file:", false, false)));
    }

private:
    /** Cosa cambia il disegno in miniatura di una clip. */
    static juce::String previewKey (te::Clip& clip)
    {
        juce::String key;
        key << clip.itemID.toString() << "/" << clip.getLengthInBeats().inBeats() << "/" << clip.getOffsetInBeats().inBeats() << "/";

        if (auto midi = dynamic_cast<te::MidiClip*> (&clip))
        {
            double sum = 0.0;

            for (auto n : midi->getSequence().getNotes())
                sum += n->getStartBeat().inBeats() * 3.7 + n->getLengthBeats().inBeats() * 1.3 + n->getNoteNumber() * 17.0;

            key << midi->getSequence().getNumNotes() << "/" << sum;
        }

        return key;
    }

    /** Un'onda appena creata si dice gia' letta tutta: finche' non sa quanto e' lunga non lo e'. */
    bool waveIsReady() const
    {
        return thumbnail == nullptr || (thumbnail->getTotalLength() > 0.0 && thumbnail->isFullyLoaded());
    }

    /** Onda o note in miniatura, da un'immagine: con molte clip che suonano non si ricalcola ogni volta. */
    void drawPreview (juce::Graphics& g, te::Clip& clip, juce::Rectangle<float> r, juce::Colour colour)
    {
        auto wave = dynamic_cast<te::WaveAudioClip*> (&clip);

        if (wave == nullptr)
            thumbnail.reset();
        else if (thumbnail == nullptr || thumbnailClip != clip.itemID)
            thumbnail = std::make_unique<te::SmartThumbnail> (clip.edit.engine, te::AudioFile (clip.edit.engine, wave->getOriginalFile()), *this, &clip.edit);

        thumbnailClip = clip.itemID;
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const bool loaded = waveIsReady();
        juce::String key = previewKey (clip);
        key << "|" << (int) colour.getARGB() << "|" << r.getWidth() << "|" << r.getHeight() << "|" << scale;

        if (key != previewImageKey)
        {
            previewImage = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (r.getWidth() * scale)),
                                        juce::jmax (1, juce::roundToInt (r.getHeight() * scale)), true);
            juce::Graphics ig (previewImage);
            ig.addTransform (juce::AffineTransform::scale (scale));
            const auto area = r.withZeroOrigin().reduced (2.0f, 4.0f);

            if (wave != nullptr)
                drawWarpedWaveform (ig, *thumbnail, *wave, area, colour);
            else if (auto midi = dynamic_cast<te::MidiClip*> (&clip))
                drawNotePreview (ig, *midi, area.withTrimmedLeft ((float) launchZone - 4.0f), colour, false);

            // Un'onda ancora in lettura si ridisegna la prossima volta
            previewImageKey = loaded ? key : juce::String();
        }

        g.setOpacity (1.0f);
        g.drawImage (previewImage, r);
    }

    static constexpr juce::uint32 flashMs = 450;
    juce::String shown, previewImageKey;
    juce::Image previewImage;
    std::unique_ptr<te::SmartThumbnail> thumbnail;
    te::EditItemID thumbnailClip;
    recording::Recorder::SlotRecordState lastRecState = recording::Recorder::SlotRecordState::none;
    bool wasPlaying = false;
    juce::uint32 launchFlashStart = 0;

    static bool isSupported (const juce::File& f)
    {
        return f.hasFileExtension (te::soundFileExtensions) || f.hasFileExtension (te::midiFileExtensions);
    }

    void dropFile (const juce::File& f)
    {
        repaint();

        if (auto slot = getSlot())
        {
            if (session::createClipFromFile (*slot, f) != nullptr)
                view.status ("Importato " + f.getFileName() + " su " + track.getName());
            else
                view.status ("Formato non supportato: " + f.getFileName());

            view.selectSlot (&track, sceneIndex);
        }
    }

    SessionView& view;
    te::AudioTrack& track;
    const int sceneIndex;
    bool dragOver = false;
};

//==============================================================================
/** La casella di un gruppo: una striscia per ogni sua clip nella scena, e un triangolo che le lancia insieme. */
class SessionView::GroupSlot final : public SessionView::Slot
{
public:
    GroupSlot (SessionView& v, te::FolderTrack& g, int index)
        : view (v), group (&g), sceneIndex (index)
    {
        midiui::mark (*this, midimap::targets::slot (g, index));
    }

    void refresh() override
    {
        state = groups::getSceneState (*group, sceneIndex);
        stripes.clear();
        juce::String now;
        now << (state.playing ? "p" : "-") << (state.queued ? "q" : "-") << (isChosen() ? "s" : "-") << (int) theme::current();

        for (auto t : groups::getTracks (*group))
            if (auto slot = session::getSlot (*t, sceneIndex); slot != nullptr && slot->getClip() != nullptr)
            {
                const auto s = session::getSlotState (*slot);
                stripes.push_back ({ clipColour (*slot->getClip()), s == session::SlotState::playing || s == session::SlotState::stopQueued });
                now << "/" << (int) stripes.back().colour.getARGB() << (stripes.back().playing ? "p" : "");
            }

        if (std::exchange (shown, now) != now || state.queued)
            repaint();
    }

    juce::String getHintAt (juce::Point<int> pos) override
    {
        if (stripes.empty())
            return pos.x < launchZone ? "Ferma il gruppo" : "In questa scena il gruppo non ha clip";

        return pos.x < launchZone ? "Lancia insieme le clip del gruppo" : "Le clip del gruppo in questa scena: il triangolo le lancia insieme";
    }

    void paint (juce::Graphics& g) override
    {
        const auto whole = getLocalBounds().toFloat();
        const bool over = isMouseOver() && getMouseXYRelative().x < launchZone;
        surface::well (g, whole, metrics::radius);
        auto r = whole;
        const auto zone = r.removeFromLeft ((float) launchZone);

        if (stripes.empty())
        {
            if (isMouseOver())
            {
                g.setColour (over ? colours::text : colours::textDim);
                g.fillRoundedRectangle (zone.withSizeKeepingCentre (7.0f, 7.0f), 1.0f);
            }
        }
        else
        {
            const auto live = theme::readable (juce::Colour (0xff4ade80));
            const bool blinkOff = state.queued && (juce::Time::getMillisecondCounter() / 250) % 2 != 0;
            icons::draw (g, icons::play(), zone.withSizeKeepingCentre (9.0f, 10.0f),
                         (state.playing ? live : over ? colours::text : colours::textMid).withMultipliedAlpha (blinkOff ? 0.35f : 1.0f));

            // Le tracce che non ci stanno si vedono comunque aprendo il gruppo
            auto area = r.withTrimmedLeft (4.0f).withTrimmedRight (8.0f).reduced (0.0f, 5.0f);
            const int rows = juce::jmin ((int) stripes.size(), juce::jmax (1, (int) (area.getHeight() / 5.0f)));
            const float gap = rows > 3 ? 1.0f : 2.0f, height = (area.getHeight() - gap * (float) juce::jmax (1, rows - 1)) / (float) juce::jmax (2, rows);

            for (int i = 0; i < rows; ++i)
            {
                const auto& s = stripes[(size_t) i];
                g.setColour (s.playing ? s.colour : colours::background.interpolatedWith (s.colour, theme::current() == theme::Kind::dark ? 0.62f : 0.72f));
                g.fillRoundedRectangle (area.removeFromTop (height), 3.0f);
                area.removeFromTop (gap);
            }

            if (state.queued)
                drawDashed (g, whole, colours::text);
        }

        if (isChosen())
        {
            g.setColour (colours::text);
            g.drawRoundedRectangle (whole.reduced (0.75f), metrics::radius, 1.5f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        view.selectSlot (group.get(), sceneIndex);

        if (e.x < launchZone && ! e.mods.isPopupMenu())
            launch();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.x >= launchZone)
            launch();
    }

    void mouseMove (const juce::MouseEvent&) override   { repaint(); }
    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

private:
    struct Stripe
    {
        juce::Colour colour;
        bool playing = false;
    };

    bool isChosen() const       { return view.getSelection() == group.get() && view.selectedScene == sceneIndex; }

    void launch()
    {
        if (stripes.empty())
            groups::stop (*group);
        else
            groups::launchScene (*group, sceneIndex);
    }

    SessionView& view;
    te::FolderTrack::Ptr group;
    const int sceneIndex;
    session::SceneState state;
    std::vector<Stripe> stripes;
    juce::String shown;
};

//==============================================================================
/** La colonna di una traccia o di un gruppo. */
class SessionView::TrackColumn final : public juce::Component,
                                       public juce::DragAndDropTarget,
                                       public HintProvider
{
public:
    TrackColumn (SessionView& v, te::Track& t)
        : view (v), track (&t), audio (dynamic_cast<te::AudioTrack*> (&t)), group (dynamic_cast<te::FolderTrack*> (&t))
    {
        const int numScenes = t.edit.getSceneList().getNumScenes();

        for (int i = 0; i < numScenes; ++i)
            slotArea.addAndMakeVisible (slots.add (group != nullptr ? static_cast<Slot*> (new GroupSlot (v, *group, i))
                                                                    : new SlotComponent (v, *audio, i)));

        slotArea.setInterceptsMouseClicks (false, true);
        addAndMakeVisible (slotArea);

        stopButton.setIconColour (colours::textDim);
        stopButton.setDrawsBackground (true);
        stopButton.onClick = [this] { group != nullptr ? groups::stop (*group) : session::stopTrack (*audio); };
        addAndMakeVisible (stopButton);

        volume.setSliderStyle (juce::Slider::LinearVertical);
        volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        volume.setRange (-60.0, 6.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.setColour (juce::Slider::trackColourId, colours::hover.brighter (0.15f));
        volume.onDragStart = [this] { track->edit.getUndoManager().beginNewTransaction ("Volume"); };
        volume.onValueChange = [this]
        {
            if (auto vp = chain::getFader (*track))
                vp->setVolumeDb ((float) volume.getValue());

            updateDbLabel();
        };
        addAndMakeVisible (volume);

        pan.slider.setRange (-1.0, 1.0, 0.01);
        pan.slider.setColour (juce::Slider::rotarySliderFillColourId, colours::textMid);
        pan.slider.setTooltip ("Pan: trascina, doppio clic per il centro");
        pan.slider.onReset = [this]
        {
            track->edit.getUndoManager().beginNewTransaction ("Pan");
            pan.slider.setValue (0.0, juce::sendNotificationSync);
        };
        pan.slider.onDragStart = [this] { track->edit.getUndoManager().beginNewTransaction ("Pan"); };
        pan.slider.onValueChange = [this]
        {
            if (auto vp = chain::getFader (*track))
                vp->setPan ((float) pan.slider.getValue());

            pan.repaint();
        };
        pan.valueText = [this]
        {
            const int amount = juce::roundToInt (pan.slider.getValue() * 100.0);
            return amount == 0 ? juce::String ("C") : juce::String (std::abs (amount)) + (amount < 0 ? " S" : " D");
        };
        addAndMakeVisible (pan);

        for (auto* b : { &muteButton, &soloButton })
        {
            b->setBaseColour (colours::panelLight);
            b->setClickingTogglesState (false);
            addAndMakeVisible (b);
        }

        muteButton.setTooltip (group != nullptr ? "Silenzia il gruppo" : "Silenzia la traccia");
        soloButton.setTooltip (group != nullptr ? "Ascolta solo questo gruppo" : "Ascolta solo questa traccia");
        muteButton.setOnColours (colours::warning, colours::ink);
        soloButton.setOnColours (colours::accent, colours::ink);
        muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); refresh(); };
        soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); refresh(); };

        armButton.setClickingTogglesState (false);
        armButton.onClick = [this]
        {
            if (auto rec = view.recorder; rec != nullptr && audio != nullptr)
            {
                rec->setArmed (*audio, ! recording::isExplicitlyArmed (*audio));
                refresh();
            }
        };
        addAndMakeVisible (armButton);

        addAndMakeVisible (dbReadout);

        addAndMakeVisible (meter);

        if (chain::canSend (t))
            for (auto r : chain::getReturnTracks (t.edit))
            {
                const int bus = *session::getReturnBus (*r);
                auto* knob = sends.add (new SendKnob (t, bus, r->getName()));
                midiui::mark (*knob, midimap::targets::send (t, bus));
                addAndMakeVisible (knob);
            }

        midiui::mark (muteButton, midimap::targets::mute (t));
        midiui::mark (soloButton, midimap::targets::solo (t));

        if (audio != nullptr)
            midiui::mark (armButton, midimap::targets::arm (*audio));

        midiui::mark (stopButton, midimap::targets::stop (t));

        if (auto vp = chain::getFader (t))
        {
            midiui::mark (volume, midimap::targets::parameter (*vp->volParam));
            midiui::mark (pan, midimap::targets::parameter (*vp->panParam));
        }

        if (auto lm = trackui::meterOf (t))
            meter.setMeasurer (&lm->measurer);

        refresh();
    }

    ~TrackColumn() override
    {
        meter.setMeasurer (nullptr);
    }

    te::Track& getTrack()           { return *track; }

    /** Allinea i controlli al modello (undo, automazioni, altre viste). */
    void refresh()
    {
        if (auto vp = chain::getFader (*track))
        {
            if (! volume.isMouseButtonDown())
                volume.setValue (vp->getVolumeDb(), juce::dontSendNotification);

            if (! pan.slider.isMouseButtonDown())
                pan.slider.setValue (vp->getPan(), juce::dontSendNotification);
        }

        // La spia accanto al nome dice che la traccia sta suonando, anche col mixer fuori vista
        if (const bool on = meter.getLevelDb() > -54.0f; std::exchange (sounding, on) != on)
            repaint (headerArea());

        for (auto* s : sends)
            s->refresh();

        muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
        soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);

        if (auto rec = view.recorder; rec != nullptr && audio != nullptr)
        {
            armButton.setState (recordingui::armStateOf (*rec, *audio));
            armButton.setTooltip (recordingui::armTooltip (*rec, *audio));
        }

        armButton.setVisible (view.recorder != nullptr && audio != nullptr && ! session::getReturnBus (*audio));      // ritorni e gruppi non si registrano
        const auto colour = trackColour (*track);
        pan.slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
        volume.setColour (juce::Slider::trackColourId, colour);
        updateDbLabel();
    }

    void refreshSlots()
    {
        for (auto* s : slots)
            s->refresh();

        monitored = audio != nullptr && guitar::isHeard (*audio);
        juce::String now;
        now << track->getName() << (int) trackColour (*track).getARGB() << (view.isChosen (*track) ? "s" : "-")
            << (freeze::isFrozen (*track) ? "f" : "-") << (monitored ? "m" : "-") << trackui::describe (*track) << (int) theme::current()
            << (group != nullptr && groups::isOpen (*group) ? "o" : "-") << (isMouseOver() && foldArea().contains (getMouseXYRelative()) ? "h" : "-");

        if (std::exchange (shownHeader, now) != now)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto header = headerArea().toFloat();
        const bool selected = view.isChosen (*track);

        const auto colour = trackColour (*track);

        trackui::drawHeader (g, header, colour, selected);

        auto text = header.withTrimmedBottom (4.0f).reduced (8.0f, 0.0f);

        if (group != nullptr)
        {
            groupui::drawFold (g, foldArea().toFloat(), *group, isMouseOver() && foldArea().contains (getMouseXYRelative()));
            text.setLeft ((float) foldArea().getRight());
        }

        trackui::drawTile (g, text.removeFromLeft (22.0f).withSizeKeepingCentre (22.0f, 22.0f), *track);
        text.removeFromLeft (7.0f);
        surface::led (g, text.removeFromRight (9.0f).getCentre(), 8.0f, colour, sounding);
        text.removeFromRight (5.0f);
        g.setColour (colours::text);
        g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
        if (freeze::isFrozen (*track))
        {
            freezeui::drawSnowflake (g, text.removeFromRight (20.0f).withSizeKeepingCentre (13.0f, 13.0f), freezeui::iceColour());
        }

        if (monitored)
            recordingui::drawMonitoring (g, text.removeFromRight (18.0f));

        g.drawText (track->getName(), text, juce::Justification::centredLeft, true);

        // Il colore della traccia nel canale sta sul cursore del fader
        surface::panel (g, mixerArea().toFloat());
        drawFaderScale (g, volume);
    }

    void resized() override
    {
        slotArea.setBounds (0, view.slotsTop(), getWidth(), view.slotsHeight());
        layoutSlots();
        stopButton.setBounds (getLocalBounds().withTop (slotArea.getBottom() + metrics::gap).removeFromTop (stopRowHeight)
                                              .withSizeKeepingCentre (32, stopRowHeight));

        auto mixer = mixerArea().reduced (8, 10);
        auto buttons = mixer.removeFromBottom (26);
        const int third = buttons.getWidth() / (group != nullptr ? 2 : 3);      // un gruppo non ha il pulsante per armarlo
        muteButton.setBounds (buttons.removeFromLeft (third).reduced (2, 0));
        soloButton.setBounds (buttons.removeFromLeft (third).reduced (2, 0));
        armButton.setBounds (buttons.reduced (2, 0));
        mixer.removeFromBottom (7);
        dbReadout.setBounds (mixer.removeFromBottom (20));
        mixer.removeFromBottom (6);

        // Mandate e pan in fila; il pan chiude l'ultima riga
        auto knobs = mixer.removeFromTop (view.knobsHeight());
        const int rows = view.knobsHeight() / knobRowHeight;
        const int shownSends = juce::jlimit (0, sends.size(), rows * knobsPerRow - 1);
        const int width = knobs.getWidth() / knobsPerRow;

        const auto cell = [&] (int index)
        {
            return juce::Rectangle<int> (knobs.getX() + (index % knobsPerRow) * width, knobs.getY() + (index / knobsPerRow) * knobRowHeight, width, knobRowHeight - 2);
        };

        for (int i = 0; i < sends.size(); ++i)
        {
            sends[i]->setVisible (i < shownSends);
            sends[i]->setBounds (cell (i));
        }

        if (rows > 0)
        {
            pan.setBounds (cell (sends.isEmpty() ? 1 : rows * knobsPerRow - 1));     // da solo sta nel mezzo
            mixer.removeFromTop (6);
        }
        else
        {
            // Mixer basso: fader a sinistra, manopole a destra. Niente sparisce del tutto, le altre mandate stanno nel menu della traccia
            auto side = mixer.removeFromRight (mixer.getWidth() - 62);
            const int sideRows = juce::jlimit (1, 2, side.getHeight() / (knobRowHeight - 4));
            const int shown = juce::jmin (sends.size(), 2 * sideRows - 1);
            const int usedRows = shown > 1 ? 2 : 1, height = juce::jmin (knobRowHeight - 2, side.getHeight() / usedRows);
            side = side.withSizeKeepingCentre (side.getWidth(), usedRows * height);

            for (int i = 0; i < shown; ++i)
            {
                sends[i]->setVisible (true);
                sends[i]->setBounds (side.getX() + (i % 2) * side.getWidth() / 2, side.getY() + (i / 2) * height, side.getWidth() / 2, height);
            }

            // Il pan chiude l'ultima riga, come sempre; da solo sta nel mezzo
            pan.setBounds (shown == 0 ? side : side.removeFromBottom (height).removeFromRight (side.getWidth() / 2));
        }

        placeFader (mixer, meter, volume);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! headerArea().contains (e.getPosition()))
            return;

        if (group != nullptr && foldArea().contains (e.getPosition()) && ! e.mods.isPopupMenu())
            return view.toggleGroup (*group);

        view.clickTrack (*track, e.mods);

        if (e.mods.isPopupMenu())
            showHeaderMenu();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (headerArea().contains (e.getPosition()) && ! (group != nullptr && foldArea().contains (e.getPosition())))
            rename();
    }

    // Un device lasciato in un punto qualsiasi della colonna va sulla traccia
    bool isInterestedInDragSource (const SourceDetails& d) override     { return DeviceDrag::from (d) != nullptr; }
    void itemDragEnter (const SourceDetails&) override                  { setDropTarget (true); }
    void itemDragExit (const SourceDetails&) override                   { setDropTarget (false); }

    void itemDropped (const SourceDetails& d) override
    {
        setDropTarget (false);
        view.selectTrack (track.get());
        view.status (DeviceDrag::from (d)->dropOn (*track));
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (dropTarget)
        {
            g.setColour (colours::accent.withAlpha (0.10f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
            g.setColour (colours::accent);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f, 2.0f);
        }
    }

    juce::String getHintAt (juce::Point<int> pos) override
    {
        if (group != nullptr && foldArea().contains (pos))
            return groups::isOpen (*group) ? "Chiudi il gruppo: resta solo la sua colonna" : "Apri il gruppo per vedere le sue tracce";

        if (headerArea().contains (pos) && group != nullptr)
            return juce::String::fromUTF8 ("Gruppo: i suoi effetti valgono per tutte le tracce dentro \xc2\xb7 doppio clic per rinominarlo \xc2\xb7 clic destro per il menu");

        if (headerArea().contains (pos))
            return juce::String::fromUTF8 ("Traccia: doppio clic per rinominarla \xc2\xb7 clic destro per colore, ingresso, congela \xc2\xb7 Ctrl+clic ne sceglie altre");

        return {};
    }

    void layoutSlots()
    {
        int y = -view.sceneScroll;

        for (auto* s : slots)
        {
            s->setBounds (0, y, getWidth(), view.slotHeight());
            y += view.slotHeight() + metrics::gap;
        }
    }

private:
    juce::Rectangle<int> headerArea() const     { return getLocalBounds().removeFromTop (headerHeight); }
    juce::Rectangle<int> foldArea() const       { return headerArea().withTrimmedBottom (4).withTrimmedLeft (4).removeFromLeft (groupui::foldWidth); }
    juce::Rectangle<int> mixerArea() const      { return getLocalBounds().removeFromBottom (view.mixerHeight()); }

    void updateDbLabel()
    {
        dbReadout.setText (dbText (volume.getValue()));
    }

    void setDropTarget (bool b)
    {
        dropTarget = b;
        repaint();
    }

    void rename()
    {
        showRenameBox (*this, headerArea().reduced (2), track->getName(), [t = track] (const juce::String& n)
        {
            t->edit.getUndoManager().beginNewTransaction (t->isAudioTrack() ? "Rinomina traccia" : "Rinomina gruppo");
            t->setName (n);
        });
    }

    void showHeaderMenu()
    {
        juce::PopupMenu m;
        juce::Component::SafePointer<TrackColumn> safe (this);
        te::Track::Ptr anyTrack (track);
        te::AudioTrack::Ptr t (audio);

        m.addItem ("Rinomina", [safe] { if (safe != nullptr) safe->rename(); });
        m.addSubMenu ("Colore", colourMenu ([anyTrack] (juce::Colour c)
        {
            anyTrack->edit.getUndoManager().beginNewTransaction (anyTrack->isAudioTrack() ? "Colore traccia" : "Colore gruppo");
            anyTrack->setColour (c);
        }));

        if (group != nullptr)
        {
            m.addSubMenu ("Aggiungi un ritorno", view.returnMenu());
            m.addSeparator();
            groupui::addGroupItems (m, *group, view.groupActions());
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
            return;
        }

        if (auto rec = view.recorder)
        {
            m.addSubMenu ("Ingresso", recordingui::inputMenu (*rec, *t, view.onManageInputs));
            m.addItem ("Arma per la registrazione", true, recording::isExplicitlyArmed (*t),
                       [t, r = juce::WeakReference<recording::Recorder> (rec)]
                       {
                           if (r != nullptr)
                               r->setArmed (*t, ! recording::isExplicitlyArmed (*t));
                       });
        }

        m.addSubMenu ("Aggiungi un ritorno", view.returnMenu());
        m.addSeparator();
        groupui::addTrackItems (m, *t, view.getChosenTracks(), view.groupActions());
        m.addSeparator();
        freezeui::addMenuItems (m, *t, [safe] (const juce::String& s)
        {
            if (safe != nullptr)
            {
                safe->repaint();
                safe->view.status (s);
            }
        });
        m.addSeparator();
        m.addItem ("Elimina traccia", [t] { session::deleteTrack (*t); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    SessionView& view;
    te::Track::Ptr track;
    te::AudioTrack* const audio;        ///< track, se e' una traccia
    te::FolderTrack* const group;       ///< track, se e' un gruppo
    juce::Component slotArea;       ///< ritaglia gli slot che scorrono
    juce::OwnedArray<Slot> slots;
    juce::OwnedArray<SendKnob> sends;
    MixerKnob pan { "Pan" };
    bool monitored = false;     ///< il suo ingresso si sta sentendo
    juce::String shownHeader;
    bool dropTarget = false, sounding = false;
    IconButton stopButton { "Ferma le clip della traccia", icons::stop() };
    juce::Slider volume;
    FlatButton muteButton { "M", 11.0f }, soloButton { "S", 11.0f };
    recordingui::ArmButton armButton;
    Readout dbReadout;
    LevelMeter meter;
};

//==============================================================================
class SessionView::SceneColumn final : public juce::Component,
                                      public juce::DragAndDropTarget,
                                      public HintProvider,
                                      public midiui::ZoneProvider,
                                      private te::TransportControl::Listener
{
public:
    explicit SceneColumn (SessionView& v) : view (v)
    {
        addSceneButton.setBaseColour (colours::panel);
        addSceneButton.setTooltip ("Aggiungi una scena");
        addSceneButton.onClick = [this]
        {
            if (view.edit != nullptr)
                session::addScene (*view.edit);
        };
        addAndMakeVisible (addSceneButton);

        stopAllButton.setBaseColour (colours::panel);
        stopAllButton.setTooltip ("Ferma tutte le clip");
        stopAllButton.onClick = [this]
        {
            if (view.edit != nullptr)
                session::stopAllClips (*view.edit);
        };
        addAndMakeVisible (stopAllButton);

        addReturnButton.setBaseColour (colours::panelLight);
        addReturnButton.setTooltip ("Aggiungi un ritorno: un effetto condiviso, con una mandata su ogni traccia");
        addReturnButton.onClick = [this]
        {
            if (view.edit != nullptr)
                view.returnMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addReturnButton));
        };
        addAndMakeVisible (addReturnButton);

        masterVolume.setSliderStyle (juce::Slider::LinearVertical);
        masterVolume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        masterVolume.setRange (-60.0, 6.0, 0.1);
        masterVolume.setSkewFactorFromMidPoint (-12.0);
        masterVolume.setDoubleClickReturnValue (true, 0.0);
        masterVolume.onDragStart = [this]
        {
            if (view.edit != nullptr)
                view.edit->getUndoManager().beginNewTransaction ("Volume master");
        };
        masterVolume.onValueChange = [this]
        {
            if (view.edit != nullptr)
                if (auto vp = view.edit->getMasterVolumePlugin())
                    vp->setVolumeDb ((float) masterVolume.getValue());

            updateLabel();
        };
        addAndMakeVisible (masterVolume);
        midiui::mark (masterVolume, midimap::targets::command ("master"));
        midiui::mark (stopAllButton, midimap::targets::command ("stopAll"));

        addAndMakeVisible (dbReadout);
        addAndMakeVisible (meter);
    }

    ~SceneColumn() override
    {
        listenTo (nullptr);
    }

    void refresh()
    {
        // Il misuratore del master vive nel contesto di riproduzione, che il motore
        // libera e ricrea (render del freeze, export): ci facciamo avvisare
        listenTo (view.edit);

        // Colori impostati a mano: si riprendono qui, cosi' seguono il tema
        masterVolume.setColour (juce::Slider::trackColourId, trackui::masterColour());

        if (view.edit == nullptr)
            return;

        if (auto vp = view.edit->getMasterVolumePlugin(); vp != nullptr && ! masterVolume.isMouseButtonDown())
            masterVolume.setValue (vp->getVolumeDb(), juce::dontSendNotification);

        // Il contesto di riproduzione puo' essere ricreato: ricollega il misuratore.
        auto context = view.edit->getTransport().getCurrentPlaybackContext();
        meter.setMeasurer (context != nullptr ? &context->masterLevels : nullptr);
        updateLabel();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
        g.drawText ("Scene", getLocalBounds().removeFromTop (headerHeight).reduced (8, 0), juce::Justification::centredLeft);

        if (view.edit != nullptr)
        {
            auto scenes = view.edit->getSceneList().getScenes();
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (listArea());

            for (int i = 0; i < scenes.size(); ++i)
            {
                auto r = sceneArea (i).toFloat();
                const auto whole = r;
                const bool over = hoverScene == i;
                const auto state = session::getSceneState (*view.edit, i);
                const auto live = juce::Colour (0xff4ade80);
                surface::raised (g, r, metrics::radius, over);

                icons::draw (g, icons::play(), r.removeFromLeft ((float) launchZone).withSizeKeepingCentre (9.0f, 10.0f),
                             state.playing ? theme::readable (live) : over ? colours::text : colours::textDim);

                juce::String side;

                if (state.queued)
                    side = "tra " + juce::String (juce::jmax (1, (int) std::ceil (state.beatsToLaunch)));
                else if (state.playing)
                    side = juce::String (state.currentBar) + " di " + juce::String (state.bars);
                else if (state.bars > 0)
                    side = juce::String (state.bars) + " batt.";

                r.removeFromRight (8.0f);

                if (side.isNotEmpty())
                {
                    g.setColour (state.playing || state.queued ? colours::text : colours::textDim);
                    g.setFont (fonts::mono (10.5f));
                    g.drawText (side, r.removeFromRight (50.0f), juce::Justification::centredRight, false);
                }

                g.setColour (colours::text);
                g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
                g.drawText (sceneName (*scenes[i], i), r.reduced (1.0f, 0.0f), juce::Justification::centredLeft, true);

                if (state.queued)
                    drawDashed (g, whole, colours::text);
                else if (state.playing)
                    surface::ring (g, whole, metrics::radius, live);
            }
        }

        const auto card = masterArea();
        surface::panel (g, card.toFloat());

        if (view.getSelection() != nullptr && view.getSelection()->isMasterTrack())
        {
            g.setColour (trackui::masterColour());
            g.drawRoundedRectangle (card.toFloat().reduced (1.0f), metrics::radius + 2.0f, 1.5f);
        }

        auto title = card.reduced (12, 8).removeFromTop (18);
        surface::led (g, title.removeFromRight (8).toFloat().getCentre(), 6.0f, juce::Colour (0xff3ecf74), meter.getLevelDb() > -54.0f);
        g.setColour (colours::text);
        g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
        g.drawText ("Master", title, juce::Justification::centredLeft);
        drawMasterDevices (g, title);
        drawFaderScale (g, masterVolume);

        if (dropTarget)
        {
            g.setColour (colours::accent.withAlpha (0.10f));
            g.fillRoundedRectangle (card.toFloat(), 8.0f);
            g.setColour (colours::accent);
            g.drawRoundedRectangle (card.toFloat().reduced (1.0f), 8.0f, 2.0f);
        }
    }

    void resized() override
    {
        addSceneButton.setBounds (getLocalBounds().removeFromTop (headerHeight).removeFromRight (28).withSizeKeepingCentre (28, 28));
        stopAllButton.setBounds (getLocalBounds().withTop (listArea().getBottom() + metrics::gap).removeFromTop (stopRowHeight));

        // Le stesse righe del mixer delle tracce: fader e valori restano allineati
        auto mixer = getLocalBounds().removeFromBottom (view.mixerHeight()).reduced (8, 10);
        addReturnButton.setBounds (mixer.removeFromBottom (26).reduced (2, 0));
        mixer.removeFromBottom (7);
        dbReadout.setBounds (mixer.removeFromBottom (20));
        mixer.removeFromBottom (6);
        mixer.removeFromTop (juce::jmax (20, view.knobsHeight()) + 6);

        placeFader (mixer, meter, masterVolume);
    }

    juce::String getHintAt (juce::Point<int> pos) override
    {
        if (masterArea().contains (pos))
            return "Master: clic per vedere i suoi effetti, che valgono per tutto il brano, o trascinane uno qui";

        return sceneAt (pos) >= 0 ? juce::String::fromUTF8 ("Clic: lancia la scena (Maiusc+Invio) \xc2\xb7 clic destro per rinominarla, inserirne o eliminarla")
                                  : juce::String();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int s = sceneAt (e.getPosition());

        if (s != hoverScene)
        {
            hoverScene = s;
            repaint();
        }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        view.scrollScenes (w.deltaY);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoverScene = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int index = sceneAt (e.getPosition());

        if (view.edit != nullptr && masterArea().contains (e.getPosition()))
            return view.selectTrack (view.edit->getMasterTrack());

        if (view.edit == nullptr || index < 0)
            return;

        if (e.mods.isPopupMenu())
            showMenu (index);
        else
            session::launchScene (*view.edit, index);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int index = sceneAt (e.getPosition()); index >= 0 && e.x > launchZone)
            rename (index);
    }

    // Un device lasciato sulla scheda del Master vale per tutto il brano; fuori da li' ne nasce una traccia
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return view.edit != nullptr && DeviceDrag::from (d) != nullptr && masterArea().contains (d.localPosition.toInt());
    }

    void itemDragEnter (const SourceDetails&) override      { setDropTarget (true); }
    void itemDragExit (const SourceDetails&) override       { setDropTarget (false); }

    void itemDropped (const SourceDetails& d) override
    {
        setDropTarget (false);

        if (auto master = view.edit->getMasterTrack())
        {
            view.selectTrack (master);
            view.status (DeviceDrag::from (d)->dropOn (*master));
        }
    }

private:
    juce::Rectangle<int> masterArea() const     { return getLocalBounds().removeFromBottom (view.mixerHeight()); }

    void setDropTarget (bool b)
    {
        dropTarget = b;
        repaint();
    }

    /** I device del Master sotto il titolo; quelli che non ci stanno si contano. */
    void drawMasterDevices (juce::Graphics& g, juce::Rectangle<int> title)
    {
        auto master = view.edit != nullptr ? view.edit->getMasterTrack() : nullptr;

        if (master == nullptr)
            return;

        const auto devices = chain::getDevices (*master);
        constexpr int rowHeight = 16;
        auto area = masterArea().reduced (12, 0).withTop (title.getBottom() + 1).withBottom (juce::jmin (meter.getY(), masterVolume.getY()) - 2);
        const int rows = area.getHeight() / rowHeight, shown = devices.size() <= rows ? devices.size() : rows - 1;
        g.setFont (fonts::ui (11.5f));

        if (shown <= 0 && ! devices.isEmpty())
        {
            g.setColour (colours::textMid);
            g.drawText (juce::String (devices.size()) + (devices.size() == 1 ? " effetto" : " effetti"), title.withTrimmedRight (14), juce::Justification::centredRight, false);
            return;
        }

        for (int i = 0; i < shown; ++i)
        {
            auto row = area.removeFromTop (rowHeight);
            surface::led (g, row.removeFromLeft (8).toFloat().getCentre(), 6.0f, colours::accent, devices[i]->isEnabled());
            g.setColour (devices[i]->isEnabled() ? colours::text : colours::textDim);
            g.drawText (names::of (*devices[i]), row.withTrimmedLeft (6), juce::Justification::centredLeft, true);
        }

        if (shown < devices.size())
        {
            const int more = devices.size() - shown;
            g.setColour (colours::textMid);
            g.drawText (more == 1 ? juce::String ("e un altro") : "e altri " + juce::String (more), area.removeFromTop (rowHeight).withTrimmedLeft (14), juce::Justification::centredLeft, false);
        }
    }

    juce::Rectangle<int> listArea() const       { return { 0, view.slotsTop(), getWidth(), view.slotsHeight() }; }

    std::vector<midiui::Zone> getMidiZones() override
    {
        std::vector<midiui::Zone> zones;

        if (view.edit != nullptr)
            for (int i = 0; i < view.edit->getSceneList().getNumScenes(); ++i)
                zones.push_back ({ sceneArea (i).getIntersection (listArea()), midimap::targets::scene (i) });

        return zones;
    }

    juce::Rectangle<int> sceneArea (int index) const
    {
        return { 0, view.slotsTop() - view.sceneScroll + index * (view.slotHeight() + metrics::gap), getWidth(), view.slotHeight() };
    }

    int sceneAt (juce::Point<int> p) const
    {
        if (view.edit == nullptr || ! listArea().contains (p))
            return -1;

        for (int i = 0; i < view.edit->getSceneList().getNumScenes(); ++i)
            if (sceneArea (i).contains (p))
                return i;

        return -1;
    }

    void rename (int index)
    {
        if (auto scene = view.edit->getSceneList().getScenes()[index])
            showRenameBox (*this, sceneArea (index).reduced (2), sceneName (*scene, index), [scene] (const juce::String& n)
            {
                scene->edit.getUndoManager().beginNewTransaction ("Rinomina scena");
                scene->name = n;
            });
    }

    void showMenu (int index)
    {
        auto& list = view.edit->getSceneList();
        juce::PopupMenu m;
        juce::Component::SafePointer<SceneColumn> safe (this);

        m.addItem ("Lancia", [&list, index] { session::launchScene (list.edit, index); });
        m.addItem ("Rinomina", [safe, index] { if (safe != nullptr) safe->rename (index); });
        m.addItem ("Inserisci scena sopra", [&list, index]
        {
            list.edit.getUndoManager().beginNewTransaction ("Inserisci scena");
            list.insertScene (index);
        });
        m.addSeparator();
        m.addItem ("Elimina scena", list.getNumScenes() > 1, false, [&list, index]
        {
            if (auto s = list.getScenes()[index])
            {
                list.edit.getUndoManager().beginNewTransaction ("Elimina scena");
                list.deleteScene (*s);
            }
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    void listenTo (te::Edit* e)
    {
        if (e == listenedEdit)
            return;

        // L'edit precedente e' ancora vivo: chi cambia progetto passa prima da nullptr
        meter.setMeasurer (nullptr);

        if (listenedEdit != nullptr)
            listenedEdit->getTransport().removeListener (this);

        listenedEdit = e;

        if (listenedEdit != nullptr)
            listenedEdit->getTransport().addListener (this);
    }

    void playbackContextChanged() override
    {
        // Il contesto vecchio (se c'era) e' gia' distrutto
        meter.forgetMeasurer();
    }

    void updateLabel()
    {
        dbReadout.setText (dbText (masterVolume.getValue()));
    }

    SessionView& view;
    int hoverScene = -1;
    bool dropTarget = false;
    FlatButton addSceneButton { "+", 15.0f };
    FlatButton stopAllButton { "Ferma tutte", 11.5f }, addReturnButton { "+ Ritorno", 11.5f };
    juce::Slider masterVolume;
    Readout dbReadout;
    LevelMeter meter;
    te::Edit* listenedEdit = nullptr;
};

//==============================================================================
class SessionView::Content final : public juce::Component,
                                   public juce::DragAndDropTarget
{
public:
    explicit Content (SessionView& v) : view (v)
    {
        addTrackButton.setBaseColour (colours::panel);
        addTrackButton.setTooltip ("Aggiungi una traccia (Ctrl+T)");
        addTrackButton.onClick = [this]
        {
            if (view.edit != nullptr)
                if (auto t = session::addTrack (*view.edit))
                    view.selectTrack (t);
        };
        addAndMakeVisible (addTrackButton);
    }

    void rebuild()
    {
        columns.clear();

        if (view.edit != nullptr)
            for (auto t : groups::getVisibleTracks (*view.edit))
                addAndMakeVisible (columns.add (new TrackColumn (view, *t)));

        updateSize();
    }

    void updateSize()
    {
        // Poche tracce si allargano a riempire, molte si stringono e poi scorrono
        const int room = view.viewport.getMaximumVisibleWidth() - padding - addTrackWidth;
        columnWidth = juce::jlimit (performance::minColumnWidth(), performance::maxColumnWidth(), room / juce::jmax (1, columns.size()) - columnGap);
        const int w = padding + columns.size() * (columnWidth + columnGap) + addTrackWidth;
        setSize (juce::jmax (w, view.viewport.getMaximumVisibleWidth()), juce::jmax (0, view.viewport.getHeight() - scrollBarSize));
        resized();
    }

    void refresh()
    {
        for (auto* c : columns)
        {
            c->refresh();
            c->refreshSlots();
        }
    }

    /** Dietro ai gruppi aperti: dalla loro colonna all'ultima delle tracce dentro. */
    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < columns.size(); ++i)
            if (auto group = dynamic_cast<te::FolderTrack*> (&columns[i]->getTrack()); group != nullptr && groups::isOpen (*group))
            {
                const int last = juce::jmin (columns.size() - 1, i + (int) groups::getTracks (*group).size());
                groupui::drawBand (g, columns[i]->getBounds().getUnion (columns[last]->getBounds()).expanded (columnGap / 2 - 1, 4).toFloat(), trackColour (*group));
            }
    }

    void layoutSlots()
    {
        for (auto* c : columns)
            c->layoutSlots();
    }

    void show (te::Track* t)
    {
        for (auto* c : columns)
            if (&c->getTrack() == t)
            {
                const auto shown = view.viewport.getViewArea();
                const auto b = c->getBounds();

                if (b.getX() < shown.getX() || b.getRight() > shown.getRight())
                    view.viewport.setViewPosition (b.getX() < shown.getX() ? b.getX() - padding : b.getRight() + padding - shown.getWidth(), 0);
            }
    }

    // Un device lasciato fuori dalle colonne fa nascere una traccia
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return view.edit != nullptr && DeviceDrag::from (d) != nullptr;
    }

    void itemDropped (const SourceDetails& d) override
    {
        if (auto t = session::addTrack (*view.edit))
        {
            view.status (DeviceDrag::from (d)->dropOn (*t, false));
            view.selectTrack (t);
        }
    }

    // In verticale scorrono gli slot, in orizzontale (Shift o rotella laterale) le tracce
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
            juce::Component::mouseWheelMove (e, w);
        else
            view.scrollScenes (w.deltaY);
    }

    void repaintTracks()
    {
        for (auto* c : columns)
            c->repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedLeft (padding).withTrimmedTop (padding).withTrimmedBottom (bottomPadding);

        for (auto* c : columns)
        {
            c->setBounds (r.removeFromLeft (columnWidth));
            r.removeFromLeft (columnGap);
        }

        addTrackButton.setBounds (r.removeFromLeft (36).removeFromTop (headerHeight));
    }

private:
    SessionView& view;
    static constexpr int addTrackWidth = 40;
    int columnWidth = performance::minColumnWidth();
    juce::OwnedArray<TrackColumn> columns;
    FlatButton addTrackButton { "+", 18.0f };
};

//==============================================================================
SessionView::SessionView()
{
    content = std::make_unique<Content> (*this);
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (false, true, false, true);
    viewport.setScrollBarThickness (scrollBarSize);
    addAndMakeVisible (viewport);

    scenes = std::make_unique<SceneColumn> (*this);
    addAndMakeVisible (*scenes);

    sceneScrollBar.setAutoHide (true);
    sceneScrollBar.addListener (this);
    addChildComponent (sceneScrollBar);
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

SessionView::~SessionView()
{
    stopTimer();
    sceneScrollBar.removeListener (this);
    scenes = nullptr;
    content = nullptr;
}

void SessionView::setEdit (te::Edit* e)
{
    edit = e;
    selectedTrackID = {};
    selectedScene = 0;
    sceneScroll = 0;
    rebuildIfNeeded (true);

    if (edit != nullptr)
        selectFirst();
}

void SessionView::setRecorder (recording::Recorder* r)
{
    recorder = r;
    content->refresh();
    scenes->refresh();
}

/** La prima che si vede: quelle di un gruppo chiuso no. */
void SessionView::selectFirst()
{
    const auto visible = groups::getVisibleTracks (*edit);
    selectTrack (visible.empty() ? nullptr : visible.front());
}

te::Track* SessionView::getSelection() const
{
    return edit != nullptr && selectedTrackID.isValid() ? te::findTrackForID (*edit, selectedTrackID) : nullptr;
}

te::AudioTrack* SessionView::getSelectedTrack() const       { return dynamic_cast<te::AudioTrack*> (getSelection()); }

void SessionView::selectTrack (te::Track* t)
{
    chosen.clear();

    if (t != nullptr)
        chosen.push_back (t->itemID);

    setSelection (t);
}

void SessionView::setSelection (te::Track* t)
{
    const auto id = t != nullptr ? t->itemID : te::EditItemID();
    content->repaintTracks();
    scenes->repaint();

    if (id == selectedTrackID && t != nullptr)
        return;

    selectedTrackID = id;

    if (onTrackSelected)
        onTrackSelected (t);
}

bool SessionView::isChosen (const te::Track& t) const
{
    return std::find (chosen.begin(), chosen.end(), t.itemID) != chosen.end();
}

std::vector<te::AudioTrack*> SessionView::getChosenTracks() const
{
    std::vector<te::AudioTrack*> tracks;

    if (edit != nullptr)
        for (auto t : te::getAudioTracks (*edit))
            if (isChosen (*t))
                tracks.push_back (t);

    return tracks;
}

void SessionView::clickTrack (te::Track& t, const juce::ModifierKeys& mods)
{
    // Il menu vale per tutte quelle scelte, se si apre su una di loro
    if (mods.isPopupMenu() && isChosen (t))
        return;

    auto anchor = getSelection();

    if (mods.isPopupMenu() || t.isMasterTrack() || anchor == nullptr || anchor->isMasterTrack() || ! (mods.isShiftDown() || mods.isCommandDown()))
        return selectTrack (&t);

    if (mods.isShiftDown())
    {
        // Da quella scelta per prima a questa, comprese quelle in mezzo
        const auto visible = groups::getVisibleTracks (*edit);
        auto from = std::find (visible.begin(), visible.end(), anchor), to = std::find (visible.begin(), visible.end(), &t);

        if (from == visible.end() || to == visible.end())
            return selectTrack (&t);

        if (to < from)
            std::swap (from, to);

        chosen.clear();
        std::for_each (from, to + 1, [this] (auto track) { chosen.push_back (track->itemID); });
        return setSelection (anchor);
    }

    if (! isChosen (t))
    {
        chosen.push_back (t.itemID);
        return setSelection (&t);
    }

    // L'ultima non si toglie: qualcosa resta sempre scelto
    if (chosen.size() > 1)
    {
        std::erase (chosen, t.itemID);
        setSelection (te::findTrackForID (*edit, chosen.back()));
    }
}

groupui::Actions SessionView::groupActions()
{
    juce::Component::SafePointer<SessionView> safe (this);
    return { [safe] (const juce::String& s) { if (safe != nullptr) safe->status (s); },
             [safe] (te::Track* t) { if (safe != nullptr) safe->selectTrack (t); } };
}

bool SessionView::groupChosenTracks()
{
    if (edit == nullptr || chosen.size() < 2)
        return false;

    const auto tracks = getChosenTracks();

    if (tracks.size() < chosen.size())
        status ("Un gruppo non ne contiene altri: scegli solo le tracce");
    else
        groupui::groupTracks (tracks, groupActions());

    return true;
}

bool SessionView::ungroupSelection()
{
    auto group = dynamic_cast<te::FolderTrack*> (getSelection());

    if (group != nullptr)
        groupui::ungroup (*group, groupActions());

    return group != nullptr;
}

void SessionView::toggleGroup (te::FolderTrack& group)
{
    groupui::toggleOpen (group);

    // Chiudendolo, la traccia scelta dentro non si vedrebbe piu'
    if (auto t = getSelection(); t != nullptr && ! groups::isOpen (group) && groups::getGroupOf (*t) == &group)
        selectTrack (&group);
}

void SessionView::selectSlot (te::Track* t, int sceneIndex)
{
    selectedScene = sceneIndex;
    selectTrack (t);
    content->refresh();
    grabKeyboardFocus();

    if (onClipSelected)
    {
        auto slot = getSelectedSlot();
        onClipSelected (slot != nullptr ? slot->getClip() : nullptr);
    }
}

te::ClipSlot* SessionView::getSelectedSlot() const
{
    if (auto t = getSelectedTrack())
        return session::getSlot (*t, selectedScene);

    return nullptr;
}

bool SessionView::canRecordInto (te::AudioTrack& track, te::ClipSlot& slot) const
{
    // Un ritorno puo' essere pronto perche' selezionato, ma non ha niente da registrare
    return recorder != nullptr && ! session::getReturnBus (track) && recorder->canRecordInto (slot);
}

void SessionView::triggerSlot (te::AudioTrack& track, te::ClipSlot& slot)
{
    if (freeze::isFrozen (track))
        return status (freezeui::frozenNotice (track));

    if (auto clip = slot.getClip())
        return session::launchClip (*clip);

    if (recorder != nullptr && recorder->getSlotRecordState (slot) == recording::Recorder::SlotRecordState::recording)
        return recorder->stopSlotRecording (slot);

    if (! canRecordInto (track, slot))
        return session::stopTrack (track);

    if (auto res = recorder->startSlotRecording (slot); res.failed() && onProblem != nullptr)
        onProblem (res.getErrorMessage());
    else
        status ("Registrazione su " + track.getName() + ": premi di nuovo per fermarla a tempo");
}

void SessionView::triggerSlot (te::AudioTrack& track, int sceneIndex)
{
    if (auto slot = session::getSlot (track, sceneIndex))
        triggerSlot (track, *slot);
}

void SessionView::launchSelectedScene (int direction)
{
    if (edit == nullptr || edit->getSceneList().getNumScenes() == 0)
        return;

    const int scene = juce::jlimit (0, edit->getSceneList().getNumScenes() - 1, selectedScene + direction);

    if (scene != selectedScene)
        selectSlot (getSelection(), scene);

    session::launchScene (*edit, scene);
    status ("Lanciata " + sceneName (*edit->getSceneList().getScenes()[scene], scene));
}

void SessionView::status (const juce::String& s)
{
    if (onStatus)
        onStatus (s);
}

void SessionView::rebuildIfNeeded (bool force)
{
    juce::String sig;

    if (edit != nullptr)
    {
        sig << edit->getSceneList().getNumScenes() << ":";

        for (auto track : groups::getVisibleTracks (*edit))
        {
            sig << track->itemID.toString() << ",";
            auto t = dynamic_cast<te::AudioTrack*> (track);

            if (t == nullptr)
                continue;

            sig << "/" << t->getClipSlotList().getClipSlots().size();

            if (auto bus = session::getReturnBus (*t))
                sig << "/" << session::busName (*bus) << t->getName();

            sig << ",";
        }
    }

    if (force || sig != gridSignature)
    {
        gridSignature = sig;
        numReturns = edit != nullptr ? (int) chain::getReturnTracks (*edit).size() : 0;
        content->rebuild();
        scenes->resized();
        scenes->refresh();
        updateSceneScroll();

        if (edit != nullptr && getSelection() == nullptr)
            selectFirst();

        std::erase_if (chosen, [this] (auto id) { return edit == nullptr || te::findTrackForID (*edit, id) == nullptr; });

        // Una traccia appena nata puo' essere fuori dalla parte visibile
        content->show (getSelection());
    }
}

void SessionView::timerCallback()
{
    rebuildIfNeeded();
    content->refresh();
    scenes->refresh();
    scenes->repaint();
}

void SessionView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void SessionView::resized()
{
    auto r = getLocalBounds();
    auto right = r.removeFromRight (padding + sceneColumnWidth);
    sceneScrollBar.setBounds (right.removeFromRight (padding).withTrimmedTop (padding + slotsTop())
                                   .withHeight (slotsHeight()).withSizeKeepingCentre (scrollBarSize, slotsHeight()));
    scenes->setBounds (right.withTrimmedTop (padding).withTrimmedBottom (bottomPadding + scrollBarSize));
    viewport.setBounds (r.withTrimmedRight (columnGap + 2));
    content->updateSize();
    updateSceneScroll();
}

//==============================================================================
int SessionView::spaceBesidesMixer() const
{
    return getHeight() - padding - bottomPadding - scrollBarSize - slotsTop() - 2 * metrics::gap - stopRowHeight;
}

int SessionView::slotHeight() const
{
    // Su uno schermo grande gli slot crescono un poco, invece di lasciare un vuoto sopra il mixer
    const int numScenes = edit != nullptr ? edit->getSceneList().getNumScenes() : 0, usual = performance::slotHeight();
    return numScenes == 0 ? usual : juce::jlimit (usual, usual + maxExtraSlotHeight, (spaceBesidesMixer() - maxMixerHeight) / numScenes - metrics::gap);
}

int SessionView::knobsHeight() const
{
    // Con poco spazio le righe di manopole lasciano il posto alle scene: pan e mandate passano accanto al fader
    int rows = (juce::jmin (numReturns, maxSends) + knobsPerRow) / knobsPerRow;

    while (rows > 0 && spaceBesidesMixer() - baseMixerHeight - rows * knobRowHeight < minSlotsHeight)
        --rows;

    return rows * knobRowHeight;
}

int SessionView::mixerHeight() const
{
    const int needed = knobsHeight() + (knobsHeight() > 0 ? baseMixerHeight
                                                          : juce::jlimit (smallMixerHeight, baseMixerHeight, spaceBesidesMixer() - minSlotsHeight));

    // Lo spazio che le scene non usano va ai fader
    const int numScenes = edit != nullptr ? edit->getSceneList().getNumScenes() : 0;
    const int spare = spaceBesidesMixer() - numScenes * (slotHeight() + metrics::gap);
    return juce::jlimit (needed, juce::jmax (needed, maxMixerHeight), spare);
}

juce::PopupMenu SessionView::returnMenu()
{
    juce::PopupMenu m;

    if (edit != nullptr)
        addReturnItems (m, *edit, [safe = juce::Component::SafePointer<SessionView> (this)] (te::AudioTrack& t)
        {
            if (safe != nullptr)
            {
                safe->selectTrack (&t);
                safe->status ("Ritorno " + session::busName (*session::getReturnBus (t)) + ": alza la mandata sulle tracce per sentirlo");
            }
        });

    return m;
}

int SessionView::slotsTop() const       { return headerHeight + metrics::gap; }

int SessionView::slotsHeight() const
{
    return juce::jmax (0, spaceBesidesMixer() - mixerHeight());
}

void SessionView::updateSceneScroll()
{
    const int numScenes = edit != nullptr ? edit->getSceneList().getNumScenes() : 0;
    const int total = juce::jmax (0, numScenes * (slotHeight() + metrics::gap) - metrics::gap);
    sceneScrollBar.setRangeLimits (0.0, juce::jmax (1, total), juce::dontSendNotification);
    setSceneScroll (juce::jlimit (0, juce::jmax (0, total - slotsHeight()), sceneScroll));
    sceneScrollBar.setVisible (total > slotsHeight() && slotsHeight() > 0);
}

void SessionView::setSceneScroll (int y)
{
    sceneScroll = y;
    sceneScrollBar.setCurrentRange (y, slotsHeight(), juce::dontSendNotification);
    content->layoutSlots();
    scenes->repaint();
}

void SessionView::scrollScenes (float wheelDelta)
{
    sceneScroll -= juce::roundToInt (wheelDelta * 160.0f);
    updateSceneScroll();
}

void SessionView::scrollBarMoved (juce::ScrollBar*, double start)
{
    if (juce::roundToInt (start) != sceneScroll)
        setSceneScroll (juce::roundToInt (start));
}

void SessionView::showSelection()
{
    const int step = slotHeight() + metrics::gap;
    const int top = selectedScene * step, bottom = top + slotHeight();

    if (top < sceneScroll)
        sceneScroll = top;
    else if (bottom > sceneScroll + slotsHeight())
        sceneScroll = bottom - slotsHeight();

    updateSceneScroll();
    content->show (getSelection());
}

bool SessionView::keyPressed (const juce::KeyPress& key)
{
    if (edit == nullptr)
        return false;

    // Le frecce passano anche dai gruppi, e dal Master si torna all'ultima colonna
    const auto tracks = groups::getVisibleTracks (*edit);
    const auto current = std::find (tracks.begin(), tracks.end(), getSelection());
    const int numScenes = edit->getSceneList().getNumScenes();

    if (key.isKeyCode (juce::KeyPress::returnKey))
    {
        if (key.getModifiers().isShiftDown())
            session::launchScene (*edit, selectedScene);
        else if (auto slot = getSelectedSlot())
            triggerSlot (*getSelectedTrack(), *slot);
        else if (auto group = dynamic_cast<te::FolderTrack*> (getSelection()))
            groups::launchScene (*group, selectedScene);

        return true;
    }

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (auto slot = getSelectedSlot(); slot != nullptr && slot->getClip() != nullptr)
        {
            edit->getUndoManager().beginNewTransaction ("Elimina clip");
            session::deleteClip (*slot);
        }

        return true;
    }

    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
    {
        selectSlot (getSelection(), juce::jlimit (0, juce::jmax (0, numScenes - 1),
                                                      selectedScene + (key == juce::KeyPress::upKey ? -1 : 1)));
        showSelection();
        return true;
    }

    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        if (tracks.empty())
            return true;

        const int next = juce::jlimit (0, (int) tracks.size() - 1, (int) std::distance (tracks.begin(), current) + (key == juce::KeyPress::leftKey ? -1 : 1));
        selectSlot (tracks[(size_t) next], selectedScene);
        showSelection();
        return true;
    }

    return false;
}

} // namespace sonora
