/*
    Sonora - test del manuale: il testo si legge, i rimandi e le figure esistono, la ricerca trova.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <juce_core/juce_core.h>

#include "session/Manual.h"

namespace
{

using namespace sonora::manual;

struct ManualTests final : public juce::UnitTest
{
    ManualTests() : juce::UnitTest ("Manuale", "Sonora") {}

    void runTest() override
    {
        beginTest ("Il manuale si legge, con rimandi e figure");
        const juce::File folder (SONORA_MANUAL_FOLDER);
        const auto book = Book::parse (folder.getChildFile ("manuale.xml").loadFileAsString());
        expect (book.chapters.size() >= 20);

        for (auto& c : book.chapters)
        {
            expect (c.id.isNotEmpty() && c.title.isNotEmpty() && ! c.blocks.empty(), c.title);

            for (auto& b : c.blocks)
            {
                expect (! b.cells.empty() && b.plainText().isNotEmpty(), c.title);

                if (b.kind == Block::Kind::figure)
                    expect (folder.getChildFile (b.figure + ".png").existsAsFile(), b.figure);

                for (auto& cell : b.cells)
                    for (auto& span : cell)
                        expect (span.link.isEmpty() || (book.find (span.link) && span.text.isNotEmpty()), span.link);
            }
        }

        beginTest ("Le pagine che l'app apre con F1 esistono");

        for (auto* id : { "finestra", "libreria", "catena", "pianoroll", "clipaudio", "session", "arrangement", "chitarra", "controller" })
            expect (book.find (id).has_value(), id);

        const auto small = Book::parse (juce::String::fromUTF8 (
            "<manuale><chapter id=\"uno\" t=\"Primo\"><p>Premi <k>Ctrl</k> <k>S</k>\n e vedi <ref id=\"due\"/>.</p><ol><li>a</li><li>b</li></ol></chapter>"
            "<chapter id=\"due\" t=\"Il volume\"><h2>Regolare</h2><p>La Velocit\xc3\xa0 del volume.</p>"
            "<table><tr><th>Tasto volume</th></tr><tr><td>M</td><td>Muto</td></tr></table></chapter></manuale>"));

        beginTest ("Spazi, rimandi, elenchi e tabelle");
        expectEquals (small.chapters[0].blocks[0].plainText(), juce::String ("Premi Ctrl S e vedi 2, Il volume."));
        expectEquals (small.chapters[0].blocks[2].number, 2);
        expectEquals (small.chapters[1].blocks[3].plainText(), juce::String ("M: Muto"));

        beginTest ("La ricerca vuole tutte le parole, ignora accenti e maiuscole e mette prima i titoli");
        const auto hits = small.search ("VOLUME");
        expectEquals ((int) hits.size(), 3);                    // il titolo, il rimando, il testo: non l'intestazione della tabella
        expect (hits[0].place == Place { 1, -1 });
        expectEquals ((int) small.search ("velocita vol").size(), 1);
        expectEquals (small.search ("velocita")[0].section, juce::String ("Regolare"));
        expect (small.search ("volume pippo").empty() && small.search ("  ").empty());
        expect (Book::parse ("<rotto").chapters.empty());
    }
};

ManualTests manualTests;

} // namespace
