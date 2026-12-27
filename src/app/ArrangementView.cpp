/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "ArrangementView.h"

#include "Animation.h"
#include "AudioClipEditor.h"
#include "DeviceDrag.h"
#include "FreezeUI.h"
#include "NotePreview.h"
#include "RecordingUI.h"
#include "Surface.h"
#include "TrackUI.h"
#include "session/GuitarRig.h"
#include "session/Automation.h"
#include "session/Chain.h"
#include "session/Names.h"
#include "session/Session.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora
{

namespace
{
    constexpr int toolbarHeight = 40;
    constexpr int sectionsHeight = 24;
    constexpr int rulerHeight = 24;
    constexpr int headerWidth = 228;
    constexpr int masterHeight = 40;
    constexpr int groupIndent = 14;
    constexpr int laneGap = 6;
    constexpr int resizeEdge = 6;
    constexpr int clipTitleHeight = 20;
    constexpr int fadeHandleSize = 10;
    constexpr int padding = 16;
    constexpr int scrollBarSize = 8;
    constexpr double wheelPixels = 224.0;       // come le liste di JUCE
    constexpr int automationHeight = 52;
    constexpr int pointRadius = 4;
    constexpr int valueInset = 6;

    bool isOnFrozenTrack (te::Clip& c)
    {
        auto t = dynamic_cast<te::AudioTrack*> (c.getTrack());
        return t != nullptr && freeze::isFrozen (*t);
    }

    namespace au = sonora::automation;

    void addWithShortcut (juce::PopupMenu& m, const juce::String& name, const juce::String& shortcut, bool enabled, std::function<void()> action)
    {
        juce::PopupMenu::Item item (name);
        item.setEnabled (enabled);
        item.shortcutKeyDescription = shortcut;
        item.setAction (std::move (action));
        m.addItem (std::move (item));
    }

    juce::Colour colourOf (te::Clip& c)
    {
        auto col = c.getColour();

        if (! c.state.hasProperty (te::IDs::colour))
            if (auto t = c.getTrack())
                col = trackui::colourOf (*t);

        return col.isTransparent() ? colours::accent : col;
    }
}

//==============================================================================
/** Un comando della barra. Senza niente su cui agire e' spento ma si preme lo stesso:
    cosi' dice che cosa manca. */
class ArrangementView::CommandButton final : public juce::Button
{
public:
    CommandButton (Command c, Icon i) : juce::Button (commandName (c)), command (c), icon (std::move (i))
    {
        setTooltip (commandName (c) + " (" + commandShortcut (c) + ")");
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }

    int preferredWidth() const
    {
        return 38 + juce::GlyphArrangement::getStringWidthInt (font(), getName());
    }

    void setReady (bool b)
    {
        if (std::exchange (ready, b) != b)
            repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds();
        surface::raised (g, r.toFloat(), metrics::radius, over, down);
        const auto colour = ready ? colours::text : colours::textDim;
        r.removeFromLeft (10);
        icons::draw (g, icon, r.removeFromLeft (13).withSizeKeepingCentre (13, 13).toFloat(), ready ? colours::textMid : colours::textDim);
        g.setColour (colour);
        g.setFont (font());
        g.drawText (getName(), r.withTrimmedLeft (6), juce::Justification::centredLeft, false);
    }

    const Command command;

private:
    static juce::Font font()        { return fonts::ui (12.0f, fonts::Weight::medium); }

    Icon icon;
    bool ready = true;
};

juce::String ArrangementView::commandName (Command c)
{
    switch (c)
    {
        case Command::split:        return "Dividi";
        case Command::copy:         return "Copia";
        case Command::cut:          return "Taglia";
        case Command::paste:        return "Incolla";
        case Command::duplicate:    return "Duplica";
        case Command::join:         return "Unisci";
        case Command::mute:         return "Silenzia";
        case Command::remove:       return "Elimina";
        case Command::selectAll:    return "Seleziona tutto";
    }

    return {};
}

juce::String ArrangementView::commandShortcut (Command c)
{
    switch (c)
    {
        case Command::split:        return "Ctrl+E";
        case Command::copy:         return "Ctrl+C";
        case Command::cut:          return "Ctrl+X";
        case Command::paste:        return "Ctrl+V";
        case Command::duplicate:    return "Ctrl+D";
        case Command::join:         return "Ctrl+J";
        case Command::mute:         return "0";
        case Command::remove:       return "Canc";
        case Command::selectAll:    return "Ctrl+A";
    }

    return {};
}

//==============================================================================
ArrangementView::ArrangementView()
{
    backButton.setBaseColour (colours::panel);
    backButton.setOnColours (colours::warning, colours::ink);
    backButton.setTooltip ("Ferma le clip della session e torna a suonare la linea del tempo");
    backButton.onClick = [this]
    {
        if (edit != nullptr)
            arrangement::backToArrangement (*edit);
    };

    snapButton.setBaseColour (colours::panel);
    snapButton.onClick = [this] { showSnapMenu(); };

    for (auto* bar : { &timeBar, &tracksBar })
    {
        bar->setAutoHide (false);
        bar->addListener (this);
        addAndMakeVisible (bar);
    }

    fitButton.setBaseColour (colours::panel);
    fitButton.setTooltip ("Mostra tutto il brano");
    fitButton.onClick = [this] { fitToContent(); };

    addTrackButton.setBaseColour (colours::panel);
    addTrackButton.setTooltip ("Aggiungi una traccia (Ctrl+T)");
    addTrackButton.onClick = [this]
    {
        if (edit != nullptr)
            if (auto t = session::addTrack (*edit); t != nullptr && onTrackSelected)
                onTrackSelected (t);
    };

    addSectionButton.setBaseColour (colours::panel);
    addSectionButton.setTooltip ("Segna una sezione del brano (Intro, Strofa, Ritornello...) dalla testina");
    addSectionButton.onClick = [this]
    {
        if (edit != nullptr)
            addSection (edit->tempoSequence.toBeats (edit->getTransport().getPosition()));
    };

    for (auto* b : { &backButton, &snapButton, &fitButton, &addTrackButton, &addSectionButton })
        addAndMakeVisible (b);

    for (auto& [c, icon] : { std::pair { Command::split, icons::split() }, { Command::duplicate, icons::duplicate() },
                             { Command::copy, icons::copy() }, { Command::mute, icons::mute() }, { Command::paste, icons::paste() } })
    {
        auto b = std::make_unique<CommandButton> (c, icon);
        b->onClick = [this, command = c] { perform (command); };
        addChildComponent (*b);
        commandButtons.push_back (std::move (b));
    }

    moreButton.setDrawsBackground (true);
    moreButton.setTooltip ("Tutti i comandi sulle clip");
    moreButton.setWantsKeyboardFocus (false);
    moreButton.setMouseClickGrabsKeyboardFocus (false);
    moreButton.onClick = [this] { showCommandMenu(); };
    addAndMakeVisible (moreButton);

    meterArea.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (meterArea);

    playhead = std::make_unique<anim::PlayheadOverlay> (
        [this]() -> std::optional<int>
        {
            if (edit == nullptr)
                return std::nullopt;

            return xForBeat (edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats());
        },
        [this] { return edit != nullptr && edit->getTransport().isPlaying(); });
    addAndMakeVisible (*playhead);
    backButton.setVisible (false);

    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

ArrangementView::~ArrangementView()
{
    timeBar.removeListener (this);
    tracksBar.removeListener (this);
    stopTimer();
}

void ArrangementView::setEdit (te::Edit* e)
{
    edit = e;
    selectedClip = nullptr;
    selection.clear();
    dragged.clear();
    drag = Drag::none;
    thumbnails.clear();
    meters.clear();
    viewStart = 0.0;
    scrollY = 0;

    if (edit != nullptr)
        fitToContent();

    repaint();
}

void ArrangementView::fitToContent()
{
    if (edit == nullptr)
        return;

    if (lanesArea().getWidth() < 200)
    {
        needsFit = true;
        return;
    }

    needsFit = false;
    const auto end = arrangement::getEndOfContent (*edit, 16).inBeats();
    pixelsPerBeat = juce::jlimit (2.0, 400.0, (double) juce::jmax (100, lanesArea().getWidth() - 20) / end);
    viewStart = 0.0;
    updateScrollBars();
    updateMeters();
    repaint();
}

//==============================================================================
std::vector<te::Track*> ArrangementView::getRows() const
{
    return edit != nullptr ? groups::getVisibleTracks (*edit) : std::vector<te::Track*>();
}

juce::Array<te::AudioTrack*> ArrangementView::visibleTracks() const
{
    juce::Array<te::AudioTrack*> tracks;

    for (auto row : getRows())
        if (auto t = dynamic_cast<te::AudioTrack*> (row))
            tracks.add (t);

    return tracks;
}

int ArrangementView::rowOf (const te::Track* t) const
{
    const auto rows = getRows();
    const auto found = std::find (rows.begin(), rows.end(), t);
    return t != nullptr && found != rows.end() ? (int) std::distance (rows.begin(), found) : -1;
}

te::AudioTrack* ArrangementView::selectedTrack() const
{
    return getSelection != nullptr ? dynamic_cast<te::AudioTrack*> (getSelection()) : nullptr;
}

groupui::Actions ArrangementView::groupActions()
{
    juce::Component::SafePointer<ArrangementView> safe (this);
    return { [safe] (const juce::String& s) { if (safe != nullptr) safe->say (s); },
             [safe] (te::Track* t) { if (safe != nullptr && safe->onTrackSelected) safe->onTrackSelected (t); } };
}

void ArrangementView::toggleGroup (te::FolderTrack& group)
{
    groupui::toggleOpen (group);

    // Chiudendolo, la traccia scelta dentro non si vedrebbe piu'
    if (auto t = getSelection ? getSelection() : nullptr; t != nullptr && ! groups::isOpen (group) && groups::getGroupOf (*t) == &group && onTrackSelected)
        onTrackSelected (&group);

    updateScrollBars();
    updateMeters();
    repaint();
}

int ArrangementView::tracksHeight() const
{
    int total = 0;

    if (edit != nullptr)
        for (auto t : getRows())
            total += trackBlockHeight (*t);

    return total;
}

void ArrangementView::updateScrollBars()
{
    if (edit == nullptr || lanesArea().isEmpty())
        return;

    // Dopo l'ultima clip resta spazio per continuare il brano
    const double visible = lanesArea().getWidth() / pixelsPerBeat;
    const double bar = juce::jmax (1.0, arrangement::barLength (*edit).inBeats());
    const double end = juce::jmax (arrangement::getEndOfContent (*edit, 16).inBeats() + 8.0 * bar, viewStart + visible);
    timeBar.setRangeLimits (0.0, end, juce::dontSendNotification);
    timeBar.setCurrentRange (viewStart, visible, juce::dontSendNotification);
    timeBar.setSingleStepSize (bar);

    const int total = tracksHeight(), height = lanesArea().getHeight();
    scrollY = juce::jlimit (0, juce::jmax (0, total - height), scrollY);
    tracksBar.setVisible (total > height);
    tracksBar.setRangeLimits (0.0, juce::jmax (1, total), juce::dontSendNotification);
    tracksBar.setCurrentRange (scrollY, height, juce::dontSendNotification);
    tracksBar.setSingleStepSize (laneHeight);
}

void ArrangementView::scrollBarMoved (juce::ScrollBar* bar, double newStart)
{
    if (bar == &timeBar)
        scrollTime (newStart);
    else
        scrollY = juce::roundToInt (newStart);

    repaint();
}

void ArrangementView::scrollTime (double newStart)
{
    viewStart = juce::jmax (0.0, newStart);
    followPaused = true;
}

juce::Rectangle<int> ArrangementView::sectionsArea() const
{
    return getLocalBounds().reduced (padding, 0).withTrimmedTop (toolbarHeight).removeFromTop (sectionsHeight - 3)
                           .withTrimmedLeft (headerWidth + 6);
}

juce::Rectangle<int> ArrangementView::rulerArea() const
{
    return getLocalBounds().reduced (padding, 0).withTrimmedTop (toolbarHeight + sectionsHeight).removeFromTop (rulerHeight)
                           .withTrimmedLeft (headerWidth + 6);
}

juce::Rectangle<int> ArrangementView::lanesArea() const
{
    return getLocalBounds().reduced (padding, 0).withTrimmedTop (toolbarHeight + sectionsHeight + rulerHeight + 6)
                           .withTrimmedBottom (padding + masterHeight + 6)
                           .withTrimmedLeft (headerWidth + 6);
}

int ArrangementView::xForBeat (double beat) const      { return lanesArea().getX() + (int) std::round ((beat - viewStart) * pixelsPerBeat); }
double ArrangementView::beatForX (int x) const         { return viewStart + (x - lanesArea().getX()) / pixelsPerBeat; }

int ArrangementView::trackBlockHeight (const te::Track& t) const
{
    return laneHeight + laneGap + au::getShownLanes (t).size() * (automationHeight + laneGap);
}

int ArrangementView::laneTop (int index) const
{
    int y = lanesArea().getY() - scrollY;

    const auto rows = getRows();

    for (int i = 0; i < index && i < (int) rows.size(); ++i)
        y += trackBlockHeight (*rows[(size_t) i]);

    return y;
}

te::Track* ArrangementView::rowAtY (int y) const
{
    if (edit == nullptr || y < lanesArea().getY() || y >= lanesArea().getBottom())
        return nullptr;

    int top = laneTop (0);

    for (auto t : getRows())
    {
        if (y >= top && y < top + laneHeight)
            return t;

        top += trackBlockHeight (*t);
    }

    return nullptr;
}

te::AudioTrack* ArrangementView::trackAtY (int y) const     { return dynamic_cast<te::AudioTrack*> (rowAtY (y)); }

juce::Rectangle<int> ArrangementView::clipRect (te::Clip& c) const
{
    const int index = rowOf (c.getTrack());

    if (index < 0)
        return {};

    const int x1 = xForBeat (c.getStartBeat().inBeats());
    const int x2 = xForBeat (c.getEndBeat().inBeats());
    return { x1, laneTop (index) + 1, juce::jmax (4, x2 - x1), laneHeight - 2 };
}

te::Clip* ArrangementView::clipAt (juce::Point<int> p) const
{
    if (edit == nullptr || ! lanesArea().contains (p))
        return nullptr;

    if (auto t = trackAtY (p.y))
    {
        auto clips = arrangement::getClips (*t);

        for (int i = clips.size(); --i >= 0;)
            if (clipRect (*clips[i]).contains (p))
                return clips[i];
    }

    return nullptr;
}

//==============================================================================
std::vector<ArrangementView::AutomationLane> ArrangementView::automationLanes (te::Track& t, int trackIndex) const
{
    std::vector<AutomationLane> result;
    int y = laneTop (trackIndex) + laneHeight + laneGap;
    const auto lanes = lanesArea();

    for (auto& key : au::getShownLanes (t))
    {
        AutomationLane l;
        l.track = &t;
        l.key = key;
        l.param = au::findParameter (t, key);
        l.header = { padding, y, headerWidth, automationHeight };
        l.lane = { lanes.getX(), y, lanes.getWidth(), automationHeight };
        result.push_back (std::move (l));
        y += automationHeight + laneGap;
    }

    return result;
}

std::optional<ArrangementView::AutomationLane> ArrangementView::automationLaneAt (juce::Point<int> p) const
{
    if (edit == nullptr || p.y < lanesArea().getY())
        return std::nullopt;

    const auto rows = getRows();
    int top = lanesArea().getY() - scrollY;

    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto& row = *rows[(size_t) i];
        const int height = trackBlockHeight (row);

        if (p.y >= top + laneHeight && p.y < top + height)
            for (auto& l : automationLanes (row, i))
                if (p.y >= l.lane.getY() && p.y < l.lane.getBottom())
                    return l;

        top += height;
    }

    return std::nullopt;
}

int ArrangementView::xForTime (te::TimePosition t) const
{
    return xForBeat (edit->tempoSequence.toBeats (t).inBeats());
}

te::TimePosition ArrangementView::timeForX (int x, bool snapToGrid) const
{
    const double beat = juce::jmax (0.0, beatForX (x));
    return edit->tempoSequence.toTime (snapToGrid ? snap (beat) : te::BeatPosition::fromBeats (beat));
}

float ArrangementView::yForValue (juce::Rectangle<int> lane, float normalised) const
{
    const float h = (float) (lane.getHeight() - 2 * valueInset);
    return (float) (lane.getBottom() - valueInset) - normalised * h;
}

float ArrangementView::valueForY (juce::Rectangle<int> lane, int y) const
{
    const float h = (float) (lane.getHeight() - 2 * valueInset);
    return juce::jlimit (0.0f, 1.0f, ((float) (lane.getBottom() - valueInset) - (float) y) / h);
}

int ArrangementView::automationPointAt (const AutomationLane& l, juce::Point<int> p) const
{
    if (l.param == nullptr)
        return -1;

    auto& curve = l.param->getCurve();
    int best = -1;
    float bestDistance = (float) pointRadius + 4.0f;

    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        const juce::Point<float> pt ((float) xForTime (curve.getPointTime (i)),
                                     yForValue (l.lane, au::toNormalised (*l.param, curve.getPointValue (i))));
        const float d = pt.getDistanceFrom (p.toFloat());

        if (d < bestDistance)
        {
            best = i;
            bestDistance = d;
        }
    }

    return best;
}

