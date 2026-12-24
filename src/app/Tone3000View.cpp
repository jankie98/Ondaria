/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Tone3000View.h"

#include <Tone3000Logos.h>

namespace sonora
{

namespace
{
    juce::String utf8 (const char* s)       { return juce::String::fromUTF8 (s); }

    float widthOf (const juce::Font& f, const juce::String& s)      { return juce::GlyphArrangement::getStringWidth (f, s); }

    /** Il testo va a capo e si ferma con i puntini. */
    void drawParagraph (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r, const juce::Font& f, juce::Colour c)
    {
        const int lines = juce::jmax (1, (int) ((float) r.getHeight() / f.getHeight()));
        g.setColour (c);
        g.setFont (f);
        g.drawFittedText (s, r, juce::Justification::topLeft, lines, 1.0f);
    }
}

//==============================================================================
juce::Image ToneImages::get (const juce::String& url, bool keep)
{
    if (url.isEmpty())
        return {};

    if (auto found = images.find (url); found != images.end())
        return found->second;

    if (asked.insert (url).second)
        client.getImage (url, keep, [this, url] (const tone3000::Status& s, const juce::Image& image)
        {
            // Una che non arriva resta al suo disegno: non si insiste
            if (! s.ok())
                return;

            if (images.size() > 300)
            {
                images.clear();
                asked.clear();
            }

            images[url] = image;

            if (onLoaded)
                onLoaded();
        });

    return {};
}

//==============================================================================
void tones::drawPicture (juce::Graphics& g, juce::Rectangle<float> r, float radius, const tone3000::Tone& tone, const juce::Image& image)
{
    juce::Graphics::ScopedSaveState saved (g);
    juce::Path shape;
    shape.addRoundedRectangle (r, radius);
    g.reduceClipRegion (shape);

    if (image.isValid())
    {
        g.drawImage (image, r, juce::RectanglePlacement (juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination));
        return;
    }

    // Un disegno semplice, con un colore che resta lo stesso per lo stesso suono
    const auto tint = juce::Colour::fromHSV ((float) (tone.id % 12) / 12.0f, 0.35f, 0.5f, 1.0f);
    g.setColour (tint.withMultipliedBrightness (0.35f));
    g.fillRect (r);
    const float h = r.getHeight() * 0.68f;

    if (tone.gear == "pedal")
    {
        const auto box = juce::Rectangle<float> (h * 0.62f, h).withCentre (r.getCentre());
        g.setColour (tint);
        g.fillRoundedRectangle (box, h * 0.07f);
        g.setColour (colours::background);

        for (float x : { 0.28f, 0.72f })
            g.fillEllipse (juce::Rectangle<float> (h * 0.16f, h * 0.16f).withCentre (box.getRelativePoint (x, 0.22f)));

        g.setColour (colours::textMid);
        g.fillEllipse (juce::Rectangle<float> (h * 0.2f, h * 0.2f).withCentre (box.getRelativePoint (0.5f, 0.75f)));
        return;
    }

    const auto box = juce::Rectangle<float> (h * 1.35f, h).withCentre (r.getCentre());

    if (tone.isCabinet())
    {
        g.setColour (colours::background);
        g.fillRoundedRectangle (box, h * 0.06f);

        for (float x : { 0.27f, 0.73f })
        {
            const auto cone = juce::Rectangle<float> (h * 0.5f, h * 0.5f).withCentre (box.getRelativePoint (x, 0.5f));
            g.setColour (tint.withMultipliedBrightness (0.7f));
            g.drawEllipse (cone, 2.0f);
            g.fillEllipse (cone.withSizeKeepingCentre (h * 0.16f, h * 0.16f));
        }

        return;
    }

    g.setColour (tint.withMultipliedBrightness (0.7f));
    g.fillRoundedRectangle (box, h * 0.06f);
    auto front = box.reduced (h * 0.08f);
    const auto controls = front.removeFromTop (h * 0.24f);
    front.removeFromTop (h * 0.07f);
    g.setColour (tint);
    g.fillRoundedRectangle (controls, h * 0.03f);
    g.setColour (tint.withMultipliedSaturation (0.5f));
    g.fillRoundedRectangle (front, h * 0.03f);
    g.setColour (colours::background);

    for (int i = 0; i < 5; ++i)
        g.fillEllipse (juce::Rectangle<float> (h * 0.11f, h * 0.11f).withCentre (controls.getRelativePoint (0.14f + 0.18f * (float) i, 0.5f)));
}

void tones::drawAvatar (juce::Graphics& g, juce::Rectangle<float> r, const juce::Image& image)
{
    juce::Graphics::ScopedSaveState saved (g);
    juce::Path circle;
    circle.addEllipse (r);
    g.reduceClipRegion (circle);

    if (image.isValid())
        g.drawImage (image, r, juce::RectanglePlacement (juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination));
    else
        g.fillAll (colours::outline.brighter (0.2f));
}

namespace
{
    void drawSvg (juce::Graphics& g, juce::Rectangle<float> r, const juce::Drawable* logo)
    {
        if (logo != nullptr)
            logo->drawWithin (g, r, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
    }
}

void tones::drawLogo (juce::Graphics& g, juce::Rectangle<float> r)
{
    static const auto logo = juce::Drawable::createFromImageData (Tone3000Logos::tone3000_svg, Tone3000Logos::tone3000_svgSize);
    drawSvg (g, r, logo.get());
}

void tones::drawMark (juce::Graphics& g, juce::Rectangle<float> r)
{
    static const auto logo = juce::Drawable::createFromImageData (Tone3000Logos::t3k_svg, Tone3000Logos::t3k_svgSize);
    drawSvg (g, r, logo.get());
}

int tones::drawChips (juce::Graphics& g, juce::Rectangle<int> r, const juce::StringArray& names)
{
    const auto font = fonts::ui (11.0f);
    const int left = r.getX();

    for (auto& name : names)
    {
        const int w = (int) widthOf (font, name) + 16;

        if (name.isEmpty() || w > r.getWidth())
            continue;

        const auto chip = r.removeFromLeft (w);
        r.removeFromLeft (6);
        g.setColour (colours::outline);
        g.fillRoundedRectangle (chip.toFloat(), 5.0f);
        g.setColour (colours::text);
        g.setFont (font);
        g.drawText (name, chip, juce::Justification::centred);
    }

    return r.getX() - left;
}

//==============================================================================
ToneWelcome::ToneWelcome()
{
    setWantsKeyboardFocus (true);
    go.setBaseColour (colours::warning);
    go.setToggleState (true, juce::dontSendNotification);
    go.setOnColours (colours::warning, colours::ink);
    notNow.setBaseColour (colours::panelLight);
    go.onClick = [this] { if (onContinue) onContinue(); };
    notNow.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (go);
    addAndMakeVisible (notNow);
}

void ToneWelcome::paint (juce::Graphics& g)
{
    g.fillAll (colours::background.withAlpha (0.82f));
    g.setColour (colours::panel);
    g.fillRoundedRectangle (card.toFloat(), 12.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 12.0f, 1.0f);

    auto r = text;
    auto line = r.removeFromTop (26);
    const auto font = fonts::ui (20.0f, fonts::Weight::semibold);
    g.setColour (colours::text);
    g.setFont (font);
    g.drawText ("Ondaria", line.removeFromLeft ((int) widthOf (font, "Ondaria") + 12), juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.drawText ("+", line.removeFromLeft (24), juce::Justification::centredLeft);
    tones::drawLogo (g, line.toFloat().withSizeKeepingCentre ((float) line.getWidth(), 20.0f));

    r.removeFromTop (18);
    drawParagraph (g, utf8 ("Suona migliaia di ampli, pedali e cabinet catturati dalla comunit\xc3\xa0 di TONE3000, scegliendoli dal loro catalogo."),
                   r.removeFromTop (40), fonts::ui (14.5f), colours::text);
    r.removeFromTop (10);
    drawParagraph (g, utf8 ("Si apre il browser: accedi con la tua email, scegli un suono e torni qui con il suono gi\xc3\xa0 caricato. L'accesso avviene sul loro sito."),
                   r.removeFromTop (40), fonts::ui (13.0f), colours::textMid);
}

void ToneWelcome::resized()
{
    card = getLocalBounds().withSizeKeepingCentre (juce::jmin (520, getWidth() - 24), 266);
    text = card.reduced (32);
    auto buttons = text.removeFromBottom (36);
    go.setBounds (buttons.removeFromLeft (170));
    buttons.removeFromLeft (10);
    notNow.setBounds (buttons.removeFromLeft (84));
}

void ToneWelcome::mouseDown (const juce::MouseEvent& e)
{
    if (! card.contains (e.getPosition()) && onClose)
        onClose();
}

bool ToneWelcome::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey || k == juce::KeyPress::returnKey)
    {
        if (auto& f = k == juce::KeyPress::returnKey ? onContinue : onClose)
            f();

        return true;
    }

