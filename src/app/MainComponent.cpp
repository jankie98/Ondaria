/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "MainComponent.h"
#include "session/AudioCards.h"
#include "session/Warp.h"
#include "Animation.h"
#include "FreezeUI.h"
#include "PluginIsolation.h"
#include "Settings.h"
#include "Surface.h"
#include "Theme.h"
#include "SonoraFonts.h"
#include "TabletPage.h"
#include "session/Arrangement.h"
#include "session/Chain.h"
#include "session/MidiInputs.h"
#include "session/ProjectFile.h"
#include "session/Session.h"

namespace te = tracktion;

namespace sonora
{

static constexpr const char* keyboardDeviceName = "Tastiera Ondaria";
static constexpr int statusBarHeight = StatusBar::height;
static constexpr int detailHeaderHeight = 40;
static constexpr int handleSize = 7;            // presa dei bordi, a cavallo della linea
static constexpr int detailNameWidth = 150;     // nome della traccia, prima delle schede

// Limiti dei pannelli: sotto questi le viste non si usano piu'
static constexpr int minBrowserWidth = 200, maxBrowserWidth = 440, minViewWidth = 640;
static constexpr int minDetailHeight = 204, minViewHeight = 300;
static constexpr int smallWindowHeight = 800;   // sotto, il pannello in basso parte ridotto: prima le scene

//==============================================================================
MainComponent::MainComponent (te::Engine& e)
    : engine (e), topBar (e), browser (e), guitarView (e)
{
    arrangement.getSelection = [this] { return sessionView.getSelection(); };
    arrangement.onTrackSelected = [this] (te::Track* t) { sessionView.selectTrack (t); };
    arrangement.onTrackClicked = [this] (te::Track& t, const juce::ModifierKeys& mods) { sessionView.clickTrack (t, mods); };
    arrangement.isTrackChosen = [this] (const te::Track& t) { return sessionView.isChosen (t); };
    arrangement.getChosenTracks = [this] { return sessionView.getChosenTracks(); };
    arrangement.onStatus = [this] (const juce::String& s) { status (s); };

    guitarView.onStatus = [this] (const juce::String& s) { status (s); };
    guitarView.onProblem = [this] (const juce::String& s) { problem (s); };
    guitarView.onShowAudioSettings = [this] { showAudioSettings(); };
    guitarView.onTrackShown = [this] (te::AudioTrack* t) { sessionView.selectTrack (t); };
    guitarView.getDeviceLatencyMs = [this]
    {
        const auto& r = monitor.getReading();
        return r.running ? r.roundTripMs() : 0.0;
    };

    guitarView.onLiveChanged = [this] (bool on)
    {
        auto& live = guitarView.getLiveView();
        live.setVisible (on);

        if (on)
        {
            setMidiMapping (false);
            live.setBounds (getLocalBounds());
            live.toFront (true);
        }
        else
        {
            guitarView.grabKeyboardFocus();
        }

        if (auto window = findParentComponentOfClass<juce::ResizableWindow>())
        {
            if (on)
                wasFullScreenBeforePerformance = window->isFullScreen();

            if (on || ! wasFullScreenBeforePerformance)
                window->setFullScreen (on);
        }
    };
    guitarView.onCompactChanged = [this] (bool open)
    {
        if (auto window = findParentComponentOfClass<juce::DocumentWindow>())
            window->setMinimised (open);
    };

    topBar.onViewChanged = [this] (TopBar::View v) { setView (v); };
    topBar.onShowMenu = [this] { showMainMenu(); };
    topBar.onShowCommandPalette = [this] { showCommandPalette(); };
    topBar.getRecordTarget = [this] { return recordTarget(); };
    topBar.getRecordHint = [this] { return recordHint(); };
    statusBar.onShowDiagnostics = [this] { showDiagnostics(); };
    topBar.onTogglePlay = [this] { togglePlay(); };
    topBar.onStop = [this] { stopTransport (true); };
    topBar.onRecord = [this] { toggleRecord(); };
    topBar.onCapture = [this] { captureNow(); };
    topBar.canCapture = [this]
    {
        if (capturer == nullptr || recorder == nullptr || edit == nullptr)
            return false;

        for (auto t : te::getAudioTracks (*edit))
            if (recorder->isArmed (*t) && capturer->hasSomethingFor (*t))
                return true;

        return false;
    };
    topBar.isRecording = [this] { return recorder != nullptr && recorder->isRecording(); };

    browser.getEdit = [this] { return edit.get(); };
    browser.onManagePlugins = [this] { showPluginManager(); };
    browser.onProblem = [this] (const juce::String& s) { problem (s); };
    browser.onPeek = [this] { sidePeek.peek(); };
    guitarView.onBrowserCollapsed = [this] (bool b) { setBrowserCollapsed (b); };
    browser.onOpenChanged = [this] (bool open) { setBrowserCollapsed (! open); };
    browser.onPluginChosen = [this] (const juce::PluginDescription& d) { insertDevice (d); };

    sessionView.onTrackSelected = [this] (te::Track* t)
    {
        deviceChain.setTrack (t);
        if (recorder != nullptr)
            recorder->setSelectedTrack (dynamic_cast<te::AudioTrack*> (t));
        repaint (0, getHeight() - getDetailHeight() - statusBarHeight, getWidth(), detailHeaderHeight);
    };
    sessionView.onStatus = [this] (const juce::String& s) { status (s); };
    sessionView.onProblem = [this] (const juce::String& s) { problem (s); };
    sessionView.onClipSelected = [this] (te::Clip* c) { showClip (c); };
    arrangement.onClipSelected = [this] (te::Clip* c) { showClip (c); };
    arrangement.onClipOpened = [this] { openDetail (Detail::clip); };

    showClip = [this] (te::Clip* c)
    {
        auto midi = dynamic_cast<te::MidiClip*> (c);
        auto audio = dynamic_cast<te::WaveAudioClip*> (c);
        pianoRoll.setClip (midi);
        audioEditor.setClip (audio);

        if (midi != nullptr || audio != nullptr)
            setDetail (Detail::clip);
        else if (detail == Detail::clip)
            setDetail (Detail::devices);
    };

    pianoRoll.onStatus = [this] (const juce::String& s) { status (s); };
    pianoRoll.onPreviewNote = [this] (int pitch, bool on)
    {
        if (on)
            keyboardState.noteOn (1, pitch, 0.8f);
        else
            keyboardState.noteOff (1, pitch, 0.0f);
    };

    for (auto* tab : { &devicesTab, &clipTab })
    {
        tab->setOnColours (colours::hover, colours::text);
        addAndMakeVisible (tab);
    }

    devicesTab.onClick = [this] { openDetail (Detail::devices); };
    clipTab.onClick = [this] { openDetail (Detail::clip); };

    keyboardButton.onClick = [this]
    {
        openDetail (detail == Detail::keyboard && ! detailCollapsed ? Detail::devices : Detail::keyboard);
    };

    collapseButton.setBaseColour (colours::panelLight);
    collapseButton.onClick = [this] { chooseDetailCollapsed (! detailCollapsed); };
    loadPanelSizes();
    setUpHandles();

    addDeviceButton.setBaseColour (colours::panel);
    addDeviceButton.onClick = [this] { setBrowserCollapsed (false); browser.showDevices(); };
    deviceChain.onAddDevice = [this] { setBrowserCollapsed (false); browser.showDevices(); };

    keyboard.setAvailableRange (24, 108);
    keyboard.setLowestVisibleKey (48);
    // I colori dei tasti vengono dal LookAndFeel, cosi' seguono il tema
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    keyboardState.addListener (this);

    for (auto* c : std::initializer_list<juce::Component*> { &topBar, &statusBar, &browser, &sessionView, &deviceChain,
                                                             &keyboardButton, &addDeviceButton, &collapseButton })
        addAndMakeVisible (c);

    addChildComponent (arrangement);
    addChildComponent (guitarView);
    addChildComponent (guitarView.getLiveView());
    addChildComponent (keyboard);
    addChildComponent (pianoRoll);
    addChildComponent (audioEditor);
    addAndMakeVisible (browserHandle);
    addAndMakeVisible (detailHandle);
    browser.toFront (false);        // chiusa, si apre sopra alle viste
    browserHandle.toFront (false);
    audioEditor.onStatus = [this] (const juce::String& m) { status (m); };
    deviceChain.onStatus = [this] (const juce::String& m) { status (m); };
    setDetail (Detail::devices);
    addChildComponent (manualPanel);
    manualPanel.onLayoutChanged = [this]
    {
        if (manualPanel.isVisible())
            setMidiMapping (false);

        resized();
    };
    addChildComponent (midiMapOverlay);
    addChildComponent (midiMapPanel);
    addChildComponent (palette);
    addChildComponent (exportPanel);
    exportPanel.onStatus = [this] (const juce::String& text) { status (text); };
    addChildComponent (diagnosticsPanel);
    diagnosticsPanel.onStatus = [this] (const juce::String& text) { status (text); };
    diagnosticsPanel.onShowSettings = [this] { diagnosticsPanel.dismiss(); showAudioSettings(); };
    addChildComponent (tabletPanel);
    tabletPanel.onStatus = [this] (const juce::String& text) { status (text); };
    addChildComponent (updatePanel);
    updatePanel.onStatus = [this] (const juce::String& text) { status (text); };
    updatePanel.onProblem = [this] (const juce::String& text) { problem (text); };
    updatePanel.onRestart = [this]
    {
        saveThen ("Riavvia senza salvare", [this]
        {
            updater::restartAfterQuit (appUpdater.getPlace().getProgram());
            juce::JUCEApplication::quit();
        });
    };
    addChildComponent (audioSettings);
    audioSettings.onStatus = [this] (const juce::String& text) { status (text); };
    audioSettings.getSuggestedBuffer = [this] { return monitor.getSuggestedBuffer (juce::Time::getCurrentTime()); };
    audioSettings.onShowDiagnostics = [this] { showDiagnostics(); };
    audioSettings.onLayoutChanged = [this] { sessionView.repaint(); arrangement.repaint(); };
    audioSettings.onBeforeDeviceChange = [this]
    {
        // Cambiare scheda a meta' di una presa la taglierebbe comunque: meglio chiuderla per bene
        if (edit != nullptr)
            edit->getTransport().stop (false, false);
    };
    sessionView.onManageInputs = [this] { showAudioSettings (AudioSettingsPanel::Page::inputs); };
    arrangement.onManageInputs = [this] { showAudioSettings (AudioSettingsPanel::Page::inputs); };
    diagnosticsPanel.onReopenDevice = [this]
    {
        const auto error = restarter.restart (engine.getDeviceManager());
        audiocards::restoreChannels (engine);
        updateDiagnostics();
        error.isEmpty() ? status ("Scheda audio riaperta") : problem ("La scheda audio non si riapre: " + error);
    };

    audiocards::restoreChannels (engine);
    setUpMidiMapping();

    // Tastiera virtuale: permette di suonare gli strumenti anche senza controller.
    auto& dm = engine.getDeviceManager();

    dm.createVirtualMidiDevice (keyboardDeviceName);
    updateMidiInputs();

    // Riapre l'ultimo progetto, o quello predefinito.
    // Se non si legge resta dov'e', e si lavora in "Senza titolo (2)".
    juce::Array<juce::File> unreadable;
    projectOpened (projectfile::openOrCreate (engine, getProjectsFolder(), "Senza titolo", unreadable));

    // La finestra non c'e' ancora: le domande aspettano che compaia
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), unreadable]
    {
        if (safe == nullptr)
            return;

        if (unreadable.isEmpty())
            return safe->offerRecovery();

        juce::StringArray names;

        for (auto& f : unreadable)
            names.add (f.getFullPathName());

        safe->ask ("Progetto non leggibile",
                   juce::String::fromUTF8 ("Questo file non si apre ed \xc3\xa8 rimasto com'era:\n")
                     + names.joinIntoString ("\n") + "\n\nHo aperto \""
                     + te::EditFileOperations (*safe->edit).getEditFile().getFileNameWithoutExtension() + "\".",
                   { "OK" }, [safe] (int) { safe->offerRecovery(); });
    });

    // Un plugin isolato e' morto: la DAW continua, il device tace finche' non lo riavvii
    sandbox::setCrashCallback ([safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& name)
    {
        if (safe != nullptr)
            safe->problem (name + " si e' fermato nel suo processo: ora tace. Riavvialo dal menu del device");
    });

    setSize (1440, 900);
    setWantsKeyboardFocus (true);
    startTimerHz (8);
}