juce::Rectangle<int> ArrangementView::hideButtonArea (const AutomationLane& l) const
{
    return { l.header.getRight() - 24, l.header.getY() + 6, 16, 16 };
}

juce::Rectangle<int> ArrangementView::masterRow() const
{
    return getLocalBounds().reduced (padding, 0).withTrimmedBottom (padding).removeFromBottom (masterHeight);
}

ArrangementView::HeaderParts ArrangementView::headerParts (int laneIndex) const
{
    HeaderParts p;
    p.all = { padding, laneTop (laneIndex), headerWidth, laneHeight };

    const auto rows = getRows();
    auto row = juce::isPositiveAndBelow (laneIndex, (int) rows.size()) ? rows[(size_t) laneIndex] : nullptr;
    const bool isGroup = row != nullptr && row->isFolderTrack();

    // Le tracce di un gruppo rientrano, volume e valori restano incolonnati
    if (row != nullptr && groups::getGroupOf (*row) != nullptr)
        p.all = p.all.withTrimmedLeft (groupIndent);

    auto r = p.all.withTrimmedLeft (12).withTrimmedRight (8);
    auto top = r.removeFromTop (r.getHeight() / 2).withTrimmedTop (4);

    if (isGroup)
    {
        top.setLeft (p.all.getX() + 4);
        p.fold = top.removeFromLeft (groupui::foldWidth);
    }

    p.automation = top.removeFromRight (22).withSizeKeepingCentre (22, 22);
    p.tile = top.removeFromLeft (20).withSizeKeepingCentre (20, 20);
    p.name = top.withTrimmedLeft (8);

    auto controls = r.withTrimmedBottom (10).withSizeKeepingCentre (r.getWidth(), 20);
    p.mute = controls.removeFromLeft (22);
    controls.removeFromLeft (4);
    p.solo = controls.removeFromLeft (22);
    controls.removeFromLeft (4);
    p.arm = isGroup ? juce::Rectangle<int>() : controls.removeFromLeft (22);
    controls.setLeft (juce::jmin (controls.getRight(), padding + 12 + 3 * 22 + 2 * 4 + 10 + (row != nullptr && groups::getGroupOf (*row) != nullptr ? groupIndent : 0)));
    p.db = controls.removeFromRight (40);
    p.volume = controls.withTrimmedRight (6);
    p.meter = p.volume.withY (p.volume.getBottom() + 1).withHeight (4);
    return p;
}

ArrangementView::HeaderParts ArrangementView::masterParts() const
{
    // Il fader del master sta sotto quelli delle tracce, incolonnato
    HeaderParts p;
    p.all = masterRow().withWidth (headerWidth);
    const auto track = headerParts (-1);        // una riga qualunque fuori dai gruppi
    p.name = p.all.withLeft (p.all.getX() + 12).withRight (track.volume.getX() - 8);
    p.volume = track.volume.withY (p.all.getCentreY() - 12);
    p.meter = p.volume.withY (p.volume.getBottom() + 1).withHeight (4);
    p.db = track.db.withY (p.volume.getY());
    return p;
}

void ArrangementView::drawVolume (juce::Graphics& g, const HeaderParts& p, te::VolumeAndPanPlugin* fader, juce::Colour colour)
{
    if (fader == nullptr)
        return;

    const double db = fader->getVolumeDb();
    const auto area = p.volume.toFloat();
    const auto bar = area.withSizeKeepingCentre (area.getWidth(), 5.0f);
    const float x = bar.getX() + bar.getWidth() * (float) trackui::positionForDb (db);
    const bool active = (drag == Drag::volume && dragVolume.get() == fader) || (isMouseOver() && p.volume.contains (getMouseXYRelative()));

    const float centre = juce::jlimit (bar.getX() + 5.5f, bar.getRight() - 5.5f, x);
    surface::rail (g, bar, centre, false);
    surface::faderCap (g, juce::Rectangle<float> (11.0f, 19.0f).withCentre ({ centre, bar.getCentreY() }), theme::fill (colour), false, active);

    g.setColour (colours::textMid);
    g.setFont (fonts::mono (11.0f));
    g.drawText (trackui::dbText (db), p.db, juce::Justification::centredRight, false);
}

void ArrangementView::setVolumeFromMouse (int x)
{
    if (dragVolume != nullptr && ! dragVolumeArea.isEmpty())
        dragVolume->setVolumeDb ((float) trackui::dbForPosition ((x - dragVolumeArea.getX()) / (double) dragVolumeArea.getWidth()));
}

void ArrangementView::drawHeader (juce::Graphics& g, te::Track& t, int laneIndex, bool selected)
{
    const auto p = headerParts (laneIndex);
    const auto header = p.all;
    const auto colour = trackui::colourOf (t);
    const auto mouse = getMouseXYRelative();
    const auto over = [&] (juce::Rectangle<int> r) { return isMouseOver() && r.contains (mouse); };

    trackui::drawHeader (g, header.toFloat(), colour, selected);
    trackui::drawTile (g, p.tile.toFloat(), t);

    auto audio = dynamic_cast<te::AudioTrack*> (&t);

    if (auto group = dynamic_cast<te::FolderTrack*> (&t))
        groupui::drawFold (g, p.fold.toFloat(), *group, over (p.fold));

    // Il nome ha la precedenza: ingresso o tipo prendono lo spazio che resta
    auto name = p.name;

    if (freeze::isFrozen (t))
        freezeui::drawSnowflake (g, name.removeFromRight (22).withSizeKeepingCentre (13, 13).toFloat(), freezeui::iceColour());

    if (audio != nullptr && guitar::isHeard (*audio))
        recordingui::drawMonitoring (g, name.removeFromRight (20).toFloat());

    const auto nameFont = fonts::ui (12.5f, fonts::Weight::medium), kindFont = fonts::ui (11.0f);
    const bool playsSession = audio != nullptr && audio->playSlotClips.get();
    const auto kind = playsSession ? juce::String ("session") : trackui::describe (t);
    const int nameWidth = juce::GlyphArrangement::getStringWidthInt (nameFont, t.getName()) + 4;
    const int kindWidth = juce::GlyphArrangement::getStringWidthInt (kindFont, kind) + 4;

    if (nameWidth + 8 + juce::jmin (kindWidth, 44) <= name.getWidth())
    {
        g.setColour (playsSession ? theme::readable (colours::warning) : colours::textMid);
        g.setFont (kindFont);
        g.drawText (kind, name.withTrimmedLeft (nameWidth + 8).withTrimmedRight (6), juce::Justification::centredRight, true);
    }

    g.setColour (colours::text);
    g.setFont (nameFont);
    g.drawText (t.getName(), name, juce::Justification::centredLeft, true);

    const auto toggle = [&] (juce::Rectangle<int> r, const juce::String& text, bool on, juce::Colour onColour)
    {
        surface::raised (g, r.toFloat(), 5.0f, over (r), false, on ? onColour : juce::Colour());
        g.setColour (on ? theme::textOn (onColour) : colours::textMid);
        g.setFont (fonts::ui (11.0f, fonts::Weight::semibold));
        g.drawText (text, r, juce::Justification::centred, false);
    };

    toggle (p.mute, "M", t.isMuted (false), colours::warning);
    toggle (p.solo, "S", t.isSolo (false), colours::accent);

    // Un ritorno non si registra
    if (recorder != nullptr && audio != nullptr && ! session::getReturnBus (*audio))
    {
        recordingui::drawArmButton (g, p.arm.toFloat(), recordingui::armStateOf (*recorder, *audio), over (p.arm));
    }

    drawVolume (g, p, chain::getFader (t), colour);

    // Pulsante delle corsie di automazione: acceso se la traccia ne mostra o ne ha
    const auto area = p.automation.toFloat();
    const bool lit = ! au::getShownLanes (t).isEmpty();

    if (over (p.automation) || lit)
    {
        g.setColour (lit ? colour.withAlpha (0.25f) : colours::hover);
        g.fillRoundedRectangle (area, 5.0f);
    }

    icons::draw (g, icons::automation(), area.reduced (4.0f),
                 lit ? theme::line (colour, 0.4f) : (au::hasAutomation (t) ? colours::textMid : colours::textDim));
}

/** Il master, sempre in fondo: volume e, sulla linea del tempo, dove finisce il brano. */
void ArrangementView::drawMaster (juce::Graphics& g)
{
    const auto p = masterParts();
    surface::panel (g, p.all.toFloat());

    if (auto t = getSelection ? getSelection() : nullptr; t != nullptr && t->isMasterTrack())
    {
        g.setColour (trackui::masterColour());
        g.drawRoundedRectangle (p.all.toFloat().reduced (1.0f), metrics::radius + 2.0f, 1.5f);
    }

    g.setColour (colours::text);
    g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
    g.drawText ("Master", p.name, juce::Justification::centredLeft, true);
    drawVolume (g, p, edit->getMasterVolumePlugin().get(), colours::textMid);

    drawOverview (g);
}

//==============================================================================
juce::Rectangle<int> ArrangementView::overviewArea() const      { return masterRow().withTrimmedLeft (headerWidth + 6); }
double ArrangementView::overviewLength() const                  { return juce::jmax (1.0, timeBar.getMaximumRangeLimit()); }

void ArrangementView::drawOverview (juce::Graphics& g)
{
    const auto all = overviewArea().toFloat();
    surface::well (g, all, 6.0f);
    const auto area = all.reduced (6.0f, 5.0f);
    juce::Array<te::AudioTrack*> tracks;

    for (auto t : te::getAudioTracks (*edit))
        if (! arrangement::getClips (*t).isEmpty())
            tracks.add (t);

    const double length = overviewLength();
    const auto xFor = [&] (double beat) { return area.getX() + area.getWidth() * (float) (beat / length); };

    // Una fila per ogni traccia con qualcosa dentro, finche' ci stanno
    const int rows = juce::jlimit (1, juce::jmax (1, (int) (area.getHeight() / 4.0f)), tracks.size());
    const float rowHeight = juce::jmin (7.0f, area.getHeight() / (float) rows), top = area.getCentreY() - rowHeight * (float) rows * 0.5f;

    for (int i = 0; i < tracks.size(); ++i)
    {
        const auto colour = theme::readable (trackui::colourOf (*tracks[i]));
        const int row = i * rows / juce::jmax (1, tracks.size());

        for (const bool muted : { true, false })
        {
            for (auto c : arrangement::getClips (*tracks[i]))
                if (c->isMuted() == muted)
                {
                    const float x = xFor (c->getStartBeat().inBeats());
                    g.setColour (colour.withMultipliedAlpha (muted ? 0.35f : 1.0f));
                    g.fillRect (x, top + rowHeight * (float) row, juce::jmax (1.0f, xFor (c->getEndBeat().inBeats()) - x - 1.0f), juce::jmax (1.0f, rowHeight - 1.0f));
                }
        }
    }

    for (auto& s : sections::getSections (*edit))
    {
        const float x = xFor (s.start.inBeats());
        g.setColour (theme::readable (s.colour));
        g.fillRect (x, all.getY() + 2.0f, juce::jmax (1.0f, juce::jmin (xFor (s.getEnd().inBeats()), area.getRight()) - x - 1.0f), 1.5f);
    }

    // Quello che si vede sopra, e la testina
    const double visible = lanesArea().getWidth() / pixelsPerBeat;
    const auto window = juce::Rectangle<float>::leftTopRightBottom (xFor (viewStart) - 3.0f, all.getY() + 1.0f, juce::jmin (area.getRight(), xFor (viewStart + visible)) + 3.0f, all.getBottom() - 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRoundedRectangle (window, 5.0f);
    g.setColour (colours::text.withAlpha (0.75f));
    g.drawRoundedRectangle (window.reduced (0.5f), 5.0f, 1.2f);
    g.fillRect (xFor (edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats()), all.getY() + 4.0f, 1.0f, all.getHeight() - 8.0f);
}

void ArrangementView::scrollToOverview (int x)
{
    const auto area = overviewArea().reduced (6, 0);
    const double beat = overviewLength() * juce::jlimit (0.0, 1.0, (double) (x - area.getX()) / juce::jmax (1, area.getWidth()));
    scrollTime (juce::jlimit (0.0, juce::jmax (0.0, overviewLength() - lanesArea().getWidth() / pixelsPerBeat), beat - lanesArea().getWidth() / pixelsPerBeat * 0.5));
    updateScrollBars();
    repaint();
}

//==============================================================================
juce::Rectangle<int> ArrangementView::sectionRect (const sections::Section& s) const
{
    const auto area = sectionsArea();
    return juce::Rectangle<int>::leftTopRightBottom (xForBeat (s.start.inBeats()), area.getY(), juce::jmax (xForBeat (s.start.inBeats()) + 3, xForBeat (s.getEnd().inBeats()) - 2), area.getBottom());
}

std::optional<sections::Section> ArrangementView::sectionAtX (int x) const
{
    for (auto& s : sections::getSections (*edit))
        if (x >= xForBeat (s.start.inBeats()) && x < xForBeat (s.getEnd().inBeats()))
            return s;

    return {};
}

void ArrangementView::drawSections (juce::Graphics& g)
{
    const auto area = sectionsArea();
    const auto all = sections::getSections (*edit);
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (area);

    if (all.empty())
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.0f));
        g.drawText ("Trascina qui per segnare una sezione: Intro, Strofa, Ritornello...", area.withTrimmedLeft (6), juce::Justification::centredLeft, true);
    }

    const auto position = edit->tempoSequence.toBeats (edit->getTransport().getPosition());
    const auto hovered = area.contains (getMouseXYRelative()) && drag == Drag::none ? sectionAtX (getMouseXYRelative().x) : std::nullopt;

    for (auto& s : all)
    {
        auto r = sectionRect (s);

        if (r.getRight() < area.getX() || r.getX() > area.getRight())
            continue;

        // Quella che suona e' piena, le altre velate
        const bool moving = drag == Drag::sectionMove && dragMoved && dragSection == s.id;
        const bool current = position >= s.start && position < s.getEnd();
        const auto colour = current ? s.colour : s.colour.interpolatedWith (colours::panel, 0.38f);
        surface::raised (g, r.toFloat(), 4.0f, hovered && hovered->id == s.id, false, colour.withMultipliedAlpha (moving ? 0.45f : 1.0f));

        // Il nome resta leggibile anche quando l'inizio e' fuori dalla vista
        r = r.withLeft (juce::jmax (r.getX(), area.getX())).reduced (7, 0);
        g.setColour (theme::textOn (colour).withMultipliedAlpha (moving ? 0.6f : 1.0f));
        g.setFont (fonts::ui (12.0f, fonts::Weight::semibold));
        g.drawText (s.name, r, juce::Justification::centredLeft, r.getWidth() > 24);
    }
}