    return false;
}

//==============================================================================
ToneWaiting::ToneWaiting()
{
    for (auto* b : { &reopen, &cancel })
    {
        b->setBaseColour (colours::panelLight);
        addAndMakeVisible (b);
    }

    reopen.onClick = [this] { if (onReopen) onReopen(); };
    cancel.onClick = [this] { if (onCancel) onCancel(); };
}

void ToneWaiting::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 10.0f, 1.0f);
    auto r = getLocalBounds().reduced (14);
    g.setColour (colours::text);
    g.setFont (fonts::ui (13.5f, fonts::Weight::semibold));
    g.drawText ("Scegli il suono nel browser", r.removeFromTop (18), juce::Justification::centredLeft);
    r.removeFromTop (6);
    drawParagraph (g, "Appena lo scegli, Ondaria lo scarica e lo mette nella catena.", r.removeFromTop (34), fonts::ui (12.0f), colours::textMid);
}

void ToneWaiting::resized()
{
    auto r = getLocalBounds().reduced (14).removeFromBottom (32);
    reopen.setBounds (r.removeFromLeft ((r.getWidth() - 8) / 2));
    r.removeFromLeft (8);
    cancel.setBounds (r);
}

//==============================================================================
struct ToneList::Grid final : public juce::Component,
                              public juce::SettableTooltipClient
{
    explicit Grid (ToneList& l) : owner (l)     { setRepaintsOnMouseActivity (true); }

    static constexpr int gap = 14;

    void set (std::vector<tone3000::Tone> t, const juce::String& m)
    {
        shown = std::move (t);
        message = m;
        layout();
        repaint();
    }

    void layout()
    {
        const int w = juce::jmax (200, owner.viewport.getWidth() - owner.viewport.getScrollBarThickness());  // la barra compare solo dopo, quindi il suo posto è sempre lasciato
        columns = juce::jmax (1, (w + gap) / (230 + gap));
        cell = { (w - (columns - 1) * gap) / columns, 0 };
        cell.y = juce::jmin (170, cell.x * 10 / 18) + 94;
        const int rows = ((int) shown.size() + columns - 1) / columns;
        setSize (w, juce::jmax (owner.viewport.getMaximumVisibleHeight(), rows * (cell.y + gap) - gap));
    }

    juce::Rectangle<int> boundsOf (int i) const     { return { (i % columns) * (cell.x + gap), (i / columns) * (cell.y + gap), cell.x, cell.y }; }

    int indexAt (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) shown.size(); ++i)
            if (boundsOf (i).contains (p))
                return i;

        return -1;
    }

    void paint (juce::Graphics& g) override
    {
        if (shown.empty())
        {
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (13.0f));
            g.drawFittedText (message, getLocalBounds().withHeight (juce::jmin (getHeight(), 220)).reduced (20), juce::Justification::centred, 3);
            return;
        }

        const int over = isMouseOver() ? indexAt (getMouseXYRelative()) : -1;

        for (int i = 0; i < (int) shown.size(); ++i)
        {
            auto r = boundsOf (i);

            // Le immagini fuori vista non si chiedono
            if (! g.clipRegionIntersects (r))
                continue;

            const auto& tone = shown[(size_t) i];
            g.setColour (i == over ? colours::hover : colours::panelLight);
            g.fillRoundedRectangle (r.toFloat(), 9.0f);
            const auto top = r.removeFromTop (cell.y - 94);
            tones::drawPicture (g, top.toFloat(), 9.0f, tone, owner.images.get (tone.imageUrl));

            if (tone.id == loading)
            {
                g.setColour (colours::background.withAlpha (0.7f));
                g.fillRoundedRectangle (top.toFloat(), 9.0f);
                g.setColour (colours::text);
                g.setFont (fonts::ui (13.0f, fonts::Weight::medium));
                g.drawText ("Scarico...", top, juce::Justification::centred);
            }

            r.reduce (12, 10);
            g.setColour (colours::text);
            g.setFont (fonts::ui (13.5f, fonts::Weight::semibold));
            g.drawText (tone.title, r.removeFromTop (18), juce::Justification::centredLeft, true);
            r.removeFromTop (6);
            tones::drawChips (g, r.removeFromTop (19), { tone.getGearName(), tone.getFormatName() });
            r.removeFromTop (8);
            auto line = r.removeFromTop (16);
            tones::drawAvatar (g, line.removeFromLeft (16).toFloat(), owner.images.get (tone.creator.avatarUrl));
            g.setColour (colours::textMid);
            g.setFont (fonts::ui (11.5f));
            g.drawText (tone.creator.name, line.withTrimmedLeft (7), juce::Justification::centredLeft, true);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int i = indexAt (e.getPosition());
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        setTooltip (i >= 0 ? shown[(size_t) i].title + ". Clic per metterlo nella catena" : juce::String());
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mouseWasDraggedSinceMouseDown() || loading != 0)
            return;

        if (const int i = indexAt (e.getPosition()); i >= 0 && owner.onChosen)
            owner.onChosen (tone3000::Tone (shown[(size_t) i]));
    }

    ToneList& owner;
    std::vector<tone3000::Tone> shown;
    juce::String message;
    juce::int64 loading = 0;
    int columns = 1;
    juce::Point<int> cell { 230, 230 };
};

