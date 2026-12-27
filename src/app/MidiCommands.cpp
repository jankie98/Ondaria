/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "MainComponent.h"
#include "session/GuitarRig.h"
#include "session/Chain.h"
#include "session/Session.h"

namespace te = tracktion;

/*  La parte di MainComponent che lega i controller MIDI all'app: i comandi generali che si possono
    associare e la modalita' "Associa MIDI". */
namespace sonora
{

void MainComponent::setUpMidiMapping()
{
    const auto trigger = [this] (const char* id, const juce::String& name, std::function<void()> fn)
    {
        midimap::Target t;
        t.name = name;
        t.fire = [this, fn = std::move (fn)] { if (edit != nullptr) fn(); };
        midiMap.addCommand (id, std::move (t));
    };

    const auto onOff = [this] (const char* id, const juce::String& name, std::function<bool()> isOn, std::function<void (bool)> setOn)
    {
        midimap::Target t;
        t.kind = midimap::Kind::onOff;
        t.name = name;
        t.isOn = [this, isOn = std::move (isOn)] { return edit != nullptr && isOn(); };
        t.setOn = [this, setOn = std::move (setOn)] (bool on) { if (edit != nullptr) setOn (on); };
        midiMap.addCommand (id, std::move (t));
    };

    const auto parameter = [this] (const char* id, const juce::String& name, std::function<te::AutomatableParameter::Ptr()> find)
    {
        midimap::Target t;
        t.kind = midimap::Kind::value;
        t.name = name;
        t.create = [this, find = std::move (find)]() -> te::AutomatableParameter::Ptr { return edit != nullptr ? find() : nullptr; };
        midiMap.addCommand (id, std::move (t));
    };

    // Trasporto e registrazione
    onOff ("play", "Riproduci / ferma", [this] { return edit->getTransport().isPlaying(); },
           [this] (bool on) { if (on != edit->getTransport().isPlaying()) togglePlay(); });
    trigger ("stop", "Stop", [this] { stopTransport (true); });
    trigger ("record", "Registra", [this] { toggleRecord(); });
    trigger ("capture", "Cattura quello che hai appena suonato", [this] { captureNow(); });
    onOff ("loop", "Loop", [this] { return edit->getTransport().looping.get(); }, [this] (bool on) { edit->getTransport().looping = on; });
    onOff ("metronome", "Metronomo", [this] { return edit->clickTrackEnabled.get(); }, [this] (bool on) { edit->clickTrackEnabled = on; });
    onOff ("automation", "Scrivi automazioni", [this] { return automation::isWriting (*edit); }, [this] (bool on) { automation::setWriting (*edit, on); });
    trigger ("tap", "Batti il tempo", [this] { topBar.tap(); });

    {
        // Da 60 a 180 battiti: su tutta la scala un gradino di manopola ne salterebbe otto
        constexpr double lowest = 60.0, highest = 180.0;
        const auto bpm = [this] { return edit != nullptr ? edit->tempoSequence.getTempos()[0]->getBpm() : lowest; };

        midimap::Target t;
        t.kind = midimap::Kind::value;
        t.name = "Tempo (da 60 a 180)";
        t.get = [bpm] { return (float) juce::jlimit (0.0, 1.0, (bpm() - lowest) / (highest - lowest)); };
        t.text = [bpm] { return juce::String (bpm(), 1) + " BPM"; };
        t.set = [this] (float v)
        {
            if (edit != nullptr)
                edit->tempoSequence.getTempos()[0]->setBpm (std::round (lowest + (highest - lowest) * v));
        };
        midiMap.addCommand ("tempo", std::move (t));
    }

    trigger ("undo", "Annulla", [this] { edit->undo(); });
    trigger ("redo", "Ripeti", [this] { edit->redo(); });

    // Mixer e clip
    parameter ("master", "Volume del master", [this]() -> te::AutomatableParameter::Ptr
    {
        auto vp = edit->getMasterVolumePlugin();
        return vp != nullptr ? vp->volParam : nullptr;
    });
    parameter ("trackVolume", "Volume della traccia scelta", [this]() -> te::AutomatableParameter::Ptr
    {
        auto t = sessionView.getSelection();
        auto vp = t != nullptr ? chain::getFader (*t) : nullptr;
        return vp != nullptr ? vp->volParam : nullptr;
    });
    onOff ("trackMute", "Muto della traccia scelta",
           [this] { auto t = sessionView.getSelection(); return t != nullptr && t->isMuted (false); },
           [this] (bool on) { if (auto t = sessionView.getSelection()) t->setMute (on); });
    onOff ("trackArm", "Arma la traccia scelta",
           [this] { auto t = sessionView.getSelectedTrack(); return t != nullptr && recording::isExplicitlyArmed (*t); },
           [this] (bool on) { if (auto t = sessionView.getSelectedTrack(); t != nullptr && recorder != nullptr) recorder->setArmed (*t, on); });
    trigger ("stopAll", "Ferma tutte le clip", [this] { session::stopAllClips (*edit); });
    trigger ("scene", "Lancia la scena scelta", [this] { sessionView.launchSelectedScene (0); });
    trigger ("nextScene", "Lancia la scena successiva", [this] { sessionView.launchSelectedScene (1); });
    trigger ("previousScene", "Lancia la scena precedente", [this] { sessionView.launchSelectedScene (-1); });

    // Guitar Studio: funziona anche quando e' aperta un'altra vista, dal vivo compreso
    trigger ("nextPreset", "Chitarra: preset successivo", [this] { guitarView.stepSound (1); });
    trigger ("previousPreset", "Chitarra: preset precedente", [this] { guitarView.stepSound (-1); });

    for (int i = 0; i < guitar::numVariants; ++i)
        trigger (("variant" + juce::String (i + 1)).toRawUTF8(), "Chitarra: variante " + juce::String::charToString ((juce::juce_wchar) ('A' + i)),
                 [this, i] { guitarView.chooseVariant (i); });

    for (int i = 0; i < 8; ++i)
        trigger (("preset" + juce::String (i + 1)).toRawUTF8(), "Chitarra: preset " + juce::String (i + 1), [this, i]
        {
            if (const auto& sounds = guitarView.getSounds(); i < (int) sounds.size())
                guitarView.chooseSound (guitar::Sound (sounds[(size_t) i]));
        });

    {
        midimap::Target t;
        t.name = "Looper: un pedale per tutto";
        t.fire = [this] { if (edit != nullptr) guitarView.pedalLooper (true); };
        t.release = [this] { if (edit != nullptr) guitarView.pedalLooper (false); };
        midiMap.addCommand ("looperPedal", std::move (t));
    }

    trigger ("looper", "Looper: registra, chiudi, aggiungi", [this] { guitarView.pressLooper(); });
    trigger ("looperStop", "Looper: ferma", [this] { if (auto l = guitarView.getLooper()) l->stop(); });
    trigger ("looperRemove", "Looper: togli l'ultimo strato", [this] { if (auto l = guitarView.getLooper()) l->removeLast(); });
    trigger ("looperClear", "Looper: svuota", [this] { if (auto l = guitarView.getLooper()) l->removeAll(); });

    trigger ("comparePlay", "Reamping: riascolta la presa", [this] { guitarView.playComparison(); });
    trigger ("compareNext", "Reamping: suono successivo", [this] { guitarView.stepVersion(); });

    trigger ("guitarMute", "Chitarra: muta e accorda", [this] { guitarView.toggleMute(); });
    trigger ("live", juce::String::fromUTF8 ("Chitarra: modalit\xc3\xa0 live"), [this]
    {
        if (! guitarView.isLive())
            setView (TopBar::View::guitar);

        guitarView.setLive (! guitarView.isLive());
    });

    trigger ("session", "Vista Session", [this] { setView (TopBar::View::session); });
    trigger ("arrangement", "Vista Arrangement", [this] { setView (TopBar::View::arrangement); });
    trigger ("guitar", "Vista Guitar Studio", [this] { setView (TopBar::View::guitar); });

    //==============================================================================
    midiMap.isArmed = [] (te::AudioTrack& t) { return recording::isExplicitlyArmed (t); };
    midiMap.onArm = [this] (te::AudioTrack& t, bool on) { if (recorder != nullptr) recorder->setArmed (t, on); };
    midiMap.onSlot = [this] (te::AudioTrack& t, int scene) { sessionView.triggerSlot (t, scene); };
    midiMap.onMessage = [this] (const juce::String& s) { status (s); };
    midiMap.onChanged = [this] { if (midiMapPanel.isVisible()) midiMapPanel.refresh(); };
    midiMap.onLearnt = [this] (const midimap::Binding& b)
    {
        const auto target = midiMap.find (b.target);
        status (b.source.getName() + " (" + b.source.device + ") associato: " + (target.has_value() ? target->name : juce::String()));

        if (midiMapPanel.isVisible())
            midiMapPanel.refresh (b.id);
    };

    midiMapPanel.onClose = [this] { setMidiMapping (false); };
    midiMapPanel.onShowMidiSettings = [this] { showAudioSettings (AudioSettingsPanel::Page::midi); };
    midiMapPanel.getControllers = [this]
    {
        juce::StringArray names;

        for (auto& d : engine.getDeviceManager().getMidiInDevices())
            if (d->isEnabled() && dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()) != nullptr)
                names.add (d->getName());

        return names;
    };
}

void MainComponent::setMidiMapping (bool on)
{
    if (on == midiMapPanel.isVisible() || (on && guitarView.isLive()))
        return;

    // Una colonna sola a destra; sul palco non c'e' posto per nessuna
    if (on)
    {
        manualPanel.dismiss();

        if (performance::enabled)
            togglePerformance();
    }
    else
    {
        midiMap.stopLearning();
    }

    midiMapPanel.setVisible (on);
    resized();
    midiMapOverlay.setActive (on);
    grabKeyboardFocus();
}

/** Dal menu di un comando si puo' chiedere un'associazione anche con la modalita' spenta: si accende. */
void MainComponent::updateMidiMapping()
{
    if (midiMap.getLearningTarget().isNotEmpty() && ! midiMapPanel.isVisible())
        setMidiMapping (true);
}

} // namespace sonora