/** La sezione che si sta trascinando, sopra a tutto, e il punto dove andra' a finire. */
void ArrangementView::drawDraggedSection (juce::Graphics& g)
{
    const auto s = drag == Drag::sectionMove && dragMoved ? sections::getSection (*edit, dragSection) : std::nullopt;

    if (! s)
        return;

    const auto area = sectionsArea(), lanes = lanesArea();
    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (juce::Rectangle<int>::leftTopRightBottom (area.getX(), area.getY(), area.getRight(), lanes.getBottom()));
    const float x = (float) xForBeat (dropPosition.inBeats());
    g.setColour (colours::text);
    g.fillRect (x - 1.0f, (float) area.getY(), 2.0f, (float) (lanes.getBottom() - area.getY()));
    const auto ghost = sectionRect (*s).withX (getMouseXYRelative().x - (dragStart.x - xForBeat (s->start.inBeats()))).toFloat();
    surface::raised (g, ghost, 4.0f, true, false, s->colour.withAlpha (0.85f));
    g.setColour (theme::textOn (s->colour));
    g.setFont (fonts::ui (12.0f, fonts::Weight::semibold));
    g.drawText (s->name, ghost.reduced (7.0f, 0.0f), juce::Justification::centredLeft, true);
}

void ArrangementView::addSection (te::BeatPosition at)
{
    const double bar = arrangement::barLength (*edit).inBeats();
    auto start = te::BeatPosition::fromBeats (std::floor (at.inBeats() / bar + 1.0e-6) * bar);

    // Dentro una sezione che c'e' gia': si va avanti fino al primo posto libero
    while (auto s = sections::getSectionAt (*edit, start))
        start = s->getEnd();

    edit->getUndoManager().beginNewTransaction ("Nuova sezione");

    if (const int id = sections::add (*edit, start, te::BeatDuration::fromBeats (8.0 * bar)))
        say (sections::getSection (*edit, id)->name + juce::String::fromUTF8 (" aggiunta: doppio clic per rinominarla \xc2\xb7 trascinala per spostare anche le sue clip"));

    repaint();
}

void ArrangementView::renameSection (int id)
{
    if (auto s = sections::getSection (*edit, id))
    {
        auto r = sectionRect (*s).getIntersection (sectionsArea());
        showRenameBox (*this, r.withWidth (juce::jmax (120, juce::jmin (220, r.getWidth()))).expanded (0, 2), s->name,
                       [this, safe = juce::Component::SafePointer (this), id] (const juce::String& name)
        {
            if (safe == nullptr || edit == nullptr)
                return;

            edit->getUndoManager().beginNewTransaction ("Rinomina sezione");
            sections::rename (*edit, id, name);
            repaint();
        });
    }
}

void ArrangementView::moveOrDuplicateSection (int id, std::optional<te::BeatPosition> newPosition)
{
    const auto s = sections::getSection (*edit, id);

    if (! s)
        return;

    edit->getUndoManager().beginNewTransaction (newPosition ? "Sposta sezione" : "Duplica sezione");
    const auto r = newPosition ? sections::moveWithContent (*edit, id, *newPosition) : sections::duplicateWithContent (*edit, id);
    say (r.failed() ? r.getErrorMessage() : s->name + (newPosition ? " spostata" : " ripetuta") + ", con le sue clip e automazioni");
    updateScrollBars();
    repaint();
}

void ArrangementView::showSectionMenu (int id)
{
    const auto s = sections::getSection (*edit, id);

    if (! s)
        return;

    juce::PopupMenu m, names;
    const auto run = [this, safe = juce::Component::SafePointer (this)] (std::function<void()> action)
    {
        return [this, safe, action = std::move (action)]
        {
            if (safe != nullptr && edit != nullptr)
            {
                action();
                repaint();
            }
        };
    };

    for (auto& [name, colour] : sections::getCommonNames())
        names.addItem (name, true, s->name == name, run ([this, id, n = name]
        {
            edit->getUndoManager().beginNewTransaction ("Rinomina sezione");
            sections::rename (*edit, id, n);
        }));

    names.addSeparator();
    names.addItem ("Altro nome...", run ([this, id] { renameSection (id); }));
    m.addSubMenu ("Nome", names);
    m.addSubMenu ("Colore", trackui::colourMenu ([this, id, safe = juce::Component::SafePointer (this)] (juce::Colour c)
    {
        if (safe == nullptr || edit == nullptr)
            return;

        edit->getUndoManager().beginNewTransaction ("Colore sezione");
        sections::setColour (*edit, id, c);
        repaint();
    }));
    m.addSeparator();
    m.addItem ("Suona in loop", run ([this, s]
    {
        auto& transport = edit->getTransport();
        transport.setLoopRange (edit->tempoSequence.toTime (te::BeatRange (s->start, s->getEnd())));
        transport.looping = true;

        if (! transport.isPlaying())
            transport.setPosition (transport.getLoopRange().getStart());
    }));
    m.addItem ("Duplica con le clip", run ([this, id] { moveOrDuplicateSection (id, std::nullopt); }));
    m.addSeparator();
    m.addItem ("Togli l'etichetta (le clip restano)", run ([this, id]
    {
        edit->getUndoManager().beginNewTransaction ("Togli sezione");
        sections::remove (*edit, id);
    }));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void ArrangementView::sectionMouseDown (const juce::MouseEvent& e)
{
    dragStart = e.getPosition();
    dragStartBeat = beatForX (e.x);
    const auto s = sectionAtX (e.x);

    if (! s)
    {
        if (! e.mods.isPopupMenu())
            drag = Drag::sectionNew;

        return;
    }

    if (e.mods.isPopupMenu())
        return showSectionMenu (s->id);

    dragSection = s->id;
    dropPosition = s->start;
    const auto r = sectionRect (*s);
    const int edge = juce::jmin (resizeEdge, r.getWidth() / 4);
    drag = e.x < r.getX() + edge ? Drag::sectionStart : e.x >= r.getRight() - edge ? Drag::sectionEnd : Drag::sectionMove;
}

void ArrangementView::sectionMouseDrag (const juce::MouseEvent& e)
{
    if (! dragMoved && e.getDistanceFromDragStart() < 4)
        return;

    const auto bar = arrangement::barLength (*edit);
    const auto at = snap (beatForX (e.x));

    if (drag == Drag::sectionNew)
    {
        // La sezione nasce col primo movimento, poi se ne trascina il bordo
        const auto start = te::BeatPosition::fromBeats (juce::jmax (0.0, std::floor (juce::jmin (dragStartBeat, beatForX (e.x)) / bar.inBeats()) * bar.inBeats()));
        edit->getUndoManager().beginNewTransaction ("Nuova sezione");
        dragSection = sections::add (*edit, start, bar);
        drag = dragSection == 0 ? Drag::none : beatForX (e.x) < dragStartBeat ? Drag::sectionStart : Drag::sectionEnd;
    }
    else if (drag == Drag::sectionMove)
    {
        dropPosition = sections::getDropPosition (*edit, dragSection, te::BeatPosition::fromBeats (juce::jmax (0.0, beatForX (e.x))));
    }
    else if (auto s = sections::getSection (*edit, dragSection))
    {
        if (! dragMoved)
            edit->getUndoManager().beginNewTransaction ("Bordi della sezione");

        const auto minLength = juce::jmin (bar, s->length);
        sections::setRange (*edit, dragSection, drag == Drag::sectionStart ? at : s->start, drag == Drag::sectionEnd ? at : s->getEnd(), minLength);
    }

    dragMoved = true;
    repaint();
}

void ArrangementView::sectionMouseUp()
{
    const auto s = sections::getSection (*edit, dragSection);

    if (drag != Drag::sectionMove || ! s)
        return;

    if (! dragMoved)
        edit->getTransport().setPosition (edit->tempoSequence.toTime (s->start));
    else if (dropPosition != s->start)
        moveOrDuplicateSection (dragSection, dropPosition);
}

void ArrangementView::drawAutomationLane (juce::Graphics& g, const AutomationLane& l, juce::Colour colour, bool selected)
{
    const auto mouse = getMouseXYRelative();
    const bool hover = isMouseOver() && l.lane.contains (mouse);

    // Intestazione: nome del parametro, valore attuale, chiudi
    surface::panel (g, l.header.toFloat());
    g.setColour (colour.withAlpha (0.55f));
    g.fillRect (l.header.getX() + 1, l.header.getY() + 6, 2, l.header.getHeight() - 12);

    auto text = l.header.reduced (12, 6).withTrimmedRight (22);
    g.setColour (l.param != nullptr ? colours::textMid : colours::textDim);
    g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
    g.drawText (l.param != nullptr ? au::displayName (*l.param) : juce::String ("Parametro non disponibile"),
                text.removeFromTop (16), juce::Justification::centredLeft, true);

    if (l.param != nullptr)
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::mono (10.5f));
        g.drawText (au::valueText (*l.param, l.param->getCurrentValue()), text.removeFromBottom (14),
                    juce::Justification::centredLeft, true);
    }

    const auto close = hideButtonArea (l).toFloat();
    const bool closeHover = isMouseOver() && close.expanded (3.0f).contains (mouse.toFloat());
    g.setColour (closeHover ? colours::text : colours::textDim);
    g.drawLine (close.getX() + 4.0f, close.getY() + 4.0f, close.getRight() - 4.0f, close.getBottom() - 4.0f, 1.3f);
    g.drawLine (close.getRight() - 4.0f, close.getY() + 4.0f, close.getX() + 4.0f, close.getBottom() - 4.0f, 1.3f);

    // Corsia
    surface::well (g, l.lane.toFloat());

    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (l.lane.getIntersection (lanesArea()));
    drawGrid (g, l.lane.withTrimmedBottom (1));

    if (l.param == nullptr)
        return;

    // Riferimenti a meta' e agli estremi
    g.setColour (colours::divider.withAlpha (0.6f));
    g.fillRect (l.lane.getX(), juce::roundToInt (yForValue (l.lane, 0.5f)), l.lane.getWidth(), 1);

    auto& curve = l.param->getCurve();
    const int numPoints = curve.getNumPoints();

    if (numPoints == 0)
    {
        const float y = yForValue (l.lane, au::normalisedValueAt (*l.param, {}));
        g.setColour (colour.withAlpha (0.35f));
        g.drawHorizontalLine (juce::roundToInt (y), (float) l.lane.getX(), (float) l.lane.getRight());
        g.setColour (colours::textDim.withAlpha (hover ? 0.9f : 0.5f));
        g.setFont (fonts::ui (11.0f));
        g.drawText ("Clic per aggiungere un punto", l.lane.reduced (10, 4), juce::Justification::topLeft);
        return;
    }

    // La curva, campionata ogni due pixel (segue anche i tratti curvati)
    juce::Path line, fill;
    const int x1 = l.lane.getX(), x2 = l.lane.getRight();

    for (int x = x1; x <= x2 + 1; x += 2)
    {
        const auto t = timeForX (x, false);
        const float y = yForValue (l.lane, au::normalisedValueAt (*l.param, t));

        if (x == x1)
        {
            line.startNewSubPath ((float) x, y);
            fill.startNewSubPath ((float) x, (float) l.lane.getBottom());
        }
        else
        {
            line.lineTo ((float) x, y);
        }

        fill.lineTo ((float) x, y);
    }

    fill.lineTo ((float) x2 + 1.0f, (float) l.lane.getBottom());
    fill.closeSubPath();

    g.setColour (colour.withAlpha (selected ? 0.16f : 0.1f));
    g.fillPath (fill);
    g.setColour (theme::line (colour, 0.2f));
    g.strokePath (line, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const int hovered = hover ? automationPointAt (l, mouse) : -1;
    const bool dragging = drag == Drag::point && dragParam == l.param;

    for (int i = 0; i < numPoints; ++i)
    {
        const float x = (float) xForTime (curve.getPointTime (i));

        if (x < (float) x1 - 10.0f || x > (float) x2 + 10.0f)
            continue;

        const float y = yForValue (l.lane, au::toNormalised (*l.param, curve.getPointValue (i)));
        const bool active = i == hovered || (dragging && i == dragPoint);
        const float r = active ? (float) pointRadius + 1.5f : (float) pointRadius;
        g.setColour (colours::background);
        g.fillEllipse (x - r - 1.5f, y - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f);
        g.setColour (active ? colours::text : theme::line (colour, 0.4f));
        g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);

        // Valore accanto al punto che si sta trascinando o indicando
        if (active)
        {
            const auto label = au::valueText (*l.param, curve.getPointValue (i));
            g.setFont (fonts::mono (10.5f));
            const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 10;
            auto box = juce::Rectangle<float> (x + 8.0f, y - 9.0f, (float) w, 16.0f);

            if (box.getRight() > (float) x2)
                box.setX (x - 8.0f - (float) w);

            box.setY (juce::jlimit ((float) l.lane.getY() + 1.0f, (float) l.lane.getBottom() - 17.0f, box.getY()));
            g.setColour (colours::panelLight);
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (colours::text);
            g.drawText (label, box, juce::Justification::centred);
        }
    }
}

