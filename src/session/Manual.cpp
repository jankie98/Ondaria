/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Manual.h"

namespace sonora::manual
{

namespace
{
    /** Minuscole e senza accenti: "Velocità" si trova anche con "velocita". */
    juce::String simplified (const juce::String& s)
    {
        static const auto accented = juce::String::fromUTF8 ("\xc3\xa0\xc3\xa1\xc3\xa8\xc3\xa9\xc3\xac\xc3\xad\xc3\xb2\xc3\xb3\xc3\xb9\xc3\xba");
        return s.toLowerCase().replaceCharacters (accented, "aaeeiioouu");
    }

    /** Un a capo nel sorgente vale uno spazio, come in una pagina web. */
    juce::String collapsed (const juce::String& s)
    {
        juce::String out;
        bool space = false;

        for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const bool blank = *p == ' ' || *p == '\n' || *p == '\r' || *p == '\t';

            if (! (blank && space))
                out << (blank ? juce::String (" ") : juce::String::charToString (*p));

            space = blank;
        }

        return out;
    }

    void append (Text& text, const juce::XmlElement& parent, Span::Style style)
    {
        for (auto* e : parent.getChildIterator())
        {
            if (e->isTextElement())
                text.push_back ({ collapsed (e->getText()), style, {} });
            else if (e->hasTagName ("ref"))
                text.push_back ({ {}, Span::Style::plain, e->getStringAttribute ("id") });
            else
                append (text, *e, e->hasTagName ("b") ? Span::Style::bold
                                  : e->hasTagName ("i") ? Span::Style::label
                                  : e->hasTagName ("k") ? Span::Style::key
                                  : e->hasTagName ("c") ? Span::Style::code : style);
        }
    }

    Text textOf (const juce::XmlElement& e)
    {
        Text text;
        append (text, e, Span::Style::plain);

        if (! text.empty())
        {
            text.front().text = text.front().text.trimStart();
            text.back().text = text.back().text.trimEnd();
        }

        return text;
    }

    void addBlocks (Chapter& chapter, const juce::XmlElement& parent, int& figures)
    {
        using Kind = Block::Kind;

        auto add = [&chapter] (Kind kind, const juce::XmlElement& e, int number = 0)
        {
            Block b;
            b.kind = kind;
            b.cells.push_back (textOf (e));
            b.number = number;
            chapter.blocks.push_back (std::move (b));
        };

        for (auto* e : parent.getChildIterator())
        {
            const auto tag = e->getTagName();
            const auto type = e->getStringAttribute ("class");

            if (tag == "p")          add (type == "lead" ? Kind::lead : Kind::paragraph, *e);
            else if (tag == "h2")    add (Kind::section, *e);
            else if (tag == "h3")    add (Kind::subsection, *e);
            else if (tag == "div")   add (type == "warn" ? Kind::warning : Kind::tip, *e);
            else if (tag == "cols")  addBlocks (chapter, *e, figures);
            else if (tag == "ul" || tag == "ol")
            {
                int n = 0;

                for (auto* li : e->getChildWithTagNameIterator ("li"))
                    add (tag == "ol" ? Kind::numbered : Kind::bullet, *li, ++n);
            }
            else if (tag == "table")
            {
                for (auto* tr : e->getChildWithTagNameIterator ("tr"))
                {
                    Block b;
                    b.kind = tr->getChildByName ("th") != nullptr ? Kind::headerRow : Kind::row;
                    b.shortcuts = type == "ks";

                    for (auto* cell : tr->getChildIterator())
                        if (! cell->isTextElement())
                            b.cells.push_back (textOf (*cell));

                    chapter.blocks.push_back (std::move (b));
                }
            }
            else if (tag == "fig")
            {
                Block b;
                b.kind = Kind::figure;
                b.cells.push_back ({ { e->getStringAttribute ("cap"), Span::Style::plain, {} } });
                b.number = ++figures;
                b.figure = e->getStringAttribute ("id");
                b.figureWidth = (float) e->getDoubleAttribute ("w", 100.0) / 100.0f;

                for (auto* pt : e->getChildWithTagNameIterator ("pt"))
                    b.points.push_back ({ (float) pt->getDoubleAttribute ("x"), (float) pt->getDoubleAttribute ("y"), pt->getAllSubText().trim() });

                chapter.blocks.push_back (std::move (b));
            }
        }
    }

