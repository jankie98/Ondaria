/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DeviceVisualiser.h"
#include "Settings.h"
#include "Surface.h"
#include "Theme.h"
#include "Widgets.h"
#include "session/Notes.h"
#include "session/Sampler.h"

namespace te = tracktion;

namespace sonora
{

/** Il Campionatore: l'onda del campione scelto con le sue regolazioni, e accanto la lista. Vuoto,
    invita a caricarne uno. I file arrivano dal pulsante, dalla libreria o dal sistema. */
class SamplerVisualiser final : public DeviceVisualiser,
                                public juce::FileDragAndDropTarget,
                                public juce::DragAndDropTarget
{
public:
    SamplerVisualiser (te::SamplerPlugin& p, juce::Colour trackColour) : DeviceVisualiser (trackColour), plugin (p)
    {
        setRepaintsOnMouseActivity (true);

        loadButton.setIcon (icons::plus());
        loadButton.setTooltip (juce::String::fromUTF8 ("Carica uno o pi\xc3\xb9 file audio"));
        loadButton.onClick = [this] { chooseFiles (-1); };
        addAndMakeVisible (loadButton);

        for (auto* n : { &keyNote, &lowNote, &highNote })
        {
            n->toText = [] (double v) { return notes::noteName (juce::roundToInt (v)); };
            n->fromText = [] (const juce::String& s) { return noteFromText (s); };
        }

        keyNote.onChange = [this] (double v)
        {
            // Un campione con un tasto solo si sposta tutto insieme
            const auto& s = sounds[(size_t) selected];
            const int note = juce::roundToInt (v);
            const bool single = s.lowNote == s.highNote && s.lowNote == s.keyNote;
            setNotes (note, single ? note : s.lowNote, single ? note : s.highNote);
        };
        lowNote.onChange = [this] (double v)
        {
            const auto& s = sounds[(size_t) selected];
            setNotes (s.keyNote, juce::jmin (juce::roundToInt (v), s.highNote), s.highNote);
        };
        highNote.onChange = [this] (double v)
        {
            const auto& s = sounds[(size_t) selected];
            setNotes (s.keyNote, s.lowNote, juce::jmax (juce::roundToInt (v), s.lowNote));
        };
        gain.onChange = [this] (double v)
        {
            edit ("Volume del campione", [this, v] { sampler::setGainDb (plugin, selected, (float) v); });
        };

        toEnd.setTooltip ("Suona fino in fondo anche se lasci il tasto, come un colpo di batteria");
        toEnd.setBaseColour (colours::panelLight);
        toEnd.setOnColours (colours::accent, colours::ink);
        toEnd.onClick = [this]
        {
            edit ("Suona fino in fondo", [this] { sampler::setPlaysToEnd (plugin, selected, ! sounds[(size_t) selected].playsToEnd); });
        };

        for (auto* c : controls())
            addChildComponent (c);

        reload();
    }

    int getWantedWidth() const override     { return leftWidth + gap + listWidth; }

    juce::String getTooltip() override
    {
        if (sounds.empty())
            return "Trascina qui un campione dalla libreria o dal computer, oppure premi Carica campioni";

        return rowAt (getMouseXYRelative()) >= 0 ? "Clic per sceglierlo, clic destro per sostituirlo o toglierlo" : "Trascina qui altri campioni per aggiungerli";
    }

    void refresh() override
    {
        // Confronta lo stato, senza toccare il disco a ogni fotogramma
        if (! plugin.state.isEquivalentTo (shownState))
            reload();
    }

    void paint (juce::Graphics& g) override
    {
        if (sounds.empty())
        {
            surface::stripes (g, getLocalBounds().toFloat().reduced (1.0f), 8.0f, dragOver);
            g.setColour (dragOver ? colours::text : colours::textMid);
            g.setFont (fonts::ui (12.5f));
            g.drawText ("Trascina qui un campione", getLocalBounds().withBottom (loadButton.getY() - 6), juce::Justification::centredBottom, true);
            return;
        }

        paintWave (g);
        paintList (g);

        g.setColour (colours::textDim);
        g.setFont (fonts::ui (11.0f));

        for (auto [c, label] : std::initializer_list<std::pair<juce::Component*, const char*>> { { &keyNote, "Nota" }, { &lowNote, "Da" }, { &highNote, "A" }, { &gain, "Volume" } })
            if (c->isVisible())
                g.drawText (label, c->getBounds().withY (c->getY() - 14).withHeight (13), juce::Justification::centred);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (dragOver && ! sounds.empty())
            surface::ring (g, getLocalBounds().toFloat().reduced (1.0f), 8.0f, colours::accent);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const bool tall = r.getHeight() >= 84;

        for (auto* c : controls())
            c->setVisible (tall && ! sounds.empty());

        if (sounds.empty())
        {
            loadButton.setBounds (r.withSizeKeepingCentre (150, 28).translated (0, 12));
            return;
        }

        auto right = r.removeFromRight (listWidth);
        loadButton.setBounds (right.removeFromBottom (24));
        right.removeFromBottom (5);
        list = right;
        scroll (0);
        r.removeFromRight (gap);

        if (tall)
        {
            auto row = r.removeFromBottom (24);
            r.removeFromBottom (15);

            for (auto* c : { &keyNote, &lowNote, &highNote })
            {
                c->setBounds (row.removeFromLeft (48));
                row.removeFromLeft (4);
            }

            gain.setBounds (row.removeFromLeft (70));
            row.removeFromLeft (4);
            toEnd.setBounds (row);
        }

        screen = r;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int row = rowAt (e.getPosition()); row >= 0)
            select (row);
        else if (! screen.contains (e.getPosition()))
            return;

        if (e.mods.isPopupMenu() && ! sounds.empty())
            showMenu();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        // Se la lista ci sta tutta, la rotella fa scorrere la catena
        if (! list.contains (e.getPosition()) || (int) sounds.size() <= visibleRows())
            return juce::Component::mouseWheelMove (e, w);

        scroll (w.deltaY > 0 ? -1 : 1);
    }

