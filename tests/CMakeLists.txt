# Plugin CLAP di prova (librerie dinamiche con estensione .clap)
foreach (name TestGainPlugin CrashingPlugin)
    add_library (${name} MODULE plugins/${name}.cpp)
    target_link_libraries (${name} PRIVATE clap)
    set_target_properties (${name} PROPERTIES PREFIX "" SUFFIX ".clap"
                           CXX_VISIBILITY_PRESET hidden
                           LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/clap-plugins")
endforeach()

# Variante di Test Gain che va in crash mentre suona (per i plugin isolati)
add_library (CrashOnProcessPlugin MODULE plugins/TestGainPlugin.cpp)
target_link_libraries (CrashOnProcessPlugin PRIVATE clap)
target_compile_definitions (CrashOnProcessPlugin PRIVATE SONORA_TEST_CRASH_ON_PROCESS=1)
set_target_properties (CrashOnProcessPlugin PROPERTIES PREFIX "" SUFFIX ".clap"
                       CXX_VISIBILITY_PRESET hidden
                       LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/clap-plugins")

# Variante che si blocca o fa una pausa mentre suona (in una cartella sua: quella sopra
# e' il caso di prova della scansione, con un numero preciso di plugin)
add_library (SlowProcessPlugin MODULE plugins/TestGainPlugin.cpp)
target_link_libraries (SlowProcessPlugin PRIVATE clap)
target_compile_definitions (SlowProcessPlugin PRIVATE SONORA_TEST_SLOW_PROCESS=1)
set_target_properties (SlowProcessPlugin PROPERTIES PREFIX "" SUFFIX ".clap"
                       CXX_VISIBILITY_PRESET hidden
                       LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/clap-plugins-lenti")

# Variante che chiede all'host di riavviarla mentre suona
add_library (RestartPlugin MODULE plugins/TestGainPlugin.cpp)
target_link_libraries (RestartPlugin PRIVATE clap)
target_compile_definitions (RestartPlugin PRIVATE SONORA_TEST_RESTART=1)
set_target_properties (RestartPlugin PROPERTIES PREFIX "" SUFFIX ".clap"
                       CXX_VISIBILITY_PRESET hidden
                       LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/clap-plugins-lenti")

# Modulo VST3 che lascia un thread al lavoro dopo essere stato chiuso, nella cartella che JUCE si
# aspetta su Linux: altrove il test non c'e'
add_library (LingeringModule MODULE plugins/LingeringModule.cpp)
set_target_properties (LingeringModule PROPERTIES PREFIX "" SUFFIX ".so" CXX_VISIBILITY_PRESET hidden
                       LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/LingeringModule.vst3/Contents/${CMAKE_SYSTEM_PROCESSOR}-linux")

juce_add_console_app (SonoraHostTests PRODUCT_NAME "SonoraHostTests")
target_sources (SonoraHostTests PRIVATE HostTests.cpp SandboxTests.cpp ${SONORA_HOST_SOURCES_ABS})
sonora_configure_target (SonoraHostTests)
target_link_libraries (SonoraHostTests PRIVATE juce::juce_audio_processors juce::juce_audio_utils)
target_compile_definitions (SonoraHostTests PRIVATE
    JUCE_UNIT_TESTS=1
    SONORA_TEST_GAIN_PLUGIN="$<TARGET_FILE:TestGainPlugin>"
    SONORA_TEST_CRASH_PLUGIN="$<TARGET_FILE:CrashingPlugin>"
    SONORA_TEST_PROCESS_CRASH_PLUGIN="$<TARGET_FILE:CrashOnProcessPlugin>"
    SONORA_TEST_SLOW_PLUGIN="$<TARGET_FILE:SlowProcessPlugin>"
    SONORA_TEST_RESTART_PLUGIN="$<TARGET_FILE:RestartPlugin>"
    SONORA_TEST_LINGERING_MODULE="$<TARGET_FILE:LingeringModule>"
    SONORA_SCANNER_PATH="$<TARGET_FILE:sonora-plugin-scanner>")
add_dependencies (SonoraHostTests TestGainPlugin CrashingPlugin CrashOnProcessPlugin SlowProcessPlugin RestartPlugin LingeringModule sonora-plugin-scanner)

add_test (NAME SonoraHostTests COMMAND SonoraHostTests)

# Test di integrazione con Tracktion Engine
juce_add_console_app (SonoraEngineTests PRODUCT_NAME "SonoraEngineTests" NEEDS_CURL TRUE)
target_sources (SonoraEngineTests PRIVATE EngineTests.cpp SessionTests.cpp NotesTests.cpp ArrangementTests.cpp RecordingTests.cpp CaptureTests.cpp AutomationTests.cpp ExportTests.cpp FreezeTests.cpp WarpTests.cpp RackTests.cpp SamplerTests.cpp SidechainTests.cpp GroupTests.cpp ChainTests.cpp LooperTests.cpp NamesTests.cpp SandboxEngineTests.cpp ProjectFileTests.cpp RecoveryTests.cpp DiagnosticsTests.cpp ReferenceTests.cpp MidiMapTests.cpp MidiInputTests.cpp FakeAlsaSeq.cpp FakeAlsaSeq.h ${SONORA_SESSION_SOURCES_ABS} ${SONORA_HOST_SOURCES_ABS})
sonora_configure_target (SonoraEngineTests)
target_link_libraries (SonoraEngineTests PRIVATE
    ondaria-nam
    juce::juce_cryptography
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils)
target_compile_definitions (SonoraEngineTests PRIVATE
    SONORA_MANUAL_FOLDER="${CMAKE_SOURCE_DIR}/resources/manuale"
    SONORA_NAM_EXAMPLES="${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore/example_models"
    JUCE_UNIT_TESTS=1
    SONORA_TEST_GAIN_PLUGIN="$<TARGET_FILE:TestGainPlugin>"
    SONORA_TEST_CRASH_PLUGIN="$<TARGET_FILE:CrashingPlugin>"
    SONORA_TEST_PROCESS_CRASH_PLUGIN="$<TARGET_FILE:CrashOnProcessPlugin>"
    SONORA_TEST_SLOW_PLUGIN="$<TARGET_FILE:SlowProcessPlugin>"
    SONORA_SCANNER_PATH="$<TARGET_FILE:sonora-plugin-scanner>")
add_dependencies (SonoraEngineTests TestGainPlugin CrashingPlugin CrashOnProcessPlugin SlowProcessPlugin sonora-plugin-scanner)

# Device di Ondaria
target_sources (SonoraEngineTests PRIVATE AmpTests.cpp DeviceTests.cpp GuitarLooperTests.cpp GuitarRecordingTests.cpp GuitarRigTests.cpp NamTests.cpp PluginInstallTests.cpp PresetTests.cpp TabletLinkTests.cpp ManualTests.cpp UpdaterTests.cpp Tone3000Tests.cpp AudioInputTests.cpp ${SONORA_DEVICE_SOURCES_ABS})

add_test (NAME SonoraEngineTests COMMAND SonoraEngineTests)
