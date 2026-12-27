/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarCompareView.h"
#include "GuitarStage.h"
#include "MidiMapView.h"
#include "Surface.h"

namespace te = tracktion;

namespace sonora
{

using Kind = guitar::Version::Kind;

namespace
{
    juce::String utf8 (const char* s)       { return juce::String::fromUTF8 (s); }

    juce::Colour versionColour (int index)
    {
        const juce::uint32 all[] = { 0xffff8fa3, 0xffbd8cff, 0xff3fcbe8, 0xff5fc9a8, 0xffe8c84f };
        return juce::Colour (all[index % 5]);
    }

    juce::String nameOf (const guitar::Version& v)
    {
        return v.kind == Kind::now ? juce::String ("Suono di adesso") : v.kind == Kind::recorded ? juce::String ("Suono registrato") : v.name;
    }

    juce::String versionsText (int n)           { return n == 1 ? juce::String ("1 versione") : juce::String (n) + " versioni"; }
}

//==============================================================================
/** Un suono con cui si puo' sentire la presa. */
class GuitarCompareBar::Card final : public juce::Button
{
public:
    explicit Card (GuitarCompareBar& b) : juce::Button ({}), bar (b), menuButton (utf8 ("Altro su questa versione"), icons::more())
    {
        onClick = [this] { bar.listenTo (version); };
        menuButton.setIconSize (15.0f);
        menuButton.onClick = [this] { bar.showMenu (version, menuButton); };
        addChildComponent (menuButton);
    }

    void show (const guitar::Version& v, int number, bool on, te::AudioTrack& guitar)
    {
        if (v.clip != version.clip || thumbnail == nullptr)
        {
            auto w = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (guitar.edit, v.clip));
            thumbnail = w != nullptr ? std::make_unique<te::SmartThumbnail> (guitar.edit.engine, te::AudioFile (guitar.edit.engine, w->getOriginalFile()), *this, &guitar.edit) : nullptr;
        }

        const auto soundTrack = guitar::findSoundTrack (guitar);
        const auto newColour = v.kind == Kind::now ? guitar.getColour() : v.kind == Kind::recorded && soundTrack != nullptr ? soundTrack->getColour() : versionColour (number - 1);
        const auto newDetail = v.kind == Kind::now ? juce::String ("Segue le manopole")
                             : v.kind == Kind::recorded ? juce::String ("Con la chitarra")
                             : "Versione " + juce::String (number) + (std::abs (v.matchDb) < 0.05f ? juce::String() : ", " + juce::String (v.matchDb > 0.0f ? "+" : "") + juce::String (v.matchDb, 1) + " dB");

        if (v.clip != version.clip || v.kind != version.kind || newColour != colour || newDetail != detail || nameOf (v) != getButtonText())
        {
            version = v;
            colour = newColour;
            detail = newDetail;
            setButtonText (nameOf (v));
            setTooltip (v.kind == Kind::now ? utf8 ("La chitarra pulita attraverso ampli ed effetti di adesso: muovi le manopole e senti la differenza")
                        : v.kind == Kind::recorded ? utf8 ("Il suono com'era quando l'hai registrato") : v.name + utf8 (", gi\xc3\xa0 pronto: cambiare le manopole non lo tocca"));
            repaint();
        }

        setToggleState (on, juce::dontSendNotification);
        menuButton.setVisible (v.kind == Kind::made);
    }

    const guitar::Version& getVersion() const       { return version; }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto area = getLocalBounds().toFloat();
        const bool on = getToggleState();
        surface::raised (g, area, 8.0f, over, down, on ? colours::accent.withAlpha (0.22f) : juce::Colour());

        if (on)
            surface::ring (g, area.reduced (0.75f), 8.0f, colours::accent);

        auto r = getLocalBounds().reduced (10, 0);
        surface::led (g, r.removeFromLeft (8).toFloat().getCentre(), 8.0f, colours::accent, on);
        r.removeFromLeft (9);

        if (menuButton.isVisible())
            r.removeFromRight (24);