juce::PopupMenu ArrangementView::automationMenu (te::Track& track)
{
    juce::PopupMenu m;
    te::Track::Ptr t (&track);
    juce::Component::SafePointer<ArrangementView> safe (this);
    auto refresh = [safe] { if (safe != nullptr) safe->repaint(); };

    auto addParam = [&] (juce::PopupMenu& menu, const au::ParameterInfo& info, const juce::String& label)
    {
        const bool shown = au::isLaneShown (track, info.key);
        // Un pallino accanto ai parametri che hanno gia' dei punti
        const auto text = au::hasAutomation (*info.param) ? label + juce::String (juce::CharPointer_UTF8 ("  \xe2\x80\xa2")) : label;
        menu.addItem (text, true, shown, [t, key = info.key, shown, refresh]
        {
            au::setLaneShown (*t, key, ! shown);
            refresh();
        });
    };

    // Il mixer in cima, poi un sottomenu per ogni device
    std::vector<std::pair<juce::String, juce::PopupMenu>> devices;

    for (auto& info : au::getParameters (track))
    {
        auto plugin = info.param->getPlugin();

        if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) != nullptr)
        {
            addParam (m, info, info.param->getParameterName());
            continue;
        }

        const auto owner = plugin != nullptr ? names::of (*plugin) : juce::String ("Altro");

        if (devices.empty() || devices.back().first != owner)
            devices.push_back ({ owner, {} });

        addParam (devices.back().second, info, info.param->getParameterName());
    }

    if (! devices.empty())
    {
        m.addSeparator();

        for (auto& [name, sub] : devices)
            m.addSubMenu (name, sub);
    }

    m.addSeparator();
    m.addItem ("Mostra quelli con automazione", au::hasAutomation (track), false, [t, refresh]
    {
        au::showAutomatedLanes (*t);
        refresh();
    });
    m.addItem ("Nascondi tutte le corsie", ! au::getShownLanes (track).isEmpty(), false, [t, refresh]
    {
        au::hideAllLanes (*t);
        refresh();
    });
    return m;
}

void ArrangementView::showLaneMenu (const AutomationLane& l, int pointIndex)
{
    juce::PopupMenu m;
    te::Track::Ptr t (l.track);
    auto param = l.param;
    const auto key = l.key;
    juce::Component::SafePointer<ArrangementView> safe (this);
    auto refresh = [safe] { if (safe != nullptr) safe->repaint(); };

    if (param != nullptr)
    {
        if (pointIndex >= 0)
        {
            m.addItem ("Elimina il punto", [param, pointIndex, refresh]
            {
                param->getEdit().getUndoManager().beginNewTransaction ("Elimina punto");
                au::removePoint (*param, pointIndex);
                refresh();
            });

            if (pointIndex < param->getCurve().getNumPoints() - 1)
                m.addItem ("Raddrizza il tratto", std::abs (param->getCurve().getPointCurve (pointIndex)) > 1.0e-4f, false,
                           [param, pointIndex, refresh]
                {
                    param->getEdit().getUndoManager().beginNewTransaction ("Raddrizza tratto");
                    au::setCurve (*param, pointIndex, 0.0f);
                    refresh();
                });

            m.addSeparator();
        }

        m.addItem ("Cancella tutta l'automazione", au::hasAutomation (*param), false, [param, refresh]
        {
            param->getEdit().getUndoManager().beginNewTransaction ("Cancella automazione");
            au::clear (*param);
            refresh();
        });
    }

    m.addItem ("Nascondi la corsia", [t, key, refresh]
    {
        au::setLaneShown (*t, key, false);
        refresh();
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

te::BeatPosition ArrangementView::snap (double beat) const
{
    const double step = gridBeats();
    return te::BeatPosition::fromBeats (juce::jmax (0.0, std::round (beat / step) * step));
}

te::SmartThumbnail* ArrangementView::getThumbnail (te::WaveAudioClip& c)
{
    auto& thumb = thumbnails[c.itemID];

    if (thumb == nullptr)
        thumb = std::make_unique<te::SmartThumbnail> (c.edit.engine, te::AudioFile (c.edit.engine, c.getOriginalFile()), *this, &c.edit);

    return thumb.get();
}

//==============================================================================
void ArrangementView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    if (edit == nullptr)
        return;

    updateSnapButton();

    if (commandText.isNotEmpty())
    {
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawText (commandText, commandLabel, juce::Justification::centredLeft, true);
    }

    auto& ts = edit->tempoSequence;
    const auto lanes = lanesArea();
    const auto ruler = rulerArea();
    const auto rows = getRows();

    drawSections (g);

    // Righello con le battute e il loop
    surface::well (g, ruler.toFloat(), 4.0f);

    auto& transport = edit->getTransport();
    const auto loop = ts.toBeats (transport.getLoopRange());

    if (loop.getLength() > 0_bd)
    {
        const int lx1 = xForBeat (loop.getStart().inBeats()), lx2 = xForBeat (loop.getEnd().inBeats());
        auto loopRect = juce::Rectangle<int>::leftTopRightBottom (juce::jmax (lx1, ruler.getX()), ruler.getY(),
                                                                  juce::jmin (lx2, ruler.getRight()), ruler.getBottom());
        const auto loopColour = transport.looping.get() ? theme::fill (colours::accent) : colours::textDim;
        g.setColour (loopColour.withAlpha (0.10f));
        g.fillRoundedRectangle (loopRect.toFloat(), 6.0f);
        g.setColour (loopColour);
        g.fillRoundedRectangle (loopRect.removeFromTop (3).toFloat(), 1.5f);
    }

    drawRulerMarks (g, ruler);

    // Sotto l'ultima traccia la griglia continua sullo sfondo
    {
        const int end = rows.empty() ? lanes.getY() : laneTop ((int) rows.size()) + 1;

        if (end < lanes.getBottom())
            drawGrid (g, lanes.withTop (juce::jmax (lanes.getY(), end)));
    }

    drawBands (g);

    // Corsie e intestazioni
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto t = rows[(size_t) i];
        auto audio = dynamic_cast<te::AudioTrack*> (t);
        const int y = laneTop (i);

        if (y + trackBlockHeight (*t) < lanes.getY() || y > lanes.getBottom())
            continue;

        g.saveState();
        g.reduceClipRegion (getLocalBounds().withTop (lanes.getY()).withBottom (lanes.getBottom()));

        const bool selected = isTrackChosen && isTrackChosen (*t);
        const auto colour = trackui::colourOf (*t);
        drawHeader (g, *t, i, selected);

        auto lane = juce::Rectangle<int> (lanes.getX(), y, lanes.getWidth(), laneHeight);
        surface::well (g, lane.toFloat());

        if (selected)
        {
            g.setColour (colour.withAlpha (0.13f));
            g.fillRoundedRectangle (lane.toFloat(), metrics::radius);
        }

        g.reduceClipRegion (lanes);
        drawGrid (g, lane.withTrimmedBottom (1));

        if (auto group = dynamic_cast<te::FolderTrack*> (t))
            drawGroupLane (g, *group, lane);

        for (auto c : audio != nullptr ? arrangement::getClips (*audio) : juce::Array<te::Clip*>())
        {
            auto r = clipRect (*c);

            if (r.getRight() >= lanes.getX() && r.getX() <= lanes.getRight())
                drawClip (g, *c, r);
        }

        // Quello che non si sente e' velato: muta, o un'altra traccia in solo
        if (t->isMuted (true) || ! t->shouldBePlayed())
        {
            g.setColour (colours::background.withAlpha (0.5f));
            g.fillRect (lane);
        }

        // Registrazione in corso: dall'inizio alla testina
        if (recorder != nullptr && audio != nullptr && transport.isPlaying())
        {
            if (auto punchIn = recorder->getPunchInTime (*audio))
            {
                const int x1 = xForBeat (ts.toBeats (*punchIn).inBeats());
                const int x2 = xForBeat (ts.toBeats (transport.getPosition()).inBeats());

                if (x2 > x1)
                {
                    auto rec = juce::Rectangle<int> (x1, y, x2 - x1, laneHeight).toFloat();
                    g.setColour (colours::record.withAlpha (0.25f));
                    g.fillRoundedRectangle (rec, metrics::radius);
                    g.setColour (theme::fill (colours::record));
                    g.fillRoundedRectangle (rec.removeFromTop (16.0f), metrics::radius);
                    g.setColour (theme::textOn (colours::record));
                    g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
                    g.drawText ("Registrazione", rec.withHeight (16.0f).reduced (6.0f, 0.0f).withY (rec.getY() - 16.0f),
                                juce::Justification::centredLeft, true);

                    // Quello che sta arrivando: forma d'onda o note, mentre lo suoni
                    if (auto take = recorder->getLiveTake (*audio))
                        recordingui::drawLiveTake (g, *take, rec.reduced (2.0f, 3.0f), transport.getPosition(),
                                                   [this, &ts] (te::TimePosition time)
                                                   { return (float) xForBeat (ts.toBeats (time).inBeats()); },
                                                   theme::line (colours::record, 0.35f));
                }
            }
        }

        g.restoreState();

        // Corsie di automazione sotto la traccia
        for (auto& l : automationLanes (*t, i))
        {
            if (l.lane.getBottom() < lanes.getY() || l.lane.getY() > lanes.getBottom())
                continue;

            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (getLocalBounds().withTop (lanes.getY()).withBottom (lanes.getBottom()));
            drawAutomationLane (g, l, colour, selected);
        }
    }

    drawMaster (g);
    drawDraggedSection (g);

    if (drag == Drag::marquee && dragMoved)
    {
        g.setColour (colours::accent.withAlpha (0.14f));
        g.fillRect (marquee);
        g.setColour (colours::accent);
        g.drawRect (marquee, 1);
    }

    if (rows.empty())
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (13.0f));
        g.drawText ("Aggiungi una traccia con Ctrl+T", lanes, juce::Justification::centred);
    }
}

/** Dietro alle intestazioni di un gruppo aperto: si vede quali tracce tiene insieme. */
void ArrangementView::drawBands (juce::Graphics& g)
{
    const auto lanes = lanesArea();
    const auto rows = getRows();
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (getLocalBounds().withTop (lanes.getY() - 3).withBottom (lanes.getBottom()));

    for (int i = 0; i < (int) rows.size(); ++i)
        if (auto group = dynamic_cast<te::FolderTrack*> (rows[(size_t) i]); group != nullptr && groups::isOpen (*group))
        {
            const int end = laneTop (i + 1 + (int) groups::getTracks (*group).size()) - laneGap;
            groupui::drawBand (g, juce::Rectangle<int>::leftTopRightBottom (padding - 4, laneTop (i) - 3, lanes.getX() - 2, end + 2).toFloat(), trackui::colourOf (*group));
        }
}

/** Le clip delle tracce di un gruppo in piccolo, una fila per traccia. */
void ArrangementView::drawGroupLane (juce::Graphics& g, te::FolderTrack& group, juce::Rectangle<int> lane)
{
    std::vector<te::AudioTrack*> tracks;

    for (auto t : groups::getTracks (group))
        if (! arrangement::getClips (*t).isEmpty())
            tracks.push_back (t);

    if (tracks.empty())
        return;

    const auto area = lane.toFloat().reduced (0.0f, 4.0f);
    const float gap = tracks.size() > 6 ? 1.0f : 3.0f;
    const float height = juce::jmin (26.0f, (area.getHeight() - gap * (float) (tracks.size() - 1)) / (float) tracks.size());
    float y = area.getY();

    for (auto t : tracks)
    {
        for (auto c : arrangement::getClips (*t))
        {
            const float x1 = (float) xForBeat (c->getStartBeat().inBeats()), x2 = (float) xForBeat (c->getEndBeat().inBeats());

            if (x2 < area.getX() || x1 > area.getRight())
                continue;

            const auto colour = c->state.hasProperty (te::IDs::colour) ? c->getColour() : trackui::colourOf (*t);
            g.setColour (colours::background.interpolatedWith (colour, theme::current() == theme::Kind::dark ? 0.55f : 0.70f).withMultipliedAlpha (c->isMuted() || t->isMuted (false) ? 0.4f : 1.0f));
            g.fillRoundedRectangle (x1, y, juce::jmax (2.0f, x2 - x1 - 1.0f), juce::jmax (1.0f, height), juce::jmin (4.0f, height * 0.3f));
        }

        y += height + gap;
    }
}

/** Le linee della griglia su un'area: battute, beat e suddivisioni hanno tre forze diverse, e
    ognuna compare solo quando c'e' posto. Vanno sopra lo sfondo della corsia e sotto le clip. */
void ArrangementView::drawGrid (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const int beatsPerBar = juce::jmax (1, (int) arrangement::barLength (*edit).inBeats());
    const double step = std::min (gridBeats(), 1.0);
    const bool showSteps = step * pixelsPerBeat >= 8.0, showBeats = pixelsPerBeat >= 8.0;
    const int barStep = barLabelStep();
    const double unit = showSteps ? step : showBeats ? 1.0 : (double) beatsPerBar;
    juce::RectangleList<int> bars, minorBars, beats, steps;

    for (auto n = (juce::int64) std::floor (juce::jmax (0.0, viewStart) / unit); ; ++n)
    {
        const double b = (double) n * unit;
        const int x = xForBeat (b);

        if (x >= area.getRight())
            break;

        if (x < area.getX())
            continue;

        const double nearest = std::round (b);
        const bool onBeat = std::abs (b - nearest) < 1.0e-6;
        const auto beat = (juce::int64) nearest;
        const bool onBar = onBeat && beat % beatsPerBar == 0;
        auto& lines = ! onBeat ? steps : ! onBar ? beats : beat / beatsPerBar % barStep == 0 ? bars : minorBars;
        lines.addWithoutMerging ({ x, area.getY(), 1, area.getHeight() });
    }

    // Sul tema chiaro la stessa trasparenza si vede meno
    const float strength = theme::current() == theme::Kind::light ? 1.5f : 1.0f;

    for (auto& [lines, alpha] : { std::pair (&steps, 0.055f), { &beats, 0.10f }, { &minorBars, 0.13f }, { &bars, 0.24f } })
    {
        g.setColour (colours::text.withAlpha (alpha * strength));
        g.fillRectList (*lines);
    }
}

/** Ogni quante battute mettere un numero, per non affollare il righello. */
int ArrangementView::barLabelStep() const
{
    const double bar = pixelsPerBeat * arrangement::barLength (*edit).inBeats();
    int every = 1;

    while (bar * every < 36.0 && every < 4096)
        every *= 2;

    return every;
}

