/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarLooperView.h"
#include "Dots.h"
#include "GuitarStage.h"
#include "MidiMapView.h"
#include "Surface.h"
#include "session/Arrangement.h"
#include "session/ParameterEdit.h"

namespace te = tracktion;

namespace sonora
{

using State = devices::LooperDevice::State;

namespace
{
    juce::String utf8 (const char* s)       { return juce::String::fromUTF8 (s); }

    juce::Colour layerColour (int index)
    {
        const juce::uint32 all[] = { 0xfff2a04a, 0xff3fcbe8, 0xffff8fa3, 0xffbd8cff };
        return juce::Colour (all[juce::jlimit (0, 3, index)]);
    }

    juce::Colour stateColour (State s)
    {
        switch (s)
        {
            case State::waiting:
            case State::recording:      return colours::record;
            case State::playing:        return colours::play;
            case State::overdubbing:    return colours::accent;
            case State::empty:
            case State::stopped:        break;
        }

        return colours::textMid;
    }

    double beatsPerBar (te::Edit& e)        { return arrangement::barLength (e).inBeats(); }

    juce::String barsText (int bars)        { return bars == 0 ? juce::String ("Libera") : bars == 1 ? juce::String ("1 battuta") : juce::String (bars) + " battute"; }
}

//==============================================================================
ParameterFader::ParameterFader (te::Plugin& p, te::AutomatableParameter::Ptr parameter, bool v)
    : keepAlive (&p), param (parameter), vertical (v)
{
}

ParameterFader::~ParameterFader()       { endGesture(); }

void ParameterFader::refresh()
{
    if (! juce::approximatelyEqual (shown, param->getCurrentNormalisedValue()))
        repaint();
}

void ParameterFader::paint (juce::Graphics& g)
{
    // Lo stesso fader del mixer
    shown = param->getCurrentNormalisedValue();
    const auto r = getLocalBounds().toFloat();

    if (vertical)
    {
        const auto area = r.reduced (2.0f, 0.0f);
        const float cap = 26.0f, y = juce::jmap (shown, area.getBottom() - cap * 0.5f - 3.0f, area.getY() + cap * 0.5f + 1.0f);
        surface::rail (g, area.withSizeKeepingCentre (8.0f, area.getHeight()), y, true);
        surface::faderCap (g, juce::Rectangle<float> (area.getWidth(), cap).withCentre ({ area.getCentreX(), y }), theme::fill (colour), true, dragging);
    }
    else
    {
        const float cap = 12.0f, x = juce::jmap (shown, r.getX() + cap * 0.5f, r.getRight() - cap * 0.5f);
        surface::rail (g, r.withSizeKeepingCentre (r.getWidth(), 5.0f), x, false, theme::fill (colour));
        surface::faderCap (g, juce::Rectangle<float> (cap, 20.0f).withCentre ({ x, r.getCentreY() }), theme::fill (colour), false, dragging || isMouseOver());
    }
}

void ParameterFader::mouseDown (const juce::MouseEvent&)
{
    param->getEdit().getUndoManager().beginNewTransaction (param->getParameterName());
    before = param->getCurrentExplicitValue();
    start = param->getCurrentNormalisedValue();
    dragging = true;
    param->parameterChangeGestureBegin();
}

void ParameterFader::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    const float moved = vertical ? -(float) e.getDistanceFromDragStartY() / (float) juce::jmax (1, getHeight() - 30)
                                 : (float) e.getDistanceFromDragStartX() / (float) juce::jmax (1, getWidth() - 12);
    param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, start + moved), juce::sendNotification);
    repaint();
}

void ParameterFader::mouseDoubleClick (const juce::MouseEvent&)
{
    if (const auto initial = param->getDefaultValue())
    {
        param->setParameter (*initial, juce::sendNotification);
        endGesture();
        repaint();
    }
}

void ParameterFader::endGesture()
{
    if (std::exchange (dragging, false))
    {
        param->parameterChangeGestureEnd();
        parameters::recordChange (*param, before);
    }
}

//==============================================================================
LoopRing::LoopRing() : juce::Button ("Looper")
{
    setWantsKeyboardFocus (false);
    midiui::mark (*this, midimap::targets::command ("looperPedal"));
}

