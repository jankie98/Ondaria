/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "ManualPanel.h"
#include "ManualPages.h"
#include "Surface.h"

namespace sonora
{

using namespace manual;

namespace
{
    constexpr int headerHeight = 48, searchHeight = 34, margin = 18, sideWidth = 270, maxTextWidth = 760;

    juce::Image loadFigure (const juce::String& name)
    {
        int size = 0;

        if (auto* data = ManualPages::getNamedResource ((name + "_png").toRawUTF8(), size))
            return juce::ImageFileFormat::loadFrom (data, (size_t) size);

        return {};
    }

    /** Uno schermo normale mostra la figura molto piu' piccola: prima la si dimezza, o le scritte si sgranano. */
    juce::Image shrunkFor (juce::Image image, float pixelWidth)
    {
        while ((float) image.getWidth() > pixelWidth * 2.0f)
            image = image.rescaled (image.getWidth() / 2, image.getHeight() / 2, juce::Graphics::highResamplingQuality);

        return image;
    }
}

//==============================================================================
/** Una pagina da scorrere: capitolo, indice o risultati. Tiene quello che disegna gia' misurato,
    e lo rifa' quando cambiano contenuto, larghezza o tema. */
class ManualPanel::Page final : public juce::Component
{
public:
    explicit Page (const Book& b) : book (b)
    {
        setWantsKeyboardFocus (false);
    }

    std::function<void (Place)> onOpen;
    std::function<void()> onFigure;

    void clear()
    {
        texts.clear();
        shapes.clear();
        pictures.clear();
        links.clear();
        y = 0.0f;
        block = -1;
        pressed = hovered = -1;
    }

    //==============================================================================
    void setChapter (int index, int highlight, int widthIn)
    {
        clear();
        marked = highlight;
        begin (widthIn);

        auto& chapter = book.chapters[(size_t) index];
        write ({ { juce::String (index + 1) + "  ", Span::Style::plain, {} }, { chapter.title, Span::Style::plain, {} } },
               0.0f, width, fonts::ui (24.0f, fonts::Weight::semibold), colours::text, true);
        y += 12.0f;

        for (block = 0; block < (int) chapter.blocks.size(); ++block)
            add (chapter.blocks[(size_t) block], chapter.blocks[(size_t) juce::jmax (0, block - 1)].kind);

        block = -1;
        y += 22.0f;

        if (index + 1 < (int) book.chapters.size())
        {
            shapes.push_back ({ Shape::Kind::line, { left, y, width, 1.0f }, {} });
            y += 12.0f;
            link ("Avanti: " + book.chapters[(size_t) index + 1].title, { index + 1, -1 }, 0.0f, 13.5f, colours::accent);
        }

        end();
    }

    void setContents (int current, int widthIn, bool title)
    {
        clear();
        marked = -1;
        begin (widthIn);

        if (title)
        {
            write ("Manuale di Ondaria", 0.0f, fonts::ui (24.0f, fonts::Weight::semibold), colours::text);
            y += 6.0f;
            write ("F1 apre la pagina su quello che hai sotto il mouse.", 0.0f, fonts::ui (13.5f), colours::textMid);
            y += 10.0f;
        }

        for (int c = 0; c < (int) book.chapters.size(); ++c)
        {
            auto& chapter = book.chapters[(size_t) c];
            y += title ? 9.0f : 3.0f;
            link (juce::String (c + 1) + "  " + chapter.title, { c, -1 }, 0.0f, 14.0f, c == current ? colours::accent : colours::text, true);

            // Accanto al testo bastano le sezioni del capitolo aperto
            if (! title && c != current)
                continue;

            for (int i = 0; i < (int) chapter.blocks.size(); ++i)
                if (chapter.blocks[(size_t) i].kind == Block::Kind::section)
                    link (chapter.blocks[(size_t) i].plainText(), { c, i }, 20.0f, 13.0f, colours::textMid);
        }

        end();
    }