/** I numeri di battute e beat, con le tacche che continuano nella griglia. */
void ArrangementView::drawRulerMarks (juce::Graphics& g, juce::Rectangle<int> ruler) const
{
    const int beatsPerBar = juce::jmax (1, (int) arrangement::barLength (*edit).inBeats());
    const bool showBeats = pixelsPerBeat >= 8.0, labelBeats = pixelsPerBeat >= 44.0;
    const int barStep = barLabelStep(), unit = showBeats ? 1 : beatsPerBar;

    for (auto beat = (juce::int64) juce::jmax (0.0, std::floor (viewStart / unit)) * unit; ; beat += unit)
    {
        const int x = xForBeat ((double) beat);

        if (x >= ruler.getRight())
            break;

        if (x < ruler.getX())
            continue;

        const auto bar = beat / beatsPerBar;
        const bool onBar = beat % beatsPerBar == 0, labelled = onBar && bar % barStep == 0;
        g.setColour (colours::text.withAlpha (labelled ? 0.55f : 0.25f));
        g.fillRect (x, ruler.getBottom() - (labelled ? 9 : onBar ? 6 : 4), 1, labelled ? 9 : onBar ? 6 : 4);

        if (labelled || (labelBeats && ! onBar))
        {
            g.setColour (labelled ? colours::text : colours::textDim);
            g.setFont (fonts::mono (labelled ? 11.5f : 10.5f));
            g.drawText (juce::String (bar + 1) + (onBar ? juce::String() : "." + juce::String (beat % beatsPerBar + 1)),
                        x + 4, ruler.getY(), 44, ruler.getHeight() - 3, juce::Justification::centredLeft);
        }
    }
}

void ArrangementView::drawClip (juce::Graphics& g, te::Clip& c, juce::Rectangle<int> r)
{
    const auto colour = colourOf (c);
    const bool selected = isSelected (c);

    // Zoom semantico: molto lontano una clip e' solo un blocco di colore
    if (r.getWidth() < 24)
    {
        g.setColour (colour.withAlpha (0.75f));
        g.fillRoundedRectangle (r.toFloat(), 3.0f);

        if (isOnFrozenTrack (c))
            freezeui::drawFrozenVeil (g, r.toFloat(), 3.0f);

        if (selected)
        {
            g.setColour (colours::text);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 3.0f, 1.5f);
        }

        return;
    }

    const bool lightTheme = theme::current() == theme::Kind::light;
    // Trasparente: la griglia si vede anche sotto le clip
    g.setColour (colour.withAlpha (selected ? (lightTheme ? 0.62f : 0.42f) : lightTheme ? 0.44f : 0.27f));
    g.fillRoundedRectangle (r.toFloat().reduced (0.75f, 0.0f), 7.0f);
    auto title = r.removeFromTop (clipTitleHeight);

    if (title.getWidth() >= 36)
    {
        g.setColour (lightTheme ? theme::line (colour).darker (0.5f) : colour.brighter (0.5f));
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.drawText (c.getName(), title.reduced (9, 0), juce::Justification::centredLeft, true);
    }

    auto body = r.reduced (2, 3);

    if (auto mc = dynamic_cast<te::MidiClip*> (&c))
    {
        // Ingrandendo le note diventano piu' spesse e mostrano la velocity
        drawNotePreview (g, *mc, body.toFloat(), theme::line (colour, 0.4f), pixelsPerBeat >= 48.0);
    }
    else if (auto wc = dynamic_cast<te::WaveAudioClip*> (&c))
    {
        if (auto thumb = getThumbnail (*wc))
            drawWarpedWaveform (g, *thumb, *wc, body.toFloat(), theme::line (colour));

        drawFades (g, *wc, clipRect (c).withTrimmedTop (clipTitleHeight).toFloat());
    }

    if (c.isMuted())
    {
        g.setColour (colours::background.withAlpha (0.6f));
        g.fillRoundedRectangle (clipRect (c).toFloat(), 5.0f);

        // Il nome resta leggibile, e il simbolo dice perche' la clip e' spenta
        if (title.getWidth() >= 54)
        {
            g.setColour (colours::background.interpolatedWith (colour, 0.4f));
            g.fillRoundedRectangle (title.toFloat(), 5.0f);
            g.fillRect (title.withTrimmedTop (8));
            auto name = title.reduced (6, 0);
            icons::draw (g, icons::mute(), name.removeFromLeft (12).withSizeKeepingCentre (12, 12).toFloat(), colours::text);
            name.removeFromLeft (5);
            g.setColour (colours::text);
            g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
            g.drawText (c.getName(), name, juce::Justification::centredLeft, true);
        }
    }

    if (isOnFrozenTrack (c))
        freezeui::drawFrozenVeil (g, clipRect (c).toFloat(), 5.0f);

    if (selected)
    {
        g.setColour (colours::text);
        g.drawRoundedRectangle (clipRect (c).toFloat().reduced (0.5f), 5.0f, 1.5f);
    }
}

/** Le dissolvenze: velo sopra quello che si sente meno, curva e maniglie negli angoli. */
void ArrangementView::drawFades (juce::Graphics& g, te::AudioClipBase& c, juce::Rectangle<float> body)
{
    const double length = c.getPosition().getLength().inSeconds();

    if (length <= 0.0)
        return;

    const auto draw = [&] (te::TimeDuration fade, te::AudioFadeCurve::Type type, bool start)
    {
        const float w = body.getWidth() * (float) (fade.inSeconds() / length);

        if (w < 1.0f)
            return;

        const float outer = start ? body.getX() : body.getRight(), direction = start ? 1.0f : -1.0f;
        juce::Path veil, line;
        veil.startNewSubPath (outer, body.getY());
        line.startNewSubPath (outer, body.getBottom());
        veil.lineTo (outer, body.getBottom());

        for (int i = 1; i <= 24; ++i)
        {
            const float alpha = (float) i / 24.0f;
            const juce::Point<float> p (outer + direction * w * alpha,
                                        body.getBottom() - body.getHeight() * te::AudioFadeCurve::alphaToGainForType (type, alpha));
            veil.lineTo (p);
            line.lineTo (p);
        }

        veil.closeSubPath();
        g.setColour (colours::background.withAlpha (0.6f));
        g.fillPath (veil);
        g.setColour (colours::text.withAlpha (0.8f));
        g.strokePath (line, juce::PathStrokeType (1.3f));
    };

    draw (c.getFadeIn(), c.getFadeInType(), true);
    draw (c.getFadeOut(), c.getFadeOutType(), false);

    // Le maniglie compaiono quando la clip e' sotto il mouse o selezionata
    const bool active = isSelected (c) || (isMouseOver() && clipRect (c).contains (getMouseXYRelative()));

    if (! active || isOnFrozenTrack (c))
        return;

    for (auto edge : { arrangement::FadeEdge::start, arrangement::FadeEdge::end })
        if (const auto h = fadeHandle (c, edge); ! h.isEmpty())
        {
            const auto dot = h.toFloat().withSizeKeepingCentre (8.0f, 8.0f);
            g.setColour (colours::background);
            g.fillRoundedRectangle (dot.expanded (1.0f), 2.5f);
            g.setColour (colours::text);
            g.fillRoundedRectangle (dot, 2.0f);
        }
}

juce::Rectangle<int> ArrangementView::fadeHandle (te::AudioClipBase& c, arrangement::FadeEdge edge) const
{
    const auto r = clipRect (c);
    const double length = c.getPosition().getLength().inSeconds();

    // Su una clip stretta le maniglie coprirebbero tutto
    if (r.getWidth() < 48 || length <= 0.0)
        return {};

    const bool start = edge == arrangement::FadeEdge::start;
    const int w = juce::roundToInt (r.getWidth() * (start ? c.getFadeIn() : c.getFadeOut()).inSeconds() / length);
    const int x = start ? juce::jmin (r.getX() + w, r.getRight() - fadeHandleSize)
                        : juce::jmax (r.getRight() - w - fadeHandleSize, r.getX());
    return { x, r.getY() + clipTitleHeight, fadeHandleSize, fadeHandleSize };
}

ArrangementView::Zone ArrangementView::zoneAt (te::Clip& c, juce::Point<int> p) const
{
    if (auto audio = dynamic_cast<te::AudioClipBase*> (&c))
    {
        if (fadeHandle (*audio, arrangement::FadeEdge::start).expanded (2, 1).contains (p))
            return Zone::fadeIn;

        if (fadeHandle (*audio, arrangement::FadeEdge::end).expanded (2, 1).contains (p))
            return Zone::fadeOut;
    }

    const auto r = clipRect (c);

    if (r.getRight() - p.x <= resizeEdge)
        return Zone::endEdge;

    // Una clip strettissima resta almeno afferrabile
    if (p.x - r.getX() < resizeEdge && r.getWidth() > 3 * resizeEdge)
        return Zone::startEdge;

    return Zone::body;
}

juce::Array<te::Clip*> ArrangementView::clipsAtPlayhead()
{
    juce::Array<te::Clip*> clips;

    if (auto t = edit != nullptr ? selectedTrack() : nullptr; t != nullptr && ! freeze::isFrozen (*t))
    {
        const auto at = edit->tempoSequence.toBeats (edit->getTransport().getPosition());

        for (auto c : arrangement::getClips (*t))
            if (at > c->getStartBeat() && at < c->getEndBeat())
                clips.add (c);
    }

    return clips;
}

/** I comandi stanno sempre a destra, con o senza selezione. Quelli che non ci stanno
    passano nel menu "...", che li ha tutti. */
void ArrangementView::updateCommandBar()
{
    const int num = (int) selection.size();
    auto bar = getLocalBounds().reduced (padding, 0).removeFromTop (toolbarHeight).reduced (0, 6)
                               .withLeft ((backButton.isVisible() ? backButton.getRight() : fitButton.getRight()) + 12);

    moreButton.setBounds (bar.removeFromRight (30));

    // Si toglie dal fondo: Incolla sta davanti e non sposta gli altri quando compare
    int available = bar.getWidth();
    std::vector<CommandButton*> shown;

    for (auto& b : commandButtons)
    {
        const bool wanted = b->command != Command::paste || ! clipboard.isEmpty();
        const int w = b->preferredWidth() + 5;
        const bool fits = wanted && w <= available;
        b->setVisible (fits);

        if (fits)
        {
            available -= w;
            shown.push_back (b.get());
        }
        else if (wanted)
        {
            available = 0;
        }

        b->setReady (b->command == Command::paste || num > 0 || (b->command == Command::split && ! clipsAtPlayhead().isEmpty()));
    }

    const auto place = [&bar] (CommandButton& b)
    {
        bar.removeFromRight (5);
        b.setBounds (bar.removeFromRight (b.preferredWidth()));
    };

    for (auto i = shown.rbegin(); i != shown.rend(); ++i)
        if ((*i)->command != Command::paste)
            place (**i);

    for (auto* b : shown)
        if (b->command == Command::paste)
            place (*b);

    juce::String text;

    if (num > 0)
        text = num == 1 ? juce::String ("1 clip selezionata") : juce::String (num) + " clip selezionate";
    else if (! clipboard.isEmpty())
        text = clipboard.size() == 1 ? juce::String ("1 clip copiata") : juce::String (clipboard.size()) + " clip copiate";

    commandText = bar.getWidth() >= 140 ? text : juce::String();
    commandLabel = bar.withTrimmedRight (10);
}

void ArrangementView::showCommandMenu()
{
    juce::PopupMenu m;
    juce::Component::SafePointer<ArrangementView> safe (this);
    const int num = (int) selection.size();

    const auto add = [&] (Command c, bool enabled)
    {
        addWithShortcut (m, commandName (c), commandShortcut (c), enabled, [safe, c]
        {
            if (safe != nullptr)
                safe->perform (c);
        });
    };

    add (Command::split, num > 0 || ! clipsAtPlayhead().isEmpty());
    add (Command::join, num > 1);
    m.addSeparator();
    add (Command::cut, num > 0);
    add (Command::copy, num > 0);
    add (Command::paste, ! clipboard.isEmpty());
    add (Command::duplicate, num > 0);
    m.addSeparator();
    add (Command::mute, num > 0);
    add (Command::remove, num > 0);
    m.addSeparator();
    add (Command::selectAll, edit != nullptr);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton));
}

void ArrangementView::updateMeters()
{
    if (edit == nullptr)
        return;

    const auto lanes = lanesArea();
    meterArea.setBounds (0, lanes.getY(), lanes.getX(), juce::jmax (0, getHeight() - lanes.getY()));
    const auto rows = getRows();

    std::erase_if (meters, [&] (auto& entry)
    {
        return std::none_of (rows.begin(), rows.end(), [&] (auto t) { return t->itemID == entry.first; });
    });

    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto& row = *rows[(size_t) i];
        auto& m = meters[row.itemID];

        if (m == nullptr)
        {
            m = std::make_unique<HeaderMeter>();
            m->meter.setHorizontal (true);
            m->meter.setMono (true);
            meterArea.addAndMakeVisible (m->meter);
        }

        if (auto* plugin = trackui::meterOf (row); plugin != m->plugin.get())
        {
            m->meter.setMeasurer (plugin != nullptr ? &plugin->measurer : nullptr);
            m->plugin = plugin;
        }

        const auto r = headerParts (i).meter;
        m->meter.setVisible (r.getY() >= lanes.getY() && r.getBottom() <= lanes.getBottom());
        m->meter.setBounds (r - meterArea.getPosition());
    }
}

void ArrangementView::resized()
{
    auto bar = getLocalBounds().reduced (padding, 0).removeFromTop (toolbarHeight).reduced (0, 6);
    addTrackButton.setBounds (bar.removeFromLeft (headerWidth + 6).withWidth (90));
    snapButton.setBounds (bar.removeFromLeft (122));
    bar.removeFromLeft (6);
    fitButton.setBounds (bar.removeFromLeft (64));
    bar.removeFromLeft (6);
    backButton.setBounds (bar.removeFromLeft (150));

    addSectionButton.setBounds (juce::Rectangle<int> (padding, sectionsArea().getY(), 90, sectionsHeight - 3));

    const auto lanes = lanesArea();
    playhead->setArea (juce::Rectangle<int>::leftTopRightBottom (lanes.getX(), rulerArea().getY(), lanes.getRight(), lanes.getBottom()));

    timeBar.setBounds (lanes.getX(), getHeight() - padding + (padding - scrollBarSize) / 2, lanes.getWidth(), scrollBarSize);
    tracksBar.setBounds (getWidth() - padding + (padding - scrollBarSize) / 2, lanes.getY(), scrollBarSize, lanes.getHeight());

    updateCommandBar();

    if (needsFit)
        fitToContent();

    updateScrollBars();
    updateMeters();
}

