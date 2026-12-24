/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "PluginManagerPanel.h"

namespace sonora
{

/** La lista di JUCE; i file trascinati sulla tabella vanno al pannello, che li copia e li analizza. */
class PluginManagerPanel::List final : public juce::PluginListComponent
{
public:
    List (PluginManagerPanel& p, const juce::File& deadMansPedal)
        : PluginListComponent (p.formats, p.known, deadMansPedal, nullptr, true)
    {
        // Il suo menu e' sostituito da "Altro..."
        getOptionsButton().setVisible (false);

        auto& header = getTableListBox().getHeader();
        const char* names[] { "Nome", "Formato", "Categoria", "Produttore", "Descrizione" };

        for (int i = 0; i < juce::numElementsInArray (names); ++i)
            header.setColumnName (header.getColumnIdOfIndex (i, false), names[i]);
    }

private:
    bool isInterestedInFileDrag (const juce::StringArray&) override     { return false; }
};

//==============================================================================
class PluginManagerPanel::Job final : public juce::ThreadPoolJob
{
public:
    Job (std::function<void (Job&)> w, std::function<void (Job&)> f)
        : ThreadPoolJob ("Plugin"), finished (std::move (f)), work (std::move (w)) {}

    JobStatus runJob() override
    {
        work (*this);
        done = true;
        return jobHasFinished;
    }

    void setProgress (double p, const juce::String& name)
    {
        const juce::ScopedLock sl (lock);
        amount = p;
        current = name;
    }

    std::pair<double, juce::String> getProgress() const
    {
        const juce::ScopedLock sl (lock);
        return { amount, current };
    }

    const std::function<void (Job&)> finished;
    std::atomic<bool> done { false };

    // Scritti dal lavoro, letti solo quando ha finito
    plugininstall::Found found;
    plugininstall::Report report;

private:
    const std::function<void (Job&)> work;
    juce::CriticalSection lock;
    double amount = -1.0;
    juce::String current;
};

//==============================================================================
PluginManagerPanel::PluginManagerPanel (juce::AudioPluginFormatManager& f, juce::KnownPluginList& k, const juce::File& deadMansPedal)
    : formats (f), known (k), list (std::make_unique<List> (*this, deadMansPedal))
{
    addButton.setBaseColour (colours::accent);
    addButton.setToggleState (true, juce::dontSendNotification);
    addButton.setOnColours (colours::accent, colours::ink);
    addButton.onClick = [this] { showAddMenu(); };

    searchButton.setBaseColour (colours::panelLight);
    searchButton.setTooltip ("Cerca i plugin nuovi o aggiornati nelle cartelle di sistema e in quelle dell'utente");
    searchButton.onClick = [this]
    {
        run ([&k = known, &f = formats] (Job& j)
             {
                 j.report = plugininstall::searchInstalled (k, f, [&j] (double p, const juce::String& n) { j.setProgress (p, n); });
             },
             [this] (Job& j) { showReport (j.report, true); });
    };

    moreButton.setBaseColour (colours::panelLight);
    moreButton.onClick = [this] { showMoreMenu(); };

    cancelButton.setBaseColour (colours::panelLight);
    cancelButton.onClick = [this]
    {
        if (job != nullptr)
            job->signalJobShouldExit();
    };

    for (auto* b : { &addButton, &searchButton, &moreButton })
        addAndMakeVisible (b);

    addAndMakeVisible (*list);
    addChildComponent (cancelButton);
    addChildComponent (progressBar);

    status.setMultiLine (true);
    status.setReadOnly (true);
    status.setCaretVisible (false);
    status.setFont (fonts::ui (12.5f));
    status.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    status.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    status.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (status);

    setStatus ("Scegli un file o una cartella con \"Aggiungi plugin...\", oppure trascinali qui. Ondaria li copia al posto giusto ("
                 + plugininstall::getUserFolder ("VST3").getFullPathName() + ", "
                 + plugininstall::getUserFolder ("CLAP").getFullPathName() + "...) e li analizza.", colours::textMid);
}

PluginManagerPanel::~PluginManagerPanel()
{
    stopTimer();

    // Lo scanner controlla di continuo se deve uscire; una copia invece arriva in fondo
    pool.removeAllJobs (true, -1);
}

void PluginManagerPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
}

void PluginManagerPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto top = r.removeFromTop (30);

    addButton.setBounds (top.removeFromLeft (140));
    top.removeFromLeft (8);
    searchButton.setBounds (top.removeFromLeft (168));
    moreButton.setBounds (top.removeFromRight (80));
    r.removeFromTop (10);

    auto bottom = r.removeFromBottom (62);
    r.removeFromBottom (8);

    if (job != nullptr)
    {
        auto line = bottom.removeFromBottom (26);
        cancelButton.setBounds (line.removeFromRight (80));
        line.removeFromRight (10);
        progressBar.setBounds (line.reduced (0, 5));
    }

    status.setBounds (bottom);
    list->setBounds (r);
}

void PluginManagerPanel::setStatus (const juce::String& text, juce::Colour c)
{
    status.setColour (juce::TextEditor::textColourId, c);
    status.setText (text, false);
    status.applyColourToAllText (c);
}

void PluginManagerPanel::setDragOver (bool over)
{
    if (dragOver != over)
    {
        dragOver = over;
        list->setAlpha (over ? 0.4f : 1.0f);
    }
}

void PluginManagerPanel::filesDropped (const juce::StringArray& paths, int, int)
{
    setDragOver (false);

    juce::Array<juce::File> files;

    for (auto& p : paths)
        files.add (juce::File (p));

    addFrom (files);
}

//==============================================================================
void PluginManagerPanel::showAddMenu()
{
    juce::PopupMenu m;
    m.addItem ("Da un file (CLAP, LADSPA)...", [this] { choose (false); });
    m.addItem ("Da una cartella (VST3, LV2, o con dentro altri plugin)...", [this] { choose (true); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton).withDeletionCheck (*this));
}

void PluginManagerPanel::choose (bool folder)
{
    const auto downloads = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads");
    const auto start = chooser != nullptr && chooser->getResult() != juce::File() ? chooser->getResult().getParentDirectory()
                     : downloads.isDirectory() ? downloads : juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    using Flags = juce::FileBrowserComponent;
    const int mode = Flags::openMode | (folder ? (int) Flags::canSelectDirectories
                                                : (int) Flags::canSelectFiles | (int) Flags::canSelectMultipleItems);

    chooser = std::make_unique<juce::FileChooser> (folder ? "Scegli la cartella del plugin" : "Scegli i plugin da aggiungere", start);
    chooser->launchAsync (mode, [this] (const juce::FileChooser& fc)
    {
        if (! fc.getResults().isEmpty())
            addFrom (fc.getResults());
    });
}

void PluginManagerPanel::addFrom (const juce::Array<juce::File>& files)
{
    run ([files] (Job& j) { j.found = plugininstall::find (files); },
         [this] (Job& j) { install (j.found); });
}

void PluginManagerPanel::install (const plugininstall::Found& found)
{
    if (found.plugins.empty())
        return setStatus (found.problems.joinIntoString ("\n"), colours::warning);

    auto start = [this, found]
    {
        run ([&k = known, &f = formats, plugins = found.plugins] (Job& j)
             {
                 j.report = plugininstall::add (plugins, k, f, [&j] (double p, const juce::String& n) { j.setProgress (p, n); });
             },
             [this, problems = found.problems] (Job& j)
             {
                 auto report = j.report;
                 report.problems.addArray (problems);
                 showReport (report, false);
             });
    };

    juce::StringArray replaced;

    for (auto& p : found.plugins)
        if (plugininstall::getDestination (p, formats).exists())
            replaced.add (p.source.getFileName());

    if (replaced.isEmpty())
        return start();

    const int total = replaced.size();

    if (total > 8)
    {
        replaced.removeRange (8, total);
        replaced.add ("e altri " + juce::String (total - 8));
    }

    setStatus ({}, colours::textMid);

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle (total == 1 ? "Sostituire il plugin?" : "Sostituire i plugin?")
                                    .withMessage (juce::String::fromUTF8 ("Nella tua cartella dei plugin c'\xc3\xa8 gi\xc3\xa0:\n\n")
                                                    + replaced.joinIntoString ("\n")
                                                    + "\n\nSe un progetto lo sta usando, la versione nuova vale dal prossimo avvio di Ondaria.")
                                    .withButton ("Sostituisci", 1).withButton ("Annulla", 0)
                                    .withAssociatedComponent (this),
                                  [safe = SafePointer (this), start] (int button)
                                  {
                                      if (safe != nullptr && button == 1)
                                          start();
                                  });
}