void LoopRing::show (const devices::LooperDevice::Status& s, bool isFull)
{
    const float now = s.length > 0 && s.state != State::empty && s.state != State::waiting ? (float) ((double) s.position / (double) s.length) : 0.0f;

    if (s.state != state || isFull != full)
    {
        state = s.state;
        full = isFull;
        const char* tips[] = { "Registra il primo giro: decide quanto dura il loop",
                               "Sta per partire. Un clic annulla",
                               "Chiudi il giro: il loop comincia a suonare",
                               "Aggiungi uno strato: suona sopra al loop",
                               "Finisci lo strato: il loop continua a suonare",
                               "Fai ripartire il loop" };
        setTooltip (full && state == State::playing ? utf8 ("Gli strati sono gi\xc3\xa0 quattro: togline uno per aggiungerne") : utf8 (tips[(int) state]));
        repaint();
    }

    if (std::abs (now - turn) * (float) getWidth() > 0.3f)
    {
        turn = now;
        repaint();
    }
}

void LoopRing::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto all = getLocalBounds().toFloat();
    const float size = juce::jmin (all.getWidth(), all.getHeight()), thickness = size * 0.05f;
    const auto circle = all.withSizeKeepingCentre (size, size).reduced (thickness * 0.5f + 1.0f);
    const auto colour = stateColour (state);

    juce::Path track, done;
    track.addEllipse (circle);
    g.setColour (colours::hover);
    g.strokePath (track, juce::PathStrokeType (thickness));

    if (turn > 0.0f)
    {
        done.addCentredArc (circle.getCentreX(), circle.getCentreY(), circle.getWidth() * 0.5f, circle.getHeight() * 0.5f, 0.0f, 0.0f,
                            juce::MathConstants<float>::twoPi * juce::jmin (1.0f, turn), true);
        g.setColour (theme::fill (colour));
        g.strokePath (done, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    const auto inside = circle.reduced (size * 0.085f);
    surface::raised (g, inside, inside.getWidth() * 0.5f, over, down);

    const char* labels[] = { "Registra", "Annulla", "Chiudi", "Aggiungi", "Fatto", "Riparti" };
    const Icon symbols[] = { icons::record(), icons::close(), icons::loop(), icons::plus(), icons::check(), icons::play() };
    const auto index = (size_t) state;
    const bool blocked = full && state == State::playing;
    const float text = size * 0.105f, icon = size * 0.17f;
    auto words = inside.withSizeKeepingCentre (inside.getWidth() * 0.92f, icon + text * 1.7f);
    icons::draw (g, symbols[index], words.removeFromTop (icon).withSizeKeepingCentre (icon, icon),
                 state == State::empty ? colours::record : blocked ? colours::textDim : colour);
    g.setColour (blocked ? colours::textDim : colours::text);
    g.setFont (fonts::ui (juce::jmax (11.0f, text), fonts::Weight::semibold));
    g.drawText (blocked ? "Pieno" : labels[index], words.withTrimmedTop (text * 0.35f), juce::Justification::centred, false);
}

//==============================================================================
void LoopDisplay::show (const devices::LooperDevice::Status& s, double barBeats)
{
    const char* names[] = { "Vuoto", "Aspetto", "Registro", "Suona", "Aggiungo", "Fermo" };
    const juce::String newName (names[(int) s.state]);
    juce::String where;

    if (s.state == State::empty || s.state == State::waiting)
    {
        where = "-.-";
    }
    else if (s.beats > 0.0 && s.length > 0)
    {
        const int beat = (int) (s.beats * (double) s.position / (double) s.length + 1.0e-6);
        const int bar = juce::jmax (1, juce::roundToInt (barBeats));
        where = juce::String (beat / bar + 1) + "." + juce::String (beat % bar + 1);
    }
    else
    {
        where = juce::String (std::floor ((double) s.position / s.sampleRate * 10.0) / 10.0, 1);
    }

    if (newName != name || where != position)
    {
        name = newName;
        position = where;
        repaint();
    }

    colour = stateColour (s.state);
}

void LoopDisplay::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    surface::display (g, area, juce::jmin (12.0f, area.getHeight() * 0.22f));
    const float pitch = juce::jmin (5.0f, area.getHeight() / 15.0f);
    auto r = area.reduced (area.getHeight() * 0.3f, 0.0f);
    g.setColour (colours::displayText);
    const auto font = fonts::mono (juce::jmin (36.0f, area.getHeight() * 0.44f));
    g.setFont (font);
    g.drawText (position, r.removeFromRight (juce::GlyphArrangement::getStringWidth (font, "00.0") + 2.0f), juce::Justification::centredRight, false);
    dots::text (g, name, r, pitch, theme::lit (colour), juce::Justification::centredLeft, juce::Colour());
}

