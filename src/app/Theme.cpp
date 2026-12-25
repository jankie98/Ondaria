/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Theme.h"
#include "Dots.h"
#include "SonoraFonts.h"
#include "Surface.h"

namespace sonora
{

namespace
{
    struct Typefaces
    {
        juce::Typeface::Ptr regular  = load (SonoraFonts::InterRegular_ttf, SonoraFonts::InterRegular_ttfSize);
        juce::Typeface::Ptr medium   = load (SonoraFonts::InterMedium_ttf, SonoraFonts::InterMedium_ttfSize);
        juce::Typeface::Ptr semibold = load (SonoraFonts::InterSemiBold_ttf, SonoraFonts::InterSemiBold_ttfSize);
        juce::Typeface::Ptr mono     = load (SonoraFonts::JetBrainsMonoRegular_ttf, SonoraFonts::JetBrainsMonoRegular_ttfSize);

        static juce::Typeface::Ptr load (const char* data, int size)
        {
            return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
        }

        static Typefaces& get()
        {
            static Typefaces t;
            return t;
        }
    };

    juce::Font makeFont (juce::Typeface::Ptr tf, float height)
    {
        if (tf == nullptr)
            return juce::Font (juce::FontOptions (height));

        return juce::Font (juce::FontOptions (tf).withHeight (height));
    }
}

juce::Font fonts::ui (float height, Weight w)
{
    auto& t = Typefaces::get();
    return makeFont (w == Weight::semibold ? t.semibold : w == Weight::medium ? t.medium : t.regular, height);
}

juce::Font fonts::mono (float height)
{
    return makeFont (Typefaces::get().mono, height);
}

//==============================================================================
//==============================================================================
namespace
{
    theme::Kind currentTheme = theme::Kind::dark;

    struct Palette
    {
        juce::uint32 background, sidebar, panel, panelLight, hover, divider, outline, emptySlot,
                     text, textMid, textDim, accent, play, record, warning, selection,
                     raisedTop, raisedBottom, panelTop, panelBottom, knobTop, knobBottom, capTop, capBottom,
                     ledOff, edge, shadow, display, displayText, displayDim, dotOff, displayGrid, displayWarm;
    };

    constexpr Palette darkPalette  { 0xff1c1d20, 0xff212226, 0xff2b2c31, 0xff36383e, 0xff3f4148, 0xff303237, 0xff4b4e57, 0xff141518,
                                     0xffececee, 0xffc8cad0, 0xffaeb1b9, 0xff86a6ff, 0xff52dc8b, 0xffff7d80, 0xfff5b34a, 0xff3c3f48,
                                     0xff3e4046, 0xff313338, 0xff303136, 0xff292a2e, 0xff4b4d55, 0xff303137, 0xff6e727c, 0xff3c3e46,
                                     0xff5c5f69, 0x14ffffff, 0x70000000, 0xff101114, 0xffeeeff2, 0xffaeb1b9, 0xff26282d,
                                     0xff34363d, 0xffffbf6b };