void PluginManagerPanel::showReport (const plugininstall::Report& report, bool searching)
{
    juce::StringArray lines;

    if (report.cancelled)
        lines.add ("Interrotto.");

    if (report.added.size() == 1)
        lines.add ("Aggiunto: " + report.added[0] + ".");
    else if (! report.added.isEmpty())
        lines.add ("Aggiunti " + juce::String (report.added.size()) + " plugin"
                     + (report.added.size() <= 8 ? ": " + report.added.joinIntoString (", ") : juce::String()) + ".");
    else if (searching && ! report.cancelled)
        lines.add ("Nessun plugin nuovo.");

    lines.addArray (report.problems);
    setStatus (lines.joinIntoString ("\n"), report.problems.isEmpty() ? colours::text : colours::warning);
}

//==============================================================================
void PluginManagerPanel::showMoreMenu()
{
    const auto selected = list->getTableListBox().getSelectedRow();
    const auto types = known.getTypes();
    const auto file = juce::isPositiveAndBelow (selected, types.size())
                        ? juce::File::createFileWithoutCheckingPath (types[selected].fileOrIdentifier) : juce::File();

    juce::PopupMenu m;
    m.addItem ("Mostra la cartella del plugin selezionato", file.exists(), false, [file] { file.revealToUser(); });
    m.addItem ("Togli dalla lista i plugin selezionati", selected >= 0, false, [this] { list->removeSelectedPlugins(); });
    m.addItem (juce::String::fromUTF8 ("Togli dalla lista i plugin che non esistono pi\xc3\xb9"), [this]
    {
        for (auto& t : known.getTypes())
            if (! formats.doesPluginStillExist (t))
                known.removeType (t);
    });
    m.addSeparator();

    // Per chi tiene i plugin in cartelle sue e non vuole copiarli
    juce::PopupMenu inPlace;

    for (auto* format : formats.getFormats())
        if (format->canScanForPlugins())
            inPlace.addItem (format->getName() + "...", [this, format] { list->scanFor (*format); });

    m.addSubMenu ("Analizza altre cartelle senza copiare", inPlace);
    m.addSeparator();
    m.addItem ("Svuota la lista", known.getNumTypes() > 0, false, [this] { known.clear(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreButton).withDeletionCheck (*this));
}

//==============================================================================
void PluginManagerPanel::run (std::function<void (Job&)> work, std::function<void (Job&)> finished)
{
    if (job != nullptr || list->isScanning())
        return;

    job = std::make_unique<Job> (std::move (work), std::move (finished));
    progress = -1.0;
    pool.addJob (job.get(), false);

    for (auto* b : { &addButton, &searchButton, &moreButton })
        b->setEnabled (false);

    cancelButton.setVisible (true);
    progressBar.setVisible (true);
    setStatus ("Cerco i plugin...", colours::textMid);
    resized();
    startTimerHz (20);
}

void PluginManagerPanel::timerCallback()
{
    if (job == nullptr)
        return stopTimer();

    if (! job->done)
    {
        const auto [amount, name] = job->getProgress();
        progress = amount;

        if (name.isNotEmpty())
            setStatus ("Analizzo " + name + "...", colours::textMid);

        return;
    }

    // Il pool puo' tenere il lavoro ancora per un istante
    pool.waitForJobToFinish (job.get(), -1);
    stopTimer();

    for (auto* b : { &addButton, &searchButton, &moreButton })
        b->setEnabled (true);

    cancelButton.setVisible (false);
    progressBar.setVisible (false);

    // finished puo' avviare un altro lavoro: questo resta vivo fino alla fine della chiamata
    const auto done = std::move (job);
    done->finished (*done);
    resized();
}

} // namespace sonora