        // L'onda sta accanto al nome se resta posto per leggerlo
        if (const int width = juce::jmin (56, r.getWidth() - 124); width >= 40 && thumbnail != nullptr && thumbnail->getTotalLength() > 0.0)
        {
            const auto wave = r.removeFromRight (width).toFloat().withSizeKeepingCentre ((float) width, 20.0f);
            const double length = thumbnail->getTotalLength();
            const float gain = 0.95f / juce::jmax (0.08f, TakeLane::peakOf (*thumbnail, 0.0, length));
            surface::wave (g, wave, colour.withMultipliedAlpha (on ? 1.0f : 0.65f), [&] (float x0, float x1) { return juce::jmin (1.0f, TakeLane::peakOf (*thumbnail, x0 * length, x1 * length) * gain); });
            r.removeFromRight (6);
        }

        g.setColour (colours::text);
        g.setFont (fonts::ui (12.5f, fonts::Weight::semibold));

        // Nelle finestre basse resta solo il nome
        if (getHeight() < 34)
            return g.drawText (getButtonText(), r, juce::Justification::centredLeft, true);

        r = r.withSizeKeepingCentre (r.getWidth(), 32);
        g.drawText (getButtonText(), r.removeFromTop (17), juce::Justification::centredLeft, true);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (11.0f));
        g.drawText (detail, r, juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        menuButton.setBounds (getLocalBounds().removeFromRight (34));
    }

private:
    GuitarCompareBar& bar;
    guitar::Version version;
    juce::String detail;
    juce::Colour colour;
    std::unique_ptr<te::SmartThumbnail> thumbnail;
    IconButton menuButton;
};

//==============================================================================
GuitarCompareBar::GuitarCompareBar (GuitarRemote& r) : remote (r)
{
    lane.setEmptyText ("Registra prima la chitarra pulita, in modo Solo DI o DI e suono");

    replayButton.setTooltip ("Riascolta la presa dall'inizio con il suono scelto");
    replayButton.onClick = [this] { replay(); };
    repeatButton.setDrawsBackground (true);
    repeatButton.setClickingTogglesState (true);
    repeatButton.setToggleState (true, juce::dontSendNotification);
    repeatButton.setTooltip ("Arrivata in fondo, la presa ricomincia");

    for (auto* b : { &previousTake, &nextTake })
    {
        b->setDrawsBackground (true);
        b->onClick = [this, step = b == &previousTake ? -1 : 1]
        {
            const auto now = std::find (takes.begin(), takes.end(), di);
            const auto next = std::distance (takes.begin(), now) + step;

            if (juce::isPositiveAndBelow ((int) next, (int) takes.size()))
                show (takes[(size_t) next]);
        };
        addAndMakeVisible (b);
    }

    volumeButton.setIcon (icons::equaliser());
    volumeButton.setBaseColour (colours::panelLight);
    volumeButton.setOnColours (colours::accent.withAlpha (0.28f), colours::text);
    volumeButton.setTooltip (utf8 ("Porta le versioni al volume di quella registrata, per confrontare il suono e non chi suona pi\xc3\xb9 forte. Il suono di adesso resta com'\xc3\xa8"));
    volumeButton.onClick = [this]
    {
        if (auto track = remote.getGuitar())
        {
            const bool on = ! guitar::hasSameVolume (*track);
            track->edit.getUndoManager().beginNewTransaction (on ? "Stesso volume" : "Volume di ogni versione");
            guitar::setSameVolume (*track, on);
            refresh();
        }
    };

    soundsButton.setIcon (icons::plus());
    soundsButton.setBaseColour (colours::panelLight);
    soundsButton.setTooltip ("Suona questa chitarra pulita con altri preset, anche tanti insieme: ognuno diventa una versione");
    soundsButton.onClick = [this] { if (onChooseSounds) onChooseSounds(); };
    keepButton.setIcon (icons::check());
    keepButton.setBaseColour (colours::accent);
    keepButton.setTextColour (colours::ink);
    keepButton.setTooltip ("Fa una versione con ampli ed effetti di adesso, da confrontare con le altre");
    keepButton.onClick = [this] { keep(); };
    replayButton.setBaseColour (colours::panelLight);
    midiui::mark (replayButton, midimap::targets::command ("comparePlay"));

    viewport.setViewedComponent (&row, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (6);

    for (auto c : std::initializer_list<juce::Component*> { &lane, &replayButton, &repeatButton, &volumeButton, &soundsButton, &keepButton, &viewport })
        addAndMakeVisible (c);
}

GuitarCompareBar::~GuitarCompareBar() = default;

void GuitarCompareBar::trackChanged()
{
    cards.clear();
    versions.clear();
    takes.clear();
    di = {};
    replaying = false;
    lane.set (nullptr, nullptr);
    refresh();
}

void GuitarCompareBar::show (te::EditItemID id)
{
    di = id;
    refresh();
}

te::WaveAudioClip* GuitarCompareBar::getDi() const
{
    auto track = remote.getGuitar();
    return track != nullptr && di.isValid() ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (track->edit, di)) : nullptr;
}