    // Chiaro: grigio neutro e opaco. Testi e accenti stanno almeno a 4.5:1 su sfondo e pannelli,
    // 4.2:1 sulle righe sotto il mouse
    constexpr Palette lightPalette { 0xffcfd0d2, 0xffc9cacd, 0xffdadbdd, 0xffd2d3d5, 0xffe4e5e6, 0xffb9babd, 0xff9b9da1, 0xffbfc0c3,
                                     0xff17181a, 0xff303236, 0xff43454a, 0xff2a45b8, 0xff0c5628, 0xff9c1212, 0xff743a04, 0xffc6cee8,
                                     0xffe9eaeb, 0xffdadbdd, 0xffe2e3e4, 0xffd8d9db, 0xfff3f3f4, 0xffd9dadc, 0xff4b4d52, 0xff25262a,
                                     0xff8e9095, 0xccffffff, 0x54303238, 0xffe3e4e5, 0xff1c1d21, 0xff4a4c51, 0xffd0d1d4,
                                     0xffb6b8bc, 0xff6b3b08 };
}

theme::Kind theme::current()        { return currentTheme; }

juce::String theme::name (Kind k)   { return k == Kind::light ? "chiaro" : "scuro"; }

void theme::apply (Kind k)
{
    currentTheme = k;
    const auto& p = k == Kind::light ? lightPalette : darkPalette;

    colours::background = juce::Colour (p.background);
    colours::sidebar    = juce::Colour (p.sidebar);
    colours::panel      = juce::Colour (p.panel);
    colours::panelLight = juce::Colour (p.panelLight);
    colours::hover      = juce::Colour (p.hover);
    colours::divider    = juce::Colour (p.divider);
    colours::outline    = juce::Colour (p.outline);
    colours::emptySlot  = juce::Colour (p.emptySlot);
    colours::text       = juce::Colour (p.text);
    colours::textMid    = juce::Colour (p.textMid);
    colours::textDim    = juce::Colour (p.textDim);
    colours::accent     = juce::Colour (p.accent);
    colours::play       = juce::Colour (p.play);
    colours::record     = juce::Colour (p.record);
    colours::warning    = juce::Colour (p.warning);
    colours::selection  = juce::Colour (p.selection);
    colours::raisedTop    = juce::Colour (p.raisedTop);
    colours::raisedBottom = juce::Colour (p.raisedBottom);
    colours::panelTop     = juce::Colour (p.panelTop);
    colours::panelBottom  = juce::Colour (p.panelBottom);
    colours::knobTop      = juce::Colour (p.knobTop);
    colours::knobBottom   = juce::Colour (p.knobBottom);
    colours::capTop       = juce::Colour (p.capTop);
    colours::capBottom    = juce::Colour (p.capBottom);
    colours::ledOff       = juce::Colour (p.ledOff);
    colours::edge         = juce::Colour (p.edge);
    colours::shadow       = juce::Colour (p.shadow);
    colours::display      = juce::Colour (p.display);
    colours::displayText  = juce::Colour (p.displayText);
    colours::displayDim   = juce::Colour (p.displayDim);
    colours::dotOff       = juce::Colour (p.dotOff);
    colours::displayGrid  = juce::Colour (p.displayGrid);
    colours::displayWarm  = juce::Colour (p.displayWarm);

    if (auto lf = dynamic_cast<SonoraLookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
        lf->refreshColours();

    auto& desktop = juce::Desktop::getInstance();

    for (int i = 0; i < desktop.getNumComponents(); ++i)
    {
        if (auto c = desktop.getComponent (i))
        {
            if (auto w = dynamic_cast<juce::ResizableWindow*> (c))
                w->setBackgroundColour (colours::background);

            c->sendLookAndFeelChange();
            c->repaint();
        }
    }
}

namespace
{
    /** Il corrispondente, nella palette data, di un colore preso da una delle due. */
    juce::Colour translate (juce::Colour c, const Palette& target)
    {
        const auto opaque = c.withAlpha ((juce::uint8) 255).getARGB();
        constexpr size_t n = sizeof (Palette) / sizeof (juce::uint32);
        const auto* targetEntries = reinterpret_cast<const juce::uint32*> (&target);

        for (auto* p : { &darkPalette, &lightPalette })
        {
            const auto* entries = reinterpret_cast<const juce::uint32*> (p);

            for (size_t i = 0; i < n; ++i)
                if (entries[i] == opaque)
                    return juce::Colour (targetEntries[i]).withAlpha (c.getAlpha());
        }

        return c;
    }
}

juce::Colour theme::follow (juce::Colour c)     { return translate (c, currentTheme == Kind::light ? lightPalette : darkPalette); }
juce::Colour theme::fill (juce::Colour c)       { return translate (c, darkPalette); }

juce::Colour theme::lit (juce::Colour c)
{
    const auto followed = follow (c);
    return followed == c ? readable (c) : followed;
}

bool theme::isNeutral (juce::Colour c)
{
    const auto now = follow (c);
    return now == colours::panel || now == colours::panelLight || now == colours::hover || now == colours::outline;
}

namespace
{
    float luminance (juce::Colour c)
    {
        const auto linear = [] (float v) { return v <= 0.03928f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear (c.getFloatRed()) + 0.7152f * linear (c.getFloatGreen()) + 0.0722f * linear (c.getFloatBlue());
    }
}

juce::Colour theme::textOn (juce::Colour c)
{
    const float l = luminance (fill (c)), ink = luminance (colours::ink);
    return 1.05f / (l + 0.05f) > (l + 0.05f) / (ink + 0.05f) ? juce::Colours::white : colours::ink;
}

juce::Colour theme::line (juce::Colour c, float amount)
{
    return currentTheme == Kind::light ? c.darker (0.6f) : c.brighter (amount);
}

juce::Colour theme::readable (juce::Colour c)
{
    if (currentTheme == Kind::dark)
        return c;

    for (int i = 0; i < 4 && (luminance (colours::panel) + 0.05f) / (luminance (c) + 0.05f) < 3.0f; ++i)
        c = c.darker (0.35f);

    return c;
}

theme::Kind theme::load (juce::PropertySet& props)
{
    return props.getValue ("tema") == "chiaro" ? Kind::light : Kind::dark;
}

void theme::save (juce::PropertySet& props, Kind k)
{
    props.setValue ("tema", name (k));
}

//==============================================================================
SonoraLookAndFeel::SonoraLookAndFeel()
{
    refreshColours();
}

void SonoraLookAndFeel::refreshColours()
{
    setColourScheme ({ colours::background, colours::panel, colours::panelLight,
                       colours::outline, colours::text, colours::accent,
                       colours::background, colours::hover, colours::text });

    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::DocumentWindow::backgroundColourId, colours::background);
    setColour (juce::ListBox::backgroundColourId, colours::sidebar);
    setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::backgroundColourId, colours::panel);
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour (juce::TextEditor::textColourId, colours::text);
    setColour (juce::TextEditor::highlightColourId, colours::accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, colours::text);
    setColour (juce::CaretComponent::caretColourId, colours::accent);
    setColour (juce::TextButton::buttonColourId, colours::panel);
    setColour (juce::TextButton::buttonOnColourId, colours::hover);
    setColour (juce::TextButton::textColourOffId, colours::textMid);
    setColour (juce::TextButton::textColourOnId, colours::text);
    setColour (juce::ToggleButton::textColourId, colours::textMid);
    setColour (juce::ToggleButton::tickColourId, colours::accent);
    setColour (juce::Label::textColourId, colours::text);
    setColour (juce::PopupMenu::backgroundColourId, colours::panelLight);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, colours::background);
    setColour (juce::ComboBox::backgroundColourId, colours::panel);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ScrollBar::thumbColourId, colours::outline);
    setColour (juce::Slider::thumbColourId, colours::text);
    setColour (juce::Slider::trackColourId, colours::accent);
    setColour (juce::Slider::backgroundColourId, colours::panelLight);
    setColour (juce::Slider::rotarySliderFillColourId, colours::accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, colours::hover);
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, colours::panel);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panelLight);
    setColour (juce::TooltipWindow::textColourId, colours::text);
    setColour (juce::TooltipWindow::outlineColourId, colours::outline);
    setColour (juce::AlertWindow::backgroundColourId, colours::panel);
    setColour (juce::AlertWindow::textColourId, colours::text);
    setColour (juce::TreeView::backgroundColourId, colours::sidebar);
    setColour (juce::TableHeaderComponent::backgroundColourId, colours::panel);
    setColour (juce::TableHeaderComponent::textColourId, colours::textMid);
    setColour (juce::TableHeaderComponent::outlineColourId, colours::divider);

    setColour (juce::MidiKeyboardComponent::whiteNoteColourId, theme::current() == theme::Kind::light ? juce::Colour (0xfff4f5f6) : colours::text);
    setColour (juce::MidiKeyboardComponent::blackNoteColourId, theme::current() == theme::Kind::light ? juce::Colour (0xff2a2c31) : colours::panel);
    setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, colours::textDim);
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, colours::accent);
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::accent.withAlpha (0.3f));
    setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, colours::panel);
    setColour (juce::MidiKeyboardComponent::upDownButtonArrowColourId, colours::textMid);
}