ToneList::ToneList (tone3000::Client& c, ToneImages& i)
    : client (c), images (i), close ("Torna alla catena", icons::close())
{
    const std::pair<const char*, tone3000::List> pages[] = { { "Preferiti", tone3000::List::favourites }, { "Scaricati", tone3000::List::downloaded },
                                                              { "Creati da te", tone3000::List::created }, { "Di tendenza", tone3000::List::trending },
                                                              { "Nuovi", tone3000::List::latest } };
    for (auto [name, page] : pages)
    {
        auto* b = tabs.add (new FlatButton (name, 13.0f));
        b->setOnColours (colours::outline, colours::text);
        b->onClick = [this, page = page] { show (page); };
        addAndMakeVisible (b);
    }

    grid = std::make_unique<Grid> (*this);
    viewport.setViewedComponent (grid.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    browse.setButtonText ("Sfoglia TONE3000");
    browse.setToggleState (true, juce::dontSendNotification);
    browse.setOnColours (colours::warning, colours::ink);
    browse.onClick = [this] { if (onBrowse) onBrowse(); };
    close.setDrawsBackground (true);
    close.onClick = [this] { if (onClose) onClose(); };
    userButton.setTooltip ("Il tuo account di TONE3000");
    userButton.onClick = [this] { showUserMenu(); };
    powered.onClick = [] { juce::URL ("https://www.tone3000.com").launchInDefaultBrowser(); };

    for (auto b : std::initializer_list<juce::Component*> { &userButton, &browse, &powered, &close })
        addAndMakeVisible (b);

    setWantsKeyboardFocus (true);
}

ToneList::~ToneList() = default;

void ToneList::open()
{
    setLoading (0);
    show (list);
    client.getUser ([safe = juce::Component::SafePointer (this)] (const tone3000::Status& s, const tone3000::User& u)
    {
        if (safe == nullptr || ! s.ok())
            return;

        safe->user = u;
        safe->userButton.setButtonText (u.name);
        safe->resized();
        safe->repaint();
    });
}

void ToneList::setLoading (juce::int64 id)
{
    grid->loading = id;
    grid->repaint();
}

void ToneList::show (tone3000::List l)
{
    list = l;

    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setToggleState (i == (int) l, juce::dontSendNotification);

    grid->set ({}, "Carico...");
    viewport.setViewPosition (0, 0);
    client.getTones (l, [safe = juce::Component::SafePointer (this), wanted = ++request] (const tone3000::Status& s, const std::vector<tone3000::Tone>& tones)
    {
        if (safe == nullptr || wanted != safe->request)
            return;

        if (s.signedOut)
        {
            if (safe->onSignedOut)
                safe->onSignedOut();

            return;
        }

        const char* empty[] = { "Qui compaiono i suoni che segni come preferiti su TONE3000", "Non hai ancora scaricato suoni da TONE3000",
                                "Non hai ancora pubblicato suoni su TONE3000", "Nessun suono di tendenza", "Nessun suono nuovo" };
        safe->grid->set (tones, s.ok() ? juce::String (empty[(int) safe->list]) : s.error);
    });
}

void ToneList::showUserMenu()
{
    juce::PopupMenu m;
    m.addItem ("Esci da TONE3000", [safe = juce::Component::SafePointer (this)]
    {
        if (safe == nullptr)
            return;

        safe->client.signOut();
        safe->user = {};
        safe->userButton.setButtonText ({});

        if (safe->onClose)
            safe->onClose();
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (userButton));
}

void ToneList::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);
    tones::drawLogo (g, logoArea.toFloat());

    if (user.name.isNotEmpty())
        tones::drawAvatar (g, avatarArea.toFloat(), images.get (user.avatarUrl));
}