void ArrangementView::timerCallback()
{
    if (edit == nullptr)
        return;

    // La clip selezionata puo' essere stata eliminata (anche con un undo).
    std::erase_if (selection, [] (auto& c) { return c->getTrack() == nullptr; });

    if (selectedClip != nullptr && selectedClip->getTrack() == nullptr)
        setSelection (selectedClips());

    // Serve solo quando la session ha preso il posto della linea del tempo
    const bool session = arrangement::isAnyTrackPlayingSession (*edit);
    backButton.setToggleState (session, juce::dontSendNotification);
    backButton.setVisible (session);
    updateCommandBar();

    // Segue la testina durante la riproduzione.
    auto& transport = edit->getTransport();

    // Mentre si scrivono automazioni, si vede subito la corsia del parametro che si muove
    if (transport.isPlaying())
        au::showLanesBeingWritten (*edit);

    if (transport.isPlaying() && drag == Drag::none)
    {
        const auto beat = edit->tempoSequence.toBeats (transport.getPosition()).inBeats();
        const double visible = lanesArea().getWidth() / pixelsPerBeat;

        const bool inView = beat >= viewStart && beat <= viewStart + visible * 0.9;

        // Chi ha spostato la vista a mano la ritrova dov'era, finche' la testina non ci arriva
        if (inView)
            followPaused = false;
        else if (! followPaused)
            viewStart = juce::jmax (0.0, beat - visible * 0.1);
    }
    else if (! transport.isPlaying())
    {
        followPaused = false;
    }

    updateScrollBars();
    updateMeters();         // una corsia aperta o uno scorrimento spostano le intestazioni
    repaint();
}

//==============================================================================
void ArrangementView::selectClip (te::Clip* c)
{
    selectedClip = c;
    selection.clear();

    if (c != nullptr)
        selection.push_back (c);

    if (c != nullptr && onTrackSelected)
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            onTrackSelected (t);

    if (onClipSelected)
        onClipSelected (c);

    repaint();
}

bool ArrangementView::isSelected (const te::Clip& c) const
{
    return std::any_of (selection.begin(), selection.end(), [&c] (auto& s) { return s.get() == &c; });
}

juce::Array<te::Clip*> ArrangementView::selectedClips() const
{
    juce::Array<te::Clip*> clips;

    for (auto& c : selection)
        clips.add (c.get());

    return clips;
}

void ArrangementView::setSelection (const juce::Array<te::Clip*>& clips)
{
    if (clips.size() < 2)
        return selectClip (clips.getFirst());

    // Piu' clip: il pannello dettaglio resta com'e', se mostra una di queste
    if (selectedClip == nullptr || ! clips.contains (selectedClip.get()))
        selectClip (clips.getFirst());

    selection.clear();

    for (auto c : clips)
        selection.push_back (c);

    repaint();
}

void ArrangementView::toggleSelected (te::Clip& c)
{
    auto clips = selectedClips();

    if (clips.contains (&c))
        clips.removeFirstMatchingValue (&c);
    else
        clips.add (&c);

    setSelection (clips);
}

/** Le selezionate che si possono modificare. Se sono tutte su tracce congelate lo dice. */
juce::Array<te::Clip*> ArrangementView::editableClips()
{
    juce::Array<te::Clip*> clips;

    for (auto& c : selection)
        if (c->getTrack() != nullptr && ! isOnFrozenTrack (*c))
            clips.add (c.get());

    if (clips.isEmpty() && ! selection.empty())
        if (auto t = dynamic_cast<te::AudioTrack*> (selection.front()->getTrack()))
            say (freezeui::frozenNotice (*t));

    return clips;
}

void ArrangementView::say (const juce::String& s)
{
    if (onStatus)
        onStatus (s);
}

void ArrangementView::splitAt (const juce::Array<te::Clip*>& clips, te::BeatPosition at)
{
    edit->getUndoManager().beginNewTransaction ("Dividi clip");
    const auto right = arrangement::splitClips (clips, at);

    if (right.isEmpty())
        return say ("Per dividere, metti la testina dentro la clip: clic sul righello o nel vuoto di una corsia");

    setSelection (right);
}

void ArrangementView::perform (Command command)
{
    if (edit == nullptr)
        return;

    auto& um = edit->getUndoManager();
    auto& transport = edit->getTransport();
    const auto position = edit->tempoSequence.toBeats (transport.getPosition());

    if (command == Command::selectAll)
    {
        juce::Array<te::Clip*> all;

        for (auto t : te::getAudioTracks (*edit))
            all.addArray (arrangement::getClips (*t));

        return setSelection (all);
    }

    if (command == Command::paste)
    {
        if (clipboard.isEmpty())
            return say ("Non hai ancora copiato niente: seleziona delle clip e premi Ctrl+C");

        auto track = selectedTrack();

        if (track == nullptr)
            track = te::getAudioTracks (*edit).getFirst();

        if (track == nullptr)
            return;

        // Mentre suona si incolla sulla griglia, non dove capita
        um.beginNewTransaction ("Incolla clip");
        const auto pasted = clipboard.paste (*track, transport.isPlaying() ? snap (position.inBeats()) : position);

        if (! pasted.clips.isEmpty())
            setSelection (pasted.clips);

        // Un altro Ctrl+V prosegue da dove si e' arrivati
        if (! transport.isPlaying() && ! pasted.clips.isEmpty())
            transport.setPosition (edit->tempoSequence.toTime (pasted.end));

        if (pasted.skipped > 0)
            say (juce::String::fromUTF8 (pasted.clips.isEmpty() ? "Qui non si pu\xc3\xb2 incollare: la traccia \xc3\xa8 congelata"
                                                                : "Alcune clip non sono state incollate: la loro traccia \xc3\xa8 congelata o manca"));

        return;
    }

    // Senza una selezione si divide quello che sta sotto la testina, sulla traccia scelta
    if (command == Command::split && selection.empty())
        if (const auto under = clipsAtPlayhead(); ! under.isEmpty())
            return splitAt (under, position);

    if (selection.empty())
        return say ("Seleziona prima una o " + juce::String::fromUTF8 ("pi\xc3\xb9 clip"));

    if (command == Command::copy)
    {
        clipboard.copy (selectedClips());
        say ((clipboard.size() == 1 ? juce::String ("1 clip copiata") : juce::String (clipboard.size()) + " clip copiate")
             + ": Ctrl+V la incolla alla testina, sulla traccia selezionata");
        return updateCommandBar();
    }

    const auto clips = editableClips();

    if (clips.isEmpty())
        return;

    switch (command)
    {
        case Command::split:
            splitAt (clips, position);
            break;

        case Command::cut:
            clipboard.copy (clips);
            um.beginNewTransaction ("Taglia clip");
            selectClip (nullptr);

            for (auto c : clips)
                arrangement::deleteClip (*c);

            break;

        case Command::remove:
            um.beginNewTransaction ("Elimina clip");
            selectClip (nullptr);

            for (auto c : clips)
                arrangement::deleteClip (*c);

            break;

        case Command::duplicate:
            um.beginNewTransaction ("Duplica clip");
            setSelection (arrangement::duplicateClips (clips));
            break;

        case Command::join:
        {
            um.beginNewTransaction ("Unisci clip");
            juce::Array<te::Clip*> joined;
            const auto r = arrangement::joinClips (clips, joined);

            if (! joined.isEmpty())
                setSelection (joined);

            say (r.wasOk() ? "Clip unite (Ctrl+Z per tornare indietro)" : r.getErrorMessage());
            break;
        }

        case Command::mute:
            um.beginNewTransaction ("Silenzia clip");
            say (arrangement::toggleMute (clips) ? "Clip silenziate: 0 per riattivarle" : "Clip riattivate");
            break;

        case Command::copy:
        case Command::paste:
        case Command::selectAll:
            break;
    }

    repaint();
}

//==============================================================================
/** Comincia a spostare la selezione. Con Ctrl si spostano delle copie. */
void ArrangementView::beginMove()
{
    dragged.clear();
    const auto tracks = visibleTracks();
    auto clips = editableClips();

    if (dragCopies)
    {
        juce::Array<te::Clip*> copies;

        for (auto c : clips)
            if (auto copy = arrangement::copyInPlace (*c))
                copies.add (copy);

        clips = copies;
        setSelection (clips);
    }

    for (auto c : clips)
        dragged.push_back ({ c, c->getStartBeat(), tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())) });
}

void ArrangementView::moveSelection (double beat, int y)
{
    if (dragged.empty())
        return;

    const auto tracks = visibleTracks();

    // La clip presa col mouse segue la griglia, le altre mantengono le distanze
    double delta = snap (dragClipStart.inBeats() + beat - dragStartBeat).inBeats() - dragClipStart.inBeats();
    int down = 0;

    if (auto t = trackAtY (y))
        down = tracks.indexOf (t) - dragTrack;

    for (auto& d : dragged)
        delta = juce::jmax (delta, -d.start.inBeats());

    // Si cambia traccia solo se ci stanno tutte, e nessuna finisce su una congelata
    const bool fits = std::all_of (dragged.begin(), dragged.end(), [&] (auto& d)
    {
        auto t = d.track >= 0 ? tracks[d.track + down] : nullptr;
        return t != nullptr && ! freeze::isFrozen (*t);
    });

    for (auto& d : dragged)
        if (d.clip->getTrack() != nullptr)
            arrangement::moveClip (*d.clip, d.start + te::BeatDuration::fromBeats (delta), fits ? tracks[d.track + down] : nullptr);
}

void ArrangementView::finishMarquee (bool add)
{
    auto clips = add ? selectedClips() : juce::Array<te::Clip*>();

    for (auto t : te::getAudioTracks (*edit))
        for (auto c : arrangement::getClips (*t))
            if (clipRect (*c).intersects (marquee))
                clips.addIfNotAlreadyThere (c);

    setSelection (clips);
}

void ArrangementView::renameTrack (te::Track& t)
{
    if (onTrackSelected)
        onTrackSelected (&t);

    const auto p = headerParts (rowOf (&t));
    showRenameBox (*this, p.name.withSizeKeepingCentre (p.name.getWidth(), 24), t.getName(), [track = te::Track::Ptr (&t)] (const juce::String& n)
    {
        track->edit.getUndoManager().beginNewTransaction (track->isAudioTrack() ? "Rinomina traccia" : "Rinomina gruppo");
        track->setName (n);
    });
}

void ArrangementView::showHeaderMenu (te::Track& row)
{
    juce::PopupMenu m;
    te::Track::Ptr rowPtr (&row);

    m.addItem ("Rinomina", [rowPtr, safe = juce::Component::SafePointer<ArrangementView> (this)]
    {
        if (safe != nullptr && safe->edit != nullptr)
            safe->renameTrack (*rowPtr);
    });
    m.addSubMenu ("Colore", trackui::colourMenu ([rowPtr] (juce::Colour c)
    {
        rowPtr->edit.getUndoManager().beginNewTransaction (rowPtr->isAudioTrack() ? "Colore traccia" : "Colore gruppo");
        rowPtr->setColour (c);
    }));
    m.addSeparator();

    if (auto group = dynamic_cast<te::FolderTrack*> (&row))
    {
        m.addSubMenu ("Automazione", automationMenu (row));
        m.addSeparator();
        groupui::addGroupItems (m, *group, groupActions());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        return;
    }

    te::AudioTrack::Ptr t (dynamic_cast<te::AudioTrack*> (&row));

    if (t == nullptr)
        return;

    auto& track = *t;

    if (recorder != nullptr)
    {
        juce::WeakReference<recording::Recorder> rec (recorder);
        m.addSubMenu ("Ingresso", recordingui::inputMenu (*recorder, track, onManageInputs));
        m.addItem ("Arma per la registrazione", true, recording::isExplicitlyArmed (track), [t, rec]
        {
            if (rec != nullptr)
                rec->setArmed (*t, ! recording::isExplicitlyArmed (*t));
        });
        m.addSeparator();
    }

    m.addSubMenu ("Automazione", automationMenu (track));
    m.addSeparator();
    groupui::addTrackItems (m, track, getChosenTracks ? getChosenTracks() : std::vector<te::AudioTrack*> { t.get() }, groupActions());
    m.addSeparator();
    freezeui::addMenuItems (m, track, [safe = juce::Component::SafePointer<ArrangementView> (this)] (const juce::String& s)
    {
        if (safe != nullptr)
        {
            safe->repaint();

            if (safe->onStatus)
                safe->onStatus (s);
        }
    });
    m.addSeparator();
    m.addItem ("Elimina traccia", [t] { session::deleteTrack (*t); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void ArrangementView::mouseDown (const juce::MouseEvent& e)
{
    if (edit == nullptr)
        return;

    grabKeyboardFocus();
    drag = Drag::none;
    dragMoved = false;
    const auto pos = e.getPosition();
    auto& ts = edit->tempoSequence;

    if (sectionsArea().contains (pos))
        return sectionMouseDown (e);

    if (overviewArea().contains (pos))
    {
        drag = Drag::overview;
        return scrollToOverview (pos.x);
    }

    if (rulerArea().contains (pos))
    {
        dragStartBeat = beatForX (pos.x);

        if (e.mods.isShiftDown())
        {
            drag = Drag::loop;
        }
        else
        {
            drag = Drag::ruler;
            edit->getTransport().setPosition (ts.toTime (snap (dragStartBeat)));
        }

        return;
    }

    // Corsie di automazione
    if (auto l = automationLaneAt (pos))
    {
        if (onTrackSelected)
            onTrackSelected (l->track);

        if (pos.x < lanesArea().getX())
        {
            if (e.mods.isPopupMenu())
                showLaneMenu (*l, -1);
            else if (hideButtonArea (*l).expanded (3).contains (pos))
                au::setLaneShown (*l->track, l->key, false);

            repaint();
            return;
        }

        if (l->param == nullptr)
            return;

        const int index = automationPointAt (*l, pos);

        if (e.mods.isPopupMenu())
        {
            showLaneMenu (*l, index);
            return;
        }

        auto& curve = l->param->getCurve();
        edit->getUndoManager().beginNewTransaction ("Automazione");
        dragParam = l->param;
        dragLane = l->lane;
        dragStartY = pos.y;

        if (index >= 0)
        {
            dragPoint = index;
            drag = Drag::point;
        }
        else if (e.mods.isAltDown())
        {
            // Alt: curva il tratto sotto il mouse
            const auto t = timeForX (pos.x, false);
            dragPoint = -1;

            for (int i = 0; i < curve.getNumPoints() - 1; ++i)
                if (curve.getPointTime (i) <= t && curve.getPointTime (i + 1) > t)
                    dragPoint = i;

            if (dragPoint >= 0)
            {
                dragCurveStart = curve.getPointCurve (dragPoint);
                drag = Drag::curve;
            }
        }
        else
        {
            dragPoint = au::addPoint (*l->param, timeForX (pos.x, ! e.mods.isCommandDown()), valueForY (l->lane, pos.y));
            drag = Drag::point;
        }

        repaint();
        return;
    }

    if (masterRow().contains (pos))
    {
        const auto parts = masterParts();

        if (parts.volume.expanded (3, 2).contains (pos))
        {
            edit->getUndoManager().beginNewTransaction ("Volume master");
            dragVolume = edit->getMasterVolumePlugin();
            dragVolumeArea = parts.volume;
            drag = Drag::volume;
        }
        else if (onTrackSelected && ! overviewArea().contains (pos))
        {
            onTrackSelected (edit->getMasterTrack());
            repaint();
        }

        return;
    }

    // Intestazioni: selezionano la traccia, i pulsanti fanno il loro
    if (pos.x < lanesArea().getX())
    {
        if (auto t = rowAtY (pos.y))
        {
            const auto parts = headerParts (rowOf (t));
            auto audio = dynamic_cast<te::AudioTrack*> (t);

            if (auto group = dynamic_cast<te::FolderTrack*> (t); group != nullptr && parts.fold.expanded (2).contains (pos) && ! e.mods.isPopupMenu())
            {
                toggleGroup (*group);
            }
            else if (recorder != nullptr && audio != nullptr && ! session::getReturnBus (*audio) && parts.arm.expanded (2).contains (pos) && ! e.mods.isPopupMenu())
            {
                recorder->setArmed (*audio, ! recording::isExplicitlyArmed (*audio));
            }
            else if (parts.mute.expanded (2).contains (pos) && ! e.mods.isPopupMenu())
            {
                t->setMute (! t->isMuted (false));
            }
            else if (parts.solo.expanded (2).contains (pos) && ! e.mods.isPopupMenu())
            {
                t->setSolo (! t->isSolo (false));
            }
            else if (parts.volume.expanded (3, 2).contains (pos) && ! e.mods.isPopupMenu())
            {
                if (onTrackSelected)
                    onTrackSelected (t);

                edit->getUndoManager().beginNewTransaction ("Volume");
                dragVolume = chain::getFader (*t);
                dragVolumeArea = parts.volume;
                drag = Drag::volume;
            }
            else if (parts.automation.expanded (2).contains (pos) && ! e.mods.isPopupMenu())
            {
                if (onTrackSelected)
                    onTrackSelected (t);

                automationMenu (*t).showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (
                    localAreaToGlobal (parts.automation)));
            }
            else
            {
                if (onTrackClicked)
                    onTrackClicked (*t, e.mods);

                if (e.mods.isPopupMenu())
                    showHeaderMenu (*t);
            }
        }

        repaint();
        return;
    }

    auto c = clipAt (pos);
    dragStart = pos;
    dragMoved = false;
    dragCopies = false;
    const bool adding = e.mods.isShiftDown() || (e.mods.isCommandDown() && ! e.mods.isPopupMenu());

    if (c == nullptr)
    {
        if (! adding)
            selectClip (nullptr);

        if (auto t = rowAtY (pos.y); t != nullptr && onTrackSelected)
            onTrackSelected (t);

        if (e.mods.isPopupMenu())
        {
            showLaneAreaMenu (pos);
            return;
        }

        // Nel vuoto: trascinando si disegna un riquadro, con un clic si sposta la testina
        marquee = {};
        drag = Drag::marquee;
        return;
    }

    // Una clip gia' nel gruppo non lo scioglie: si potrebbe volerlo trascinare (vedi mouseUp)
    if (e.mods.isShiftDown() && ! e.mods.isPopupMenu())
    {
        toggleSelected (*c);

        if (! isSelected (*c))
            return;
    }
    else if (! isSelected (*c) && ! adding)
    {
        selectClip (c);
    }
    else if (onTrackSelected)
    {
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            onTrackSelected (t);
    }

    // Le clip di una traccia congelata non si toccano: suona il file del freeze
    if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()); t != nullptr && freeze::isFrozen (*t))
    {
        if (e.mods.isPopupMenu())
            showHeaderMenu (*t);
        else if (onStatus)
            onStatus (freezeui::frozenNotice (*t));

        return;
    }

    if (e.mods.isPopupMenu())
    {
        showClipMenu (*c, pos);
        return;
    }

    edit->getUndoManager().beginNewTransaction ("Modifica clip");
    dragClip = c;
    dragClipStart = c->getStartBeat();
    dragClipLength = c->getEndBeat() - c->getStartBeat();
    dragStartBeat = beatForX (pos.x);
    dragTrack = visibleTracks().indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));

    switch (e.mods.isCommandDown() ? Zone::body : zoneAt (*c, pos))
    {
        case Zone::body:        drag = Drag::move; break;
        case Zone::startEdge:   drag = Drag::trimStart; break;
        case Zone::endEdge:     drag = Drag::resize; break;
        case Zone::fadeIn:      drag = Drag::fadeIn; break;
        case Zone::fadeOut:     drag = Drag::fadeOut; break;
    }
}