juce::Typeface::Ptr SonoraLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    // I font senza nome esplicito (quelli di default di JUCE) usano Inter.
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()
         || f.getTypefaceName().isEmpty())
    {
        auto replacement = fonts::ui (f.getHeight(), f.isBold() ? fonts::Weight::semibold : fonts::Weight::regular);

        if (auto tf = replacement.getTypefacePtr())
            return tf;
    }

    return LookAndFeel_V4::getTypefaceForFont (f);
}

void SonoraLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& background,
                                              bool highlighted, bool down)
{
    const auto colour = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : background;
    juce::Graphics::ScopedSaveState state (g);

    if (! b.isEnabled())
        g.setOpacity (0.5f);

    surface::raised (g, b.getLocalBounds().toFloat(), metrics::radius, highlighted && b.isEnabled(), down,
                     theme::isNeutral (colour) ? juce::Colour() : colour);
}

juce::Font SonoraLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return fonts::ui (juce::jmin (13.0f, (float) buttonHeight * 0.5f), fonts::Weight::medium);
}

void SonoraLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat();
    auto box = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.25f);

    if (b.getToggleState())
        surface::raised (g, box, 3.0f, highlighted, false, colours::accent);
    else
        surface::well (g, box, 3.0f, highlighted ? colours::hover : juce::Colour());

    if (b.getToggleState())
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.25f, box.getCentreY());
        tick.lineTo (box.getX() + box.getWidth() * 0.45f, box.getBottom() - box.getHeight() * 0.28f);
        tick.lineTo (box.getRight() - box.getWidth() * 0.22f, box.getY() + box.getHeight() * 0.28f);
        g.setColour (theme::textOn (colours::accent));
        g.strokePath (tick, juce::PathStrokeType (1.6f));
    }

    g.setColour (b.findColour (juce::ToggleButton::textColourId));
    g.setFont (fonts::ui (12.5f));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (4.0f), juce::Justification::centredLeft, true);
}

void SonoraLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& ed)
{
    const auto colour = ed.findColour (juce::TextEditor::backgroundColourId);

    if (! colour.isTransparent())
        surface::well (g, juce::Rectangle<int> (w, h).toFloat(), metrics::radius, theme::isNeutral (colour) ? juce::Colour() : colour);
}

void SonoraLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed)
{
    if (ed.hasKeyboardFocus (true) && ! ed.isReadOnly())
    {
        g.setColour (ed.findColour (juce::TextEditor::focusedOutlineColourId).withAlpha (0.7f));
        g.drawRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (0.5f), metrics::radius, 1.0f);
    }
}

void SonoraLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h,
                                       bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, w, thumbSize)
                          : juce::Rectangle<int> (thumbStart, y, thumbSize, h);

    g.setColour (colours::textDim.withAlpha (over || down ? 0.9f : 0.5f));
    g.fillRoundedRectangle (thumb.toFloat().reduced (2.0f), 3.0f);
}

void SonoraLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (colours::panelLight);
    g.setColour (colours::outline);
    g.drawRect (0, 0, w, h);
}

juce::Font SonoraLookAndFeel::getPopupMenuFont()
{
    return fonts::ui (13.0f);
}

void SonoraLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int, int& width, int& height)
{
    // Righe alte abbastanza da prenderle al primo colpo
    height = isSeparator ? 9 : 25;
    width = isSeparator ? 50 : (int) std::ceil (juce::GlyphArrangement::getStringWidth (getPopupMenuFont(), text)) + 56;
}

void SonoraLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                                           bool hasSubMenu, const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour (colours::outline);
        g.fillRect (area.reduced (8, 0).withSizeKeepingCentre (area.getWidth() - 16, 1));
        return;
    }

    auto r = area.reduced (5, 0);
    const bool lit = isHighlighted && isActive;

    if (lit)
    {
        g.setColour (theme::fill (colours::accent));
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
    }

    const auto colour = lit ? theme::textOn (colours::accent) : textColour != nullptr ? *textColour : colours::text;
    const auto dim = isActive ? 1.0f : 0.45f;
    auto mark = r.removeFromLeft (24).toFloat();
    g.setColour (colour.withMultipliedAlpha (dim));

    if (icon != nullptr)
    {
        icon->drawWithin (g, mark.withSizeKeepingCentre (14.0f, 14.0f), juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize, dim);
    }
    else if (isTicked)
    {
        const auto c = mark.withSizeKeepingCentre (10.0f, 8.0f);
        juce::Path tick;
        tick.startNewSubPath (c.getX(), c.getCentreY());
        tick.lineTo (c.getX() + 3.6f, c.getBottom());
        tick.lineTo (c.getRight(), c.getY());
        g.strokePath (tick, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    r.removeFromRight (6);

    if (hasSubMenu)
    {
        const auto c = r.removeFromRight (12).toFloat().withSizeKeepingCentre (4.0f, 8.0f);
        juce::Path arrow;
        arrow.startNewSubPath (c.getX(), c.getY());
        arrow.lineTo (c.getRight(), c.getCentreY());
        arrow.lineTo (c.getX(), c.getBottom());
        g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setFont (getPopupMenuFont());
    g.drawFittedText (text, r, juce::Justification::centredLeft, 1, 0.85f);

    if (shortcut.isNotEmpty())
    {
        g.setColour ((lit ? colour : colours::textMid).withMultipliedAlpha (lit ? 0.8f : dim));
        g.setFont (fonts::mono (11.0f));
        g.drawText (shortcut, r, juce::Justification::centredRight, false);
    }
}

void SonoraLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.0f, fonts::Weight::semibold));
    g.drawFittedText (name, area.withTrimmedLeft (13).withTrimmedRight (8), juce::Justification::centredLeft, 1, 0.85f);
}

juce::Font SonoraLookAndFeel::getLabelFont (juce::Label& l)
{
    return l.getFont();
}

void SonoraLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float minPos, float maxPos, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
        return;
    }

    const bool vertical = style == juce::Slider::LinearVertical;
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float thickness = juce::jmin (6.0f, (vertical ? r.getWidth() : r.getHeight()) * 0.4f);
    const auto cap = getCapSize (s);

    // Tacche ai lati della corsa, se c'e' posto
    if (vertical && w >= 30)
    {
        g.setColour (colours::outline);

        for (int i = 0; i <= 9; ++i)
        {
            const float length = i % 3 == 0 ? r.getWidth() - 2.0f : r.getWidth() - 8.0f;
            g.fillRect (juce::Rectangle<float> (length, 1.0f).withCentre ({ r.getCentreX(), std::round (r.getY() + r.getHeight() * (float) i / 9.0f) }));
        }
    }

    const auto track = vertical ? r.expanded (0.0f, 3.0f).withSizeKeepingCentre (thickness, r.getHeight() + 6.0f)
                                : r.withSizeKeepingCentre (r.getWidth() + 6.0f, thickness);
    surface::well (g, track, thickness * 0.5f);

    // La parte percorsa e' piena: il livello si legge anche senza guardare la scala
    const auto level = s.findColour (juce::Slider::trackColourId).withAlpha (1.0f);
    const auto done = (vertical ? track.withTop (pos) : track.withRight (pos)).reduced (vertical ? 1.0f : 0.0f, vertical ? 0.0f : 1.0f);

    if (! done.isEmpty())
    {
        g.setColour (theme::fill (level).withMultipliedAlpha (s.isEnabled() ? 0.85f : 0.3f));
        g.fillRoundedRectangle (done, thickness * 0.5f);
    }

    surface::faderCap (g, juce::Rectangle<float> (cap.x, cap.y).withCentre (vertical ? juce::Point<float> (track.getCentreX(), pos)
                                                                                     : juce::Point<float> (pos, track.getCentreY())),
                       s.findColour (juce::Slider::trackColourId).withAlpha (1.0f), vertical);
}

