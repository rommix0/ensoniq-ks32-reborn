# The KS-32 JUCE app (Plan 7): Standalone and VST3, and on macOS an Audio Unit, around
# ens::app::Engine.
# JUCE is fetched into the build directory (<build>/_deps), never into the source tree.
enable_language(C)  # JUCE compiles C sources; the default builds stay C++ only
include(FetchContent)
FetchContent_Declare(juce
  GIT_REPOSITORY https://github.com/juce-framework/JUCE
  GIT_TAG 8.0.16-security  # ruling R6: the security release of 8.0.15
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)

set(ks32_formats Standalone VST3)
if(APPLE)
  list(APPEND ks32_formats AU)  # Audio Unit v2 (aumu Ks32 Kemu)
endif()

juce_add_plugin(KS32
  PRODUCT_NAME "KS-32"
  VERSION 0.8.0
  BUNDLE_ID com.ks32emulator.ks32
  COMPANY_NAME "KS-32 Emulator"
  PLUGIN_MANUFACTURER_CODE Kemu
  PLUGIN_CODE Ks32
  FORMATS ${ks32_formats}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/icon/KS-32.png"
  ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/icon/KS-32-32.png")

# JUCE makes the Mac icon from the two images above while configuring. Put the hand-made one in its
# place: it holds every size, with simpler art at 16, 32 and 64 px.
if(APPLE)
  get_target_property(ks32_icns KS32 JUCE_ICON_FILE)
  configure_file(icon/KS-32.icns "${ks32_icns}" COPYONLY)
endif()

target_sources(KS32 PRIVATE
  source/Processor.cpp source/PanelEditor.cpp source/AppSettings.cpp source/RomFolder.cpp source/MemoryFile.cpp
  source/SettingsPage.cpp)
target_compile_definitions(KS32 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(KS32
  PRIVATE ens_app juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# The linker signs only the executable. Sign the finished Audio Unit bundle too (ad hoc), so that its
# signature is valid; the VST3 gets this from JUCE.
if(APPLE)
  add_custom_command(TARGET KS32_AU POST_BUILD
    COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:KS32_AU>" VERBATIM)
endif()

# The checks that need JUCE but no window of their own: the ROM folder, the memory file and the
# processor's memory-file guards (dummy files only), and the built VST3 (and Audio Unit) loaded
# through JUCE's own hosts (ruling R8; needs the ROMs). The processor is compiled in as a plain class (no wrapper).
juce_add_console_app(KS32_AppTests PRODUCT_NAME "KS32_AppTests" VERSION 0.8.0)
target_sources(KS32_AppTests PRIVATE
  tests/app_tests.cpp source/RomFolder.cpp source/MemoryFile.cpp source/AppSettings.cpp
  source/Processor.cpp source/PanelEditor.cpp source/SettingsPage.cpp)
target_compile_definitions(KS32_AppTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1
  JucePlugin_Name="KS-32" JucePlugin_Build_Standalone=0
  KS32_ROM_DIR="${ENS_ROM_DIR}"
  KS32_VST3_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:KS32_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
add_dependencies(KS32_AppTests KS32_VST3)
if(APPLE)
  target_sources(KS32_AppTests PRIVATE tests/au_register.cpp)
  target_compile_definitions(KS32_AppTests PRIVATE JUCE_PLUGINHOST_AU=1
    KS32_AU_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:KS32_AU,JUCE_PLUGIN_ARTEFACT_FILE>>")
  add_dependencies(KS32_AppTests KS32_AU)
endif()
target_link_libraries(KS32_AppTests
  PRIVATE ens_app juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
add_test(NAME app_tests COMMAND KS32_AppTests)
