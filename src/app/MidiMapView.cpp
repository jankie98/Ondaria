/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "MidiMapView.h"
#include "Surface.h"

namespace sonora
{

using midimap::Binding;
using midimap::Router;
using midimap::Source;

namespace
{
    const juce::Identifier targetProperty ("midiTarget");
    const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");

    // Un'associazione si chiede anche dai menu dei comandi, che non conoscono la finestra
    Router* activeRouter = nullptr;

    /** Per i pulsanti piccoli: "21", "C3", "P5". */
    juce::String shortName (const Source& s)
    {
        switch (s.kind)
        {
            case Source::Kind::controller:  return juce::String (s.number);
            case Source::Kind::note:        return s.getName().fromLastOccurrenceOf (" ", false, false);
            case Source::Kind::program:     return "P" + juce::String (s.number + 1);
            case Source::Kind::pitchBend:   return "PB";
        }

        return {};
    }

    constexpr int headerHeight = 48, rowHeight = 46, optionHeight = 36;
}

//==============================================================================
void midiui::mark (juce::Component& c, const juce::String& target)
{
    c.getProperties().set (targetProperty, target);
}

void midiui::addMenuItems (juce::PopupMenu& m, const juce::String& target)
{
    if (activeRouter == nullptr || ! activeRouter->find (target).has_value())
        return;

    const auto bindings = activeRouter->getBindingsFor (target);

    m.addItem (bindings.empty() ? "Associa MIDI..." : "Associa un altro comando MIDI...", [target]
    {
        if (activeRouter != nullptr)
            activeRouter->learn (target);
    });

    for (auto& b : bindings)
        m.addItem ("Togli " + b.source.getName(), [id = b.id]
        {
            if (activeRouter != nullptr)
                activeRouter->remove (id);
        });
}

//==============================================================================
MidiMapOverlay::MidiMapOverlay (juce::Component& r, Router& toUse) : root (r), router (toUse)
{
    setWantsKeyboardFocus (false);
    activeRouter = &router;
}

void MidiMapOverlay::setActive (bool on)
{
    setVisible (on);

    if (! on)
    {
        stopTimer();
        places.clear();
        hovered = -1;
        return;
    }

    startTimerHz (12);
    timerCallback();
}

/** Le zone dei componenti visibili, tagliate dove finisce chi li contiene (un viewport, una lista). */
void MidiMapOverlay::collect (juce::Component& c, juce::Rectangle<int> visible, std::vector<Place>& result) const
{
    if (! c.isVisible() || &c == this)
        return;

    const auto area = root.getLocalArea (&c, c.getLocalBounds()).getIntersection (visible);

    if (area.isEmpty())
        return;

    if (const auto target = c.getProperties()[targetProperty].toString(); target.isNotEmpty())
        result.push_back ({ { area, target }, &c, {}, {} });

    if (auto provider = dynamic_cast<midiui::ZoneProvider*> (&c))
        for (auto& z : provider->getMidiZones())
            if (const auto r = root.getLocalArea (&c, z.area).getIntersection (area); ! r.isEmpty())
                result.push_back ({ { r, z.target }, &c, {}, {} });

    for (auto* child : c.getChildren())
        collect (*child, area, result);
}

void MidiMapOverlay::timerCallback()
{
    std::vector<Place> now;
    collect (root, root.getLocalBounds(), now);
    std::map<juce::String, std::pair<juce::String, juce::String>> labels;

    for (auto& b : router.getBindings())
        labels[b.target] = { b.source.getName(), shortName (b.source) };

    for (auto& p : now)
        if (const auto it = labels.find (p.zone.target); it != labels.end())
            std::tie (p.label, p.shortLabel) = it->second;

    if (now == places && learning == router.getLearningTarget())
        return;

    places = std::move (now);
    learning = router.getLearningTarget();
    hovered = placeAt (getMouseXYRelative());
    repaint();
}

int MidiMapOverlay::placeAt (juce::Point<int> p) const
{
    // L'ultimo sta sopra
    for (int i = (int) places.size(); --i >= 0;)
        if (places[(size_t) i].zone.area.contains (p))
            return i;

    return -1;
}

bool MidiMapOverlay::hitTest (int x, int y)     { return placeAt ({ x, y }) >= 0; }

void MidiMapOverlay::paint (juce::Graphics& g)
{
    const auto font = fonts::mono (11.0f);

    for (int i = 0; i < (int) places.size(); ++i)
    {
        auto& p = places[(size_t) i];
        const auto r = p.zone.area.toFloat().reduced (0.5f);
        const float radius = juce::jmin (metrics::radius, r.getHeight() * 0.3f);
        const bool chosen = p.zone.target == learning, mapped = p.label.isNotEmpty();
        g.setColour (colours::accent.withAlpha (chosen ? 0.45f : i == hovered ? 0.32f : mapped ? 0.24f : 0.17f));
        g.fillRoundedRectangle (r, radius);

        g.setColour (colours::accent.withAlpha (chosen || i == hovered ? 1.0f : mapped ? 0.7f : 0.4f));
        g.drawRoundedRectangle (r, radius, chosen ? 2.0f : 1.0f);

        if (! mapped)
            continue;

        // Il nome del comando fisico, o solo il numero dove non ci sta
        const float room = r.getWidth() - 4.0f;
        const bool fits = juce::GlyphArrangement::getStringWidth (font, p.label) + 8.0f <= room;
        const auto& text = fits ? p.label : p.shortLabel;

        const float width = juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidth (font, text) + 8.0f);
        // Su una manopola sta sul cappuccio, per non coprire il nome che ha sotto
        const bool knob = r.getHeight() > 44.0f && r.getHeight() < 1.6f * r.getWidth();
        auto chip = (knob ? r.withHeight (r.getHeight() * 0.6f) : r).withSizeKeepingCentre (width, juce::jmin (16.0f, r.getHeight()));

        // Le righe con un nome lungo, come clip e scene, ce l'hanno in fondo
        if (r.getWidth() > 90.0f && r.getWidth() > 2.0f * r.getHeight())
            chip.setX (r.getRight() - chip.getWidth() - 6.0f);

        const auto fill = theme::fill (colours::accent);
        g.setColour (fill);
        g.fillRoundedRectangle (chip, 4.0f);
        g.setColour (theme::textOn (fill));
        g.setFont (font);
        g.drawText (text, chip, juce::Justification::centred, false);
    }
}