void GuitarCompareBar::refresh()
{
    auto track = remote.getGuitar();

    if (track == nullptr)
        return;

    const bool recording = track->edit.getTransport().isRecording();

    if (! recording)
    {
        // Una presa nuova si mette davanti da sola
        const auto last = takes.empty() ? te::EditItemID() : takes.back();
        takes = guitar::getCleanTakes (*track);

        if (std::find (takes.begin(), takes.end(), di) == takes.end() || (! takes.empty() && takes.back() != last && last.isValid()))
            di = takes.empty() ? te::EditItemID() : takes.back();
    }

    versions = guitar::getVersions (*track, di);

    if (versions.size() != cards.size())
    {
        while (cards.size() > versions.size())
            cards.pop_back();

        while (cards.size() < versions.size())
        {
            cards.push_back (std::make_unique<Card> (*this));
            row.addAndMakeVisible (*cards.back());
        }

        layOutCards();
    }

    for (int i = 0, number = 0; i < (int) versions.size(); ++i)
    {
        auto& v = versions[(size_t) i];
        auto c = te::findClipForID (track->edit, v.clip);
        cards[(size_t) i]->show (v, v.kind == Kind::made ? ++number : 0, c != nullptr && ! c->isMuted(), *track);
        cards[(size_t) i]->setEnabled (! recording);
    }

    auto clip = getDi();
    lane.set (track, nullptr);
    lane.refresh (di);
    updateReplay();

    const bool ready = clip != nullptr && ! recording;
    const int at = (int) std::distance (takes.begin(), std::find (takes.begin(), takes.end(), di));
    previousTake.setEnabled (ready && at > 0);
    nextTake.setEnabled (ready && at + 1 < (int) takes.size());

    for (auto* b : std::initializer_list<juce::Button*> { &replayButton, &repeatButton, &volumeButton, &soundsButton, &keepButton })
        b->setEnabled (ready);

    // Lo scuro si legge solo sull'arancione
    keepButton.setTextColour (ready ? colours::ink : colours::textMid);

    volumeButton.setToggleState (guitar::hasSameVolume (*track), juce::dontSendNotification);

    // Il punto in cui si sta ascoltando; ferma, quanto dura la presa
    double seconds = 0.0;

    if (clip != nullptr)
    {
        const auto range = clip->getEditTimeRange();
        const auto now = track->edit.getTransport().getPosition();
        seconds = track->edit.getTransport().isPlaying() && range.contains (now) ? (now - range.getStart()).inSeconds() : range.getLength().inSeconds();
    }

    const auto text = juce::String::formatted ("%02d:%04.1f", (int) (seconds / 60.0), std::floor (std::fmod (seconds, 60.0) * 10.0) / 10.0);
    const auto note = clip == nullptr ? juce::String ("Nessuna presa") : "Presa " + juce::String (at + 1) + " di " + juce::String (takes.size());

    if (text != timeText || note != noteText)
    {
        timeText = text;
        noteText = note;
        repaint();
    }
}

//==============================================================================
void GuitarCompareBar::replay()
{
    auto clip = getDi();

    if (clip == nullptr || clip->edit.getTransport().isRecording())
        return;

    auto& transport = clip->edit.getTransport();

    if (std::exchange (replaying, false) && transport.isPlaying())
        return transport.stop (false, false);

    transport.setPosition (clip->getPosition().getStart());
    transport.play (false);
    replaying = true;
}

/** In fondo alla presa si ricomincia, o ci si ferma: non si prosegue nel resto del brano. */
void GuitarCompareBar::updateReplay()
{
    if (auto clip = getDi(); clip == nullptr || ! clip->edit.getTransport().isPlaying() || clip->edit.getTransport().isRecording())
    {
        replaying = false;
    }
    else if (auto& transport = clip->edit.getTransport(); replaying && transport.getPosition() >= clip->getPosition().getEnd())
    {
        if (! repeatButton.getToggleState())
        {
            replaying = false;
            transport.stop (false, false);
        }

        transport.setPosition (clip->getPosition().getStart());
    }

    replayButton.setIcon (replaying ? icons::stop() : icons::play());
    replayButton.setButtonText (replayButton.getWidth() < 60 ? "" : replaying ? "Ferma" : "Riascolta");
}