    void setResults (const juce::String& query, const std::vector<Hit>& hits, int widthIn)
    {
        clear();
        marked = -1;
        begin (widthIn);

        write (hits.empty() ? "Nessun risultato per \"" + query + "\". Prova con meno parole."
                            : juce::String (hits.size()) + (hits.size() == 1 ? " risultato" : " risultati"),
               0.0f, fonts::ui (13.0f), colours::textMid);
        y += 4.0f;

        for (auto& hit : hits)
        {
            const float top = y;
            y += 9.0f;
            auto& chapter = book.chapters[(size_t) hit.place.chapter].title;
            write (hit.section, 0.0f, fonts::ui (14.0f, fonts::Weight::semibold), colours::text);

            if (chapter != hit.section)
                write (chapter, 0.0f, fonts::ui (12.0f), colours::textDim);

            if (hit.excerpt.isNotEmpty())
            {
                y += 2.0f;
                write (hit.excerpt, 0.0f, fonts::ui (13.0f), colours::textMid);
            }

            y += 9.0f;
            links.push_back ({ { left - 8.0f, top, width + 16.0f, y - top }, hit.place, true });
            shapes.push_back ({ Shape::Kind::line, { left, y, width, 1.0f }, {} });
        }

        end();
    }

    /** Dove comincia un blocco, con un po' d'aria sopra. */
    int getTopOf (int wanted) const
    {
        for (auto& t : texts)
            if (t.block == wanted)
                return juce::jmax (0, (int) t.area.getY() - 14);

        return 0;
    }