    /** Un pezzo di testo intorno alla prima parola trovata. */
    juce::String excerptOf (const juce::String& text, const juce::String& word)
    {
        constexpr int length = 130;

        if (text.length() <= length)
            return text;

        int start = juce::jmax (0, simplified (text).indexOf (word) - 40);

        while (start > 0 && text[start - 1] != ' ')
            --start;

        const auto ellipsis = juce::String::charToString ((juce::juce_wchar) 0x2026);
        const auto piece = text.substring (start, start + length);

        return (start > 0 ? ellipsis : juce::String())
                 + (start + length < text.length() ? piece.upToLastOccurrenceOf (" ", false, false) + ellipsis : piece);
    }
}

//==============================================================================
juce::String Block::plainText() const
{
    juce::String s;

    for (auto& cell : cells)
    {
        if (s.isNotEmpty())
            s << ": ";

        for (auto& span : cell)
            s << span.text;
    }

    for (auto& p : points)
        s << (s.isEmpty() ? "" : ", ") << p.text;

    return s;
}

Book Book::parse (const juce::String& xml)
{
    Book book;

    // XmlDocument perde uno spazio che sta da solo tra due etichette, come quello tra due tasti: scritto cosi' resta
    auto source = xml.replace ("\r\n", "\n");

    for (auto* tag : { "</k>", "</b>", "</i>", "</c>", "/>" })
        for (auto* blank : { " ", "\n" })
            source = source.replace (juce::String (tag) + blank + "<", juce::String (tag) + "&#32;<");

    juce::XmlDocument document (source);
    document.setEmptyTextElementsIgnored (false);

    const auto root = document.getDocumentElement();

    if (root == nullptr)
        return book;

    int figures = 0;

    for (auto* e : root->getChildWithTagNameIterator ("chapter"))
    {
        Chapter c;
        c.id = e->getStringAttribute ("id");
        c.title = e->getStringAttribute ("t");
        addBlocks (c, *e, figures);
        book.chapters.push_back (std::move (c));
    }

    // Un rimando si scrive col numero e il nome del capitolo, che possono cambiare
    for (auto& c : book.chapters)
        for (auto& b : c.blocks)
            for (auto& cell : b.cells)
                for (auto& span : cell)
                    if (span.link.isNotEmpty())
                        if (const auto target = book.find (span.link))
                            span.text = juce::String (*target + 1) + ", " + book.chapters[(size_t) *target].title;

    return book;
}

std::optional<int> Book::find (const juce::String& chapterId) const
{
    for (size_t i = 0; i < chapters.size(); ++i)
        if (chapters[i].id == chapterId)
            return (int) i;

    return {};
}

std::vector<Hit> Book::search (const juce::String& query, int most) const
{
    const auto words = juce::StringArray::fromTokens (simplified (query), " ", {});
    std::vector<Hit> titles, texts;

    auto matches = [&words] (const juce::String& text)
    {
        const auto s = simplified (text);
        return std::all_of (words.begin(), words.end(), [&s] (auto& w) { return s.contains (w); });
    };

    if (query.trim().isEmpty())
        return {};

    for (int c = 0; c < (int) chapters.size(); ++c)
    {
        auto& chapter = chapters[(size_t) c];
        juce::String section;

        if (matches (chapter.title))
            titles.push_back ({ { c, -1 }, chapter.title, {} });

        for (int i = 0; i < (int) chapter.blocks.size(); ++i)
        {
            auto& b = chapter.blocks[(size_t) i];
            const auto text = b.plainText();
            const bool title = b.kind == Block::Kind::section || b.kind == Block::Kind::subsection;

            if (title)
                section = text;

            if (b.kind == Block::Kind::headerRow || ! matches (text))
                continue;

            if (title)
                titles.push_back ({ { c, i }, text, {} });
            else
                texts.push_back ({ { c, i }, section.isEmpty() ? chapter.title : section, excerptOf (text, words[0]) });
        }
    }

    titles.insert (titles.end(), texts.begin(), texts.end());

    if ((int) titles.size() > most)
        titles.resize ((size_t) most);

    return titles;
}

} // namespace sonora::manual