juce::Point<float> SonoraLookAndFeel::getCapSize (juce::Slider& s)
{
    return s.isVertical() ? juce::Point<float> (juce::jlimit (16.0f, 26.0f, (float) s.getWidth() - 4.0f), 16.0f)
                          : juce::Point<float> (10.0f, juce::jlimit (12.0f, 17.0f, (float) s.getHeight()));
}

int SonoraLookAndFeel::getSliderThumbRadius (juce::Slider& s)
{
    if (s.isRotary())
        return LookAndFeel_V4::getSliderThumbRadius (s);

    // Mezzo cursore: a fondo corsa resta tutto dentro
    const auto cap = getCapSize (s);
    return juce::roundToInt ((s.isVertical() ? cap.y : cap.x) * 0.5f) + 1;
}

void SonoraLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float proportion,
                                          float startAngle, float endAngle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    const auto bounds = area.withSizeKeepingCentre (size, size);

    if (const auto& ink = s.getProperties()[hardwareKnob]; ! ink.isVoid())
    {
        const float dot = size > 44.0f ? 2.6f : 2.0f;
        g.setColour (juce::Colour ((juce::uint32) (juce::int64) ink));

        for (int i = 0; i <= 10; ++i)
            g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre (bounds.getCentre().getPointOnCircumference (size * 0.5f - dot * 0.6f, startAngle + (float) i * 0.1f * (endAngle - startAngle))));

        const auto cap = bounds.reduced (size * 0.13f);
        const bool hot = s.isMouseOverOrDragging();
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillEllipse (cap.translated (0.0f, size * 0.06f));
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (hot ? 0xff50545f : 0xff3f434c), cap.getY(), juce::Colour (0xff15161a), cap.getBottom()));
        g.fillEllipse (cap);
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.28f), cap.getY(), juce::Colours::transparentWhite, cap.getCentreY()));
        g.drawEllipse (cap.reduced (0.5f), 1.0f);

        const float angle = startAngle + proportion * (endAngle - startAngle), radius = cap.getWidth() * 0.5f;
        g.setColour (juce::Colour (0xfff4f5f6));
        g.drawLine ({ cap.getCentre().getPointOnCircumference (radius * 0.36f, angle), cap.getCentre().getPointOnCircumference (radius * 0.88f, angle) }, juce::jmax (2.0f, radius * 0.14f));
        return;
    }

    // Gli slider bipolari (es. pan) partono dal centro.
    const auto declared = s.getProperties()[bipolarKnob];
    const bool bipolar = declared.isVoid() ? s.getMinimum() < 0.0 && s.getMaximum() > 0.0 : (bool) declared;
    const auto colour = theme::fill (s.findColour (juce::Slider::rotarySliderFillColourId)).withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.4f);
    const auto mark = s.getProperties()[knobDefault];
    surface::dial (g, bounds, startAngle, endAngle, bipolar ? 0.5f : 0.0f, proportion, colour, s.isEnabled() && s.isMouseOverOrDragging());

    // Tacca del valore iniziale, quando la manopola non e' gia' li'
    if (! mark.isVoid() && std::abs ((float) mark - proportion) > 0.01f)
    {
        const float angle = startAngle + (float) mark * (endAngle - startAngle);
        g.setColour (colours::textDim);
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (bounds.getCentre().getPointOnCircumference (size * 0.5f - 1.5f, angle)));
    }
}

} // namespace sonora