void MidiMapOverlay::mouseMove (const juce::MouseEvent& e)
{
    if (const int now = placeAt (e.getPosition()); std::exchange (hovered, now) != now)
        repaint();
}

void MidiMapOverlay::mouseExit (const juce::MouseEvent&)
{
    if (std::exchange (hovered, -1) >= 0)
        repaint();
}

void MidiMapOverlay::mouseDown (const juce::MouseEvent& e)
{
    const int index = placeAt (e.getPosition());

    if (index < 0)
        return;

    const auto target = places[(size_t) index].zone.target;

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;

        if (const auto t = router.find (target))
            m.addSectionHeader (t->name);

        midiui::addMenuItems (m, target);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition().withDeletionCheck (*this));
        return;
    }

    // Un secondo clic lascia stare
    target == router.getLearningTarget() ? router.stopLearning() : router.learn (target);
    timerCallback();
}

void MidiMapOverlay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // La rotella scorre quello che sta sotto, senza muovere la manopola
    const int index = placeAt (e.getPosition());

    if (index < 0)
        return;

    std::vector<Place> now;
    collect (root, root.getLocalBounds(), now);
    auto* owner = places[(size_t) index].owner;

    if (std::none_of (now.begin(), now.end(), [owner] (auto& p) { return p.owner == owner; }))
        return;

    if (dynamic_cast<midiui::ZoneProvider*> (owner) == nullptr)
        owner = owner->getParentComponent();

    if (owner != nullptr)
        owner->mouseWheelMove (e.getEventRelativeTo (owner), w);
}

juce::String MidiMapOverlay::getHintAt (juce::Point<int> p)
{
    const int index = placeAt (p);

    if (index < 0)
        return {};

    auto& place = places[(size_t) index];
    const auto t = router.find (place.zone.target);
    return (t.has_value() ? t->name : juce::String())
             + (place.label.isEmpty() ? juce::String ("  ") + dot + "  clic, poi muovi un controllo del controller"
                                      : ": " + place.label + "  " + dot + "  clic per cambiarlo, clic destro per toglierlo");
}