void ArrangementView::mouseDrag (const juce::MouseEvent& e)
{
    if (edit == nullptr)
        return;

    auto& ts = edit->tempoSequence;
    const double beat = beatForX (e.x);

    if (drag == Drag::sectionNew || drag == Drag::sectionMove || drag == Drag::sectionStart || drag == Drag::sectionEnd)
        return sectionMouseDrag (e);

    if (drag == Drag::overview)
        return scrollToOverview (e.x);

    if (drag == Drag::ruler)
    {
        edit->getTransport().setPosition (ts.toTime (snap (beat)));
        return;
    }

    if (drag == Drag::loop)
    {
        auto a = snap (juce::jmin (beat, dragStartBeat)), b = snap (juce::jmax (beat, dragStartBeat));

        if (b > a)
        {
            edit->getTransport().setLoopRange (ts.toTime (te::BeatRange (a, b)));
            edit->getTransport().looping = true;
        }

        return;
    }

    if (drag == Drag::volume)
    {
        // Il primo clic non sposta il fader: si parte quando si trascina
        if (e.getDistanceFromDragStart() >= 2 || dragMoved)
        {
            dragMoved = true;
            setVolumeFromMouse (e.x);
            repaint();
        }

        return;
    }

    if (drag == Drag::point && dragParam != nullptr)
    {
        dragPoint = au::movePoint (*dragParam, dragPoint, timeForX (e.x, ! e.mods.isCommandDown()), valueForY (dragLane, e.y));
        repaint();
        return;
    }

    if (drag == Drag::curve && dragParam != nullptr)
    {
        // Trascinando in su il tratto si gonfia verso l'alto. Nel motore una curvatura
        // positiva abbassa i tratti in salita e alza quelli in discesa.
        auto& curve = dragParam->getCurve();
        const bool rising = curve.getPointValue (dragPoint + 1) >= curve.getPointValue (dragPoint);
        const float delta = (float) (e.y - dragStartY) / 80.0f;
        au::setCurve (*dragParam, dragPoint, dragCurveStart + (rising ? delta : -delta));
        repaint();
        return;
    }

    // Un tremolio della mano durante un clic non e' un trascinamento
    const bool started = ! dragMoved && e.getDistanceFromDragStart() >= 4;
    dragMoved = dragMoved || started;

    if (! dragMoved)
        return;

    if (drag == Drag::marquee)
    {
        marquee = juce::Rectangle<int> (dragStart, e.getPosition()).getIntersection (lanesArea());
        repaint();
        return;
    }

    if (dragClip == nullptr || dragClip->getTrack() == nullptr)
        return;

    const auto step = te::BeatDuration::fromBeats (gridBeats());

    if (drag == Drag::move)
    {
        if (started)
        {
            dragCopies = e.mods.isCommandDown();

            if (! isSelected (*dragClip))
                selectClip (dragClip.get());

            beginMove();
        }

        moveSelection (beat, e.y);
    }
    else if (drag == Drag::resize)
    {
        const auto end = snap (dragClipStart.inBeats() + dragClipLength.inBeats() + beat - dragStartBeat);
        arrangement::resizeClip (*dragClip, end - dragClipStart, step);
    }
    else if (drag == Drag::trimStart)
    {
        arrangement::trimClipStart (*dragClip, snap (dragClipStart.inBeats() + beat - dragStartBeat), step);
    }
    else if (drag == Drag::fadeIn || drag == Drag::fadeOut)
    {
        // Le dissolvenze sono piccole: la griglia le renderebbe a scatti
        if (auto audio = dynamic_cast<te::AudioClipBase*> (dragClip.get()))
        {
            const auto time = timeForX (e.x, false);
            const auto range = audio->getEditTimeRange();

            if (drag == Drag::fadeIn)
                arrangement::setFade (*audio, arrangement::FadeEdge::start, time - range.getStart());
            else
                arrangement::setFade (*audio, arrangement::FadeEdge::end, range.getEnd() - time);
        }
    }

    repaint();
}

void ArrangementView::mouseUp (const juce::MouseEvent& e)
{
    if (edit != nullptr)
        sectionMouseUp();

    if (edit != nullptr && drag == Drag::marquee)
    {
        if (dragMoved)
            finishMarquee (e.mods.isShiftDown() || e.mods.isCommandDown());
        else if (! edit->getTransport().isPlaying())
            edit->getTransport().setPosition (edit->tempoSequence.toTime (snap (beatForX (e.x))));
    }
    else if (drag == Drag::move && ! dragMoved && dragClip != nullptr)
    {
        // Solo un clic: Ctrl aggiunge o toglie, senza tasti resta selezionata quella cliccata
        if (e.mods.isCommandDown())
            toggleSelected (*dragClip);
        else if (! e.mods.isShiftDown() && selection.size() > 1)
            selectClip (dragClip.get());
    }

    drag = Drag::none;
    dragSection = 0;
    dragParam = nullptr;
    dragVolume = nullptr;
    dragClip = nullptr;
    dragged.clear();
    repaint();
}

void ArrangementView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto l = automationLaneAt (e.getPosition()))
    {
        // Doppio clic su un punto: lo toglie
        if (const int index = automationPointAt (*l, e.getPosition()); index >= 0)
        {
            edit->getUndoManager().beginNewTransaction ("Elimina punto");
            au::removePoint (*l->param, index);
            repaint();
        }

        return;
    }

    // Doppio clic: volume a 0 dB, o nome della traccia
    if (edit != nullptr && e.x < lanesArea().getX())
    {
        const auto reset = [this] (te::VolumeAndPanPlugin::Ptr fader, const juce::String& name)
        {
            edit->getUndoManager().beginNewTransaction (name);

            if (fader != nullptr)
                fader->setVolumeDb (0.0f);

            repaint();
        };

        if (masterParts().volume.expanded (3, 2).contains (e.getPosition()))
            reset (edit->getMasterVolumePlugin(), "Volume master");
        else if (auto t = lanesArea().getBottom() > e.y ? rowAtY (e.y) : nullptr)
        {
            const auto parts = headerParts (rowOf (t));

            if (parts.volume.expanded (3, 2).contains (e.getPosition()))
                reset (chain::getFader (*t), "Volume");
            else if (parts.name.contains (e.getPosition()))
                renameTrack (*t);
        }

        return;
    }

    if (edit != nullptr && sectionsArea().contains (e.getPosition()))
    {
        if (auto s = sectionAtX (e.x))
            renameSection (s->id);
        else
            addSection (te::BeatPosition::fromBeats (juce::jmax (0.0, beatForX (e.x))));

        return;
    }

    if (edit != nullptr && overviewArea().contains (e.getPosition()))
        return fitToContent();

    if (edit == nullptr || ! lanesArea().contains (e.getPosition()))
        return;

    // Doppio clic su una clip: la apre nell'editor
    if (clipAt (e.getPosition()) != nullptr)
    {
        if (onClipOpened)
            onClipOpened();

        return;
    }

    if (auto group = dynamic_cast<te::FolderTrack*> (rowAtY (e.y)))
        return toggleGroup (*group);

    if (auto t = trackAtY (e.y))
    {
        if (freeze::isFrozen (*t))
        {
            if (onStatus)
                onStatus (freezeui::frozenNotice (*t));

            return;
        }

        edit->getUndoManager().beginNewTransaction ("Nuova clip MIDI");
        // Come nella session view, una clip nuova parte dall'inizio della battuta
        const double bar = arrangement::barLength (*edit).inBeats();
        const auto start = te::BeatPosition::fromBeats (std::floor (beatForX (e.x) / bar) * bar);

        if (auto c = arrangement::createMidiClip (*t, start, 1))
            selectClip (c);
    }
}

void ArrangementView::mouseMove (const juce::MouseEvent& e)
{
    auto newCursor = juce::MouseCursor::NormalCursor;

    if (auto c = clipAt (e.getPosition()); c != nullptr && ! isOnFrozenTrack (*c))
        switch (zoneAt (*c, e.getPosition()))
        {
            case Zone::startEdge:
            case Zone::endEdge:     newCursor = juce::MouseCursor::LeftRightResizeCursor; break;
            case Zone::fadeIn:
            case Zone::fadeOut:     newCursor = juce::MouseCursor::PointingHandCursor; break;
            case Zone::body:        newCursor = juce::MouseCursor::DraggingHandCursor; break;
        }

    if (edit != nullptr && sectionsArea().contains (e.getPosition()))
        if (auto s = sectionAtX (e.x))
        {
            const auto r = sectionRect (*s);
            const int edge = juce::jmin (resizeEdge, r.getWidth() / 4);
            newCursor = e.x < r.getX() + edge || e.x >= r.getRight() - edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor;
        }

    if (auto l = automationLaneAt (e.getPosition()); l && e.x >= lanesArea().getX())
    {
        newCursor = automationPointAt (*l, e.getPosition()) >= 0 ? juce::MouseCursor::DraggingHandCursor
                                                                 : juce::MouseCursor::CrosshairCursor;
        repaint (l->lane);
    }

    setMouseCursor (newCursor);

    if (e.x < lanesArea().getX())
        repaint (0, 0, lanesArea().getX(), getHeight());
}

void ArrangementView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown())
    {
        const double anchor = beatForX (e.x);
        pixelsPerBeat = juce::jlimit (2.0, 400.0, pixelsPerBeat * (w.deltaY > 0 ? 1.2 : 1.0 / 1.2));
        viewStart = juce::jmax (0.0, anchor - (e.x - lanesArea().getX()) / pixelsPerBeat);
    }
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY;
        scrollTime (viewStart - d * wheelPixels / pixelsPerBeat);
    }
    else
    {
        scrollY -= juce::roundToInt (w.deltaY * wheelPixels);
    }

    updateScrollBars();
    repaint();
}

bool ArrangementView::keyPressed (const juce::KeyPress& key)
{
    if (edit == nullptr)
        return false;

    const auto mods = key.getModifiers();
    const auto run = [this] (Command c) { perform (c); return true; };

    if (! mods.isAnyModifierKeyDown())
    {
        if (selection.empty())
            return false;

        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
            return run (Command::remove);

        if (key == juce::KeyPress::escapeKey)
        {
            selectClip (nullptr);
            return true;
        }

        if (key.getTextCharacter() == '0')
            return run (Command::mute);

        return false;
    }

    if (! mods.isCommandDown() || mods.isShiftDown() || mods.isAltDown())
        return false;

    switch (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) key.getKeyCode()))
    {
        case 'a':   return run (Command::selectAll);
        case 'c':   return run (Command::copy);
        case 'd':   return run (Command::duplicate);
        case 'e':   return run (Command::split);
        case 'j':   return run (Command::join);
        case 'v':   return run (Command::paste);
        case 'x':   return run (Command::cut);
        default:    return false;
    }
}