MainComponent::~MainComponent()
{
    tabletServer.stop();                // le sue note arrivano da un altro thread
    sandbox::setCrashCallback (nullptr);
    keyboardState.removeListener (this);
    setEdit (nullptr);
}

juce::File MainComponent::getProjectsFolder()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Ondaria");
    folder.createDirectory();
    return folder;
}

//==============================================================================
void MainComponent::setEdit (std::unique_ptr<te::Edit> newEdit)
{
    // Cambiare progetto o uscire annulla la prova di durata
    if (enduranceTest != nullptr)
    {
        endEnduranceTest();
        diagnosticsPanel.setTest ({}, false);
    }

    midiMap.setEdit (nullptr);
    sessionView.setRecorder (nullptr);
    arrangement.setRecorder (nullptr);
    guitarView.setRecorder (nullptr);
    guitarView.setEdit (nullptr);
    sessionView.setEdit (nullptr);
    arrangement.setEdit (nullptr);
    pianoRoll.setClip (nullptr);
    audioEditor.setClip (nullptr);
    deviceChain.setTrack (nullptr);
    topBar.setEdit (nullptr);

    if (recorder != nullptr)
        recorder->stopAllSlotRecordings();

    if (edit != nullptr)
        edit->getTransport().stop (false, true);

    recorder.reset();
    autosaver.reset();

    if (capturer != nullptr)
        capturer->setEdit (nullptr);

    edit = std::move (newEdit);

    if (edit == nullptr)
        return;

    edit->playInStopEnabled = true;

    if (te::getAudioTracks (*edit).isEmpty())
        edit->ensureNumberOfAudioTracks (4);

    session::ensureGrid (*edit);
    automation::prepareEdit (*edit);
    edit->getUndoManager().clearUndoHistory();
    edit->getTransport().ensureContextAllocated();

    recorder = std::make_unique<recording::Recorder> (*edit);
    autosaver = std::make_unique<recovery::Autosaver> (*edit, recovery::getDefaultFolder (engine));

    if (capturer == nullptr)
        capturer = std::make_unique<capture::Capturer> (engine);

    capturer->setEdit (edit.get());
    recorder->onSlotRecorded = [this] (te::Clip& c)
    {
        if (auto slot = c.getClipSlot())
            status ("Registrata la clip \"" + c.getName() + "\" su " + slot->track.getName());
    };

    topBar.setEdit (edit.get());
    sessionView.setRecorder (recorder.get());
    arrangement.setRecorder (recorder.get());
    sessionView.setEdit (edit.get());
    arrangement.setEdit (edit.get());
    guitarView.setRecorder (recorder.get());
    guitarView.setEdit (edit.get());
    recorder->setSelectedTrack (sessionView.getSelectedTrack());
    midiMap.setEdit (edit.get());

    if (auto top = getTopLevelComponent(); top != nullptr && top != this)
        top->setName ("Ondaria - " + te::EditFileOperations (*edit).getEditFile().getFileNameWithoutExtension());

    repaint();
}

void MainComponent::projectOpened (std::unique_ptr<te::Edit> e)
{
    setEdit (std::move (e));
    status ("Progetto: " + te::EditFileOperations (*edit).getEditFile().getFileNameWithoutExtension() + leftOffText());
}

juce::String MainComponent::leftOffText() const
{
    const int off = edit != nullptr ? isolation::countLeftOff (*edit) : 0;

    if (off == 0)
        return {};

    return ". " + juce::String (off) + (off == 1 ? " plugin spento: non parte" : " plugin spenti: non partono") + " nel processo separato";
}

void MainComponent::openProject (const juce::File& file)
{
    auto opened = projectfile::open (engine, file);

    // Il progetto corrente resta aperto
    if (opened.edit == nullptr)
        return ask ("Progetto non aperto", opened.error, { "OK" }, {});

    projectOpened (std::move (opened.edit));
}

void MainComponent::newProject()
{
    saveThen ("Crea senza salvare", [this]
    {
        projectOpened (projectfile::create (engine, getProjectsFolder().getNonexistentChildFile ("Nuovo progetto",
                                                                                                  projectfile::extension, false)));
        save();
    });
}

void MainComponent::openProject()
{
    chooser = std::make_unique<juce::FileChooser> ("Apri un progetto", getProjectsFolder(), juce::String ("*") + projectfile::extension);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        if (auto file = fc.getResult(); file.existsAsFile())
            saveThen ("Apri senza salvare", [this, file] { openProject (file); });
    });
}

void MainComponent::save()
{
    if (edit == nullptr)
        return;

    if (auto result = projectfile::save (*edit); result.failed())
        return ask ("Progetto non salvato", result.getErrorMessage(), { "Riprova", "Salva con nome...", "Annulla" },
                    [this] (int choice)
        {
            if (choice == 0)    save();
            if (choice == 1)    saveAs();
        });

    autosaver->clear();
    status (recorder != nullptr && recorder->isRecording()
                ? "Progetto salvato senza la registrazione in corso"
                : "Salvato " + te::EditFileOperations (*edit).getEditFile().getFileName());
}

void MainComponent::saveThen (const juce::String& discardText, std::function<void()> next)
{
    // La domanda e' gia' sullo schermo (es. si chiude di nuovo la finestra)
    if (asking)
        return;

    // La presa diventa una clip solo allo stop, anche se il progetto era pulito.
    if (recorder != nullptr)
    {
        const bool recording = recorder->isRecording();
        if (auto result = recorder->finishForProjectChange(); result.failed())
            return ask ("Registrazione non completata", result.getErrorMessage(), { "OK" }, {});

        if (recording)
            status ("Registrazione fermata. Presa nel progetto corrente.");
    }

    if (edit == nullptr || ! projectfile::isModified (*edit))
        return next();

    auto result = projectfile::save (*edit);

    if (result.wasOk())
    {
        autosaver->clear();
        return next();
    }

    ask ("Progetto non salvato", result.getErrorMessage(), { "Riprova", "Salva con nome...", discardText, "Annulla" },
         [this, discardText, next] (int choice)
    {
        if (choice == 0)    saveThen (discardText, next);
        if (choice == 1)    saveAs (next);

        if (choice == 2)
        {
            // L'ha deciso l'utente: al prossimo avvio non va riproposto
            autosaver->clear();
            next();
        }
    });
}