//==============================================================================
/** Un'associazione: chiusa dice chi muove cosa, aperta mostra come. */
class MidiMapPanel::Row final : public juce::Component
{
public:
    Row (MidiMapPanel& p, const Binding& b) : panel (p)
    {
        modeButton.setTooltip ("Che cosa manda il controller");
        modeButton.onClick = [this] { showModes(); };
        curveButton.setTooltip ("Come risponde lungo la corsa: utile con i pedali di volume e wah");
        curveButton.onClick = [this] { showCurves(); };

        for (auto* b2 : { &modeButton, &curveButton })
            b2->setBaseColour (colours::panelLight);

        fromNumber.onChange = [this] (double v) { change ([v] (Binding& x) { x.minimum = (float) v / 100.0f; }); };
        toNumber.onChange = [this] (double v) { change ([v] (Binding& x) { x.maximum = (float) v / 100.0f; }); };
        swapButton.setTooltip ("Inverti il verso");
        swapButton.onClick = [this] { change ([] (Binding& x) { std::swap (x.minimum, x.maximum); }); };
        takeoverButton.setTooltip ("Il valore non salta quando tocchi la manopola: aspetta che arrivi dove si trova");
        takeoverButton.onClick = [this] { change ([on = takeoverButton.getToggleState()] (Binding& x) { x.takeover = on; }); };
        removeButton.setBaseColour (colours::panelLight);
        removeButton.onClick = [this] { panel.router.remove (binding.id); };

        for (auto* c : std::initializer_list<juce::Component*> { &modeButton, &curveButton, &fromNumber, &toNumber, &swapButton, &takeoverButton, &removeButton })
        {
            c->setWantsKeyboardFocus (false);
            addChildComponent (c);
        }

        set (b);
    }

    void set (const Binding& b)
    {
        binding = b;
        const auto target = panel.router.find (b.target);
        found = target.has_value();
        kind = found ? target->kind : midimap::Kind::trigger;
        name = found ? target->name : b.name + juce::String::fromUTF8 (" (qui non c'\xc3\xa8)");
        modeButton.setButtonText (midimap::getModeName (b.mode));
        curveButton.setButtonText (midimap::getCurveName (b.curve));
        fromNumber.setValue (b.minimum * 100.0f, juce::dontSendNotification);
        toNumber.setValue (b.maximum * 100.0f, juce::dontSendNotification);
        takeoverButton.setToggleState (b.takeover, juce::dontSendNotification);
        resized();
        repaint();
    }

    const Binding& get() const      { return binding; }
    bool isOpen() const             { return panel.openRow == binding.id; }

    int getWantedHeight() const
    {
        const int options = (hasModes() ? 1 : 0) + (hasRange() ? 1 : 0) + (isKnob() ? 1 : 0);
        return isOpen() ? rowHeight + options * optionHeight + 28 + 14 : rowHeight;
    }