void ToneList::resized()
{
    auto r = getLocalBounds().reduced (22, 18);
    auto header = r.removeFromTop (36);
    logoArea = header.removeFromLeft (132).withSizeKeepingCentre (132, 20);
    header.removeFromLeft (16);
    close.setBounds (header.removeFromRight (36));
    header.removeFromRight (10);
    browse.setBounds (header.removeFromRight (150));
    header.removeFromRight (10);
    avatarArea = header.removeFromLeft (20).withSizeKeepingCentre (20, 20);
    userButton.setVisible (user.name.isNotEmpty());
    userButton.setBounds (header.removeFromLeft (juce::jmin (header.getWidth(), (int) widthOf (fonts::ui (13.0f), user.name) + 24)));

    r.removeFromTop (12);
    auto line = r.removeFromTop (32);

    for (auto* b : tabs)
    {
        b->setBounds (line.removeFromLeft ((int) widthOf (fonts::ui (13.0f, fonts::Weight::medium), b->getButtonText()) + 28));
        line.removeFromLeft (4);
    }

    r.removeFromTop (14);
    powered.setBounds (r.removeFromBottom (22).removeFromLeft (150));
    r.removeFromBottom (6);
    viewport.setBounds (r);
    grid->layout();
}

bool ToneList::keyPressed (const juce::KeyPress& k)
{
    if (k != juce::KeyPress::escapeKey || ! onClose)
        return false;

    onClose();
    return true;
}