void MainComponent::saveAs (std::function<void()> next)
{
    if (edit == nullptr)
        return;

    chooser = std::make_unique<juce::FileChooser> ("Salva il progetto come", te::EditFileOperations (*edit).getEditFile(),
                                                   juce::String ("*") + projectfile::extension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, next] (const juce::FileChooser& fc)
    {
        const auto chosen = fc.getResult();

        if (chosen == juce::File() || edit == nullptr)
            return;

        const auto f = chosen.withFileExtension (projectfile::extension);

        // La finestra di scelta avvisa solo per il nome scritto, senza l'estensione aggiunta qui
        if (f != chosen && f.existsAsFile())
            return ask ("Sostituire il progetto?", f.getFileName() + juce::String::fromUTF8 (" esiste gi\xc3\xa0."),
                        { "Sostituisci", "Annulla" }, [this, f, next] (int choice)
            {
                if (choice == 0)
                    saveAs (f, next);
            });

        saveAs (f, next);
    });
}

void MainComponent::saveAs (const juce::File& f, std::function<void()> next)
{
    if (edit == nullptr)
        return;

    const bool sameFile = f == te::EditFileOperations (*edit).getEditFile();

    // Il selettore e la conferma sono asincroni: nel frattempo puo' iniziare una presa.
    if ((! sameFile || next) && recorder != nullptr)
    {
        if (auto result = recorder->finishForProjectChange(); result.failed())
            return ask ("Registrazione non completata", result.getErrorMessage(), { "OK" }, {});
    }

    if (auto result = sameFile ? projectfile::save (*edit) : projectfile::saveCopy (*edit, f); result.failed())
        return ask ("Progetto non salvato", result.getErrorMessage(), { "Riprova", "Scegli un altro nome...", "Annulla" },
                    [this, f, next] (int choice)
        {
            if (choice == 0)    saveAs (f, next);
            if (choice == 1)    saveAs (next);
        });

    autosaver->clear();

    if (next != nullptr)
        return next();

    if (sameFile)
        return status (recorder != nullptr && recorder->isRecording()
                           ? "Progetto salvato senza la registrazione in corso"
                           : "Salvato " + f.getFileName());

    openProject (f);
}

void MainComponent::offerRecovery()
{
    auto orphans = recovery::findOrphans (recovery::getDefaultFolder (engine));

    if (orphans.isEmpty())
        return;

    juce::StringArray names;

    for (auto& o : orphans)
        names.add (o.original.getFileNameWithoutExtension() + ", " + o.time.formatted ("%d/%m/%Y %H:%M"));

    ask ("Recuperare il lavoro non salvato?",
         juce::String::fromUTF8 ("Ondaria si \xc3\xa8 chiusa senza salvare:\n") + names.joinIntoString ("\n")
           + juce::String::fromUTF8 ("\n\nIl recupero crea un progetto nuovo accanto all'originale, che non cambia."),
         { "Recupera", "Elimina", juce::String::fromUTF8 ("Pi\xc3\xb9 tardi") }, [this, orphans] (int choice)
    {
        if (choice == 1)
            for (auto& o : orphans)
                o.file.deleteFile();

        if (choice != 0)
            return;

        // Si recuperano tutti, e si apre il piu' recente
        juce::File newest;
        juce::StringArray errors;

        for (auto& o : orphans)
        {
            juce::File restored;

            if (auto r = recovery::restore (engine, o, getProjectsFolder(), restored); r.failed())
                errors.add (r.getErrorMessage());
            else if (newest == juce::File())
                newest = restored;
        }

        if (newest != juce::File())
            openProject (newest);

        if (! errors.isEmpty())
            ask ("Recupero non riuscito", errors.joinIntoString ("\n"), { "OK" }, {});
    });
}

juce::PopupMenu MainComponent::backupsMenu()
{
    juce::PopupMenu m;

    if (edit == nullptr)
        return m;

    const auto project = te::EditFileOperations (*edit).getEditFile();

    for (auto& backup : projectfile::getBackups (project))
        m.addItem (backup.time.formatted ("%d/%m/%Y %H:%M"), [this, project, backup]
        {
            saveThen ("Apri senza salvare", [this, project, backup]
            {
                juce::File restored;

                if (auto r = projectfile::restoreBackup (engine, project, backup, restored); r.failed())
                    return ask ("Versione non aperta", r.getErrorMessage(), { "OK" }, {});

                openProject (restored);
            });
        });

    return m;
}

void MainComponent::ask (const juce::String& title, const juce::String& message, const juce::StringArray& buttons,
                         std::function<void (int)> answer)
{
    auto* window = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon, this);

    for (int i = 0; i < buttons.size(); ++i)
        window->addButton (buttons[i], i + 1,
                           i == 0 ? juce::KeyPress (juce::KeyPress::returnKey) : juce::KeyPress(),
                           i == buttons.size() - 1 ? juce::KeyPress (juce::KeyPress::escapeKey) : juce::KeyPress());

    asking = true;
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<MainComponent> (this), answer, last = buttons.size() - 1] (int result)
    {
        if (safe == nullptr)
            return;

        safe->asking = false;

        if (answer != nullptr)
            answer (result > 0 ? result - 1 : last);
    }), true);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    // Intestazione del pannello dettaglio (nascosto in modalita' performance)
    if (getDetailHeight() > 0)
    {
        auto detailRect = getLocalBounds().withTrimmedBottom (statusBarHeight).removeFromBottom (getDetailHeight())
                                      .withTrimmedLeft (browserWidth());
        g.setColour (colours::sidebar);
        g.fillRect (detailRect);
        g.setColour (colours::divider);
        g.fillRect (detailRect.removeFromTop (1));

        auto header = detailRect.removeFromTop (detailHeaderHeight).reduced (14, 0);

        if (auto t = sessionView.getSelection())
        {
            g.setColour (trackui::colourOf (*t));
            g.fillRoundedRectangle (header.removeFromLeft (10).withSizeKeepingCentre (10, 10).toFloat(), 3.0f);
            header.removeFromLeft (10);
            g.setColour (colours::text);
            g.setFont (fonts::ui (13.0f, fonts::Weight::semibold));
            g.drawText (t->getName(), header.removeFromLeft (detailNameWidth), juce::Justification::centredLeft, true);
        }

        // Contenitore delle schede Device / Clip
        surface::well (g, devicesTab.getBounds().getUnion (clipTab.getBounds()).expanded (3).toFloat(), 8.0f);
    }
}

void MainComponent::resized()
{
    updateAutomaticDetail();

    auto r = getLocalBounds();
    palette.setBounds (r);
    guitarView.getLiveView().setBounds (r);
    exportPanel.setBounds (r);
    tabletPanel.setBounds (r);
    updatePanel.setBounds (r);
    diagnosticsPanel.setBounds (r);
    audioSettings.setBounds (r);

    if (pluginManager != nullptr)
        pluginManager->setBounds (r);

    topBar.setBounds (r.removeFromTop (metrics::topBarHeight));
    statusBar.setBounds (r.removeFromBottom (statusBarHeight));
    r = placeSideColumn (r);
    midiMapOverlay.setBounds (getLocalBounds());
    guitarView.setBounds (r);

    // Aperta al passaggio del mouse sta sopra alle viste, che non si spostano
    const auto side = r.removeFromLeft (browserWidth());
    browser.setBounds (sidePeek.getState() == SidePanel::peeking && ! side.isEmpty() ? side.withWidth (openBrowserWidth()) : side);

    auto detailArea = r.removeFromBottom (getDetailHeight());
    const auto detailTop = detailArea.getY();
    auto header = detailArea.removeFromTop (detailHeaderHeight).reduced (14, 6);
    const bool wide = header.getWidth() > 620;
    collapseButton.setBounds (header.removeFromRight (wide ? 92 : 34));
    header.removeFromRight (6);
    keyboardButton.setBounds (header.removeFromRight (30));
    header.removeFromRight (6);
    addDeviceButton.setBounds (header.removeFromRight (136));

    // Le schede stanno dopo il nome della traccia, disegnato in paint().
    auto tabsArea = header.withTrimmedLeft (180).removeFromLeft (150).reduced (3);
    devicesTab.setBounds (tabsArea.removeFromLeft (72));
    tabsArea.removeFromLeft (2);
    clipTab.setBounds (tabsArea.removeFromLeft (72));

    auto body = detailArea.reduced (14, 0).withTrimmedBottom (12);
    deviceChain.setBounds (body);
    pianoRoll.setBounds (body);
    audioEditor.setBounds (body);
    keyboard.setBounds (body);
    keyboard.setKeyWidth (juce::jmax (12.0f, (float) body.getWidth() / 52.0f));

    sessionView.setBounds (r);
    arrangement.setBounds (r);

    browserHandle.setVisible (browserWidth() > 0 && ! browserCollapsed);
    browserHandle.setBounds (r.getX() - handleSize / 2, r.getY(), handleSize, getHeight() - statusBarHeight - r.getY());
    detailHandle.setVisible (targetDetailHeight() > 0 && ! detailCollapsed);
    detailHandle.setBounds (r.getX() + handleSize, detailTop - handleSize / 2, r.getWidth() - handleSize, handleSize);
}