    /** La spia si accende quando il suo comando si muove. */
    void setLit (bool b)
    {
        if (std::exchange (lit, b) != b)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto all = getLocalBounds().toFloat().withTrimmedBottom (4.0f);
        isOpen() ? surface::panel (g, all) : surface::raised (g, all, 8.0f, isMouseOver (true));
        auto r = getLocalBounds().withHeight (rowHeight - 4).reduced (12, 5);
        icons::draw (g, isOpen() ? icons::chevron (0) : icons::chevron (1), r.removeFromRight (12).withSizeKeepingCentre (10, 10).toFloat(), colours::textDim);
        r.removeFromRight (8);
        surface::led (g, r.removeFromLeft (8).toFloat().getCentre(), 7.0f, colours::accent, lit);
        r.removeFromLeft (10);
        g.setColour (found ? colours::text : colours::textDim);
        g.setFont (fonts::ui (13.0f, fonts::Weight::medium));
        g.drawText (name, r.removeFromTop (r.getHeight() / 2 + 1), juce::Justification::centredLeft, true);
        g.setColour (colours::textMid);
        g.setFont (fonts::mono (11.0f));
        g.drawText (binding.source.getName() + dot + binding.source.device
                      + (binding.source.channel > 1 ? dot + "canale " + juce::String (binding.source.channel) : juce::String()),
                    r, juce::Justification::centredLeft, true);

        if (! isOpen())
            return;

        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));

        for (auto& [area, text] : captions)
            g.drawText (text, area, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        captions.clear();
        const bool open = isOpen();
        modeButton.setVisible (open && hasModes());
        curveButton.setVisible (open && isKnob());
        takeoverButton.setVisible (open && isKnob());

        for (auto* c : std::initializer_list<juce::Component*> { &fromNumber, &toNumber, &swapButton })
            c->setVisible (open && hasRange());

        removeButton.setVisible (open);

        if (! open)
            return;

        auto r = getLocalBounds().withTrimmedTop (rowHeight).withTrimmedBottom (4).reduced (12, 0);
        const auto line = [&r] { auto l = r.removeFromTop (28); r.removeFromTop (optionHeight - 28); return l; };
        const auto caption = [this] (juce::Rectangle<int>& l, const juce::String& text) { captions.push_back ({ l.removeFromLeft (76), text }); };

        if (hasModes())
        {
            auto l = line();
            caption (l, "Come agisce");
            modeButton.setBounds (l);
        }

        if (hasRange())
        {
            auto l = line();
            caption (l, "Da / a");
            fromNumber.setBounds (l.removeFromLeft (74));
            l.removeFromLeft (6);
            swapButton.setBounds (l.removeFromLeft (28));
            l.removeFromLeft (6);
            toNumber.setBounds (l.removeFromLeft (74));
        }

        if (isKnob())
        {
            auto l = line();
            caption (l, "Risposta");
            curveButton.setBounds (l);
        }

        auto l = r.removeFromTop (28);
        removeButton.setBounds (l.removeFromRight (64));
        takeoverButton.setBounds (l);
    }

    void mouseEnter (const juce::MouseEvent&) override      { repaint(); }
    void mouseExit (const juce::MouseEvent&) override       { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.y < rowHeight && e.mouseWasClicked())
            panel.refresh (isOpen() ? -binding.id : binding.id);
    }

private:
    bool hasModes() const       { return midimap::getModes (kind, binding.source.kind).size() > 1; }
    bool hasRange() const       { return kind == midimap::Kind::value; }
    bool isKnob() const         { return hasRange() && binding.mode == midimap::Mode::absolute; }

    void change (const std::function<void (Binding&)>& edit)
    {
        auto b = binding;
        edit (b);
        panel.router.update (b);
    }

    void showModes()
    {
        juce::PopupMenu m;

        for (auto mode : midimap::getModes (kind, binding.source.kind))
            m.addItem (midimap::getModeName (mode), true, mode == binding.mode, [safe = juce::Component::SafePointer (this), mode]
            {
                if (safe != nullptr)
                    safe->change ([mode] (Binding& b) { b.mode = mode; });
            });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (modeButton));
    }

    void showCurves()
    {
        juce::PopupMenu m;

        for (auto c : { midimap::Curve::linear, midimap::Curve::gentle, midimap::Curve::quick })
            m.addItem (midimap::getCurveName (c), true, c == binding.curve, [safe = juce::Component::SafePointer (this), c]
            {
                if (safe != nullptr)
                    safe->change ([c] (Binding& b) { b.curve = c; });
            });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (curveButton));
    }

    MidiMapPanel& panel;
    Binding binding;
    midimap::Kind kind = midimap::Kind::trigger;
    juce::String name;
    bool found = true, lit = false;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;

    FlatButton modeButton { {}, 12.0f }, curveButton { {}, 12.0f }, removeButton { "Togli", 12.0f };
    DragNumber fromNumber { 0.0, 100.0, 1.0, 0, "%" }, toNumber { 0.0, 100.0, 1.0, 0, "%" };
    IconButton swapButton { "Inverti", icons::swap() };
    juce::ToggleButton takeoverButton { "Aggancio morbido" };
};