//==============================================================================
class LoopLanes::Number final : public juce::Button
{
public:
    explicit Number (int i) : juce::Button ("Strato " + juce::String (i + 1)), index (i) { setWantsKeyboardFocus (false); }

    void show (bool isMuted, bool isRecording)
    {
        if (std::exchange (muted, isMuted) != isMuted || std::exchange (recording, isRecording) != isRecording || getTooltip().isEmpty())
        {
            setTooltip (isRecording ? juce::String ("Strato in registrazione") : (isMuted ? "Riaccendi lo strato " : "Silenzia lo strato ") + juce::String (index + 1));
            repaint();
        }
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        const auto fill = theme::fill (recording ? colours::record : layerColour (index));
        surface::raised (g, r, 6.0f, over, down, muted ? juce::Colour() : fill);
        g.setColour (muted ? colours::textMid : theme::textOn (fill));
        g.setFont (fonts::ui (juce::jlimit (11.0f, 18.0f, r.getHeight() * 0.5f), fonts::Weight::semibold));
        g.drawText (juce::String (index + 1), r, juce::Justification::centred, false);
    }

private:
    const int index;
    bool muted = false, recording = false;
};

LoopLanes::LoopLanes()
{
    for (int i = 0; i < devices::LooperDevice::maxLayers; ++i)
    {
        auto n = std::make_unique<Number> (i);
        n->onClick = [this, i]
        {
            if (onMute != nullptr && i < (int) layers.size() && ! layers[(size_t) i].recording)
                onMute (i, ! layers[(size_t) i].muted);
        };
        addChildComponent (*n);
        numbers.push_back (std::move (n));
    }
}

LoopLanes::~LoopLanes() = default;

void LoopLanes::setLarge (bool b)       { large = b; resized(); }

void LoopLanes::refresh (devices::LooperDevice* l)
{
    const auto before = status;
    status = l != nullptr ? l->getStatus() : devices::LooperDevice::Status();
    auto now = l != nullptr ? l->getLayers() : std::vector<devices::LooperDevice::LayerInfo>();

    const bool changed = now.size() != layers.size() || before.state != status.state
                      || ! std::equal (now.begin(), now.end(), layers.begin(), [] (auto& a, auto& b) { return a.audio == b.audio && a.muted == b.muted && a.recording == b.recording; });
    layers = std::move (now);

    if (changed)
    {
        for (int i = 0; i < (int) numbers.size(); ++i)
        {
            const bool there = i < (int) layers.size();
            numbers[(size_t) i]->setVisible (there);

            if (there)
                numbers[(size_t) i]->show (layers[(size_t) i].muted, layers[(size_t) i].recording);
        }

        resized();
    }

    if (changed || status.position != before.position)
        repaint();
}

juce::Rectangle<int> LoopLanes::laneArea (int index) const
{
    const int count = juce::jmax (1, (int) layers.size()), space = large ? 8 : 4;
    const int height = juce::jmin (large ? 200 : 76, (getHeight() - (count - 1) * space) / count);
    return { 0, index * (height + space), getWidth(), height };
}

void LoopLanes::resized()
{
    for (int i = 0; i < (int) numbers.size(); ++i)
        numbers[(size_t) i]->setBounds (laneArea (i).withWidth (large ? 48 : 26));
}

double LoopLanes::visibleLength() const
{
    if (status.length > 0)
        return (double) status.length;

    // Un primo giro libero: la finestra raddoppia ogni volta che lo si riempie
    double window = 4.0 * status.sampleRate;

    while ((double) status.position > window)
        window *= 2.0;

    return window;
}