//==============================================================================
void MainComponent::setView (TopBar::View v)
{
    view = v;
    topBar.setView (v);

    const std::pair<TopBar::View, juce::Component*> views[] = { { TopBar::View::session, &sessionView }, { TopBar::View::arrangement, &arrangement },
                                                                { TopBar::View::guitar, &guitarView } };

    for (auto& [kind, component] : views)
    {
        if (kind == v)
            continue;

        juce::Desktop::getInstance().getAnimator().cancelAnimation (component, false);
        component->setVisible (false);
        component->setAlpha (1.0f);
    }

    // Guitar Studio ha il suo elenco e i suoi pannelli: browser e dettaglio gli lasciano il posto
    const bool guitar = v == TopBar::View::guitar;
    browser.setVisible (! guitar && ! performance::enabled);
    detailAnimating = false;
    setDetail (detail);

    for (auto& [kind, component] : views)
        if (kind == v && ! component->isVisible())
            anim::fadeIn (*component, 140);

    if (v == TopBar::View::arrangement)
        arrangement.grabKeyboardFocus();
}

int MainComponent::browserWidth() const
{
    if (performance::enabled || view == TopBar::View::guitar)
        return 0;

    if (browserCollapsed)
        return SidePeek::stripWidth;

    return openBrowserWidth();
}

int MainComponent::openBrowserWidth() const
{
    // La larghezza scelta resta quella: se la finestra e' piccola si stringe solo per ora
    const int most = juce::jlimit (minBrowserWidth, maxBrowserWidth, getWidth() - minViewWidth);
    return juce::jlimit (minBrowserWidth, most, chosenBrowserWidth > 0 ? chosenBrowserWidth : metrics::browserWidth);
}

int MainComponent::targetDetailHeight() const
{
    if (performance::enabled || view == TopBar::View::guitar)
        return 0;

    if (detailCollapsed)
        return detailHeaderHeight;

    // Il piano roll ha bisogno di piu' spazio della catena di device: due altezze distinte.
    const bool clip = detail == Detail::clip;
    const int chosen = clip ? chosenClipHeight : chosenDeviceHeight;
    const int usual = (getHeight() < smallWindowHeight ? minDetailHeight : metrics::detailHeight) + (clip ? juce::jmax (0, getHeight() / 5) : 0);
    const int most = juce::jmax (minDetailHeight, getHeight() - metrics::topBarHeight - statusBarHeight - minViewHeight);
    return juce::jlimit (minDetailHeight, most, chosen > 0 ? chosen : usual);
}

//==============================================================================
void MainComponent::loadPanelSizes()
{
    if (auto settings = openUiSettings (engine))
    {
        chosenBrowserWidth = settings->getIntValue ("larghezzaBrowser");
        chosenDeviceHeight = settings->getIntValue ("altezzaPannelloDevice");
        chosenClipHeight = settings->getIntValue ("altezzaPannelloClip");
        detailChosen = settings->containsKey ("pannelloRidotto");
        detailCollapsed = settings->getBoolValue ("pannelloRidotto");
        browserCollapsed = settings->getBoolValue ("libreriaChiusa");
    }

    sidePeek.setCollapsed (browserCollapsed);
    guitarView.setBrowserCollapsed (browserCollapsed);
    updateCollapseButton();
}

void MainComponent::setBrowserCollapsed (bool shouldCollapse)
{
    if (shouldCollapse == browserCollapsed)
        return;

    browserCollapsed = shouldCollapse;
    sidePeek.setCollapsed (browserCollapsed);
    guitarView.setBrowserCollapsed (browserCollapsed);
    savePanelSizes();
    resized();
    repaint();
}

void MainComponent::savePanelSizes()
{
    if (auto settings = openUiSettings (engine))
    {
        settings->setValue ("larghezzaBrowser", chosenBrowserWidth);
        settings->setValue ("altezzaPannelloDevice", chosenDeviceHeight);
        settings->setValue ("altezzaPannelloClip", chosenClipHeight);

        if (detailChosen)
            settings->setValue ("pannelloRidotto", detailCollapsed);

        settings->setValue ("libreriaChiusa", browserCollapsed);
        settings->saveIfNeeded();
    }
}

void MainComponent::setUpHandles()
{
    browserHandle.getExtent = [this] { return browserWidth(); };
    browserHandle.setExtent = [this] (int w)
    {
        chosenBrowserWidth = w;
        chosenBrowserWidth = w > 0 ? browserWidth() : 0;
        resized();
        repaint();
    };

    detailHandle.getExtent = [this] { return targetDetailHeight(); };
    detailHandle.setExtent = [this] (int h)
    {
        auto& chosen = detail == Detail::clip ? chosenClipHeight : chosenDeviceHeight;
        chosen = h;
        chosen = h > 0 ? targetDetailHeight() : 0;
        detailAnimating = false;
        resized();
        repaint();
    };

    browserHandle.onFinished = detailHandle.onFinished = [this] { savePanelSizes(); };
}

void MainComponent::updateCollapseButton()
{
    collapseButton.setIcon (detailCollapsed ? icons::chevronUp() : icons::chevron (0));
    collapseButton.setButtonText (detailCollapsed ? "Apri" : "Riduci");
    collapseButton.setTooltip (detailCollapsed ? "Riapre device e clip della traccia" : juce::String::fromUTF8 ("Riduce il pannello e lascia pi\xc3\xb9 spazio alla vista"));
}

void MainComponent::updateAutomaticDetail()
{
    // Finche' non si sceglie a mano decide l'altezza della finestra; quello che si apre resta aperto
    if (detailChosen || detailTouched || ! isShowing())
        return;

    if (const bool small = getHeight() < smallWindowHeight; small != detailCollapsed)
    {
        detailCollapsed = small;
        detailAnimating = false;
        updateCollapseButton();
        setDetail (detail);
    }
}

void MainComponent::setDetailCollapsed (bool shouldCollapse)
{
    if (shouldCollapse == detailCollapsed)
        return;

    startDetailAnimation();
    detailCollapsed = shouldCollapse;
    detailTouched = true;
    updateCollapseButton();
    savePanelSizes();
    setDetail (detail);
}

void MainComponent::chooseDetailCollapsed (bool shouldCollapse)
{
    // Il pulsante e' una preferenza, da ricordare; aprire una clip o i device no
    detailChosen = true;
    setDetailCollapsed (shouldCollapse);
}

void MainComponent::openDetail (Detail d)
{
    setDetailCollapsed (false);
    setDetail (d);
}

void MainComponent::startDetailAnimation()
{
    if (isShowing())
    {
        detailHeightNow = (float) getDetailHeight();
        detailAnimating = true;
    }
}

int MainComponent::getDetailHeight() const
{
    return detailAnimating ? juce::roundToInt (detailHeightNow) : targetDetailHeight();
}

void MainComponent::animateDetail()
{
    if (! detailAnimating)
        return;

    if (! anim::approach (detailHeightNow, (float) targetDetailHeight(), 0.3f))
        detailAnimating = false;

    resized();
    repaint();
}

void MainComponent::setDetail (Detail d)
{
    if (d != detail)
        startDetailAnimation();

    detail = d;

    // Ridotto resta solo l'intestazione, con le schede che lo riaprono
    const bool open = ! detailCollapsed;
    deviceChain.setVisible (open && d == Detail::devices);
    pianoRoll.setVisible (open && d == Detail::clip && audioEditor.getClip() == nullptr);
    audioEditor.setVisible (open && d == Detail::clip && audioEditor.getClip() != nullptr);
    keyboard.setVisible (open && d == Detail::keyboard);
    addDeviceButton.setVisible (d == Detail::devices);
    devicesTab.setToggleState (d == Detail::devices, juce::dontSendNotification);
    clipTab.setToggleState (d == Detail::clip, juce::dontSendNotification);
    keyboardButton.setToggleState (d == Detail::keyboard, juce::dontSendNotification);
    resized();
    repaint();
}

void MainComponent::togglePlay()
{
    if (edit == nullptr)
        return;

    if (edit->getTransport().isPlaying())
        stopTransport (false);
    else
        edit->getTransport().play (false);
}

void MainComponent::stopTransport (bool returnToStartIfStopped)
{
    if (edit == nullptr)
        return;

    auto& t = edit->getTransport();

    if (t.isPlaying())
    {
        // Le registrazioni negli slot si chiudono prima che il trasporto si fermi.
        if (recorder != nullptr)
            recorder->stopAllSlotRecordings();

        t.stop (false, false);
    }
    else if (returnToStartIfStopped)
    {
        t.setPosition (te::TimePosition());
    }
}

juce::String MainComponent::recordTarget() const
{
    if (recorder != nullptr && edit != nullptr && recorder->isRecording() && ! edit->getTransport().isRecording())
        return "Slot";

    return view == TopBar::View::guitar ? "Chitarra" : "Arrangement";
}

juce::String MainComponent::armedTracks() const
{
    juce::StringArray names;

    for (auto t : te::getAudioTracks (*edit))
        if (recorder->isArmed (*t))
            names.add (t->getName());

    return names.size() > 3 ? juce::String (names.size()) + " tracce" : names.joinIntoString (", ");
}