/** Le righe, divise tra quelle del progetto e quelle di tutti i progetti. */
struct MidiMapPanel::List final : public juce::Component
{
    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.0f, fonts::Weight::medium));

        for (auto& [y, text] : titles)
            g.drawText (text, 2, y, getWidth(), 22, juce::Justification::centredLeft, true);

        if (rows.isEmpty())
            g.drawFittedText ("Nessuna associazione: quelle che crei compaiono qui.", getLocalBounds().withHeight (60).reduced (2, 0),
                              juce::Justification::centredLeft, 2, 1.0f);
    }

    juce::OwnedArray<Row> rows;
    std::vector<std::pair<int, juce::String>> titles;
};

//==============================================================================
MidiMapPanel::MidiMapPanel (Router& r) : router (r), list (std::make_unique<List>())
{
    viewport.setViewedComponent (list.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    addAndMakeVisible (viewport);

    closeButton.setTooltip ("Chiudi (Ctrl+M o Esc)");
    closeButton.onClick = [this] { if (onClose != nullptr) onClose(); };
    cancelButton.onClick = [this] { router.stopLearning(); };
    settingsButton.onClick = [this] { if (onShowMidiSettings != nullptr) onShowMidiSettings(); };
    commandsButton.setTooltip ("Associa un comando che qui non si vede");
    commandsButton.onClick = [this] { showCommands(); };

    for (auto* b : { &cancelButton, &settingsButton, &commandsButton })
        b->setBaseColour (colours::panelLight);

    for (auto* c : std::initializer_list<juce::Component*> { &closeButton, &commandsButton, &cancelButton, &settingsButton })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }

    setOpaque (true);
}

MidiMapPanel::~MidiMapPanel()       { viewport.setViewedComponent (nullptr, false); }

void MidiMapPanel::visibilityChanged()
{
    if (! isVisible())
        return stopTimer();

    refresh();
    timerCallback();
    startTimerHz (12);
}

/** reveal negativo: chiude quella riga. */
void MidiMapPanel::refresh (int reveal)
{
    const auto bindings = router.getBindings();

    if (reveal != 0)
    {
        const bool closes = openRow != 0 && reveal == -openRow
                             && std::none_of (bindings.begin(), bindings.end(), [reveal] (auto& b) { return b.id == reveal; });
        openRow = closes ? 0 : reveal;
    }

    auto& rows = list->rows;
    bool same = rows.size() == (int) bindings.size();

    for (int i = 0; same && i < rows.size(); ++i)
        same = rows[i]->get().id == bindings[(size_t) i].id;

    // Le stesse righe restano: una di loro puo' essere sotto il mouse in questo momento
    if (! same)
        rows.clear();

    for (int i = 0; i < (int) bindings.size(); ++i)
    {
        if (same)
            rows[i]->set (bindings[(size_t) i]);
        else
            list->addAndMakeVisible (rows.add (new Row (*this, bindings[(size_t) i])));
    }

    layOutRows();

    if (reveal != 0)
        for (auto* row : rows)
            if (row->isOpen())
                viewport.setViewPosition (0, juce::jlimit (juce::jmax (0, row->getBottom() - viewport.getHeight()), row->getY(), viewport.getViewPositionY()));
}

void MidiMapPanel::layOutRows()
{
    const int width = viewport.getWidth() - viewport.getScrollBarThickness() - 2;
    int y = 0;
    list->titles.clear();

    for (const bool isGlobal : { false, true })
    {
        bool first = true;

        for (auto* row : list->rows)
        {
            if (row->get().isGlobal() != isGlobal)
                continue;

            if (std::exchange (first, false))
            {
                y += y > 0 ? 8 : 0;
                list->titles.push_back ({ y, isGlobal ? "In tutti i progetti" : "In questo progetto" });
                y += 26;
            }

            row->setBounds (0, y, width, row->getWantedHeight());
            row->resized();
            y += row->getHeight();
        }
    }

    list->setSize (juce::jmax (1, width), juce::jmax (60, y));
    list->repaint();
}