void LoopLanes::paint (juce::Graphics& g)
{
    if (layers.empty())
    {
        surface::display (g, getLocalBounds().toFloat(), 7.0f);
        g.setColour (colours::displayDim);
        g.setFont (fonts::ui (large ? 18.0f : 12.5f));
        g.drawFittedText ("Premi Registra e suona: il primo giro decide il loop", getLocalBounds().reduced (12, 4), juce::Justification::centred, 2);
        return;
    }

    const double length = visibleLength();
    const int left = (large ? 48 : 26) + 6;

    for (int i = 0; i < (int) layers.size(); ++i)
    {
        const auto& layer = layers[(size_t) i];
        const auto lane = laneArea (i).withTrimmedLeft (left).toFloat();
        surface::display (g, lane, 5.0f);

        const auto& peaks = layer.audio->peaks;
        const auto level = [&peaks, length] (float x0, float x1)
        {
            const auto chunk = (double) dsp::Looper::peakChunk;
            const auto from = (size_t) juce::jmax (0.0, (double) x0 * length / chunk);
            const auto to = juce::jmin (peaks.size(), juce::jmax (from + 1, (size_t) ((double) x1 * length / chunk)));
            float peak = 0.0f;

            for (auto k = from; k < to; ++k)
                peak = juce::jmax (peak, peaks[k].load (std::memory_order_relaxed));

            // Come in dB: una chitarra piano si vede lo stesso
            return peak > 0.0f ? juce::jlimit (0.0f, 1.0f, juce::Decibels::gainToDecibels (peak) / 42.0f + 1.0f) : 0.0f;
        };

        const auto colour = theme::lit (layer.recording ? colours::record : layerColour (i)).withMultipliedAlpha (layer.muted ? 0.3f : 1.0f);
        surface::wave (g, lane.reduced (5.0f, lane.getHeight() < 24.0f ? 1.0f : 3.0f), colour, level);
    }

    if (status.state != State::empty && status.state != State::waiting)
    {
        const auto all = laneArea (0).getUnion (laneArea ((int) layers.size() - 1)).withTrimmedLeft (left).toFloat().reduced (5.0f, 1.0f);
        g.setColour (colours::displayText);
        g.fillRect (all.getX() + all.getWidth() * (float) juce::jlimit (0.0, 1.0, (double) status.position / length) - 1.0f, all.getY(), 2.0f, all.getHeight());
    }
}

//==============================================================================
GuitarLooperBar::GuitarLooperBar (GuitarRemote& r)
    : remote (r), optionsButton ("Opzioni del looper", icons::settings())
{
    ring.onClick = [this] { remote.pressLooper(); };
    lanes.onMute = [this] (int layer, bool muted) { if (auto l = remote.getLooper()) l->setMuted (layer, muted); };

    stopButton.setIcon (icons::stop());
    stopButton.setTooltip ("Ferma il loop. Resta nel progetto, e riparte dall'inizio");
    stopButton.onClick = [this] { if (auto l = remote.getLooper()) l->stop(); };
    removeButton.setIcon (icons::undo());
    removeButton.setTooltip ("Toglie l'ultimo strato, anche mentre lo registri. Ctrl+Z lo riporta");
    removeButton.onClick = [this] { if (auto l = remote.getLooper()) l->removeLast(); };
    clearButton.setIcon (icons::trash());
    clearButton.setTooltip ("Butta il loop e ricomincia. Ctrl+Z lo riporta");
    clearButton.onClick = [this] { if (auto l = remote.getLooper()) l->removeAll(); };
    lengthButton.setTooltip ("Quanto dura il primo giro: libero, o un numero di battute");
    lengthButton.setIcon (icons::chevron (0));
    lengthButton.onClick = [this] { showLengthMenu(); };
    saveButton.setIcon (icons::save());
    saveButton.setTooltip ("Fa del loop una clip, da usare nel brano");
    saveButton.onClick = [this] { showSaveMenu(); };
    optionsButton.setDrawsBackground (true);
    optionsButton.onClick = [this] { if (onShowOptions) onShowOptions(); };

    midiui::mark (stopButton, midimap::targets::command ("looperStop"));
    midiui::mark (removeButton, midimap::targets::command ("looperRemove"));
    midiui::mark (clearButton, midimap::targets::command ("looperClear"));

    levelLabel.setText ("Volume", juce::dontSendNotification);
    levelLabel.setFont (fonts::ui (12.0f));
    levelLabel.setBorderSize ({});
    levelLabel.setInterceptsMouseClicks (false, false);

    for (auto* b : { &stopButton, &removeButton, &clearButton, &lengthButton, &saveButton })
        b->setBaseColour (colours::panelLight);

    for (auto c : std::initializer_list<juce::Component*> { &ring, &display, &lanes, &stopButton, &removeButton, &clearButton, &lengthButton, &saveButton, &optionsButton, &levelLabel })
        addAndMakeVisible (c);
}