juce::String MainComponent::recordHint() const
{
    if (recorder == nullptr || edit == nullptr)
        return {};

    if (recorder->isRecording())
        return edit->getTransport().isRecording() ? "Ferma la registrazione (F9)" : "Ferma la registrazione negli slot (F9)";

    if (view == TopBar::View::guitar)
        return "Registra la chitarra, nel modo scelto nella barra in basso (F9)";

    const auto names = armedTracks();
    return names.isEmpty() ? juce::String ("Nessuna traccia armata: premi il cerchio accanto a M e S, poi REC")
                           : "Registra sulla linea del tempo: " + names + " (F9). Per registrare in uno slot usa il suo cerchio";
}

void MainComponent::toggleRecord()
{
    if (recorder == nullptr)
        return;

    // REC acceso si preme per fermare: anche quando a registrare sono gli slot della Session
    if (recorder->isRecording() && ! edit->getTransport().isRecording())
    {
        const auto result = recorder->stopAllSlotRecordings();
        return result.wasOk() ? status ("Registrazione negli slot fermata") : problem (result.getErrorMessage());
    }

    // In Guitar Studio si registra la chitarra, nel modo scelto li'
    if (view == TopBar::View::guitar)
    {
        if (guitarView.toggleRecording())
            return;

        if (! edit->getTransport().isRecording())
            return status ("Prima collega la chitarra: finisci i passi qui sopra e premi Suona");
    }

    const bool wasRecording = edit->getTransport().isRecording();

    if (auto res = recorder->toggleArrangementRecording(); res.failed())
        problem (res.getErrorMessage());
    else if (! wasRecording)
        status ("Registro in Arrangement: " + armedTracks() + ". REC o F9 per fermare");
}

void MainComponent::captureNow()
{
    if (capturer == nullptr || recorder == nullptr || edit == nullptr)
        return;

    const auto dest = view == TopBar::View::session ? capture::Destination::session : capture::Destination::arrangement;
    juce::Array<te::Clip*> clips;

    if (auto res = capturer->captureArmedTracks (*recorder, dest, &clips); res.failed())
    {
        problem (res.getErrorMessage());
        return;
    }

    auto clip = clips.getFirst();

    if (clip == nullptr)
        return;

    auto track = clip->getClipSlot() != nullptr ? dynamic_cast<te::AudioTrack*> (&clip->getClipSlot()->track)
                                                : dynamic_cast<te::AudioTrack*> (clip->getTrack());

    if (auto slot = clip->getClipSlot(); slot != nullptr && track != nullptr)
        sessionView.selectSlot (track, track->getClipSlotList().getClipSlots().indexOf (slot));

    showClip (clip);
    status (clips.size() == 1 ? "Catturata una clip su " + (track != nullptr ? track->getName() : juce::String())
                              : "Catturate " + juce::String (clips.size()) + " clip");
}

void MainComponent::status (const juce::String& s)      { statusBar.showMessage (s); }
void MainComponent::problem (const juce::String& s)     { statusBar.showProblem (s); }

void MainComponent::focusSearch()
{
    if (view == TopBar::View::guitar)
        return guitarView.focusSearch();

    sidePeek.peek();
    browser.focusSearch();
}

void MainComponent::timerCallback()
{
    updateAutomaticDetail();
    updateMidiInputs();
    statusBar.tick();

    if (edit != nullptr)
        statusBar.setProject (te::EditFileOperations (*edit).getEditFile().getFileNameWithoutExtension(), edit->hasChangedSinceSaved());

    updateDiagnostics();
    updateTablet();
    updateMidiMapping();

    // Nome e colore della traccia nell'intestazione del pannello, anche se cambiano altrove
    if (auto t = edit != nullptr ? sessionView.getSelection() : nullptr)
        if (const auto shown = t->getName() + t->getColour().toString(); shown != detailTitleShown)
        {
            detailTitleShown = shown;
            repaint (0, getHeight() - getDetailHeight() - statusBarHeight, getWidth(), detailHeaderHeight);
        }

    // Barra informazioni: cosa si puo' fare dove sta il mouse
    statusBar.setHint (hintUnderMouse (*this));

    // Le clip in Ripitch cambiano velocita' con il tempo del progetto
    if (edit != nullptr)
    {
        const double bpm = edit->tempoSequence.getTempoAt (te::TimePosition()).getBpm();

        if (std::abs (bpm - lastTempo) > 1.0e-6)
        {
            lastTempo = bpm;
            warp::followTempo (*edit);
        }

        autosaver->tick();

        if (autosaver->takeFailure())
            problem ("Salvataggio di recupero non riuscito: salva il progetto con Ctrl+S");
    }
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const bool cmd = mods.isCommandDown();
    const int code = key.getKeyCode();

    auto is = [&] (char c) { return code == c || code == juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) c); };

    if (key == juce::KeyPress::spaceKey && ! cmd)      { togglePlay(); return true; }
    if (key == juce::KeyPress::F9Key)                   { toggleRecord(); return true; }
    if (key == juce::KeyPress::F11Key)
    {
        if (view == TopBar::View::guitar && ! performance::enabled)
            guitarView.setLive (! guitarView.isLive());
        else
            togglePerformance();

        return true;
    }

    // Sul palco un tasto sbagliato non deve cambiare progetto o vista
    if (guitarView.isLive() && key != juce::KeyPress::spaceKey && key != juce::KeyPress::F9Key)
        return true;

    if (key == juce::KeyPress::F1Key)                   { showManual(); return true; }
    if (key == juce::KeyPress::escapeKey && performance::enabled) { togglePerformance(); return true; }
    if (key == juce::KeyPress::escapeKey && midiMapPanel.isVisible()) { setMidiMapping (false); return true; }
    if (key == juce::KeyPress::escapeKey && manualPanel.isVisible()) { manualPanel.dismiss(); return true; }
    if (cmd && mods.isShiftDown() && is ('c'))          { captureNow(); return true; }
    if (cmd && mods.isShiftDown() && is ('r'))          { showExport(); return true; }
    if (key == juce::KeyPress::tabKey && ! cmd)
    {
        setView (view == TopBar::View::session ? TopBar::View::arrangement
                 : view == TopBar::View::arrangement ? TopBar::View::guitar : TopBar::View::session);
        return true;
    }

    if (! cmd || edit == nullptr)
        return false;

    if (is ('z') && mods.isShiftDown())   { edit->redo(); return true; }
    if (is ('z'))                          { edit->undo(); return true; }
    if (is ('y'))                          { edit->redo(); return true; }
    if (is ('s') && mods.isShiftDown())   { saveAs(); return true; }
    if (is ('s'))                          { save(); return true; }
    if (is ('o'))                          { openProject(); return true; }
    if (is ('n'))                          { newProject(); return true; }
    if (is ('k'))                          { showCommandPalette(); return true; }
    if (is ('m'))                          { setMidiMapping (! midiMapPanel.isVisible()); return true; }
    if (is ('f'))                          { focusSearch(); return true; }
    if (is ('b') && ! performance::enabled)   { setBrowserCollapsed (! browserCollapsed); return true; }
    if (is ('g') && mods.isShiftDown())   { ungroupSelection(); return true; }
    if (is ('g'))                          { groupSelection(); return true; }

    if (is ('t'))
    {
        if (auto t = session::addTrack (*edit))
            sessionView.selectTrack (t);

        return true;
    }

    return false;
}

//==============================================================================
void MainComponent::toggleTheme()
{
    const auto next = theme::current() == theme::Kind::dark ? theme::Kind::light : theme::Kind::dark;
    theme::apply (next);

    if (auto settings = openUiSettings (engine))
        theme::save (*settings, next);

    status ("Tema " + theme::name (next));
}

void MainComponent::togglePerformance()
{
    performance::enabled = ! performance::enabled;

    // Sul palco servono solo le clip: niente browser, niente pannello dettaglio, schermo intero.
    browser.setVisible (! performance::enabled);
    detailAnimating = false;

    if (performance::enabled)
        setView (TopBar::View::session);

    if (auto window = findParentComponentOfClass<juce::ResizableWindow>())
    {
        if (performance::enabled)
        {
            wasFullScreenBeforePerformance = window->isFullScreen();
            window->setFullScreen (true);
        }
        else if (! wasFullScreenBeforePerformance)
        {
            window->setFullScreen (false);
        }
    }

    resized();
    sessionView.resized();
    repaint();

    status (performance::enabled ? juce::String::fromUTF8 ("Modalit\xc3\xa0 performance: clip grandi e niente distrazioni (F11 o Esc per uscire)")
                                 : juce::String::fromUTF8 ("Modalit\xc3\xa0 performance spenta"));
}

juce::PopupMenu MainComponent::scaleMenu()
{
    juce::PopupMenu m;
    const auto current = juce::Desktop::getInstance().getGlobalScaleFactor();

    for (float s : { 0.85f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f })
        m.addItem (juce::String (juce::roundToInt (s * 100.0f)) + "%", true, std::abs (current - s) < 0.01f, [this, s]
        {
            setUiScale (s);
        });

    return m;
}

void MainComponent::setUiScale (float s)
{
    applyUiScale (s);

    if (auto settings = openUiSettings (engine))
        settings->setValue ("scala", (double) s);

    status ("Scala dell'interfaccia: " + juce::String (juce::roundToInt (s * 100.0f)) + "%");
}

