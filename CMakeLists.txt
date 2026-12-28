cmake_minimum_required (VERSION 3.22)

project (Ondaria
         VERSION 0.1.0
         DESCRIPTION "DAW open source con session view, arrangement e host plugin multi-formato"
         LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set_property (GLOBAL PROPERTY USE_FOLDERS YES)

if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option (SONORA_BUILD_TESTS "Compila i test automatici" ON)
set (SONORA_VST2_SDK_DIR "" CACHE PATH "Cartella dell'SDK VST2 (opzionale): abilita l'hosting dei plugin VST2")

#==============================================================================
# Dipendenze: JUCE (dentro Tracktion Engine), Tracktion Engine, CLAP
set (TE_ADD_EXAMPLES OFF CACHE BOOL "" FORCE)

# Correzioni nostre a Tracktion Engine (patches/tracktion-*.patch) e a JUCE
# (patches/juce-*.patch): si applicano ai sottomoduli se non ci sono gia'.
# Vedi patches/README.md.
find_package (Git REQUIRED)

function (sonora_apply_patches prefix folder)
    file (GLOB patches "${CMAKE_SOURCE_DIR}/patches/${prefix}-*.patch")
    set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})

    foreach (patch IN LISTS patches)
        execute_process (COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace --reverse --check "${patch}"
                         WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/${folder}"
                         RESULT_VARIABLE alreadyApplied OUTPUT_QUIET ERROR_QUIET)

        if (NOT alreadyApplied EQUAL 0)
            execute_process (COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${patch}"
                             WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/${folder}"
                             RESULT_VARIABLE applied ERROR_VARIABLE applyError)

            if (NOT applied EQUAL 0)
                message (FATAL_ERROR "Non riesco ad applicare ${patch} a ${folder}:\n${applyError}")
            endif()

            message (STATUS "Applicata a ${folder}: ${patch}")
        endif()
    endforeach()
endfunction()

sonora_apply_patches (tracktion external/tracktion_engine)
sonora_apply_patches (juce external/tracktion_engine/modules/juce)

add_subdirectory (external/tracktion_engine/modules/juce)
add_subdirectory (external/tracktion_engine/modules)
add_subdirectory (external/clap EXCLUDE_FROM_ALL)

# Motore dei modelli NAM (Neural Amp Modeler, licenza MIT) e il nostro adattatore, compilati
# una volta sola. OBJECT perche' le architetture si registrano da sole all'avvio: in una
# libreria statica il linker le scarterebbe. Sempre con -O3: con -O2 un ampli pesa meta' in piu'.
set (NAM_DIR "${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore")
file (GLOB NAM_SOURCES CONFIGURE_DEPENDS "${NAM_DIR}/NAM/*.cpp" "${NAM_DIR}/NAM/wavenet/*.cpp")

if (NOT NAM_SOURCES OR NOT EXISTS "${NAM_DIR}/Dependencies/eigen/Eigen/Dense")
    message (FATAL_ERROR "Manca external/NeuralAmpModelerCore: esegui git submodule update --init --recursive")
endif()

