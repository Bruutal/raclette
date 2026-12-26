cmake_minimum_required(VERSION 3.22)

# ---------------------------------------------------------------------------
# Options de plateforme (doivent être définies AVANT project())
# ---------------------------------------------------------------------------
# macOS : binaire universel Apple Silicon + Intel
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures macOS (binaire universel)")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Version minimale de macOS")

# Windows : runtime C++ statique, pour distribuer l'appli sans redistribuable VC++
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(Raclette VERSION 1.4.0)

# ---------------------------------------------------------------------------
# Identité de l'application : c'est ICI qu'on la renomme.
#   APP_NAME     nom affiché (titre de fenêtre, nom du .exe / .app, dossier de données)
#   APP_COMPANY  éditeur (affiché dans les propriétés du .exe, menu macOS)
#   APP_BUNDLE   identifiant unique inversé, sans espace ni accent (macOS : obligatoire)
#   APP_ICON     image PNG carrée (1024 x 1024 conseillé) ; ignorée si le fichier n'existe pas
# (« Raclette » ci-dessous, dans juce_add_gui_app, est le nom interne de la cible CMake ;
#  le nom affiché et le nom du .exe / .app viennent de APP_NAME.)
# ---------------------------------------------------------------------------
set(APP_NAME    "Raclette")
set(APP_COMPANY "Brutal")
set(APP_BUNDLE  "com.brutal.raclette")
set(APP_ICON    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icon.png")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ---------------------------------------------------------------------------
# Options du projet
# ---------------------------------------------------------------------------
option(RACLETTE_ENABLE_ASIO "Activer le support ASIO (Windows)" ON)
option(RACLETTE_BUILD_TESTS "Compiler les tests unitaires" ON)
set(ASIO_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/asiosdk" CACHE PATH "Dossier du SDK ASIO de Steinberg")

# ---------------------------------------------------------------------------
# JUCE
# Emplacement recommandé : libs/JUCE (sous-module git, voir README).
# Transition : à défaut, on utilise le JUCE fourni avec l'ancien sous-module
# Tracktion (libs/tracktion_engine/modules/juce), que vous avez déjà.
# ---------------------------------------------------------------------------
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE")

if(NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/tracktion_engine/modules/juce")
endif()

if(NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "JUCE introuvable.\n"
        "Lancez : git submodule add https://github.com/juce-framework/JUCE.git libs/JUCE (voir README.md)")
endif()

message(STATUS "Raclette : JUCE utilisé depuis ${JUCE_DIR}")
add_subdirectory("${JUCE_DIR}" juce)

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
if(APPLE)
    set(RACLETTE_HOST_AU TRUE)
else()
    set(RACLETTE_HOST_AU FALSE)
endif()

if(EXISTS "${APP_ICON}")
    set(APP_ICON_ARGS ICON_BIG "${APP_ICON}")   # JUCE en tire le .ico (Windows) et le .icns (macOS)
    # JUCE fabrique l'icône pendant la configuration, pas pendant la compilation : on demande
    # à CMake de se reconfigurer tout seul dès que l'image change.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${APP_ICON}")

    # Les icônes déjà générées (.ico / .icns) plus anciennes que l'image sont effacées, pour que
    # JUCE les refabrique.
    file(GLOB_RECURSE _old_icons
        "${CMAKE_CURRENT_BINARY_DIR}/Raclette_artefacts/JuceLibraryCode/*.ico"
        "${CMAKE_CURRENT_BINARY_DIR}/Raclette_artefacts/JuceLibraryCode/*.icns")
    foreach(_icon IN LISTS _old_icons)
        if("${APP_ICON}" IS_NEWER_THAN "${_icon}")
            file(REMOVE "${_icon}")
        endif()
    endforeach()
    message(STATUS "Raclette : icône ${APP_ICON}")
else()
    set(APP_ICON_ARGS "")
    message(STATUS "Raclette : pas d'icône (${APP_ICON} absent)")
endif()

juce_add_gui_app(Raclette
    PRODUCT_NAME                  "${APP_NAME}"
    COMPANY_NAME                  "${APP_COMPANY}"
    BUNDLE_ID                     "${APP_BUNDLE}"
    VERSION                       ${PROJECT_VERSION}
    PLUGINHOST_AU                 ${RACLETTE_HOST_AU}
    ${APP_ICON_ARGS}

    # macOS : accès aux entrées audio
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT    "${APP_NAME} utilise les entrées de votre interface audio."

    # macOS : hardened runtime (requis pour la notarisation).
    # disable-library-validation : sans lui, les plugins tiers signés par
    # d'autres éditeurs ne peuvent pas être chargés.
    # allow-jit / allow-unsigned-executable-memory : requis par certains plugins.
    HARDENED_RUNTIME_ENABLED      TRUE
    HARDENED_RUNTIME_OPTIONS
        com.apple.security.device.audio-input
        com.apple.security.cs.disable-library-validation
        com.apple.security.cs.allow-jit
        com.apple.security.cs.allow-unsigned-executable-memory)

set(RACLETTE_SOURCES
    Source/Main.cpp
    Source/App/AppInfo.h
    Source/App/Translation.h
    Source/App/Translation.cpp
    Source/App/CrashReport.h
    Source/App/CrashReport.cpp
    Source/App/AppEngine.h
    Source/App/AppEngine.cpp
    Source/Model/Identifiers.h
    Source/Model/MusicalTime.h
    Source/Model/Show.h
    Source/Model/Show.cpp
    Source/Model/BlueprintLibrary.h
    Source/Model/BlueprintLibrary.cpp
    Source/Model/LiveLayout.h
    Source/Model/LiveLayout.cpp
    Source/Engine/TransportLogic.h
    Source/Engine/Playback.h
    Source/Engine/OutputMeter.h
    Source/Engine/Metering.h
    Source/Engine/ShowGraph.h
    Source/Engine/ShowGraph.cpp
    Source/Engine/Nodes.h
    Source/Engine/Nodes.cpp
    Source/Engine/PluginNode.h
    Source/Engine/PluginNode.cpp
    Source/Engine/MidiControl.h
    Source/Engine/Recording.h
    Source/Engine/PluginScanner.h
    Source/Engine/Macros.h
    Source/Engine/SequencerModules.h
    Source/Engine/SequencerModules.cpp
    Source/Engine/MidiToolModules.h
    Source/Engine/MidiToolModules.cpp
    Source/Engine/SampleLauncher.h
    Source/Engine/MidiPorts.h
    Source/Engine/HardwareModules.h
    Source/Engine/SampleLauncher.cpp
    Source/Engine/Modules.h
    Source/Engine/Modules.cpp
    Source/Engine/AudioEngine.h
    Source/Engine/AudioEngine.cpp
    Source/Engine/ShowEngine.h
    Source/Engine/ShowEngine.cpp
    Source/UI/Strings.h
    Source/UI/Theme.h
    Source/UI/Theme.cpp
    Source/UI/Icons.h
    Source/UI/Icons.cpp
    Source/UI/WindowLayering.h
    Source/UI/WindowLayering.cpp
    Source/UI/Dialogs.h
    Source/UI/MainWindow.h
    Source/UI/MainComponent.h
    Source/UI/MainComponent.cpp
    Source/UI/TransportBar.h
    Source/UI/ClickSettingsView.h
    Source/UI/StatusBar.h
    Source/UI/ShowView.h
    Source/UI/ShowView.cpp
    Source/UI/TimelineView.h
    Source/UI/TimelineView.cpp
    Source/UI/MidiEditor.h
    Source/UI/MidiEditor.cpp
    Source/UI/MidiImport.h
    Source/UI/RackView.h
    Source/UI/RackView.cpp
    Source/UI/MidiLearnView.h
    Source/UI/ParametersView.h
    Source/UI/SnapshotsPanel.h
    Source/UI/PlaceholderView.h
    Source/UI/ConsoleView.h
    Source/UI/Commands.h
    Source/UI/ShortcutsView.h
    Source/UI/LiveView.h
    Source/UI/LiveWidgets.h
    Source/UI/LiveLayoutEditor.h
    Source/UI/LiveTextEditor.h
    Source/UI/LfoView.h
    Source/UI/BlueprintsView.h
    Source/UI/PreferencesView.h
    Source/UI/MacroEditor.h
    Source/UI/RecorderEditor.h
    Source/UI/SampleLauncherEditor.h
    Source/UI/SampleWaveEditor.h
    Source/UI/ParameterText.h
    Source/UI/NodeColours.h
    Source/UI/AudioSettingsView.h
    Source/UI/PluginsView.h)

# Ressources intégrées à l'exécutable : traductions de l'interface (texte français -> autre langue),
# police Inter (SIL OFL, Resources/Fonts/LICENSE-Inter.txt), icônes Lucide (ISC, Resources/Icons/LICENSE-Lucide.txt :
# un fichier .svg par icône, appelée par son nom, voir UI/Icons.h)
file(GLOB RACLETTE_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icons/*.svg")
juce_add_binary_data(RacletteData SOURCES
    ${RACLETTE_ICONS}
    Resources/Translations/en.txt
    Resources/Fonts/Inter-Regular.ttf
    Resources/Fonts/Inter-Medium.ttf
    Resources/Fonts/Inter-SemiBold.ttf
    Resources/Fonts/Inter-Bold.ttf
    Resources/Fonts/Inter-Italic.ttf
    Resources/Fonts/Inter-BoldItalic.ttf)

target_sources(Raclette PRIVATE ${RACLETTE_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${RACLETTE_SOURCES})
target_include_directories(Raclette PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")

target_compile_definitions(Raclette PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Raclette,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Raclette,JUCE_VERSION>"
    JUCE_PLUGINHOST_VST3=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(Raclette
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_cryptography     # MD5 : samples identiques (Sample launcher)
        RacletteData                # traductions, polices (BinaryData)
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

if(MSVC)
    # /bigobj : les modules JUCE produisent de gros fichiers objets
    # /utf-8  : les sources contiennent des accents
    target_compile_options(Raclette PRIVATE /bigobj /utf-8 /MP)
endif()

# ---------------------------------------------------------------------------
# ASIO (Windows)
# ---------------------------------------------------------------------------
if(WIN32 AND RACLETTE_ENABLE_ASIO)
    if(NOT EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
        message(FATAL_ERROR
            "SDK ASIO introuvable dans ${ASIO_SDK_DIR}.\n"
            "Téléchargez-le sur https://www.steinberg.net/developers/ et décompressez-le dans libs/asiosdk,\n"
            "ou passez -DASIO_SDK_DIR=<chemin>, ou désactivez avec -DRACLETTE_ENABLE_ASIO=OFF.")
    endif()
    target_compile_definitions(Raclette PRIVATE JUCE_ASIO=1)
    target_include_directories(Raclette PRIVATE "${ASIO_SDK_DIR}/common")
    message(STATUS "Raclette : ASIO activé (${ASIO_SDK_DIR})")
endif()

# ---------------------------------------------------------------------------
# Tests (C++ pur, sans JUCE : compilation en quelques secondes)
# ---------------------------------------------------------------------------
if(RACLETTE_BUILD_TESTS)
    enable_testing()
    add_executable(RacletteTests Tests/MusicalTimeTests.cpp)
    target_include_directories(RacletteTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    if(MSVC)
        target_compile_options(RacletteTests PRIVATE /utf-8)
    endif()
    add_test(NAME MusicalTime COMMAND RacletteTests)
endif()