GuitarLooperBar::~GuitarLooperBar() = default;

void GuitarLooperBar::trackChanged()
{
    level.reset();
    lanes.refresh (nullptr);
}

void GuitarLooperBar::refresh()
{
    auto track = remote.getGuitar();
    auto l = remote.getLooper();

    if (track == nullptr)
        return;

    if (l == nullptr)
    {
        level.reset();
    }
    else if (level == nullptr || level->getName() != l->itemID.toString())
    {
        level = std::make_unique<ParameterFader> (*l, &l->level, false);
        level->setName (l->itemID.toString());
        level->setTooltip ("Volume del loop. Doppio clic per tornare a 0 dB");
        midiui::mark (*level, midimap::targets::parameter (l->level));
        addAndMakeVisible (*level);
        resized();
    }

    const auto status = l != nullptr ? l->getStatus() : devices::LooperDevice::Status();
    const double bar = beatsPerBar (track->edit);
    lanes.refresh (l);
    const int layers = l != nullptr ? (int) l->getLayers().size() : 0;
    ring.show (status, layers >= devices::LooperDevice::maxLayers);
    display.show (status, bar);

    const bool some = status.state != State::empty;
    stopButton.setEnabled (some && status.state != State::stopped);
    removeButton.setEnabled (some);
    clearButton.setEnabled (some);
    lengthButton.setEnabled (! some);
    saveButton.setEnabled (l != nullptr && l->hasLoop());
    levelLabel.setColour (juce::Label::textColourId, colours::textMid);

    // Con un loop dentro si legge quanto dura lui, non quanto durerebbe il prossimo
    lengthButton.setButtonText (! some || status.length <= 0 ? barsText (l != nullptr ? l->getBars() : 4)
                                : status.beats > 0.0 ? barsText (juce::roundToInt (status.beats / bar))
                                                     : juce::String ((double) status.length / status.sampleRate, 1) + " s");

    if (level != nullptr)
        level->refresh();
}

void GuitarLooperBar::showLengthMenu()
{
    auto l = remote.getLooper (true);

    if (l == nullptr)
        return;

    juce::PopupMenu m;

    for (int bars : { 0, 1, 2, 4, 8 })
        m.addItem (bars == 0 ? juce::String ("Libera: decidi tu quando chiudere") : barsText (bars), true, l->getBars() == bars,
                   [this, safe = juce::Component::SafePointer (this), bars]
                   {
                       if (auto looper = safe != nullptr ? remote.getLooper() : nullptr)
                       {
                           looper->edit.getUndoManager().beginNewTransaction ("Lunghezza del loop");
                           looper->setBars (bars);
                       }
                   });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (lengthButton));
}