void ArrangementView::showClipMenu (te::Clip& c, juce::Point<int> pos)
{
    te::Clip::Ptr clip (&c);
    juce::PopupMenu m;
    juce::Component::SafePointer<ArrangementView> safe (this);

    // Il menu si apre sulla selezione: passa da perform(), come i tasti
    const auto add = [&] (Command command, const juce::String& name, bool enabled = true)
    {
        addWithShortcut (m, name, commandShortcut (command), enabled, [safe, command]
        {
            if (safe != nullptr)
                safe->perform (command);
        });
    };

    const auto at = snap (beatForX (pos.x));
    m.addItem ("Dividi qui", at > clip->getStartBeat() && at < clip->getEndBeat(), false, [safe, clip, at]
    {
        if (safe != nullptr && clip->getTrack() != nullptr)
            safe->splitAt (safe->isSelected (*clip) ? safe->selectedClips() : juce::Array<te::Clip*> (clip.get()), at);
    });
    add (Command::split, "Dividi alla testina");
    add (Command::join, "Unisci", selection.size() > 1);
    m.addSeparator();
    add (Command::cut, "Taglia");
    add (Command::copy, "Copia");
    add (Command::paste, "Incolla alla testina", ! clipboard.isEmpty());
    add (Command::duplicate, "Duplica");
    m.addSeparator();
    add (Command::mute, clip->isMuted() ? "Fai sentire" : "Silenzia");

    if (auto audio = dynamic_cast<te::AudioClipBase*> (clip.get()))
        m.addItem ("Togli le dissolvenze", audio->getFadeIn() > 0_td || audio->getFadeOut() > 0_td, false, [safe]
        {
            if (safe == nullptr || safe->edit == nullptr)
                return;

            safe->edit->getUndoManager().beginNewTransaction ("Togli dissolvenze");

            for (auto s : safe->editableClips())
                if (auto a = dynamic_cast<te::AudioClipBase*> (s))
                {
                    arrangement::setFade (*a, arrangement::FadeEdge::start, {});
                    arrangement::setFade (*a, arrangement::FadeEdge::end, {});
                }
        });

    m.addSeparator();
    add (Command::remove, "Elimina");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void ArrangementView::showLaneAreaMenu (juce::Point<int> pos)
{
    juce::PopupMenu m;
    juce::Component::SafePointer<ArrangementView> safe (this);
    const auto at = snap (beatForX (pos.x));

    m.addItem ("Incolla qui", ! clipboard.isEmpty(), false, [safe, at]
    {
        if (safe == nullptr || safe->edit == nullptr)
            return;

        auto& transport = safe->edit->getTransport();

        if (! transport.isPlaying())
            transport.setPosition (safe->edit->tempoSequence.toTime (at));

        safe->perform (Command::paste);
    });
    addWithShortcut (m, "Seleziona tutto", commandShortcut (Command::selectAll), true, [safe]
    {
        if (safe != nullptr)
            safe->perform (Command::selectAll);
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

std::vector<midiui::Zone> ArrangementView::getMidiZones()
{
    std::vector<midiui::Zone> zones;

    if (edit == nullptr)
        return zones;

    namespace targets = midimap::targets;
    const auto lanes = lanesArea();
    const auto visible = getLocalBounds().withTop (lanes.getY()).withBottom (lanes.getBottom());
    int index = 0;

    for (auto t : getRows())
    {
        const auto p = headerParts (index++);
        auto audio = dynamic_cast<te::AudioTrack*> (t);
        auto fader = chain::getFader (*t);

        for (auto& [area, target] : std::initializer_list<std::pair<juce::Rectangle<int>, juce::String>>
                 { { p.mute, targets::mute (*t) }, { p.solo, targets::solo (*t) }, { p.arm, audio != nullptr && ! session::getReturnBus (*audio) ? targets::arm (*audio) : juce::String() },
                   { p.volume, fader != nullptr ? targets::parameter (*fader->volParam) : juce::String() } })
            if (const auto r = area.getIntersection (visible); ! r.isEmpty() && target.isNotEmpty())
                zones.push_back ({ r, target });
    }

    zones.push_back ({ masterParts().volume, targets::command ("master") });
    return zones;
}

juce::String ArrangementView::getHintAt (juce::Point<int> pos)
{
    if (edit == nullptr)
        return {};

    static const juce::String zoomHint = juce::String::fromUTF8 ("  \xc2\xb7  Ctrl+rotella zoom, Shift+rotella scorre");

    if (sectionsArea().contains (pos))
        return juce::String::fromUTF8 (sectionAtX (pos.x) ? "Sezione: clic per andare al suo inizio \xc2\xb7 trascina per spostarla con le sue clip \xc2\xb7 doppio clic per rinominarla \xc2\xb7 clic destro per loop e copia"
                                                          : "Trascina per segnare una sezione del brano");

    if (overviewArea().contains (pos))
        return juce::String::fromUTF8 ("Tutto il brano: trascina per spostarti \xc2\xb7 doppio clic per vederlo intero");

    if (rulerArea().contains (pos))
        return juce::String::fromUTF8 ("Righello: clic per spostare la testina \xc2\xb7 Maiusc+trascina per disegnare il loop");

    if (auto l = automationLaneAt (pos); l && pos.x >= lanesArea().getX())
        return automationPointAt (*l, pos) >= 0
                 ? juce::String::fromUTF8 ("Punto: trascina per spostarlo (Ctrl senza griglia) \xc2\xb7 doppio clic per toglierlo")
                 : juce::String::fromUTF8 ("Corsia di automazione: clic per aggiungere un punto \xc2\xb7 Alt+trascina per curvare un tratto");

    if (pos.x < lanesArea().getX())
    {
        if (masterParts().all.contains (pos))
            return "Master: clic per vedere i suoi effetti, che valgono per tutto il brano";

        if (auto t = rowAtY (pos.y))
        {
            const auto parts = headerParts (rowOf (t));
            auto audio = dynamic_cast<te::AudioTrack*> (t);
            auto group = dynamic_cast<te::FolderTrack*> (t);

            if (group != nullptr && parts.fold.expanded (2).contains (pos))
                return groups::isOpen (*group) ? "Chiudi il gruppo: resta solo la sua riga" : "Apri il gruppo per vedere le sue tracce";

            if (recorder != nullptr && audio != nullptr && ! session::getReturnBus (*audio) && parts.arm.expanded (2).contains (pos))
                return recordingui::armTooltip (*recorder, *audio);

            if (parts.automation.expanded (2).contains (pos))
                return group != nullptr ? "Corsie di automazione del gruppo" : "Corsie di automazione della traccia";

            if (parts.mute.contains (pos))
                return group != nullptr ? "Silenzia il gruppo" : "Silenzia la traccia";

            if (parts.solo.contains (pos))
                return group != nullptr ? "Ascolta solo questo gruppo" : "Ascolta solo questa traccia";

            if (parts.volume.contains (pos))
                return juce::String::fromUTF8 ("Volume: trascina \xc2\xb7 doppio clic per 0 dB");

            if (group != nullptr)
                return t->getName() + juce::String::fromUTF8 (": doppio clic per rinominarlo \xc2\xb7 clic destro per colore, automazioni, separare le tracce");

            return t->getName() + juce::String::fromUTF8 (": doppio clic per rinominarla \xc2\xb7 clic destro per colore, ingresso, automazioni, congela \xc2\xb7 Ctrl+clic ne sceglie altre");
        }

        return {};
    }

    if (auto c = clipAt (pos))
    {
        if (isOnFrozenTrack (*c))
            if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
                return freezeui::frozenNotice (*t);

        switch (zoneAt (*c, pos))
        {
            case Zone::startEdge:
            case Zone::endEdge:     return "Trascina il bordo per allungare o accorciare la clip";
            case Zone::fadeIn:      return "Trascina verso destra per far entrare il suono poco alla volta";
            case Zone::fadeOut:     return "Trascina verso sinistra per far sfumare il suono";
            case Zone::body:        break;
        }

        return juce::String::fromUTF8 ("Clip: trascina per spostarla, Ctrl+trascina per copiarla \xc2\xb7 Shift+clic ne aggiunge altre \xc2\xb7 clic destro per il menu");
    }

    if (dynamic_cast<te::FolderTrack*> (rowAtY (pos.y)) != nullptr)
        return juce::String::fromUTF8 ("Le clip delle tracce del gruppo \xc2\xb7 doppio clic apre o chiude il gruppo") + zoomHint;

    if (auto t = trackAtY (pos.y))
    {
        if (freeze::isFrozen (*t))
            return freezeui::frozenNotice (*t);

        return juce::String::fromUTF8 ("Clic: sposta la testina \xc2\xb7 trascina: seleziona pi\xc3\xb9 clip \xc2\xb7 doppio clic: nuova clip MIDI") + zoomHint;
    }

    return {};
}

double ArrangementView::gridBeats() const
{
    if (! adaptiveGrid)
        return snapBeats;

    const double bar = edit != nullptr ? arrangement::barLength (*edit).inBeats() : 4.0;
    return arrangement::adaptiveGridBeats (pixelsPerBeat, bar);
}

void ArrangementView::updateSnapButton()
{
    const double bar = edit != nullptr ? arrangement::barLength (*edit).inBeats() : 4.0;
    const auto text = "Griglia: " + (adaptiveGrid ? "auto " + arrangement::gridName (gridBeats(), bar)
                                                   : arrangement::gridName (snapBeats, bar));

    if (snapButton.getButtonText() != text)
        snapButton.setButtonText (text);
}

void ArrangementView::showSnapMenu()
{
    juce::PopupMenu m;
    m.addItem ("Adattiva (segue lo zoom)", true, adaptiveGrid, [this]
    {
        adaptiveGrid = true;
        updateSnapButton();
        repaint();
    });
    m.addSeparator();
    const std::pair<const char*, double> sizes[] = { { "1 battuta", 0.0 }, { "1/2", 2.0 }, { "1/4", 1.0 },
                                                     { "1/8", 0.5 }, { "1/16", 0.25 } };

    for (auto [name, beats] : sizes)
    {
        const double value = beats > 0.0 ? beats : (edit != nullptr ? arrangement::barLength (*edit).inBeats() : 4.0);
        m.addItem (name, true, ! adaptiveGrid && std::abs (snapBeats - value) < 1.0e-6, [this, value]
        {
            snapBeats = value;
            adaptiveGrid = false;
            updateSnapButton();
            repaint();
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&snapButton));
}

//==============================================================================
bool ArrangementView::isInterestedInFileDrag (const juce::StringArray& files)
{
    juce::File f (files[0]);
    return f.hasFileExtension (te::soundFileExtensions) || f.hasFileExtension (te::midiFileExtensions);
}

void ArrangementView::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropFile (juce::File (files[0]), { x, y });
}

bool ArrangementView::isInterestedInDragSource (const SourceDetails& d)
{
    return edit != nullptr && (DeviceDrag::from (d) != nullptr || d.description.toString().startsWith ("file:"));
}

int ArrangementView::trackIndexAtY (int y) const
{
    if (edit == nullptr || y < lanesArea().getY() || y >= lanesArea().getBottom())
        return -1;

    const int count = (int) getRows().size();

    for (int i = 0; i < count; ++i)
        if (y >= laneTop (i) && y < laneTop (i + 1))
            return i;

    return -1;
}

void ArrangementView::itemDragMove (const SourceDetails& d)
{
    const int index = DeviceDrag::from (d) == nullptr ? -1 : isOnMaster (d.localPosition) ? masterDrop : trackIndexAtY (d.localPosition.y);

    if (index != deviceDropTrack)
    {
        deviceDropTrack = index;
        repaint();
    }
}

void ArrangementView::itemDragExit (const SourceDetails&)
{
    deviceDropTrack = -1;
    repaint();
}

void ArrangementView::paintOverChildren (juce::Graphics& g)
{
    if (deviceDropTrack == -1)
        return;

    juce::Graphics::ScopedSaveState s (g);

    if (deviceDropTrack != masterDrop)
        g.reduceClipRegion (lanesArea().withLeft (0));

    const auto r = deviceDropTrack == masterDrop ? masterRow().toFloat() : getLocalBounds().reduced (padding - 2, 0).withTop (laneTop (deviceDropTrack)).withBottom (laneTop (deviceDropTrack + 1)).toFloat().reduced (1.0f);
    g.setColour (colours::accent.withAlpha (0.10f));
    g.fillRoundedRectangle (r, metrics::radius);
    g.setColour (colours::accent);
    g.drawRoundedRectangle (r, metrics::radius, 2.0f);
}

void ArrangementView::dropDevice (const DeviceDrag& device, juce::Point<int> pos)
{
    const auto rows = getRows();
    const int index = trackIndexAtY (pos.y);
    te::Track::Ptr t = isOnMaster (pos) ? static_cast<te::Track*> (edit->getMasterTrack()) : index >= 0 ? rows[(size_t) index] : nullptr;
    const bool isNew = t == nullptr;

    // Sotto le tracce ne nasce una nuova, nella stessa voce di annulla
    if (isNew)
        t = session::addTrack (*edit);

    if (t == nullptr)
        return;

    const auto message = device.dropOn (*t, ! isNew);

    if (onTrackSelected)
        onTrackSelected (t.get());

    if (onStatus)
        onStatus (message);
}

void ArrangementView::itemDropped (const SourceDetails& d)
{
    itemDragExit (d);

    if (auto device = DeviceDrag::from (d))
    {
        dropDevice (*device, d.localPosition);
        return;
    }

    dropFile (juce::File (d.description.toString().fromFirstOccurrenceOf ("file:", false, false)), d.localPosition);
}

void ArrangementView::dropFile (const juce::File& f, juce::Point<int> pos)
{
    if (edit == nullptr)
        return;

    auto t = trackAtY (pos.y);

    if (t == nullptr)
    {
        if (onStatus)
            onStatus ("Rilascia il file su una traccia");

        return;
    }

    edit->getUndoManager().beginNewTransaction ("Importa " + f.getFileName());
    const auto start = te::BeatPosition::fromBeats (std::floor (juce::jmax (0.0, beatForX (pos.x)) / gridBeats()) * gridBeats());

    if (auto c = arrangement::createClipFromFile (*t, start, f))
    {
        selectClip (c);

        if (onStatus)
            onStatus ("Importato " + f.getFileName() + " su " + t->getName());
    }
    else if (onStatus)
    {
        onStatus ("Formato non supportato: " + f.getFileName());
    }
}

} // namespace sonora