//==============================================================================
TonePanel::TonePanel (tone3000::Client& c, ToneImages& i, juce::Colour col) : client (c), images (i), colour (col)
{
    for (auto* b : { &modelButton, &openPage })
    {
        b->setBaseColour (colours::panelLight);
        addAndMakeVisible (b);
    }

    modelButton.setTooltip ("Gli altri modelli dello stesso suono");
    modelButton.onClick = [this] { showModels(); };
    openPage.onClick = [this]
    {
        if (source.tone.pageUrl.startsWith ("https://"))
            juce::URL::createWithoutParsing (source.tone.pageUrl).launchInDefaultBrowser();
    };
}

void TonePanel::setSource (const tone3000::Source& s, bool on, const juce::String& p)
{
    if (s.tone.id != source.tone.id)
        models.clear();

    source = s;
    enabled = on;
    problem = p;
    modelButton.setButtonText (s.model.name.isNotEmpty() ? s.model.name : juce::String ("Modello"));
    modelButton.setVisible (client.isAvailable());
    openPage.setVisible (s.tone.pageUrl.startsWith ("https://"));
    resized();
    repaint();
}

void TonePanel::showModels()
{
    if (models.empty())
    {
        modelButton.setEnabled (false);
        client.getModels (source.tone, [safe = juce::Component::SafePointer (this), id = source.tone.id] (const tone3000::Status& s, const std::vector<tone3000::Model>& found)
        {
            if (safe == nullptr)
                return;

            safe->modelButton.setEnabled (true);

            if (! s.ok())
            {
                if (safe->onFailed)
                    safe->onFailed (s);
            }
            else if (safe->source.tone.id == id && ! found.empty())
            {
                safe->models = found;
                safe->showModels();
            }
        });
        return;
    }

    juce::PopupMenu m;

    for (auto& model : models)
        m.addItem (model.name + (model.architecture == "1" ? " (A1)" : ""), true, model.id == source.model.id,
                   [safe = juce::Component::SafePointer (this), model]
        {
            if (safe != nullptr && model.id != safe->source.model.id && safe->onModelChosen)
                safe->onModelChosen (tone3000::Tone (safe->source.tone), model);
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (modelButton).withMinimumWidth (modelButton.getWidth()));
}

void TonePanel::resized()
{
    auto r = getLocalBounds();
    picture = r.removeFromLeft (juce::jmin (r.getHeight() * 13 / 10, r.getWidth() * 4 / 10));
    r.removeFromLeft (22);
    auto buttons = r.removeFromBottom (32);
    openPage.setBounds (openPage.isVisible() ? buttons.removeFromRight (juce::jmin (132, buttons.getWidth() / 2)) : juce::Rectangle<int>());
    buttons.removeFromRight (10);
    modelButton.setBounds (buttons.removeFromLeft (juce::jmin (270, buttons.getWidth())));
    r.removeFromBottom (10);
    body = r;
}

void TonePanel::paint (juce::Graphics& g)
{
    const auto& tone = source.tone;
    g.setOpacity (1.0f);
    tones::drawPicture (g, picture.toFloat(), 8.0f, tone, images.get (tone.imageUrl, true));

    if (! enabled)
    {
        g.setColour (colours::background.withAlpha (0.55f));
        g.fillRect (picture);
    }

    auto r = body;
    const auto font = fonts::ui (20.0f, fonts::Weight::semibold);
    auto line = r.removeFromTop (juce::jmin (28, r.getHeight()));
    const int w = juce::jmin ((int) widthOf (font, tone.title) + 4, line.getWidth() - tones::markWidth - 10);
    g.setColour (enabled ? colour : colours::textDim);
    g.setFont (font);
    g.drawText (tone.title, line.removeFromLeft (w), juce::Justification::centredLeft, true);
    line.removeFromLeft (8);
    tones::drawMark (g, line.removeFromLeft (tones::markWidth).withSizeKeepingCentre (tones::markWidth, tones::markHeight).toFloat());

    if (r.getHeight() < 20)
        return;

    // Il creatore si vede sempre; le etichette e la descrizione se c'e' posto
    if (r.getHeight() >= 48)
    {
        r.removeFromTop (6);
        tones::drawChips (g, r.removeFromTop (19), { tone.getGearName(), tone.getFormatName(), tone.getLicenseName() });
        r.removeFromTop (7);
    }

    line = r.removeFromTop (16);
    tones::drawAvatar (g, line.removeFromLeft (16).toFloat(), images.get (tone.creator.avatarUrl, true));
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.0f));
    g.drawText (tone.creator.name + (r.getHeight() < 16 && tone.license.isNotEmpty() ? ", " + tone.getLicenseName() : juce::String()),
                line.withTrimmedLeft (7), juce::Justification::centredLeft, true);
    r.removeFromTop (8);

    if (r.getHeight() >= 16)
        drawParagraph (g, problem.isNotEmpty() ? "Non suona: " + problem : tone.description, r, fonts::ui (12.5f), problem.isNotEmpty() ? colours::warning : colours::textMid);
}

} // namespace sonora