void GuitarLooperBar::showSaveMenu()
{
    juce::PopupMenu m;

    for (auto [name, dest] : { std::pair { "In uno slot della Session", capture::Destination::session },
                               std::pair { "Nell'Arrangement, dalla battuta della testina", capture::Destination::arrangement } })
        m.addItem (name, [this, safe = juce::Component::SafePointer (this), dest = dest] { if (safe != nullptr) remote.saveLoop (dest); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (saveButton));
}

void GuitarLooperBar::resized()
{
    auto r = getLocalBounds();
    const bool wide = r.getWidth() >= 900, tight = r.getWidth() < 700;
    ring.setBounds (r.removeFromLeft (r.getHeight()));
    r.removeFromLeft (12);
    auto top = r.removeFromTop (juce::jlimit (28, 34, r.getHeight() * 3 / 10));
    r.removeFromTop (6);
    lanes.setBounds (r);

    const auto fit = [&top, tight] (juce::Component& c, int width, bool fromRight = false)
    {
        c.setBounds ((fromRight ? top.removeFromRight (width) : top.removeFromLeft (width)).withSizeKeepingCentre (width, 28));
        fromRight ? top.removeFromRight (tight ? 4 : 6) : top.removeFromLeft (tight ? 4 : 6);
    };

    display.setBounds (top.removeFromLeft (tight ? 140 : 174));
    top.removeFromLeft (8);
    fit (stopButton, wide ? 78 : 32);
    fit (removeButton, wide ? 112 : 32);
    fit (clearButton, wide ? 82 : 32);
    fit (optionsButton, 30, true);
    fit (saveButton, wide ? 104 : 32, true);
    const int fader = juce::jlimit (50, 110, top.getWidth() - 110 - (wide ? 58 : 0));

    if (level != nullptr)
        fit (*level, fader, true);

    levelLabel.setVisible (wide && level != nullptr);

    if (wide)
        fit (levelLabel, 46, true);

    fit (lengthButton, 96, true);
}

//==============================================================================
LooperOptions::LooperOptions (GuitarRemote& r) : remote (r), closeButton ("Chiudi (Esc)", icons::close())
{
    using Device = devices::LooperDevice;
    setWantsKeyboardFocus (true);

    addRow ("Lunghezza", { "Libera", "1", "2", "4", "8" },
            [] (Device& l) { const int all[] = { 0, 1, 2, 4, 8 }; return (int) std::distance (std::begin (all), std::find (std::begin (all), std::end (all), l.getBars())); },
            [] (Device& l, int i) { const int all[] = { 0, 1, 2, 4, 8 }; l.setBars (all[i]); });
    addRow ("Si parte", { "Subito", "A battuta", "Appena suono" }, [] (Device& l) { return (int) l.getBegin(); },
            [] (Device& l, int i) { l.setBegin ((Device::Begin) i); });
    addRow ("Dopo il primo giro", { "Suona", "Aggiungi strati" }, [] (Device& l) { return l.keepsAdding() ? 1 : 0; },
            [] (Device& l, int i) { l.setKeepsAdding (i == 1); });
    addRow ("Il loop suona con", { "Suono registrato", "Preset di adesso" },
            [this] (Device&) { auto t = remote.getGuitar(); return t != nullptr ? (int) guitar::getLoopSource (*t) : 0; },
            [this] (Device&, int i)
            {
                if (auto t = remote.getGuitar())
                    if (const auto result = guitar::setLoopSource (*t, (guitar::LoopSource) i); result.failed())
                        remote.showMessage (result.getErrorMessage());
            });
    addRow (utf8 ("Un loop libero d\xc3\xa0 il tempo"), { "No", utf8 ("S\xc3\xac, se non ci sono clip") }, [] (Device& l) { return l.givesTempo() ? 1 : 0; },
            [] (Device& l, int i) { l.setGivesTempo (i == 1); });

    pedalButton.setBaseColour (colours::panelLight);
    pedalButton.setTooltip ("Un pedale o un pulsante MIDI che fa tutto da solo");
    pedalButton.onClick = [this]
    {
        juce::PopupMenu m;
        midiui::addMenuItems (m, midimap::targets::command ("looperPedal"));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pedalButton));
    };
    doneButton.setBaseColour (colours::accent);
    doneButton.setOnColours (colours::accent, colours::ink);
    doneButton.setToggleState (true, juce::dontSendNotification);
    doneButton.onClick = [this] { setVisible (false); };
    closeButton.onClick = [this] { setVisible (false); };

    for (auto c : std::initializer_list<juce::Component*> { &pedalButton, &doneButton, &closeButton })
        addAndMakeVisible (c);
}