void MidiMapPanel::showCommands()
{
    juce::PopupMenu m;

    for (auto& c : router.getCommands())
        m.addItem (c.name, true, ! router.getBindingsFor (c.target).empty(), [this, safe = juce::Component::SafePointer (this), target = c.target]
        {
            if (safe != nullptr)
                router.learn (target);
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (commandsButton).withDeletionCheck (*this));
}

void MidiMapPanel::timerCallback()
{
    const auto target = router.getLearningTarget();
    const auto controllers = getControllers != nullptr ? getControllers() : juce::StringArray();
    const auto now = juce::Time::getMillisecondCounter();
    juce::String newInstruction, newDetail, newActivity;

    if (controllers.isEmpty())
    {
        newInstruction = "Nessun controller MIDI collegato";
        newDetail = "Collegalo al computer: compare qui da solo. Se non compare, controlla che sia acceso nelle impostazioni.";
    }
    else if (target.isNotEmpty())
    {
        const auto t = router.find (target);
        newInstruction = t.has_value() ? t->name : juce::String();
        newDetail = "Adesso muovi una manopola, premi un pulsante o un pedale del controller.";
    }
    else
    {
        newInstruction = "Clicca un comando arancione";
        newDetail = juce::String::fromUTF8 ("Poi muovi la manopola o premi il pulsante che lo deve controllare. Quelli gi\xc3\xa0 associati mostrano il loro numero.");
    }

    std::optional<Source> moved;

    if (const auto last = router.getLastActivity())
    {
        if (std::exchange (activityCount, last->count) != last->count)
            activityTime = now;

        newActivity = last->source.getName() + " = " + juce::String (last->value) + dot + last->source.device;

        if (now - activityTime < 250)
            moved = last->source;
    }

    for (auto* row : list->rows)
        row->setLit (moved.has_value() && row->get().source == *moved);

    const bool nowLearning = target.isNotEmpty() && ! controllers.isEmpty(), nowConnected = ! controllers.isEmpty();

    if (newInstruction == instruction && newDetail == detail && newActivity == activity && nowLearning == learning && nowConnected == connected)
        return;

    instruction = newInstruction;
    detail = newDetail;
    activity = newActivity;
    learning = nowLearning;
    connected = nowConnected;
    resized();
    repaint();
}

void MidiMapPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::sidebar);
    g.setColour (colours::divider);
    g.fillRect (0, 0, 1, getHeight());

    g.setColour (colours::text);
    g.setFont (fonts::ui (14.0f, fonts::Weight::semibold));
    g.drawText ("Associa MIDI", 16, 0, 200, headerHeight, juce::Justification::centredLeft);

    surface::panel (g, card.toFloat());

    if (learning)
        surface::ring (g, card.toFloat(), 8.0f, colours::accent);

    auto r = card.reduced (14, 12);
    g.setColour (learning ? theme::readable (colours::accent) : colours::text);
    g.setFont (fonts::ui (13.5f, fonts::Weight::semibold));
    g.drawText (instruction, r.removeFromTop (18), juce::Justification::centredLeft, true);
    r.removeFromTop (4);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.5f));
    g.drawFittedText (detail, r.removeFromTop (48), juce::Justification::topLeft, 3, 1.0f);

    g.setColour (colours::textDim);
    g.setFont (fonts::mono (11.0f));
    g.drawText (activity.isNotEmpty() ? activity : connected ? juce::String ("In attesa del controller...") : juce::String(), activityArea, juce::Justification::centredLeft, true);
}

void MidiMapPanel::resized()
{
    auto r = getLocalBounds();
    closeButton.setBounds (r.removeFromTop (headerHeight).reduced (10, 9).removeFromRight (30));
    r.reduce (12, 0);

    const bool hasButton = learning || ! connected;
    card = r.removeFromTop (hasButton ? 134 : 94);
    const auto button = card.reduced (14, 12).removeFromBottom (28);
    cancelButton.setVisible (learning);
    settingsButton.setVisible (! connected);
    cancelButton.setBounds (button.withWidth (104));
    settingsButton.setBounds (button.withWidth (140));

    activityArea = r.removeFromTop (30).reduced (2, 0);
    commandsButton.setBounds (r.removeFromBottom (44).withSizeKeepingCentre (r.getWidth(), 30));
    r.removeFromBottom (4);
    viewport.setBounds (r);
    layOutRows();
}

} // namespace sonora