juce::PopupMenu MainComponent::isolationMenu()
{
    juce::PopupMenu m;
    const auto current = sandbox::getPolicy();

    for (auto p : { sandbox::Policy::none, sandbox::Policy::chosen, sandbox::Policy::all })
        m.addItem (sandbox::policyName (p), true, p == current, [this, p] { setIsolationPolicy (p); });

    return m;
}

void MainComponent::setIsolationPolicy (sandbox::Policy p)
{
    sandbox::setPolicy (p);
    saveSandboxSettings (engine);

    const int reloaded = edit != nullptr ? isolation::applyToEdit (*edit) : 0;
    juce::String text ("Plugin in un processo separato: " + sandbox::policyName (p).toLowerCase());

    if (reloaded > 0)
        text << " (" << reloaded << (reloaded == 1 ? " plugin ricaricato)" : " plugin ricaricati)");

    status (text + leftOffText());
}

void MainComponent::showMainMenu()
{
    juce::PopupMenu m;
    m.addItem ("Nuovo progetto", [this] { newProject(); });
    m.addItem ("Apri...", [this] { openProject(); });
    m.addItem ("Salva", [this] { save(); });
    m.addItem ("Salva con nome...", [this] { saveAs(); });

    if (auto backups = backupsMenu(); backups.getNumItems() > 0)
        m.addSubMenu ("Apri una versione precedente", backups);

    m.addSeparator();
    m.addItem ("Esporta audio...", [this] { showExport(); });
    m.addSeparator();
    m.addItem ("Impostazioni audio e MIDI...", [this] { showAudioSettings(); });
    m.addItem ("Diagnostica audio...", [this] { showDiagnostics(); });
    m.addItem ("Associa MIDI (Ctrl+M)", true, midiMapPanel.isVisible(), [this] { setMidiMapping (! midiMapPanel.isVisible()); });
    m.addItem ("Collega un tablet...", [this] { showTablet(); });
    m.addItem ("Manuale (F1)", true, manualPanel.isVisible(), [this] { manualPanel.isVisible() ? manualPanel.dismiss() : manualPanel.show(); });

    juce::PopupMenu tests;
    tests.addItem ("Nuova sessione di riferimento acustica", [this] { createReference (reference::Kind::acoustic); });
    tests.addItem ("Nuova sessione di riferimento elettrica", [this] { createReference (reference::Kind::electric); });
    tests.addSeparator();
    tests.addItem ("Prova di durata: 5 minuti", enduranceTest == nullptr, false, [this] { startEnduranceTest (300.0); });
    tests.addItem ("Prova di durata: un'ora", enduranceTest == nullptr, false, [this] { startEnduranceTest (endurance::targetSeconds); });
    m.addSubMenu ("Prove di riferimento", tests);
    m.addItem ("Tema chiaro", true, theme::current() == theme::Kind::light, [this] { toggleTheme(); });
    m.addSubMenu ("Scala interfaccia", scaleMenu());
    m.addItem (juce::String::fromUTF8 ("Modalit\xc3\xa0 performance (F11)"), true, performance::enabled, [this] { togglePerformance(); });
    m.addItem ("Gestisci e scansiona plugin...", [this] { showPluginManager(); });
    m.addSubMenu ("Plugin in un processo separato", isolationMenu());
    m.addSeparator();

    m.addItem ("Aggiorna Ondaria...", [this] { showUpdate(); });
    m.addItem ("Esci", [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (12, 44, 1, 1))));
}

void MainComponent::showUpdate()
{
    appUpdater.start();
    updatePanel.show();
}

void MainComponent::showCommandPalette()
{
    diagnosticsPanel.dismiss();
    std::vector<CommandPalette::Command> c;

    auto add = [&c] (juce::String name, juce::String shortcut, std::function<void()> fn)
    {
        c.push_back ({ std::move (name), {}, std::move (shortcut), std::move (fn) });
    };

    add ("Riproduci / ferma", "Spazio", [this] { togglePlay(); });
    add ("Registra (" + recordTarget() + ")", "F9", [this] { toggleRecord(); });
    add ("Cattura quello che hai appena suonato", "Ctrl+Shift+C", [this] { captureNow(); });
    add ("Tema chiaro o scuro", {}, [this] { toggleTheme(); });
    add (juce::String::fromUTF8 ("Modalit\xc3\xa0 performance (clip grandi, schermo intero)"), "F11", [this] { togglePerformance(); });

    for (auto p : { sandbox::Policy::none, sandbox::Policy::chosen, sandbox::Policy::all })
        add ("Plugin in un processo separato: " + sandbox::policyName (p).toLowerCase(), {}, [this, p] { setIsolationPolicy (p); });

    for (float s : { 1.0f, 1.25f, 1.5f, 2.0f })
        add ("Scala interfaccia " + juce::String (juce::roundToInt (s * 100.0f)) + "%", {}, [this, s] { setUiScale (s); });
    add ("Scrivi automazioni (attiva o disattiva)", {}, [this]
    {
        if (edit != nullptr)
        {
            automation::setWriting (*edit, ! automation::isWriting (*edit));
            status (automation::isWriting (*edit) ? "Scrittura automazioni accesa: muovi le manopole mentre il brano suona"
                                                  : "Scrittura automazioni spenta");
        }
    });
    add ("Mostra le corsie di automazione della traccia", {}, [this]
    {
        if (auto t = sessionView.getSelection())
        {
            if (t->isMasterTrack())
                return status ("Il Master non ha ancora corsie di automazione");

            setView (TopBar::View::arrangement);

            if (automation::showAutomatedLanes (*t) == 0 && automation::getShownLanes (*t).isEmpty())
                if (auto vol = chain::getFader (*t))
                    automation::setLaneShown (*t, automation::keyFor (*vol->volParam), true);

            arrangement.repaint();
        }
    });
    using Clips = ArrangementView::Command;
    const std::pair<Clips, const char*> clipCommands[] = { { Clips::split, "Dividi le clip alla testina" }, { Clips::join, "Unisci le clip selezionate" },
                                                           { Clips::copy, "Copia le clip" }, { Clips::cut, "Taglia le clip" },
                                                           { Clips::paste, "Incolla le clip alla testina" }, { Clips::duplicate, "Duplica le clip" },
                                                           { Clips::mute, "Silenzia o riattiva le clip" }, { Clips::selectAll, "Seleziona tutte le clip" } };

    for (auto& [command, name] : clipCommands)
        add (juce::String (name) + " (Arrangement)", ArrangementView::commandShortcut (command), [this, command = command]
        {
            setView (TopBar::View::arrangement);
            arrangement.perform (command);
        });

    add ("Congela o scongela la traccia", {}, [this]
    {
        auto t = sessionView.getSelectedTrack();

        if (t == nullptr)
            return status (sessionView.getSelection() == nullptr ? "Seleziona prima una traccia" : "Si congelano le tracce, non i gruppi o il Master");

        if (freeze::isFrozen (*t))
        {
            freeze::unfreeze (*t);
            status ("Scongelata " + t->getName() + ": i device tornano attivi");
        }
        else
        {
            auto r = freeze::freeze (*t);
            status (r.wasOk() ? "Congelata " + t->getName() + ": suona dal file, i device non usano CPU" : r.getErrorMessage());
        }

        repaint();
    });
    add ("Appiattisci la traccia (trasforma in audio)", {}, [this]
    {
        auto t = sessionView.getSelectedTrack();

        if (t == nullptr)
            return status (sessionView.getSelection() == nullptr ? "Seleziona prima una traccia" : "Si congelano le tracce, non i gruppi o il Master");

        t->edit.getUndoManager().beginNewTransaction ("Appiattisci " + t->getName());
        auto r = freeze::flatten (*t);
        status (r.wasOk() ? "Appiattita " + t->getName() + juce::String::fromUTF8 (": ora \xc3\xa8 una clip audio (Ctrl+Z per tornare indietro)")
                          : r.getErrorMessage());
        repaint();
    });
    add ("Arma la traccia selezionata", {}, [this]
    {
        if (auto t = sessionView.getSelectedTrack(); t != nullptr && recorder != nullptr)
            recorder->setArmed (*t, ! recording::isExplicitlyArmed (*t));
    });
    add ("Ferma tutte le clip", {}, [this] { if (edit != nullptr) session::stopAllClips (*edit); });
    add ("Nuova traccia", "Ctrl+T", [this]
    {
        if (edit != nullptr)
            if (auto t = session::addTrack (*edit))
                sessionView.selectTrack (t);
    });
    add ("Nuova scena", {}, [this] { if (edit != nullptr) session::addScene (*edit); });
    add ("Annulla", "Ctrl+Z", [this] { if (edit != nullptr) edit->undo(); });
    add ("Ripeti", "Ctrl+Shift+Z", [this] { if (edit != nullptr) edit->redo(); });
    add ("Session view", "Tab", [this] { setView (TopBar::View::session); });
    add ("Arrangement", "Tab", [this] { setView (TopBar::View::arrangement); });
    add ("Guitar Studio (suona la chitarra)", "Tab", [this] { setView (TopBar::View::guitar); });
    add (juce::String::fromUTF8 ("Guitar Studio: modalit\xc3\xa0 live"), "F11", [this] { setView (TopBar::View::guitar); guitarView.setLive (true); });
    add ("Guitar Studio: finestra compatta", {}, [this] { setView (TopBar::View::guitar); guitarView.showCompactWindow (true); });
    add ("Metronomo", {}, [this] { if (edit != nullptr) edit->clickTrackEnabled = ! edit->clickTrackEnabled.get(); });
    add ("Mostra o nascondi la tastiera", {}, [this] { keyboardButton.triggerClick(); });
    add ("Mostra la catena di device", {}, [this] { openDetail (Detail::devices); });
    add ("Mostra il piano roll della clip", {}, [this] { openDetail (Detail::clip); });
    add ("Riduci o riapri il pannello in basso", {}, [this] { chooseDetailCollapsed (! detailCollapsed); });
    add ("Nuovo progetto", "Ctrl+N", [this] { newProject(); });
    add ("Apri progetto", "Ctrl+O", [this] { openProject(); });
    add ("Salva", "Ctrl+S", [this] { save(); });
    add ("Salva con nome", "Ctrl+Shift+S", [this] { saveAs(); });
    add ("Esporta audio (mix o stem in WAV, FLAC, MP3)", "Ctrl+Shift+R", [this] { showExport(); });
    add ("Impostazioni audio e MIDI", {}, [this] { showAudioSettings(); });
    add ("Diagnostica audio (latenza, CPU, XRUN)", {}, [this] { showDiagnostics(); });
    add ("Associa MIDI: manopole e pulsanti di un controller", "Ctrl+M", [this] { setMidiMapping (true); });
    add ("Collega un tablet", {}, [this] { showTablet(); });
    add ("Manuale di Ondaria", "F1", [this] { manualPanel.show(); });

    add ("Aggiorna Ondaria", {}, [this] { showUpdate(); });
    add ("Nuova sessione di riferimento acustica", {}, [this] { createReference (reference::Kind::acoustic); });
    add ("Nuova sessione di riferimento elettrica", {}, [this] { createReference (reference::Kind::electric); });
    add ("Prova di durata: 5 minuti", {}, [this] { startEnduranceTest (300.0); });
    add ("Prova di durata: un'ora", {}, [this] { startEnduranceTest (endurance::targetSeconds); });
    if (! performance::enabled)
        add (browserCollapsed ? "Apri la libreria" : "Chiudi la libreria", "Ctrl+B", [this] { setBrowserCollapsed (! browserCollapsed); });

    add ("Gestisci e scansiona plugin", {}, [this] { showPluginManager(); });
    add ("Cerca nella libreria, o tra i preset in Guitar Studio", "Ctrl+F", [this] { focusSearch(); });
    add ("Raggruppa le tracce scelte, o i device in un rack", "Ctrl+G", [this] { groupSelection(); });
    add ("Separa il gruppo o il rack", "Ctrl+Maiusc+G", [this] { ungroupSelection(); });
    add ("Seleziona il Master", {}, [this] { sessionView.selectTrack (edit->getMasterTrack()); });

    for (auto& d : browser.getAllDevices())
        c.push_back ({ "Aggiungi " + d.name, d.pluginFormatName, {}, [this, d] { insertDevice (d); } });

    palette.show (std::move (c));
}

