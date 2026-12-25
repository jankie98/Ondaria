/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "SamplePreview.h"
#include "Dots.h"
#include "Settings.h"
#include "Surface.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora
{

namespace
{
    constexpr const char* autoKey = "ascoltoAutomatico";
    constexpr const char* syncKey = "ascoltoATempo";

    bool isMidi (const juce::File& f)       { return f.hasFileExtension (te::midiFileExtensions); }

    juce::String formatLength (double seconds)
    {
        return seconds < 60.0 ? juce::String (seconds, 1).replaceCharacter ('.', ',') + " s"
                              : juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2);
    }
}

SamplePreview::SamplePreview (te::Engine& e) : engine (e)
{
    playButton.setDrawsBackground (true);
    playButton.setTooltip ("Ascolta (Invio)");
    playButton.onClick = [this] { toggle(); };

    autoButton.setTooltip ("Ascolta un campione appena lo scegli");
    syncButton.setTooltip ("Ascolta al tempo del brano, se il campione ha un tempo");

    auto settings = openUiSettings (engine);

    for (auto [button, key] : { std::pair { &autoButton, autoKey }, { &syncButton, syncKey } })
    {
        button->setClickingTogglesState (true);
        button->setToggleState (settings == nullptr || settings->getBoolValue (key, true), juce::dontSendNotification);
        button->onClick = [this, b = button, k = key]
        {
            if (auto s = openUiSettings (engine))
            {
                s->setValue (k, b->getToggleState());
                s->saveIfNeeded();
            }

            // Il tempo si sente subito; spegnere l'ascolto automatico ferma quello in corso
            if (b == &syncButton && isPlaying())
                play();
            else if (b == &autoButton && ! b->getToggleState())
                stop();
        };
    }

    for (auto* b : { &playButton, &autoButton, &syncButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
}

SamplePreview::~SamplePreview()
{
    stop();
}

bool SamplePreview::isPlaying() const
{
    return preview != nullptr && preview->getTransport().isPlaying();
}

void SamplePreview::setFile (const juce::File& f)
{
    if (f != file)
    {
        stop();
        file = f;
        notes.clear();
        thumbnail.reset();

        if (isMidi (file))
        {
            loadNotes();
        }
        else
        {
            const te::AudioFile audio (engine, file);
            length = audio.getLength();
            thumbnail = std::make_unique<te::SmartThumbnail> (engine, audio, *this, nullptr);
        }

        repaint();
    }

    if (autoButton.getToggleState())
        play();
}

void SamplePreview::loadNotes()
{
    length = 0.0;
    juce::MidiFile midi;
    juce::FileInputStream in (file);

    if (! in.openedOk() || ! midi.readFrom (in))
        return;

    midi.convertTimestampTicksToSeconds();
    juce::MidiMessageSequence all;

    for (int i = 0; i < midi.getNumTracks(); ++i)
        all.addSequence (*midi.getTrack (i), 0.0);

    all.updateMatchedPairs();
    length = all.getEndTime();
    int lowest = 127, highest = 0;

    for (auto* e : all)
        if (e->message.isNoteOn())
        {
            lowest = juce::jmin (lowest, e->message.getNoteNumber());
            highest = juce::jmax (highest, e->message.getNoteNumber());
        }

    if (length <= 0.0)
        return;

    const auto range = (float) juce::jmax (6, highest - lowest + 1);

    for (auto* e : all)
        if (e->message.isNoteOn())
        {
            const auto start = e->message.getTimeStamp();
            const auto end = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : start + 0.1;
            notes.push_back ({ (float) (start / length), (float) (highest - e->message.getNoteNumber()) / range,
                               (float) ((end - start) / length), 1.0f / range });
        }
}

void SamplePreview::toggle()
{
    if (isPlaying())
        stop();
    else
        play();
}

void SamplePreview::stop()
{
    if (preview != nullptr)
        preview->getTransport().stop (false, true);

    preview.reset();
    stopTimer();
    playButton.setIcon (icons::play());
    playButton.setTooltip ("Ascolta (Invio)");
    repaint();
}

void SamplePreview::play()
{
    stop();

    auto* edit = getEdit != nullptr ? getEdit() : nullptr;

    // Mentre si registra non deve partire niente che finisca nei microfoni
    if (file == juce::File() || (edit != nullptr && edit->getTransport().isRecording()))
        return;

    if (! file.existsAsFile() || length <= 0.0)
    {
        if (onProblem != nullptr)
            onProblem ("Non riesco ad ascoltare \"" + file.getFileName() + "\"");

        return;
    }

    juce::ValueTree synth (te::IDs::PLUGIN);
    synth.setProperty (te::IDs::type, te::FourOscPlugin::xmlTypeName, nullptr);

    preview = te::Edit::createEditForPreviewingFile (engine, file, edit, syncButton.getToggleState(), false, nullptr,
                                                     synth, synth.createCopy());

    if (preview == nullptr)
        return;

    for (auto t : te::getAudioTracks (*preview))
        for (auto c : t->getClips())
            previewLength = c->getPosition().getLength();

    auto& transport = preview->getTransport();
    transport.looping = false;
    transport.setPosition (0_tp);
    transport.play (false);
    playButton.setIcon (icons::stop());
    playButton.setTooltip ("Ferma l'ascolto (Invio)");
    startTimerHz (30);
}

void SamplePreview::timerCallback()
{
    if (! isPlaying() || preview->getTransport().getPosition() >= te::toPosition (previewLength))
        stop();
    else
        repaint (display);
}

void SamplePreview::mouseDown (const juce::MouseEvent& e)
{
    if (display.contains (e.getPosition()))
        toggle();
}

juce::String SamplePreview::description() const
{
    if (file == juce::File())
        return {};

    if (length <= 0.0)
        return "Non leggibile";

    return formatLength (length);
}

void SamplePreview::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto bottom = r.removeFromBottom (28);
    playButton.setBounds (bottom.removeFromLeft (28));
    syncButton.setBounds (bottom.removeFromRight (26));
    bottom.removeFromRight (5);
    autoButton.setBounds (bottom.removeFromRight (26));
    r.removeFromBottom (7);
    display = r;
}

void SamplePreview::paint (juce::Graphics& g)
{
    surface::panel (g, getLocalBounds().toFloat());
    surface::display (g, display.toFloat(), 5.0f);

    const auto wave = display.toFloat().reduced (6.0f, 4.0f);
    const float played = isPlaying() && previewLength > 0_td
                            ? (float) (preview->getTransport().getPosition().inSeconds() / previewLength.inSeconds()) : -1.0f;

    if (file == juce::File())
    {
        g.setColour (colours::displayDim);
        g.setFont (fonts::ui (11.0f));
        g.drawText ("Scegli un campione per ascoltarlo", display, juce::Justification::centred, true);
    }
    else if (thumbnail != nullptr && length > 0.0)
    {
        dots::wave (g, wave, 3.0f, theme::lit (colours::accent), [this] (float x0, float x1)
        {
            float peak = 0.0f;

            for (int channel = 0; channel < juce::jmin (2, thumbnail->getNumChannels()); ++channel)
            {
                float low = 0.0f, high = 0.0f;
                thumbnail->getApproximateMinMax (x0 * length, x1 * length, channel, low, high);
                peak = juce::jmax (peak, -low, high);
            }

            return peak;
        }, played < 0.0f ? 1.0f : played);
    }
    else if (! notes.empty())
    {
        dots::background (g, wave, 3.0f);
        dots::Grid lit (g, wave, 3.0f), rest (g, wave, 3.0f);

        for (auto& n : notes)
        {
            const int column = juce::jlimit (0, juce::jmax (0, lit.columns - 1), (int) (n.getX() * (float) lit.columns));
            const int row = juce::jlimit (0, juce::jmax (0, lit.rows - 1), (int) (n.getY() * (float) lit.rows));
            const int width = juce::jlimit (1, lit.columns - column, juce::roundToInt (n.getWidth() * (float) lit.columns));
            (played < 0.0f || n.getX() <= played ? lit : rest).add (column, row, width);
        }

        rest.fill (theme::lit (colours::accent).withMultipliedAlpha (0.35f));
        lit.fill (theme::lit (colours::accent));
    }

    auto text = playButton.getBounds().withLeft (playButton.getRight() + 8).withRight (autoButton.getX() - 6);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (11.5f, fonts::Weight::medium));
    g.drawText (file.getFileNameWithoutExtension(), text.removeFromTop (15), juce::Justification::centredLeft, true);
    g.setColour (colours::textDim);
    g.setFont (fonts::mono (10.5f));
    g.drawText (description(), text, juce::Justification::centredLeft, true);
}

} // namespace sonora