    //==============================================================================
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return isEnabled() && std::any_of (files.begin(), files.end(), [] (auto& f) { return sampler::isAudioFile (juce::File (f)); });
    }

    void fileDragEnter (const juce::StringArray&, int, int) override    { setDragOver (true); }
    void fileDragExit (const juce::StringArray&) override               { setDragOver (false); }

    void filesDropped (const juce::StringArray& names, int, int) override
    {
        setDragOver (false);
        juce::Array<juce::File> files;

        for (auto& f : names)
            files.add (juce::File (f));

        load (files);
    }

    bool isInterestedInDragSource (const SourceDetails& d) override     { return isEnabled() && sampler::isAudioFile (fileFrom (d)); }
    void itemDragEnter (const SourceDetails&) override                  { setDragOver (true); }
    void itemDragExit (const SourceDetails&) override                   { setDragOver (false); }

    void itemDropped (const SourceDetails& d) override
    {
        setDragOver (false);
        load ({ fileFrom (d) });
    }

private:
    static constexpr int leftWidth = 278, listWidth = 142, gap = 10, rowHeight = 20;

    std::array<juce::Component*, 5> controls()      { return { &keyNote, &lowNote, &highNote, &gain, &toEnd }; }

    /** "C1", "f#2" o il numero della nota. */
    static std::optional<double> noteFromText (const juce::String& s)
    {
        const auto text = s.trim();

        if (text.isNotEmpty() && text.containsOnly ("0123456789"))
            return (double) juce::jlimit (0, 127, text.getIntValue());

        for (int note = 0; note < 128; ++note)
            if (notes::noteName (note).equalsIgnoreCase (text))
                return (double) note;

        return {};
    }

    /** Il file della libreria che si sta trascinando. */
    static juce::File fileFrom (const SourceDetails& d)
    {
        const auto text = d.description.toString();
        return text.startsWith ("file:") ? juce::File (text.fromFirstOccurrenceOf ("file:", false, false)) : juce::File();
    }

    void setDragOver (bool b)
    {
        dragOver = b;
        repaint();
    }

    void status (const juce::String& s)
    {
        if (onStatus != nullptr)
            onStatus (s);
    }

    //==============================================================================
    void reload()
    {
        shownState = plugin.state.createCopy();
        sounds = sampler::getSounds (plugin);
        selected = juce::jlimit (0, juce::jmax (0, (int) sounds.size() - 1), selected);
        loadButton.setBaseColour (sounds.empty() ? colours::accent : colours::panelLight);
        loadButton.setButtonText (sounds.empty() ? "Carica campioni" : "Campione");
        showSelected();
        resized();
    }

    void showSelected()
    {
        if (sounds.empty())
        {
            thumbnail.reset();
            shownFile = juce::File();
        }
        else
        {
            const auto& s = sounds[(size_t) selected];
            keyNote.setValue (s.keyNote, juce::dontSendNotification);
            lowNote.setValue (s.lowNote, juce::dontSendNotification);
            highNote.setValue (s.highNote, juce::dontSendNotification);
            gain.setValue (s.gainDb, juce::dontSendNotification);
            toEnd.setToggleState (s.playsToEnd, juce::dontSendNotification);

            if (s.file != shownFile || thumbnail == nullptr)
            {
                shownFile = s.file;
                const te::AudioFile audio (plugin.edit.engine, s.file);
                length = audio.isValid() ? audio.getLength() : 0.0;
                thumbnail = length > 0.0 ? std::make_unique<te::SmartThumbnail> (plugin.edit.engine, audio, *this, &plugin.edit) : nullptr;
            }
        }

        repaint();
    }

    void select (int row)
    {
        selected = row;
        lastEdit = {};
        showSelected();
    }

    int visibleRows() const     { return juce::jmax (1, list.getHeight() / rowHeight); }

    void scroll (int by)
    {
        firstRow = juce::jlimit (0, juce::jmax (0, (int) sounds.size() - visibleRows()), firstRow + by);
        repaint();
    }

    int rowAt (juce::Point<int> p) const
    {
        const int row = firstRow + (p.y - list.getY()) / rowHeight;
        return list.contains (p) && row < firstRow + visibleRows() && row < (int) sounds.size() ? row : -1;
    }

    //==============================================================================
    /** Una modifica che si annulla; tanti piccoli passi dello stesso comando valgono per uno. */
    void edit (const juce::String& name, const std::function<void()>& change)
    {
        if (sounds.empty())
            return;

        const auto now = juce::Time::getMillisecondCounter();

        if (now - std::exchange (lastEditTime, now) > 700 || std::exchange (lastEdit, name) != name)
            plugin.edit.getUndoManager().beginNewTransaction (name);

        lastEdit = name;
        change();
        reload();
    }

    void setNotes (int key, int low, int high)
    {
        edit ("Tasti del campione", [&] { sampler::setNotes (plugin, selected, key, low, high); });
    }

    void load (const juce::Array<juce::File>& files)
    {
        if (files.isEmpty())
            return;

        plugin.edit.getUndoManager().beginNewTransaction (files.size() == 1 ? "Carica campione" : "Carica campioni");
        lastEdit = {};
        const auto result = sampler::add (plugin, files);

        if (result.added > 0)
        {
            selected = plugin.getNumSounds() - 1;
            firstRow = selected;
        }

        reload();

        if (! result.unreadable.isEmpty())
            status ("Non riesco a leggere " + result.unreadable.joinIntoString (", "));
        else if (result.full)
            status ("Il Campionatore tiene al massimo " + juce::String (sampler::maxSounds) + " campioni: gli altri non sono entrati");
        else if (result.added > 0 && sounds.size() == 1)
            status ("\"" + sounds.front().name + "\" si suona su tutta la tastiera");
        else if (result.added > 0)
            status ("Ogni campione ha il suo tasto: \"" + sounds.back().name + juce::String::fromUTF8 ("\" \xc3\xa8 su ") + notes::noteName (sounds.back().keyNote));
    }

    /** index: il campione da sostituire, -1 per aggiungerne. */
    void chooseFiles (int index)
    {
        // Dalla cartella dell'ultimo campione caricato
        auto settings = openUiSettings (plugin.edit.engine);
        const auto last = settings != nullptr ? settings->getValue (folderKey) : juce::String();
        const auto start = juce::File::isAbsolutePath (last) && juce::File (last).isDirectory() ? juce::File (last)
                                                                                                : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        const auto patterns = "*." + juce::StringArray::fromTokens (te::soundFileExtensions, ";", {}).joinIntoString (";*.");
        chooser = std::make_unique<juce::FileChooser> (index < 0 ? "Carica campioni" : "Sostituisci il campione", start, patterns);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | (index < 0 ? juce::FileBrowserComponent::canSelectMultipleItems : 0),
                              [this, index] (const juce::FileChooser& fc)
        {
            const auto files = fc.getResults();

            if (files.isEmpty())
                return;

            if (auto s = openUiSettings (plugin.edit.engine))
            {
                s->setValue (folderKey, files.getFirst().getParentDirectory().getFullPathName());
                s->saveIfNeeded();
            }

            if (index < 0)
                return load (files);

            plugin.edit.getUndoManager().beginNewTransaction ("Sostituisci campione");
            lastEdit = {};

            if (! sampler::replace (plugin, index, files.getFirst()))
                status ("Non riesco a leggere " + files.getFirst().getFileName());

            reload();
        });
    }

    void showMenu()
    {
        juce::PopupMenu m;
        juce::Component::SafePointer<SamplerVisualiser> safe (this);
        const int index = selected;

        m.addItem ("Sostituisci...", [safe, index]
        {
            if (safe != nullptr)
                safe->chooseFiles (index);
        });
        m.addSeparator();
        m.addItem ("Togli", [safe, index]
        {
            if (safe == nullptr)
                return;

            safe->plugin.edit.getUndoManager().beginNewTransaction ("Togli campione");
            safe->lastEdit = {};
            sampler::remove (safe->plugin, index);
            safe->reload();
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    //==============================================================================
    void paintWave (juce::Graphics& g)
    {
        surface::display (g, screen.toFloat(), 8.0f);
        const auto& s = sounds[(size_t) selected];
        auto r = screen.reduced (8, 6);
        auto title = r.removeFromTop (14);

        g.setFont (fonts::mono (10.5f));
        g.setColour (display::dim());
        const auto range = s.lowNote == s.highNote ? notes::noteName (s.lowNote) : notes::noteName (s.lowNote) + " - " + notes::noteName (s.highNote);
        g.drawText (range, title.removeFromRight (72), juce::Justification::centredRight);
        g.setFont (fonts::ui (11.5f, fonts::Weight::medium));
        g.setColour (display::text());
        g.drawText (s.name, title, juce::Justification::centredLeft, true);

        if (thumbnail == nullptr)
        {
            g.setColour (display::warning());
            g.setFont (fonts::ui (11.5f));
            g.drawFittedText ("Non trovo il file: clic destro per sostituirlo", r, juce::Justification::centred, 2);
            return;
        }

        const float volume = juce::Decibels::decibelsToGain (s.gainDb);
        surface::wave (g, r.toFloat(), tint, [this, volume] (float x0, float x1)
        {
            float peak = 0.0f;

            for (int channel = 0; channel < juce::jmin (2, thumbnail->getNumChannels()); ++channel)
            {
                float low = 0.0f, high = 0.0f;
                thumbnail->getApproximateMinMax (x0 * length, x1 * length, channel, low, high);
                peak = juce::jmax (peak, -low, high);
            }

            return juce::jmin (1.0f, peak * volume);
        });
    }

    void paintList (juce::Graphics& g)
    {
        const int hover = isMouseOver() ? rowAt (getMouseXYRelative()) : -1;

        for (int row = firstRow; row < juce::jmin ((int) sounds.size(), firstRow + visibleRows()); ++row)
        {
            const auto& s = sounds[(size_t) row];
            auto r = list.withY (list.getY() + (row - firstRow) * rowHeight).withHeight (rowHeight);

            if (row == selected || row == hover)
            {
                g.setColour (row == selected ? colours::accent.withAlpha (0.22f) : colours::hover);
                g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), 5.0f);
            }

            r.reduce (7, 0);
            g.setFont (fonts::mono (10.5f));
            g.setColour (colours::textDim);
            g.drawText (notes::noteName (s.keyNote), r.removeFromLeft (28), juce::Justification::centredLeft);
            g.setFont (fonts::ui (12.0f));
            g.setColour (row == selected ? colours::text : colours::textMid);
            g.drawText (s.name, r, juce::Justification::centredLeft, true);
        }
    }

    static constexpr const char* folderKey = "cartellaCampionatore";

    te::SamplerPlugin& plugin;
    juce::ValueTree shownState;
    std::vector<sampler::Sound> sounds;
    int selected = 0, firstRow = 0;
    juce::Rectangle<int> screen, list;
    bool dragOver = false;

    std::unique_ptr<te::SmartThumbnail> thumbnail;
    juce::File shownFile;
    double length = 0.0;

    juce::String lastEdit;
    juce::uint32 lastEditTime = 0;

    FlatButton loadButton { "Carica campioni", 12.0f }, toEnd { "Intero", 11.5f };
    DragNumber keyNote { 0, 127, 1, 0 }, lowNote { 0, 127, 1, 0 }, highNote { 0, 127, 1, 0 }, gain { -48.0, 24.0, 0.1, 1, "dB" };
    std::unique_ptr<juce::FileChooser> chooser;
};

std::unique_ptr<DeviceVisualiser> createSamplerVisualiser (te::Plugin& p, juce::Colour c)
{
    if (auto s = dynamic_cast<te::SamplerPlugin*> (&p))
        return std::make_unique<SamplerVisualiser> (*s, c);

    return {};
}

} // namespace sonora