//==============================================================================
/** Con piu' tracce scelte le mette in un gruppo; se no, i device della catena in un rack. */
void MainComponent::groupSelection()
{
    if (! deviceChain.hasSelection() && sessionView.groupChosenTracks())
        return;

    setDetail (Detail::devices);
    deviceChain.groupSelection();
}

void MainComponent::ungroupSelection()
{
    if (! deviceChain.hasSelection() && sessionView.ungroupSelection())
        return;

    setDetail (Detail::devices);
    deviceChain.ungroupSelection();
}

//==============================================================================
void MainComponent::insertDevice (const juce::PluginDescription& desc)
{
    auto track = sessionView.getSelection();

    if (track == nullptr || edit == nullptr)
    {
        status ("Seleziona prima una traccia");
        return;
    }

    if (freeze::isFrozen (*track))
    {
        status (freezeui::frozenNotice (*track));
        return;
    }

    if (desc.isInstrument && sessionView.getSelectedTrack() == nullptr)
    {
        status (desc.name + " suona le note di una traccia: scegline una");
        return;
    }

    if (desc.pluginFormatName == PluginBrowserComponent::builtInFormat && desc.fileOrIdentifier == PluginBrowserComponent::rackType)
    {
        setDetail (Detail::devices);
        deviceChain.addEmptyRack();
        return;
    }

    te::Plugin::Ptr plugin;

    if (desc.pluginFormatName == PluginBrowserComponent::builtInFormat)
        plugin = edit->getPluginCache().createNewPlugin (desc.fileOrIdentifier, {});
    else
        plugin = edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc);

    if (plugin == nullptr)
    {
        problem ("Impossibile creare " + desc.name);
        return;
    }

    edit->getUndoManager().beginNewTransaction ("Aggiungi " + desc.name);

    // Se e' scelta una catena di un rack, il device va li'
    auto where = deviceChain.getInsertTargetName();

    if (! deviceChain.insertIntoTarget (plugin))
    {
        where = track->getName();
        // Come trascinandolo sulla traccia: gli strumenti in testa, gli effetti in fondo
        chain::insert (*track, plugin, { nullptr, 0, desc.isInstrument ? 0 : -1 });
    }

    if (auto external = dynamic_cast<te::ExternalPlugin*> (plugin.get());
        external != nullptr && external->getAudioPluginInstance() == nullptr)
        problem ("Errore nel caricare " + desc.name + ": " + external->getLoadError());
    else
        status ("Aggiunto " + desc.name + " a " + where);
}

//==============================================================================
/** Si cerca ogni volta: il motore rifa' l'elenco dei dispositivi quando se ne collega uno. */
static std::shared_ptr<te::MidiInputDevice> findKeyboardDevice (te::Engine& engine)
{
    for (auto& m : engine.getDeviceManager().getMidiInDevices())
        if (m->getName() == keyboardDeviceName)
            return m;

    return {};
}

/** Una nota dalla tastiera su schermo o dal tablet. Da qualunque thread. */
static void playNote (te::Engine& engine, capture::Capturer* capturer, const juce::MidiMessage& m)
{
    if (auto device = findKeyboardDevice (engine))
        device->handleIncomingMidiMessage (nullptr, m);

    if (capturer != nullptr)
        capturer->addLiveMidi (m);
}

void MainComponent::updateMidiInputs()
{
    // L'elenco arriva poco dopo l'avvio, e cambia quando si collega qualcosa
    const auto devices = engine.getDeviceManager().getMidiInDevices();
    std::vector<const void*> now;

    for (auto& m : devices)
        now.push_back (m.get());

    if (now == midiInputsSeen)
        return;

    midiInputsSeen = std::move (now);
    midiinputs::enable (engine.getDeviceManager(), loadMidiInputsOff (engine));

    // Una tastiera appena collegata suona subito la traccia scelta
    if (recorder != nullptr)
        recorder->syncInputs();
}

void MainComponent::handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity)
{
    playNote (engine, capturer.get(), juce::MidiMessage::noteOn (channel, note, velocity));
}

void MainComponent::handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity)
{
    playNote (engine, capturer.get(), juce::MidiMessage::noteOff (channel, note, velocity));
}

void MainComponent::showExport()
{
    if (edit != nullptr)
        exportPanel.show (*edit);
}

void MainComponent::showDiagnostics()
{
    updateDiagnostics();
    diagnosticsPanel.show();
}

void MainComponent::updateDiagnostics()
{
    auto& dm = engine.getDeviceManager();
    const auto now = juce::Time::getCurrentTime();
    const bool wasRunning = monitor.getReading().running, wasUnplugged = monitor.getReading().unplugged;
    monitor.update (diagnostics::read (dm, edit.get()), now);

    const bool busy = edit != nullptr && (edit->getTransport().isPlaying() || edit->getTransport().isRecording());

    if (restarter.shouldRestart (monitor.getReading(), busy))
        restarter.restart (dm);
    else if (monitor.getReading().running)
        restarter.remember (dm);

    if (monitor.getReading().unplugged && ! wasUnplugged)
        problem (juce::String::fromUTF8 ("La scheda audio si \xc3\xa8 scollegata: riprende da sola quando torna"));
    else if (wasUnplugged && monitor.getReading().running)
        status ("Scheda audio ricollegata");
    else if (wasRunning && ! monitor.getReading().running)
        problem (juce::String::fromUTF8 ("La scheda audio si \xc3\xa8 fermata: riaprila da Diagnostica audio (clic qui a destra)"));

    const auto& reading = monitor.getReading();
    statusBar.setAudio ((float) dm.getCpuUsage(), reading.running ? juce::jmax (1.0, reading.roundTripMs()) : 0.0,
                        monitor.hadRecentInterruption (now) || ! reading.running, monitor.getTotalInterruptions());

    // Una volta sola per ogni blocco: l'avviso resta nelle impostazioni audio
    if (const int size = monitor.getSuggestedBuffer (now); size > 0 && size != suggestedBuffer)
    {
        suggestedBuffer = size;
        status ("L'audio sta saltando: prova " + juce::String (size) + " campioni in Impostazioni audio");
    }

    updateEnduranceTest();

    if (diagnosticsPanel.isVisible())
        diagnosticsPanel.refresh();
}