    //==============================================================================
    void paint (juce::Graphics& g) override
    {
        const auto clip = g.getClipBounds().toFloat();

        if (juce::isPositiveAndBelow (hovered, (int) links.size()) && links[(size_t) hovered].area.intersects (clip) && links[(size_t) hovered].row)
        {
            g.setColour (colours::hover.withAlpha (0.6f));
            g.fillRoundedRectangle (links[(size_t) hovered].area, metrics::radius);
        }

        if (marked >= 0)
        {
            juce::Rectangle<float> area;

            for (auto& t : texts)
                if (t.block == marked)
                    area = area.isEmpty() ? t.area : area.getUnion (t.area);

            g.setColour (colours::accent.withAlpha (0.16f));
            g.fillRoundedRectangle (area.expanded (7.0f, 4.0f), metrics::radius);
        }

        for (auto& s : shapes)
        {
            if (! s.area.intersects (clip))
                continue;

            if (s.kind == Shape::Kind::box)
            {
                surface::panel (g, s.area, 8.0f);
                g.setColour (s.colour);
                g.fillRoundedRectangle (s.area.withWidth (4.0f).reduced (0.0f, 8.0f).translated (6.0f, 0.0f), 2.0f);
            }
            else if (s.kind == Shape::Kind::line)
            {
                g.setColour (colours::divider);
                g.fillRect (s.area);
            }
            else
            {
                g.setColour (s.colour);
                g.fillEllipse (s.area);
            }
        }

        for (auto& p : pictures)
            if (p.area.intersects (clip))
                paintPicture (g, p);

        for (auto& t : texts)
        {
            if (! t.area.intersects (clip))
                continue;

            for (auto& chip : t.chips)
            {
                g.setColour (colours::raised);
                g.fillRoundedRectangle (chip, 4.0f);
            }

            t.layout.draw (g, t.area);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int now = linkAt (e.position);
        const bool figure = now < 0 && onPicture (e.position);
        setMouseCursor (now >= 0 || figure ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);

        if (now != hovered)
        {
            hovered = now;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override       { hovered = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override     { pressed = linkAt (e.position); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int now = linkAt (e.position);

        // Aprire rifa' la pagina, e con lei questi elenchi
        if (now >= 0 && now == pressed && onOpen != nullptr)
        {
            const auto place = links[(size_t) now].place;
            onOpen (place);
        }
        else if (now < 0 && e.mouseWasClicked() && onPicture (e.position) && onFigure != nullptr)
        {
            onFigure();
        }
    }

private:
    struct Words
    {
        juce::TextLayout layout;
        juce::Rectangle<float> area;
        std::vector<juce::Rectangle<float>> chips;      ///< il fondo di tasti e codice
        int block = -1;
    };

    struct Shape
    {
        enum class Kind { line, box, dot };

        Kind kind;
        juce::Rectangle<float> area;
        juce::Colour colour;
    };

    struct Picture
    {
        juce::Image full, scaled;
        juce::Rectangle<float> area;
        std::vector<Block::Point> points;
    };

    struct Link
    {
        juce::Rectangle<float> area;
        Place place;
        bool row = false;                               ///< si illumina tutta al passaggio del mouse
    };

    //==============================================================================
    void begin (int widthIn)
    {
        const float available = (float) (widthIn - 2 * margin);
        width = juce::jmin (available, (float) maxTextWidth);
        left = (float) margin + (available - width) / 2.0f;
        y = 14.0f;
        setSize (widthIn, juce::jmax (1, getHeight()));
    }

    void end()
    {
        setSize (getWidth(), (int) y + 28);
        repaint();
    }

    /** Scrive a capo da x (dentro la colonna) e scende. accentFirst: il primo pezzo in arancione. */
    void write (const Text& text, float x, float w, const juce::Font& font, juce::Colour colour, bool accentFirst = false)
    {
        juce::AttributedString s;
        s.setLineSpacing (font.getHeight() < 20.0f ? 3.0f : 0.0f);
        s.setWordWrap (juce::AttributedString::byWord);

        const auto mono = fonts::mono (font.getHeight() * 0.9f);
        const auto gap = juce::String::charToString ((juce::juce_wchar) 0xa0);
        std::vector<std::pair<juce::Range<int>, int>> targets;
        int length = 0;

        auto append = [&] (const juce::String& t, const juce::Font& f, juce::Colour c)
        {
            s.append (t, f, c);
            length += t.length();
        };

        for (auto& span : text)
        {
            using Style = Span::Style;

            if (span.link.isNotEmpty())
            {
                if (const auto target = book.find (span.link))
                    targets.push_back ({ { length, length + span.text.length() }, *target });

                append (span.text, font, colours::accent);
            }
            else if (span.style == Style::key || span.style == Style::code)
            {
                // Lo spazio ai lati e' il bordo della targhetta
                const auto edge = mono.withHeight (font.getHeight() * 0.5f);
                append (gap, edge, colour);
                append (span.text, mono, colours::text);
                append (gap, edge, colour);
            }
            else
            {
                const bool strong = span.style != Style::plain;
                append (span.text, strong ? fonts::ui (font.getHeight(), fonts::Weight::semibold) : font,
                        accentFirst && &span == &text.front() ? colours::accent : strong ? colours::text : colour);
            }
        }

        Words words;
        words.layout.createLayout (s, w);
        words.area = { left + x, y, w, words.layout.getHeight() };
        words.block = block;

        for (auto& line : words.layout)
            for (auto* run : line.runs)
            {
                const auto across = run->getRunBoundsX() + line.lineOrigin.x + words.area.getX();
                const float base = words.area.getY() + line.lineOrigin.y;

                if (run->font.getTypefaceName() == mono.getTypefaceName() && run->font.getHeight() > mono.getHeight() - 0.5f)
                    words.chips.push_back ({ across.getStart() - 3.0f, base - mono.getAscent() - 1.0f, across.getLength() + 6.0f, mono.getHeight() + 3.0f });

                for (auto& [range, target] : targets)
                    if (range.intersects (run->stringRange))
                        links.push_back ({ { across.getStart(), base - line.ascent, across.getLength(), line.ascent + line.descent }, { target, -1 } });
            }

        y += words.area.getHeight();
        texts.push_back (std::move (words));
    }

    void write (const juce::String& text, float x, const juce::Font& font, juce::Colour colour)
    {
        write (Text { { text, Span::Style::plain, {} } }, x, width - x, font, colour);
    }

    void link (const juce::String& text, Place place, float x, float height, juce::Colour colour, bool strong = false)
    {
        const float top = y;
        y += 4.0f;
        write (text, x, fonts::ui (height, strong ? fonts::Weight::semibold : fonts::Weight::regular), colour);
        y += 4.0f;
        links.push_back ({ { left + x - 8.0f, top, width - x + 16.0f, y - top }, place, true });
    }

    void add (const Block& b, Block::Kind previous)
    {
        using Kind = Block::Kind;
        const auto body = fonts::ui (14.0f);
        const bool first = block == 0;
        const bool inList = b.kind == previous && ! first;
        auto& text = b.cells.front();

        switch (b.kind)
        {
            case Kind::lead:
                write (text, 0.0f, width, fonts::ui (15.0f), colours::textMid);
                y += 8.0f;
                break;

            case Kind::paragraph:
                y += 6.0f;
                write (text, 0.0f, width, body, colours::text.withAlpha (0.92f));
                y += 4.0f;
                break;

            case Kind::section:
                y += first ? 0.0f : 20.0f;
                write (text, 0.0f, width, fonts::ui (18.0f, fonts::Weight::semibold), colours::text);
                y += 4.0f;
                break;

            case Kind::subsection:
                y += first ? 0.0f : 14.0f;
                write (text, 0.0f, width, fonts::ui (14.5f, fonts::Weight::semibold), colours::text);
                y += 3.0f;
                break;

            case Kind::bullet:
            case Kind::numbered:
                y += inList ? 3.0f : 8.0f;

                if (b.kind == Kind::bullet)
                    shapes.push_back ({ Shape::Kind::dot, { left + 5.0f, y + 6.0f, 5.0f, 5.0f }, colours::accent });
                else
                {
                    const float top = y;
                    write (Text { { juce::String (b.number) + ".", Span::Style::plain, {} } }, 0.0f, 22.0f, body, colours::accent);
                    y = top;
                }

                write (text, 22.0f, width - 22.0f, body, colours::text.withAlpha (0.92f));
                y += 2.0f;
                break;

            case Kind::row:
            case Kind::headerRow:
                addRow (b, b.kind == Kind::headerRow || ! (previous == Kind::row || previous == Kind::headerRow));
                break;

            case Kind::tip:
            case Kind::warning:
            {
                y += 10.0f;
                const auto index = shapes.size();
                shapes.push_back ({ Shape::Kind::box, {}, b.kind == Kind::warning ? colours::warning : colours::accent });
                const float top = y;
                y += 12.0f;
                write (text, 20.0f, width - 34.0f, body, colours::text.withAlpha (0.92f));
                y += 12.0f;
                shapes[index].area = { left, top, width, y - top };
                y += 8.0f;
                break;
            }

            case Kind::figure:
                addFigure (b);
                break;
        }
    }

    void addRow (const Block& b, bool firstOfTable)
    {
        if (firstOfTable)
            y += 8.0f;

        static constexpr float two[] { 0.34f, 0.66f }, equal[] { 0.52f, 0.48f }, three[] { 0.27f, 0.29f, 0.44f };
        const auto* parts = b.cells.size() > 2 ? three : b.shortcuts ? equal : two;
        const float top = y + 5.0f;
        float x = 0.0f, bottom = top;

        for (size_t i = 0; i < juce::jmin (b.cells.size(), (size_t) 3); ++i)
        {
            const float w = width * parts[i];
            const bool header = b.kind == Block::Kind::headerRow;
            y = top;
            write (b.cells[i], x, w - 10.0f, fonts::ui (header ? 12.5f : 13.5f, header || (i == 0 && ! b.shortcuts) ? fonts::Weight::medium : fonts::Weight::regular),
                   header ? colours::textDim : colours::text.withAlpha (0.92f));
            bottom = juce::jmax (bottom, y);
            x += w;
        }

        y = bottom + 5.0f;
        shapes.push_back ({ Shape::Kind::line, { left, y, width, 1.0f }, {} });
        y += 1.0f;
    }

    void addFigure (const Block& b)
    {
        auto& text = b.cells.front();
        Picture p;
        p.full = loadFigure (b.figure);

        if (p.full.isNull())
            return;

        // Nella colonna stretta ogni figura prende tutto lo spazio, ma senza ingrandirsi oltre il vero
        const float w = juce::jmin (width, juce::jmax (width * b.figureWidth, 380.0f));
        y += 10.0f;
        p.area = { left + (width - w) / 2.0f, y, w, w * (float) p.full.getHeight() / (float) p.full.getWidth() };
        p.points = b.points;
        y = p.area.getBottom() + 7.0f;
        pictures.push_back (std::move (p));

        write ("Figura " + juce::String (b.number) + ". " + text.front().text, 0.0f, fonts::ui (12.0f), colours::textDim);
        y += 4.0f;

        int n = 0;

        for (auto& point : b.points)
        {
            const float top = y;
            write (juce::String (++n) + ".", 0.0f, fonts::ui (13.0f), colours::accent);
            y = top;
            write (point.text, 22.0f, fonts::ui (13.0f), colours::textMid);
            y += 3.0f;
        }

        y += 6.0f;
    }

    void paintPicture (juce::Graphics& g, Picture& p)
    {
        const float wanted = p.area.getWidth() * g.getInternalContext().getPhysicalPixelScaleFactor();

        if (p.scaled.isNull() || (float) p.scaled.getWidth() < juce::jmin (wanted, (float) p.full.getWidth()))
            p.scaled = shrunkFor (p.full, wanted);

        {
            juce::Graphics::ScopedSaveState saved (g);
            juce::Path shape;
            shape.addRoundedRectangle (p.area, 7.0f);
            g.reduceClipRegion (shape);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (p.scaled, p.area);
        }

        surface::ring (g, p.area, 7.0f, colours::divider, 1.0f);

        const float size = p.area.getWidth() < 500.0f ? 12.5f : 18.0f;
        g.setFont (fonts::ui (size * 0.72f, fonts::Weight::semibold));

        for (size_t i = 0; i < p.points.size(); ++i)
        {
            const auto centre = p.area.getRelativePoint (p.points[i].x / 100.0f, p.points[i].y / 100.0f);
            const auto badge = juce::Rectangle<float> (size, size).withCentre (centre);
            g.setColour (colours::displayWarm);
            g.fillEllipse (badge);
            g.setColour (colours::ink);
            g.drawText (juce::String (i + 1), badge, juce::Justification::centred, false);
        }
    }

    int linkAt (juce::Point<float> p) const
    {
        for (int i = 0; i < (int) links.size(); ++i)
            if (links[(size_t) i].area.contains (p))
                return i;

        return -1;
    }

    bool onPicture (juce::Point<float> p) const
    {
        return std::any_of (pictures.begin(), pictures.end(), [p] (auto& picture) { return picture.area.contains (p); });
    }

    const Book& book;
    std::vector<Words> texts;
    std::vector<Shape> shapes;
    std::vector<Picture> pictures;
    std::vector<Link> links;
    float left = 0.0f, width = 0.0f, y = 0.0f;
    int block = -1, marked = -1, hovered = -1, pressed = -1;
};

//==============================================================================
ManualPanel::ManualPanel()
    : book (Book::parse (juce::String::fromUTF8 (ManualPages::manuale_xml, ManualPages::manuale_xmlSize)))
{
    page = std::make_unique<Page> (book);
    side = std::make_unique<Page> (book);

    for (auto* p : { page.get(), side.get() })
        p->onOpen = [this] (Place place) { go (place); };

    page->onFigure = [this] { setWide (! wide); };

    for (auto* v : { &viewport, &sideViewport })
    {
        v->setScrollBarsShown (true, false);
        v->setWantsKeyboardFocus (false);
        addAndMakeVisible (v);
    }

    viewport.setViewedComponent (page.get(), false);
    sideViewport.setViewedComponent (side.get(), false);

    searchBox.setFont (fonts::ui (13.5f));
    searchBox.setIndents (32, 8);
    searchBox.onTextChange = [this] { search(); };
    searchBox.onEscapeKey = [this]
    {
        if (searchBox.isEmpty())
            return dismiss();

        searchBox.setText ({});
    };
    searchBox.onReturnKey = [this]
    {
        if (const auto hits = book.search (searchBox.getText(), 1); ! hits.empty())
            go (hits.front().place);
    };
    addAndMakeVisible (searchBox);

    for (auto* b : std::initializer_list<juce::Button*> { &backButton, &contentsButton, &wideButton, &closeButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    backButton.setTooltip ("Torna alla pagina di prima");
    contentsButton.setTooltip ("Tutti i capitoli del manuale");
    closeButton.setTooltip ("Chiudi il manuale (F1 o Esc)");
    contentsButton.setBaseColour (colours::panelLight);
    backButton.onClick = [this] { goBack(); };
    contentsButton.onClick = [this] { showContents(); };
    wideButton.onClick = [this] { setWide (! wide); };
    closeButton.onClick = [this] { dismiss(); };

    setOpaque (true);
    setWantsKeyboardFocus (true);
    lookAndFeelChanged();
}

ManualPanel::~ManualPanel()
{
    viewport.setViewedComponent (nullptr, false);
    sideViewport.setViewedComponent (nullptr, false);
}

//==============================================================================
std::optional<Place> ManualPanel::placeOf (const juce::String& chapterId, const juce::String& topic) const
{
    const auto chapter = book.find (chapterId);

    if (! chapter)
        return {};

    Place place { *chapter, -1 };

    if (topic.isNotEmpty())
        for (int i = 0; auto& b : book.chapters[(size_t) *chapter].blocks)
        {
            if ((b.kind == Block::Kind::section || b.kind == Block::Kind::subsection) && b.plainText() == topic)
                place.block = i;

            ++i;
        }

    return place;
}

bool ManualPanel::isAt (const juce::String& chapterId, const juce::String& topic) const
{
    return isVisible() && state.view == View::chapter && placeOf (chapterId, topic) == state.place;
}

void ManualPanel::show (const juce::String& chapterId, const juce::String& topic)
{
    show();

    if (const auto place = placeOf (chapterId, topic))
        go (*place);
}

void ManualPanel::show()
{
    if (isVisible())
        return;

    setVisible (true);

    if (onLayoutChanged != nullptr)
        onLayoutChanged();

    layOut();
}

void ManualPanel::dismiss()
{
    if (! isVisible())
        return;

    // I tasti tornano al progetto
    if (hasKeyboardFocus (true))
        if (auto* parent = getParentComponent())
            parent->grabKeyboardFocus();

    setVisible (false);
    wide = false;

    if (onLayoutChanged != nullptr)
        onLayoutChanged();
}

void ManualPanel::go (Place place, bool remember)
{
    if (remember)
    {
        state.scroll = viewport.getViewPositionY();
        history.push_back (state);
    }

    state = { View::chapter, place, -1 };
    searchBox.setText ({}, false);
    refresh();
}

void ManualPanel::showContents()
{
    if (state.view == View::contents)
        return;

    state.scroll = viewport.getViewPositionY();
    history.push_back (state);
    state = {};
    searchBox.setText ({}, false);
    refresh();
}

void ManualPanel::goBack()
{
    if (history.empty())
        return;

    const auto last = history.back();
    history.pop_back();

    // Una ricerca lasciata a meta' si ritrova solo se il testo c'e' ancora: altrimenti l'indice
    state = last.view == View::results ? State {} : last;
    searchBox.setText ({}, false);
    refresh();
}

void ManualPanel::search()
{
    if (searchBox.getText().trim().isEmpty())
    {
        if (state.view == View::results)
            goBack();

        return;
    }

    if (state.view != View::results)
    {
        state.scroll = viewport.getViewPositionY();
        history.push_back (state);
        state = { View::results, {}, 0 };
    }

    refresh();
}

void ManualPanel::setWide (bool b)
{
    wide = b;

    if (onLayoutChanged != nullptr)
        onLayoutChanged();
}

//==============================================================================
/** Rifa' la pagina e la porta al punto giusto. */
void ManualPanel::refresh()
{
    layOut();
    viewport.setViewPosition (0, state.scroll >= 0 ? state.scroll : state.place.block >= 0 ? page->getTopOf (state.place.block) : 0);
}

void ManualPanel::layOut()
{
    if (! isVisible() || getWidth() <= 0)
        return;

    const int width = viewport.getMaximumVisibleWidth() > 0 ? viewport.getWidth() - viewport.getScrollBarThickness() : 0;

    if (width <= 0)
        return;

    if (state.view == View::chapter)
        page->setChapter (state.place.chapter, state.place.block, width);
    else if (state.view == View::results)
        page->setResults (searchBox.getText().trim(), book.search (searchBox.getText()), width);
    else
        page->setContents (-1, width, true);

    if (sideViewport.isVisible())
        side->setContents (state.view == View::chapter ? state.place.chapter : -1, sideViewport.getWidth() - sideViewport.getScrollBarThickness(), false);

    backButton.setEnabled (! history.empty());
    backButton.setAlpha (history.empty() ? 0.35f : 1.0f);
}

void ManualPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::sidebar);
    g.setColour (colours::divider);
    g.fillRect (0, 0, 1, getHeight());

    if (sideViewport.isVisible())
        g.fillRect (sideViewport.getRight(), sideViewport.getY(), 1, sideViewport.getHeight());

    g.setColour (colours::text);
    g.setFont (fonts::ui (14.0f, fonts::Weight::semibold));
    g.drawText ("Manuale", backButton.getRight() + 6, 0, 90, headerHeight, juce::Justification::centredLeft);
}

void ManualPanel::paintOverChildren (juce::Graphics& g)
{
    icons::draw (g, icons::search(), searchBox.getBounds().removeFromLeft (32).withSizeKeepingCentre (13, 13).toFloat(), colours::textDim);
}

void ManualPanel::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (headerHeight).reduced (10, 9);
    backButton.setBounds (header.removeFromLeft (30));
    closeButton.setBounds (header.removeFromRight (30));
    header.removeFromRight (2);
    wideButton.setBounds (header.removeFromRight (30));
    header.removeFromRight (6);
    contentsButton.setBounds (header.removeFromRight (70));

    if (hasSideList())
    {
        header.removeFromRight (12);
        searchBox.setBounds (header.removeFromRight (juce::jmin (360, header.getWidth() - 100)));
        sideViewport.setBounds (r.removeFromLeft (sideWidth));
        r.removeFromLeft (1);
    }
    else
    {
        searchBox.setBounds (r.removeFromTop (searchHeight).reduced (margin - 4, 0));
        r.removeFromTop (8);
    }

    sideViewport.setVisible (hasSideList());
    contentsButton.setVisible (! hasSideList());
    wideButton.setIcon (wide ? icons::miniWindow() : icons::expand());
    wideButton.setTooltip (wide ? "Torna alla colonna, accanto al progetto" : "Allarga a tutta la finestra: le figure si leggono meglio");

    const auto old = viewport.getWidth();
    const auto position = old > 0 ? (double) viewport.getViewPositionY() / juce::jmax (1, page->getHeight()) : 0.0;
    viewport.setBounds (r);

    if (old != viewport.getWidth())
    {
        layOut();
        viewport.setViewPosition (0, juce::roundToInt (position * page->getHeight()));
    }
}

void ManualPanel::lookAndFeelChanged()
{
    searchBox.setTextToShowWhenEmpty ("Cerca nel manuale", colours::textDim);
    searchBox.applyColourToAllText (colours::text);
    layOut();
    repaint();
}

bool ManualPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        dismiss();
        return true;
    }

    // Gli altri tasti restano del progetto: Spazio suona anche mentre si legge
    return viewport.keyPressed (key);
}

} // namespace sonora