add_library (ondaria-nam OBJECT src/dsp/NamModel.cpp src/dsp/NamModel.h ${NAM_SOURCES})
target_compile_features (ondaria-nam PRIVATE cxx_std_20)
set_target_properties (ondaria-nam PROPERTIES CXX_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)
target_include_directories (ondaria-nam PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_include_directories (ondaria-nam SYSTEM PRIVATE
    "${NAM_DIR}" "${NAM_DIR}/Dependencies/eigen" "${NAM_DIR}/Dependencies/nlohmann" "${NAM_DIR}/Dependencies/AudioDSPTools")
target_compile_definitions (ondaria-nam PRIVATE NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST
    $<$<PLATFORM_ID:Windows>:NOMINMAX> $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN>)

if (MSVC)
    target_compile_options (ondaria-nam PRIVATE /bigobj /utf-8)
else()
    target_compile_options (ondaria-nam PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)
endif()

if (SONORA_VST2_SDK_DIR)
    juce_set_vst2_sdk_path ("${SONORA_VST2_SDK_DIR}")
endif()

#==============================================================================
# Impostazioni comuni a tutti i target che compilano i moduli JUCE.
function (sonora_configure_target target)
    target_compile_features (${target} PRIVATE cxx_std_20)
    set_target_properties (${target} PROPERTIES C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)

    target_include_directories (${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")

    target_compile_definitions (${target} PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=1
        $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LADSPA=1>
        $<$<BOOL:${SONORA_VST2_SDK_DIR}>:JUCE_PLUGINHOST_VST=1>
        JUCE_LOAD_CURL_SYMBOLS_LAZILY=1
        JUCE_WEB_BROWSER=0
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_USE_LAME_AUDIO_FORMAT=1
        TRACKTION_ENABLE_LIBLAME=1
        TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
        SONORA_VERSION="${PROJECT_VERSION}")

    target_link_libraries (${target} PRIVATE clap juce::juce_recommended_config_flags)

    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries (${target} PRIVATE "-latomic" ${CMAKE_DL_LIBS})
    endif()

    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
        target_compile_options (${target} PRIVATE -Wno-unknown-pragmas)
    endif()
endfunction()

# Sorgenti dell'host dei plugin, compilati in ogni target che li usa
# (i moduli JUCE sono librerie INTERFACE e vanno compilati per target).
set (SONORA_HOST_SOURCES
    src/host/ClapPluginFormat.cpp
    src/host/ClapPluginFormat.h
    src/host/PluginFormats.cpp
    src/host/PluginFormats.h
    src/host/IsolatedPluginScanner.cpp
    src/host/IsolatedPluginScanner.h
    src/host/SandboxedPlugin.cpp
    src/host/SandboxedPlugin.h
    src/host/SandboxProtocol.h
    src/host/SharedMemory.cpp
    src/host/SharedMemory.h
    src/host/ScanProtocol.h)
list (TRANSFORM SONORA_HOST_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/" OUTPUT_VARIABLE SONORA_HOST_SOURCES_ABS)

# Logica della session view (senza interfaccia), usata dall'app e dai test.
set (SONORA_SESSION_SOURCES
    src/session/Arrangement.cpp
    src/session/Arrangement.h
    src/session/Chain.cpp
    src/session/Chain.h
    src/session/Manual.cpp
    src/session/Manual.h
    src/session/MidiMap.cpp
    src/session/MidiMap.h
    src/session/MidiInputs.cpp
    src/session/MidiInputs.h
    src/session/Names.cpp
    src/session/Names.h
    src/session/Notes.cpp
    src/session/Notes.h
    src/session/ParameterEdit.cpp
    src/session/ParameterEdit.h
    src/session/AudioCards.cpp
    src/session/AudioCards.h
    src/session/AudioInputs.cpp
    src/session/AudioInputs.h
    src/session/GuitarLooper.cpp
    src/session/GuitarLooper.h
    src/session/GuitarRig.cpp
    src/session/GuitarRig.h
    src/session/GuitarTakes.cpp
    src/session/GuitarTakes.h
    src/session/NamLibrary.cpp
    src/session/NamLibrary.h
    src/session/PluginInstall.cpp
    src/session/PluginInstall.h
    src/session/TapTempo.h
    src/session/Tone3000.cpp
    src/session/Tone3000.h
    src/session/Presets.cpp
    src/session/Presets.h
    src/session/Automation.cpp
    src/session/Automation.h
    src/session/Freeze.cpp
    src/session/Freeze.h
    src/session/Racks.cpp
    src/session/Racks.h
    src/session/Sampler.cpp
    src/session/Sampler.h
    src/session/Groups.cpp
    src/session/Groups.h
    src/session/Sidechain.cpp
    src/session/Sidechain.h
    src/session/Warp.cpp
    src/session/Warp.h
    src/session/ProjectFile.cpp
    src/session/ProjectFile.h
    src/session/Recovery.cpp
    src/session/Recovery.h
    src/session/Tasks.h
    src/session/Diagnostics.cpp
    src/session/Diagnostics.h
    src/session/Endurance.cpp
    src/session/Endurance.h
    src/session/Reference.cpp
    src/session/Reference.h
    src/session/Export.cpp
    src/session/Export.h
    src/session/Capture.cpp
    src/session/Capture.h
    src/session/Recording.cpp
    src/session/Recording.h
    src/session/Sections.cpp
    src/session/Sections.h
    src/session/Session.cpp
    src/session/Session.h
    src/session/TabletLink.cpp
    src/session/TabletLink.h
    src/session/Https.h
    src/session/Updater.cpp
    src/session/Updater.h)
list (TRANSFORM SONORA_SESSION_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/" OUTPUT_VARIABLE SONORA_SESSION_SOURCES_ABS)

# Chi e' questa build, per sapere se ce n'e' una piu' nuova: "<numero>-<commit>", lo da' la CI.
# Senza, Ondaria e' compilata a mano e non si aggiorna da sola.
set (ONDARIA_BUILD "" CACHE STRING "Versione pubblicata: <numero della build>-<commit>")
set (ONDARIA_UPDATE_ADDRESS "" CACHE STRING "Dove cercare gli aggiornamenti, solo per le prove")

# Device di Ondaria: il suono sta in src/dsp, che non dipende da JUCE ne' dal motore.
set (SONORA_DEVICE_SOURCES
    src/devices/AmpDevices.cpp
    src/devices/AmpDevices.h
    src/devices/Device.cpp
    src/devices/Device.h
    src/devices/GuitarDevices.cpp
    src/devices/GuitarDevices.h
    src/devices/LooperDevice.cpp
    src/devices/LooperDevice.h
    src/devices/NamDevice.cpp
    src/devices/NamDevice.h
    src/dsp/Biquad.h
    src/dsp/CabinetModel.h
    src/dsp/Delays.h
    src/dsp/GainStage.h
    src/dsp/GuitarAmp.h
    src/dsp/Looper.h
    src/dsp/Loudness.h
    src/dsp/NamModel.h
    src/dsp/NoiseGate.h
    src/dsp/Overdrive.h
    src/dsp/PitchTracker.cpp
    src/dsp/PitchTracker.h
    src/dsp/Saturation.h)
list (TRANSFORM SONORA_DEVICE_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/" OUTPUT_VARIABLE SONORA_DEVICE_SOURCES_ABS)

# Caratteri dell'interfaccia (SIL Open Font License, vedi resources/fonts).
juce_add_binary_data (SonoraFonts
    HEADER_NAME SonoraFonts.h
    NAMESPACE SonoraFonts
    SOURCES
        resources/fonts/Inter-Regular.ttf
        resources/fonts/Inter-Medium.ttf
        resources/fonts/Inter-SemiBold.ttf
        resources/fonts/JetBrainsMono-Regular.ttf)
set_target_properties (SonoraFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Icona dell'app, usata anche per la finestra (barra delle applicazioni).
juce_add_binary_data (OndariaIcons
    HEADER_NAME OndariaIcons.h
    NAMESPACE OndariaIcons
    SOURCES
        resources/icons/ondaria-512.png)
set_target_properties (OndariaIcons PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Loghi di TONE3000 (vedi resources/tone3000/LEGGIMI.md)
juce_add_binary_data (Tone3000Logos
    HEADER_NAME Tone3000Logos.h
    NAMESPACE Tone3000Logos
    SOURCES
        resources/tone3000/tone3000.svg
        resources/tone3000/t3k.svg)
set_target_properties (Tone3000Logos PROPERTIES POSITION_INDEPENDENT_CODE ON)

# La pagina che Ondaria serve al tablet (vedi src/session/TabletLink.h)
juce_add_binary_data (TabletPage
    HEADER_NAME TabletPage.h
    NAMESPACE TabletPage
    SOURCES
        resources/tablet/index.html)
set_target_properties (TabletPage PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Il manuale: testo e figure (vedi docs/manuale/LEGGIMI.md)
file (GLOB ONDARIA_MANUAL_FIGURES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/resources/manuale/*.png")
juce_add_binary_data (ManualPages
    HEADER_NAME ManualPages.h
    NAMESPACE ManualPages
    SOURCES
        resources/manuale/manuale.xml
        ${ONDARIA_MANUAL_FIGURES})
set_target_properties (ManualPages PROPERTIES POSITION_INDEPENDENT_CODE ON)

#==============================================================================
# Scanner dei plugin: processo separato che carica un solo file di plugin.
juce_add_console_app (sonora-plugin-scanner PRODUCT_NAME "ondaria-plugin-scanner")
set_target_properties (sonora-plugin-scanner PROPERTIES OUTPUT_NAME "ondaria-plugin-scanner")
target_sources (sonora-plugin-scanner PRIVATE src/scanner/ScannerMain.cpp ${SONORA_HOST_SOURCES})
sonora_configure_target (sonora-plugin-scanner)
target_compile_definitions (sonora-plugin-scanner PRIVATE JUCE_GUI_BASICS_INCLUDE_XHEADERS=1)
target_link_libraries (sonora-plugin-scanner PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_utils)

#==============================================================================
# Applicazione principale
juce_add_gui_app (Sonora
    PRODUCT_NAME "Ondaria"
    COMPANY_NAME "Ondaria"
    BUNDLE_ID "org.ondaria.daw"
    ICON_BIG "${CMAKE_SOURCE_DIR}/resources/icons/ondaria-512.png"
    ICON_SMALL "${CMAKE_SOURCE_DIR}/resources/icons/ondaria-256.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    NEEDS_CURL TRUE
    NEEDS_WEB_BROWSER FALSE)

target_sources (Sonora PRIVATE
    src/app/ArrangementView.cpp
    src/app/ArrangementView.h
    src/app/Main.cpp
    src/app/MainComponent.cpp
    src/app/MainComponent.h
    src/app/AudioClipEditor.cpp
    src/app/AudioClipEditor.h
    src/app/ManualPanel.cpp
    src/app/ManualPanel.h
    src/app/MidiCommands.cpp
    src/app/MidiMapView.cpp
    src/app/MidiMapView.h
    src/app/NotePreview.h
    src/app/PianoRoll.cpp
    src/app/PianoRoll.h
    src/app/CommandPalette.cpp
    src/app/Dots.cpp
    src/app/Dots.h
    src/app/ExportPanel.cpp
    src/app/ExportPanel.h
    src/app/AudioSettingsPanel.cpp
    src/app/AudioSettingsPanel.h
    src/app/DiagnosticsPanel.cpp
    src/app/DiagnosticsPanel.h
    src/app/PluginManagerPanel.cpp
    src/app/PluginManagerPanel.h
    src/app/FreezeUI.h
    src/app/PluginIsolation.h
    src/app/TaskOverlay.h
    src/app/Settings.h
    src/app/CommandPalette.h
    src/app/DeviceChainComponent.cpp
    src/app/DeviceChainComponent.h
    src/app/DeviceVisualiser.cpp
    src/app/DeviceVisualiser.h
    src/app/AmpVisualisers.cpp
    src/app/GuitarBrowser.cpp
    src/app/GuitarCompareView.cpp
    src/app/GuitarCompareView.h
    src/app/GuitarGear.cpp
    src/app/GuitarGear.h
    src/app/GuitarLooperView.cpp
    src/app/GuitarLooperView.h
    src/app/GuitarPanels.cpp
    src/app/GuitarStage.cpp
    src/app/GuitarTakeLane.h
    src/app/GuitarView.cpp
    src/app/GuitarVisualisers.cpp
    src/app/SamplerVisualiser.cpp
    src/app/ParameterControl.cpp
    src/app/ParameterControl.h
    src/app/PluginBrowserComponent.cpp
    src/app/PluginBrowserComponent.h
    src/app/SidePeek.h
    src/app/GroupUI.h
    src/app/PluginWindow.cpp
    src/app/PluginWindow.h
    src/app/SessionView.cpp
    src/app/SessionView.h
    src/app/SonoraBehaviour.h
    src/app/SamplePreview.cpp
    src/app/SamplePreview.h
    src/app/StatusBar.cpp
    src/app/StatusBar.h
    src/app/Surface.cpp
    src/app/Surface.h
    src/app/TabletPanel.cpp
    src/app/TabletPanel.h
    src/app/Theme.cpp
    src/app/Theme.h
    src/app/Tone3000View.cpp
    src/app/Tone3000View.h
    src/app/TopBar.cpp
    src/app/TopBar.h
    src/app/UpdatePanel.cpp
    src/app/UpdatePanel.h
    src/app/Widgets.cpp
    src/app/Widgets.h
    external/qrcodegen/qrcodegen.cpp
    external/qrcodegen/qrcodegen.hpp
    ${SONORA_SESSION_SOURCES}
    ${SONORA_DEVICE_SOURCES}
    ${SONORA_HOST_SOURCES})

sonora_configure_target (Sonora)

# Solo nel suo file: cambia a ogni build, e il resto non si ricompila
set_source_files_properties (src/session/Updater.cpp PROPERTIES COMPILE_DEFINITIONS
    "ONDARIA_BUILD=\"${ONDARIA_BUILD}\";$<$<BOOL:${ONDARIA_UPDATE_ADDRESS}>:ONDARIA_UPDATE_ADDRESS=\"${ONDARIA_UPDATE_ADDRESS}\">")

# JACK (e PipeWire, che ne offre le stesse librerie): si carica all'avvio solo se c'e',
# quindi per compilare servono gli header ma il programma non dipende dalla libreria.
target_compile_definitions (Sonora PRIVATE
    $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>
    $<$<PLATFORM_ID:Linux>:JUCE_JACK_CLIENT_NAME="Ondaria">)

# TONE3000 vuole HTTPS: su Linux ci pensa libcurl, cercata solo quando serve
target_link_libraries (Sonora PRIVATE
    ondaria-nam
    juce::juce_cryptography
    SonoraFonts
    OndariaIcons
    Tone3000Logos
    TabletPage
    ManualPages
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_recommended_warning_flags)

# Lo scanner viene copiato accanto all'eseguibile dell'app.
add_dependencies (Sonora sonora-plugin-scanner)
add_custom_command (TARGET Sonora POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:sonora-plugin-scanner>"
            "$<TARGET_FILE_DIR:Sonora>")

#==============================================================================
# Installazione su Linux: app e scanner in lib/ondaria, comando "ondaria",
# voce nel menu delle applicazioni (.desktop) e icona nel tema hicolor.
# Uso: cmake --install build --component ondaria
# (il componente evita di installare anche gli header di JUCE e Tracktion).
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include (GNUInstallDirs)
    install (PROGRAMS "$<TARGET_FILE:Sonora>" "$<TARGET_FILE:sonora-plugin-scanner>"
             DESTINATION "${CMAKE_INSTALL_LIBDIR}/ondaria" COMPONENT ondaria)
    configure_file (resources/linux/ondaria.in "${CMAKE_BINARY_DIR}/ondaria" @ONLY)
    install (PROGRAMS "${CMAKE_BINARY_DIR}/ondaria" DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT ondaria)
    set (ONDARIA_EXEC "ondaria")
    configure_file (resources/linux/ondaria.desktop.in "${CMAKE_BINARY_DIR}/ondaria.desktop" @ONLY)
    install (FILES "${CMAKE_BINARY_DIR}/ondaria.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
             COMPONENT ondaria)
    install (FILES resources/icons/ondaria.svg DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
             COMPONENT ondaria)
    install (FILES resources/icons/ondaria-256.png DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
             RENAME ondaria.png COMPONENT ondaria)
endif()

#==============================================================================
if (SONORA_BUILD_TESTS)
    enable_testing()
    add_subdirectory (tests)
endif()