void MainComponent::createReference (reference::Kind kind)
{
    saveThen ("Crea senza salvare", [this, kind]
    {
        auto e = projectfile::create (engine, getProjectsFolder().getNonexistentChildFile (reference::nameOf (kind),
                                                                                          projectfile::extension, false));

        // Il progetto corrente resta aperto
        if (auto r = reference::build (*e, kind); r.failed())
            return ask ("Sessione di riferimento non creata", r.getErrorMessage(), { "OK" }, {});

        projectOpened (std::move (e));
        save();
        setView (TopBar::View::arrangement);
    });
}

endurance::Sample MainComponent::takeSample() const
{
    using diagnostics::Kind;
    endurance::Sample s;
    s.seconds = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    s.reading = monitor.getReading();
    s.interruptions = { monitor.getTotal (Kind::driverXrun), monitor.getTotal (Kind::slowBlock),
                        monitor.getTotal (Kind::lateIsolated), monitor.getTotal (Kind::overload) };
    s.samplesPlayed = sampleClock != nullptr ? sampleClock->getSamples() : 0;
    s.memory = endurance::getMemoryInUse();
    s.playing = edit != nullptr && edit->getTransport().isPlaying();
    return s;
}

void MainComponent::startEnduranceTest (double seconds)
{
    if (enduranceTest != nullptr || edit == nullptr)
        return;

    if (! monitor.getReading().running)
        return status ("Per la prova serve una scheda audio attiva: sceglila nelle impostazioni audio");

    auto& t = edit->getTransport();
    enduranceWasLooping = t.looping;
    enduranceOldLoop = t.getLoopRange();

    // Il brano ricomincia finche' la prova non finisce
    if (! t.looping)
    {
        t.setLoopRange ({ te::TimePosition(), edit->tempoSequence.toTime (arrangement::getEndOfContent (*edit)) });
        t.looping = true;
    }

    if (! t.isPlaying())
        t.play (false);

    sampleClock = std::make_unique<endurance::SampleClock> (engine.getDeviceManager().deviceManager);
    enduranceTest = std::make_unique<endurance::Test> (te::EditFileOperations (*edit).getEditFile().getFileNameWithoutExtension(),
                                                       seconds, takeSample(), juce::Time::getCurrentTime());
    juce::Desktop::setScreenSaverEnabled (false);
    showDiagnostics();
}

std::unique_ptr<endurance::Test> MainComponent::endEnduranceTest()
{
    sampleClock = nullptr;
    juce::Desktop::setScreenSaverEnabled (true);

    if (edit != nullptr)
    {
        if (edit->getTransport().isPlaying())
            stopTransport (false);

        if (! enduranceWasLooping)
        {
            edit->getTransport().looping = false;
            edit->getTransport().setLoopRange (enduranceOldLoop);
        }
    }

    return std::move (enduranceTest);
}

void MainComponent::updateEnduranceTest()
{
    if (enduranceTest == nullptr)
        return;

    enduranceTest->update (takeSample());
    diagnosticsPanel.setTest (enduranceTest->getVerdict(), enduranceTest->isRunning());

    if (enduranceTest->isRunning())
        return;

    const auto test = endEnduranceTest();
    const auto report = test->createReport() + "\n" + monitor.createReport (juce::Time::getCurrentTime());
    auto file = getProjectsFolder().getChildFile ("Rapporti")
                    .getNonexistentChildFile ("Prova " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M"), ".txt", false);
    const bool saved = file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText (report);

    ask ("Prova di durata", test->getVerdict() + "\n\n" + (saved ? "Rapporto salvato in " + file.getFullPathName()
                                                                 : juce::String ("Il rapporto non si salva: copialo da qui")),
         { "Copia rapporto", "OK" }, [this, report] (int choice)
    {
        if (diagnosticsPanel.isVisible())
            diagnosticsPanel.grabKeyboardFocus();

        if (choice == 0)
            juce::SystemClipboard::copyTextToClipboard (report);
    });
}

void MainComponent::showPluginManager()
{
    // Si rifa' ogni volta, coi colori del tema: resta solo quello che sta ancora lavorando
    if (pluginManager == nullptr || ! pluginManager->isWorking())
    {
        auto& pm = engine.getPluginManager();
        pluginManager = std::make_unique<PluginManagerPanel> (pm.pluginFormatManager, pm.knownPluginList,
                                                              engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("plugin-scan-in-corso.txt"));
        pluginManager->onStatus = [this] (const juce::String& s) { status (s); };
        addChildComponent (*pluginManager);
        pluginManager->setBounds (getLocalBounds());
    }

    pluginManager->show();
}

//==============================================================================
void MainComponent::showTablet()
{
    if (! tabletServer.isRunning())
    {
        tabletServer.addFile ("/", "text/html; charset=utf-8", TabletPage::index_html, (size_t) TabletPage::index_htmlSize);
        tabletServer.addFile ("/inter.ttf", "font/ttf", SonoraFonts::InterRegular_ttf, (size_t) SonoraFonts::InterRegular_ttfSize);
        tabletServer.addFile ("/inter-600.ttf", "font/ttf", SonoraFonts::InterSemiBold_ttf, (size_t) SonoraFonts::InterSemiBold_ttfSize);
        tabletServer.addFile ("/mono.ttf", "font/ttf", SonoraFonts::JetBrainsMonoRegular_ttf, (size_t) SonoraFonts::JetBrainsMonoRegular_ttfSize);

        // Stessa strada della tastiera su schermo, ma senza passare dalla finestra: una nota non aspetta un disegno
        tabletServer.onNote = [this] (const juce::MidiMessage& m) { playNote (engine, capturer.get(), m); };

        tabletServer.onCommand = [this] (const juce::String& command)
        {
            if (edit == nullptr)
                return;

            if (command == "play" && ! edit->getTransport().isPlaying())
                togglePlay();
            else if (command == "stop")
                stopTransport (true);

            updateTablet();
        };

        if (! tabletServer.start())
            return problem ("Il collegamento con il tablet non parte: nessuna porta di rete libera");
    }

    updateTablet();
    tabletPanel.show();
}

//==============================================================================
/** Capitolo e titolo del manuale per quello che c'e' sotto il mouse, o per la vista aperta. */
std::pair<juce::String, juce::String> MainComponent::manualTopicUnderMouse() const
{
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    auto over = [under] (const juce::Component& c) { return under != nullptr && (under == &c || c.isParentOf (under)); };

    if (midiMapPanel.isVisible() || over (midiMapPanel)) return { "controller", {} };
    if (over (topBar))          return { "finestra", "La barra in alto" };
    if (over (statusBar))       return { "finestra", "La barra di stato" };
    if (over (browser))         return { "libreria", {} };
    if (over (deviceChain))     return { "catena", {} };
    if (over (pianoRoll))       return { "pianoroll", {} };
    if (over (audioEditor))     return { "clipaudio", {} };

    return { view == TopBar::View::session ? "session" : view == TopBar::View::arrangement ? "arrangement" : "chitarra", {} };
}

void MainComponent::showManual()
{
    const auto [chapter, topic] = manualTopicUnderMouse();
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    const bool reading = under != nullptr && (under == &manualPanel || manualPanel.isParentOf (under));

    if (manualPanel.isVisible() && (reading || manualPanel.isAt (chapter, topic)))
        manualPanel.dismiss();
    else
        manualPanel.show (chapter, topic);
}

/** Mette il manuale, o "Associa MIDI", a destra e restituisce lo spazio che resta. Se la vista
    diventerebbe troppo stretta, la colonna le sta sopra invece di stringerla. */
juce::Rectangle<int> MainComponent::placeSideColumn (juce::Rectangle<int> r)
{
    if (! manualPanel.isVisible() && ! midiMapPanel.isVisible())
        return r;

    if (manualPanel.isVisible() && manualPanel.isWide())
    {
        manualPanel.setBounds (r);
        return r;
    }

    const bool manual = manualPanel.isVisible();
    const auto column = r.removeFromRight (manual ? ManualPanel::columnWidth : MidiMapPanel::columnWidth);
    (manual ? (juce::Component&) manualPanel : midiMapPanel).setBounds (column);

    const int least = view == TopBar::View::guitar ? 1000 : browserWidth() + minViewWidth;
    return r.getWidth() >= least ? r : r.withRight (column.getRight());
}

void MainComponent::updateTablet()
{
    if (! tabletServer.isRunning() || edit == nullptr)
        return;

    // Chi suona quando arriva una nota: le tracce armate che ascoltano la tastiera e hanno uno strumento
    juce::StringArray playing;

    for (auto t : te::getAudioTracks (*edit))
        if (recorder != nullptr && recorder->isArmed (*t) && session::getTrackKind (*t) == session::TrackKind::midi
             && std::any_of (t->pluginList.begin(), t->pluginList.end(), [] (auto p) { return p->isSynth(); }))
            playing.add (t->getName());

    auto state = std::make_unique<juce::DynamicObject>();
    state->setProperty ("playing", edit->getTransport().isPlaying());
    state->setProperty ("bpm", edit->tempoSequence.getTempoAt (te::TimePosition()).getBpm());
    state->setProperty ("track", playing.joinIntoString (", "));
    // La stima e' di andata e ritorno: qui conta solo l'uscita
    state->setProperty ("audioMs", juce::roundToInt (monitor.getReading().roundTripMs() * 5.0) / 10.0);
    tabletServer.setState (juce::JSON::toString (juce::var (state.release()), true));
}

void MainComponent::showAudioSettings (AudioSettingsPanel::Page page)
{
    audioSettings.show (page);
}

} // namespace sonora