void GuitarCompareBar::listenTo (const guitar::Version& v)
{
    auto track = remote.getGuitar();
    auto clip = track != nullptr ? te::findClipForID (track->edit, v.clip) : nullptr;

    if (clip == nullptr)
        return;

    track->edit.getUndoManager().beginNewTransaction ("Scegli il suono");
    guitar::listenTo (*track, *clip);
    refresh();

    // Con un pedale si puo' arrivare a una scheda fuori vista
    for (auto& c : cards)
        if (c->getVersion().clip == v.clip)
            viewport.setViewPosition (juce::jlimit (juce::jmax (0, c->getRight() - viewport.getWidth()), c->getX(), viewport.getViewPositionX()), 0);

    remote.showMessage (v.kind == Kind::now ? utf8 ("Suono di adesso: muovi le manopole, la chitarra gi\xc3\xa0 registrata le segue") : "Ascolti: " + nameOf (v));
}

void GuitarCompareBar::step()
{
    if (versions.empty())
        return;

    const auto on = std::find_if (cards.begin(), cards.end(), [] (auto& c) { return c->getToggleState(); });
    listenTo (guitar::Version (versions[on == cards.end() ? 0 : (size_t) (std::distance (cards.begin(), on) + 1) % versions.size()]));
}

void GuitarCompareBar::playThrough (const std::vector<guitar::Sound>& sounds)
{
    auto track = remote.getGuitar();
    auto clip = getDi();

    if (track == nullptr || clip == nullptr || sounds.empty())
        return;

    std::vector<te::Clip*> made;
    const auto r = guitar::playThrough (*track, *clip, sounds, &made);
    finish (r, (int) made.size(), versionsText ((int) made.size()) + (made.size() == 1 ? " pronta" : " pronte") + ": un clic su una scheda la fa sentire");
}

void GuitarCompareBar::keep()
{
    auto track = remote.getGuitar();
    auto clip = getDi();

    if (track == nullptr || clip == nullptr || (canEdit != nullptr && ! canEdit()))
        return;

    te::Clip* made = nullptr;
    const auto r = guitar::keepSound (*track, *clip, &made);
    finish (r, made != nullptr ? 1 : 0, "Suono tenuto. Continua a cambiare quello di adesso e confrontali");
}

void GuitarCompareBar::finish (const juce::Result& r, int made, const juce::String& message)
{
    refresh();

    if (made > 0)
    {
        viewport.setViewPosition (juce::jmax (0, row.getWidth() - viewport.getWidth()), 0);
        replaying = false;
        replay();
    }

    remote.showMessage (r.wasOk() ? message : r.getErrorMessage());
}