void LooperOptions::addRow (const juce::String& name, const juce::StringArray& choices, std::function<int (devices::LooperDevice&)> get,
                            std::function<void (devices::LooperDevice&, int)> set)
{
    Row row;
    row.name = name;
    row.get = [this, get = std::move (get)] { auto l = remote.getLooper(); return l != nullptr ? get (*l) : -1; };

    for (int i = 0; i < choices.size(); ++i)
    {
        auto b = std::make_unique<FlatButton> (choices[i], 12.5f);
        b->setOnColours (colours::panelLight, colours::text);
        b->onClick = [this, i, set, name]
        {
            if (auto l = remote.getLooper())
            {
                l->edit.getUndoManager().beginNewTransaction ("Looper: " + name);
                set (*l, i);
                refresh();
            }
        };
        addAndMakeVisible (*b);
        row.choices.push_back (std::move (b));
    }

    rows.push_back (std::move (row));
}

void LooperOptions::show()
{
    refresh();
    setVisible (true);
    toFront (true);
}

void LooperOptions::refresh()
{
    for (auto& row : rows)
        for (int i = 0, on = row.get(); i < (int) row.choices.size(); ++i)
            row.choices[(size_t) i]->setToggleState (i == on, juce::dontSendNotification);
}

juce::Rectangle<int> LooperOptions::panelArea() const
{
    return getLocalBounds().withSizeKeepingCentre (juce::jmin (580, getWidth() - 20), juce::jmin (470, getHeight() - 20));
}

void LooperOptions::paint (juce::Graphics& g)
{
    surface::veil (g);
    const auto area = panelArea();
    surface::sheet (g, area.toFloat());
    g.setColour (colours::text);
    g.setFont (fonts::ui (17.0f, fonts::Weight::semibold));
    g.drawText ("Opzioni del looper", area.reduced (24, 18).withHeight (28), juce::Justification::centredLeft);

    for (auto& row : rows)
    {
        g.setFont (fonts::ui (13.0f));
        g.setColour (colours::textMid);
        g.drawText (row.name, row.area, juce::Justification::centredLeft, true);

        if (! row.choices.empty())
            surface::well (g, row.choices.front()->getBounds().getUnion (row.choices.back()->getBounds()).expanded (3).toFloat(), 8.0f);
    }

    auto r = pedalArea;
    g.setColour (colours::text);
    g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
    g.drawText ("Un pedale solo", r.removeFromTop (24), juce::Justification::centredLeft);

    for (auto [what, does] : { std::pair { "Un colpo", "Registra, chiudi, aggiungi, fatto" }, std::pair { "Due colpi", "Ferma" },
                               std::pair { "Tieni premuto", "Togli l'ultimo strato; da fermo, svuota" } })
    {
        auto line = r.removeFromTop (22);
        g.setFont (fonts::ui (13.0f));
        g.setColour (colours::textMid);
        g.drawText (what, line.removeFromLeft (172), juce::Justification::centredLeft);
        g.setColour (colours::text);
        g.drawText (does, line, juce::Justification::centredLeft, true);
    }
}

void LooperOptions::resized()
{
    auto r = panelArea().reduced (24, 18);
    closeButton.setBounds (r.withHeight (28).removeFromRight (28));
    r.removeFromTop (28 + 14);
    auto bottom = r.removeFromBottom (34);
    doneButton.setBounds (bottom.removeFromRight (90));
    pedalButton.setBounds (bottom.removeFromLeft (170));

    for (auto& row : rows)
    {
        auto line = r.removeFromTop (34);
        r.removeFromTop (8);
        row.area = line.removeFromLeft (172);
        line.reduce (3, 3);
        const int n = (int) row.choices.size();

        for (int i = 0; i < n; ++i)
            row.choices[(size_t) i]->setBounds (line.getX() + line.getWidth() * i / n, line.getY(), line.getWidth() / n - 2, line.getHeight());
    }

    r.removeFromTop (6);
    pedalArea = r;
}

void LooperOptions::mouseDown (const juce::MouseEvent& e)
{
    if (! panelArea().contains (e.getPosition()))
        setVisible (false);
}

bool LooperOptions::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey)
        return false;

    setVisible (false);
    return true;
}

} // namespace sonora