void GuitarCompareBar::showMenu (const guitar::Version& v, juce::Component& target)
{
    juce::PopupMenu m;
    const auto safe = juce::Component::SafePointer (this);

    m.addItem ("Usa questo suono sulla chitarra", [this, safe, v]
    {
        auto track = safe != nullptr ? remote.getGuitar() : nullptr;

        if (track == nullptr || (canEdit != nullptr && ! canEdit()))
            return;

        track->edit.getUndoManager().beginNewTransaction ("Usa il suono di " + v.name);
        const auto r = guitar::useSoundOf (*track, v.clip);
        remote.showMessage (r.wasOk() ? "Adesso la chitarra suona con " + v.name : r.getErrorMessage());
    });
    m.addItem ("Elimina la versione", [this, safe, v]
    {
        auto track = safe != nullptr ? remote.getGuitar() : nullptr;
        auto clip = track != nullptr ? te::findClipForID (track->edit, v.clip) : nullptr;

        if (clip == nullptr)
            return;

        track->edit.getUndoManager().beginNewTransaction ("Elimina la versione " + v.name);

        // Qualcosa si deve sentire comunque
        if (auto clean = getDi(); clean != nullptr && ! clip->isMuted())
            guitar::listenTo (*track, *clean);

        clip->removeFromParent();
        remote.showMessage ("Versione eliminata: " + v.name + ". Ctrl+Z la riporta");
        refresh();
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

//==============================================================================
void GuitarCompareBar::paint (juce::Graphics& g)
{
    surface::display (g, timeArea.toFloat(), 7.0f);
    g.setColour (colours::displayText);
    g.setFont (fonts::mono (15.0f));
    g.drawText (timeText, timeArea, juce::Justification::centred, false);
    g.setColour (takes.empty() ? colours::textDim : colours::text);
    g.setFont (fonts::ui (12.0f, fonts::Weight::medium));
    g.drawText (noteText, noteArea, juce::Justification::centred, true);
    g.setFont (fonts::ui (12.0f, fonts::Weight::semibold));
    g.drawText ("DI", labelArea, juce::Justification::centredLeft, false);
}

void GuitarCompareBar::resized()
{
    auto r = getLocalBounds();
    const bool wide = r.getWidth() >= 940;
    auto top = r.removeFromTop (juce::jlimit (28, 34, r.getHeight() * 28 / 100));
    r.removeFromTop (6);

    const auto fit = [&top] (juce::Component& c, int width, bool fromRight = false)
    {
        c.setBounds ((fromRight ? top.removeFromRight (width) : top.removeFromLeft (width)).withSizeKeepingCentre (width, 28));
        fromRight ? top.removeFromRight (6) : top.removeFromLeft (6);
    };

    fit (replayButton, wide ? 102 : 32);
    fit (repeatButton, 32);
    top.removeFromLeft (4);
    timeArea = top.removeFromLeft (90);
    top.removeFromLeft (10);
    fit (previousTake, 28);
    noteArea = top.removeFromLeft (wide ? 100 : 88).withTrimmedRight (6);
    fit (nextTake, 28);
    fit (keepButton, wide ? 156 : 32, true);
    fit (soundsButton, wide ? 156 : 32, true);
    fit (volumeButton, wide ? 126 : 32, true);
    soundsButton.setButtonText (wide ? utf8 ("Prova pi\xc3\xb9 preset...") : juce::String());

    auto middle = r.removeFromTop (juce::jlimit (16, 26, r.getHeight() * 32 / 100));
    labelArea = middle.removeFromLeft (28);
    lane.setBounds (middle);
    r.removeFromTop (6);
    viewport.setBounds (r);
    layOutCards();
}

void GuitarCompareBar::layOutCards()
{
    const int n = (int) cards.size(), space = 6, smallest = 176;

    if (n == 0)
        return row.setSize (0, 0);

    const int fair = (viewport.getWidth() - space * (n - 1)) / n;
    const int width = juce::jlimit (smallest, 320, fair), total = width * n + space * (n - 1);

    // Quando si scorre, la barra sta sotto le schede
    row.setSize (total, viewport.getHeight() - (total > viewport.getWidth() ? 8 : 0));

    for (int i = 0; i < n; ++i)
        cards[(size_t) i]->setBounds (i * (width + space), 0, width, row.getHeight());
}

//==============================================================================
class SoundPicker::Row final : public juce::Button
{
public:
    explicit Row (const guitar::Sound& s) : juce::Button (s.name), sound (s)       { setClickingTogglesState (true); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        surface::raised (g, getLocalBounds().toFloat(), 8.0f, over, down, on ? juce::Colour() : colours::background);
        auto r = getLocalBounds().reduced (12, 0);
        const auto box = r.removeFromLeft (17).toFloat().withSizeKeepingCentre (17.0f, 17.0f);

        if (on)
        {
            g.setColour (colours::accent);
            g.fillRoundedRectangle (box, 4.5f);
            icons::draw (g, icons::check(), box.reduced (2.5f), colours::ink);
        }
        else
        {
            g.setColour (colours::textDim);
            g.drawRoundedRectangle (box.reduced (0.75f), 4.5f, 1.5f);
        }

        r.removeFromLeft (12);
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawText (sound.character, r.removeFromRight (110), juce::Justification::centredRight, true);
        g.setColour (colours::text);
        g.setFont (fonts::ui (13.0f, fonts::Weight::medium));
        g.drawText (sound.name, r, juce::Justification::centredLeft, true);
    }

    const guitar::Sound sound;
};

SoundPicker::SoundPicker (GuitarRemote& r) : remote (r), closeButton ("Chiudi (Esc)", icons::close())
{
    setWantsKeyboardFocus (true);
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    cancelButton.setBaseColour (colours::panelLight);
    cancelButton.onClick = [this] { setVisible (false); };
    closeButton.onClick = [this] { setVisible (false); };
    createButton.setBaseColour (colours::accent);
    createButton.setTextColour (colours::ink);
    createButton.onClick = [this]
    {
        std::vector<guitar::Sound> chosen;

        for (auto& row : rows)
            if (row->getToggleState())
                chosen.push_back (row->sound);

        setVisible (false);

        if (auto track = remote.getGuitar(); track != nullptr && guitar::hasSameVolume (*track) != sameVolume.isOn())
        {
            track->edit.getUndoManager().beginNewTransaction ("Stesso volume");
            guitar::setSameVolume (*track, sameVolume.isOn());
        }

        if (onChosen)
            onChosen (chosen);
    };

    for (auto c : std::initializer_list<juce::Component*> { &viewport, &sameVolume, &cancelButton, &createButton, &closeButton })
        addAndMakeVisible (c);
}

SoundPicker::~SoundPicker() = default;

void SoundPicker::show()
{
    auto track = remote.getGuitar();

    if (track == nullptr)
        return;

    rows.clear();

    for (auto& s : remote.getSounds())
    {
        rows.push_back (std::make_unique<Row> (s));
        rows.back()->onClick = [this] { update(); };
        list.addAndMakeVisible (*rows.back());
    }

    sameVolume.setOn (guitar::hasSameVolume (*track));
    update();
    resized();
    viewport.setViewPosition (0, 0);
    setVisible (true);
    toFront (true);
}

void SoundPicker::update()
{
    const auto n = (int) std::count_if (rows.begin(), rows.end(), [] (auto& r) { return r->getToggleState(); });
    createButton.setEnabled (n > 0);
    createButton.setTextColour (n > 0 ? colours::ink : colours::textMid);
    createButton.setButtonText (n == 0 ? juce::String ("Scegli i preset") : "Crea " + versionsText (n));
}

juce::Rectangle<int> SoundPicker::panelArea() const
{
    const int wanted = 204 + (int) rows.size() * 46;
    return getLocalBounds().withSizeKeepingCentre (juce::jmin (560, getWidth() - 20), juce::jmin (wanted, 640, getHeight() - 20));
}

void SoundPicker::paint (juce::Graphics& g)
{
    surface::veil (g);
    const auto area = panelArea();
    surface::sheet (g, area.toFloat());
    auto r = area.reduced (24, 18);
    g.setColour (colours::text);
    g.setFont (fonts::ui (17.0f, fonts::Weight::semibold));
    g.drawText (utf8 ("Prova pi\xc3\xb9 preset"), r.removeFromTop (28), juce::Justification::centredLeft);
    r.removeFromTop (8);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (13.0f));
    g.drawFittedText (utf8 ("La chitarra pulita risuona con ogni preset scelto. Ognuno diventa una versione da confrontare; quelle che hai gi\xc3\xa0 restano."),
                      r.removeFromTop (36), juce::Justification::topLeft, 2, 1.0f);
}

void SoundPicker::resized()
{
    auto r = panelArea().reduced (24, 18);
    closeButton.setBounds (r.withHeight (28).removeFromRight (28));
    r.removeFromTop (28 + 8 + 36 + 10);
    auto bottom = r.removeFromBottom (34);
    createButton.setBounds (bottom.removeFromRight (150));
    bottom.removeFromRight (10);
    cancelButton.setBounds (bottom.removeFromRight (90));
    r.removeFromBottom (12);
    sameVolume.setBounds (r.removeFromBottom (28));
    r.removeFromBottom (8);
    viewport.setBounds (r);

    const int total = (int) rows.size() * 46 - 4;
    list.setSize (r.getWidth() - (total > r.getHeight() ? 12 : 0), total);

    for (int i = 0; i < (int) rows.size(); ++i)
        rows[(size_t) i]->setBounds (0, i * 46, list.getWidth(), 42);
}

void SoundPicker::mouseDown (const juce::MouseEvent& e)
{
    if (! panelArea().contains (e.getPosition()))
        setVisible (false);
}

bool SoundPicker::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey)
        return false;

    setVisible (false);
    return true;
}

} // namespace sonora
