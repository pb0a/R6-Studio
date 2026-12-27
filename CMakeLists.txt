cmake_minimum_required(VERSION 3.21)

# The version people see. Raise it when the app gets something new. VERSION below is an internal
# number: it rises with every release, because the updater only installs higher numbers.
set(R6_SHOWN_VERSION "1.1")
string(TIMESTAMP R6_BUILD_DATE "%Y-%m-%d")

project(R6Studio
    VERSION 1.6.3
    DESCRIPTION "R6 STUDIO - Rainbow Six Siege configuration and sensitivity utility"
    LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Svg Concurrent Network Test)
qt_standard_project_setup()

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

add_compile_definitions(
    R6_VERSION="${PROJECT_VERSION}"
    R6_SHOWN_VERSION="${R6_SHOWN_VERSION}"
    QT_DISABLE_DEPRECATED_UP_TO=0x060000
    UNICODE _UNICODE)

# ---------------------------------------------------------------------------
# r6core: all non-UI logic (INI engine, discovery, backups, apply transactions,
# sensitivity maths, presets, pro database, themes, settings). Unit tested.
# ---------------------------------------------------------------------------
add_library(r6core STATIC
    src/core/utilities/Paths.h            src/core/utilities/Paths.cpp
    src/core/utilities/FileUtil.h         src/core/utilities/FileUtil.cpp
    src/core/ini/IniDocument.h            src/core/ini/IniDocument.cpp
    src/core/ini/SiegeKeys.h              src/core/ini/SiegeKeys.cpp
    src/core/ini/ScreenSettings.h         src/core/ini/ScreenSettings.cpp
    src/core/ini/IniValidator.h           src/core/ini/IniValidator.cpp
    src/core/ini/IniDiff.h                src/core/ini/IniDiff.cpp
    src/core/ini/ApplyEngine.h            src/core/ini/ApplyEngine.cpp
    src/core/backup/BackupManager.h       src/core/backup/BackupManager.cpp
    src/core/backup/LastChange.h          src/core/backup/LastChange.cpp
    src/core/file_manager/ConfigDiscovery.h src/core/file_manager/ConfigDiscovery.cpp
    src/core/file_manager/GameDetector.h  src/core/file_manager/GameDetector.cpp
    src/core/sensitivity/SensitivityProfile.h src/core/sensitivity/SensitivityProfile.cpp
    src/core/sensitivity/SensitivityMath.h src/core/sensitivity/SensitivityMath.cpp
    src/core/sensitivity/SensitivityGenerator.h src/core/sensitivity/SensitivityGenerator.cpp
    src/core/multiplier/MultiplierCalculator.h src/core/multiplier/MultiplierCalculator.cpp
    src/core/pro_settings/ProDatabase.h   src/core/pro_settings/ProDatabase.cpp
    src/core/presets/PresetStore.h        src/core/presets/PresetStore.cpp
    src/core/presets/PresetImporter.h     src/core/presets/PresetImporter.cpp
    src/core/appearance/Theme.h           src/core/appearance/Theme.cpp
    src/core/appearance/StyleSheet.h      src/core/appearance/StyleSheet.cpp
    src/core/settings/AppSettings.h       src/core/settings/AppSettings.cpp
)
target_include_directories(r6core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(r6core PUBLIC Qt6::Core Qt6::Gui)
if(WIN32)
    target_link_libraries(r6core PUBLIC advapi32 shell32 ole32 uuid)
endif()

# ---------------------------------------------------------------------------
# r6online: optional online features (sign-in, community presets, library sync).
# Separate from r6core so the offline core never links networking code.
# Built-in server address (never a secret): -DR6_DEFAULT_API_URL=https://api.example.com
# ---------------------------------------------------------------------------
set(R6_DEFAULT_API_URL "" CACHE STRING "R6 STUDIO platform API address built into the app (empty = user sets it)")
add_library(r6online STATIC
    src/core/online/OnlineFormat.h        src/core/online/OnlineFormat.cpp
    src/core/online/CredentialStore.h     src/core/online/CredentialStore.cpp
    src/core/online/LoopbackReceiver.h    src/core/online/LoopbackReceiver.cpp
    src/core/online/OnlineSession.h       src/core/online/OnlineSession.cpp
    src/core/online/LibrarySync.h         src/core/online/LibrarySync.cpp
    src/core/online/CommunityClient.h     src/core/online/CommunityClient.cpp
    src/core/online/AccountNames.h        src/core/online/AccountNames.cpp
    src/core/online/AppClient.h           src/core/online/AppClient.cpp
    src/core/online/Updates.h             src/core/online/Updates.cpp
)
target_link_libraries(r6online PUBLIC r6core Qt6::Network)
set_source_files_properties(src/core/online/Updates.cpp PROPERTIES COMPILE_DEFINITIONS "R6_BUILD_DATE=\"${R6_BUILD_DATE}\"") # only here: it changes daily
# Release-signing public keys (not secret; from `r6sign pubkey`). Empty = this build cannot install updates.
set(R6_UPDATE_PUBLIC_KEYS "" CACHE STRING "Trusted update signing keys, base64, separated by commas")
# Where updates come from (never a secret). Separate from R6_DEFAULT_API_URL, so updates work without showing Community.
set(R6_UPDATE_URL "" CACHE STRING "Update server address built into the app (empty = the Community server, if any)")
target_compile_definitions(r6online PUBLIC R6_DEFAULT_API_URL="${R6_DEFAULT_API_URL}" R6_UPDATE_URL="${R6_UPDATE_URL}" R6_UPDATE_PUBLIC_KEYS="${R6_UPDATE_PUBLIC_KEYS}")
target_include_directories(r6online PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/launcher)
if(WIN32)
    target_link_libraries(r6online PUBLIC advapi32 bcrypt) # Credential Manager, CNG signature checks
endif()
# ---------------------------------------------------------------------------
# R6 STUDIO desktop application (Qt Widgets)
# ---------------------------------------------------------------------------
qt_add_executable(R6Studio WIN32
    src/main.cpp
    src/app/AppContext.h                  src/app/AppContext.cpp
    src/app/SplashScreen.h                src/app/SplashScreen.cpp
    src/app/WindowsIntegration.h          src/app/WindowsIntegration.cpp
    src/app/Profiling.h                   src/app/Profiling.cpp
    src/ui/MainWindow.h                   src/ui/MainWindow.cpp
    src/ui/MainWindowBenchmark.cpp
    src/ui/theme/ThemeManager.h           src/ui/theme/ThemeManager.cpp
    src/ui/theme/Icons.h                  src/ui/theme/Icons.cpp
    src/ui/widgets/Widgets.h              src/ui/widgets/Widgets.cpp
    src/ui/widgets/BottomNavBar.h         src/ui/widgets/BottomNavBar.cpp
    src/ui/widgets/Figures.h              src/ui/widgets/Figures.cpp
    src/ui/widgets/AnimatedStack.h        src/ui/widgets/AnimatedStack.cpp
    src/ui/widgets/Toast.h                src/ui/widgets/Toast.cpp
    src/ui/widgets/FlowLayout.h           src/ui/widgets/FlowLayout.cpp
    src/ui/widgets/BackgroundWidget.h     src/ui/widgets/BackgroundWidget.cpp
    src/ui/widgets/IniHighlighter.h       src/ui/widgets/IniHighlighter.cpp
    src/ui/dialogs/Dialogs.h              src/ui/dialogs/Dialogs.cpp
    src/ui/dialogs/GameFolderDialog.h     src/ui/dialogs/GameFolderDialog.cpp
    src/ui/dialogs/ApplyDialog.h          src/ui/dialogs/ApplyDialog.cpp
    src/ui/dialogs/ScreenDialog.h         src/ui/dialogs/ScreenDialog.cpp
    src/ui/dialogs/PresetEditorDialog.h   src/ui/dialogs/PresetEditorDialog.cpp
    src/ui/dialogs/PlayerDetailDialog.h   src/ui/dialogs/PlayerDetailDialog.cpp
    src/ui/dashboard/HomePage.h           src/ui/dashboard/HomePage.cpp
    src/ui/ini_manager/IniManagerPage.h   src/ui/ini_manager/IniManagerPage.cpp
    src/ui/ini_manager/IniEditorView.h    src/ui/ini_manager/IniEditorView.cpp
    src/ui/ini_manager/IniCompareView.h   src/ui/ini_manager/IniCompareView.cpp
    src/ui/ini_manager/BackupsView.h      src/ui/ini_manager/BackupsView.cpp
    src/ui/sensitivity/SensitivityPage.h  src/ui/sensitivity/SensitivityPage.cpp
    src/ui/sensitivity/MultiplierView.h   src/ui/sensitivity/MultiplierView.cpp
    src/ui/pro_settings/ProSettingsPage.h src/ui/pro_settings/ProSettingsPage.cpp
    src/ui/presets/PresetsPage.h          src/ui/presets/PresetsPage.cpp
    src/ui/appearance/AppearancePage.h    src/ui/appearance/AppearancePage.cpp
    src/ui/settings/SettingsPage.h        src/ui/settings/SettingsPage.cpp
    src/ui/updates/UpdatesPage.h          src/ui/updates/UpdatesPage.cpp
    src/ui/about/AboutPage.h              src/ui/about/AboutPage.cpp
    src/ui/community/FeedPage.h           src/ui/community/FeedPage.cpp
    src/ui/community/CommunityPage.h      src/ui/community/CommunityPage.cpp
    src/ui/buys/BuysPage.h                src/ui/buys/BuysPage.cpp
)

# Windows resources (application icon + version info). GNU windres does not quote
# paths containing spaces when it runs the preprocessor, so compile the .rc from
# inside its own folder using relative paths and link the resulting object.
if(WIN32)
    if(MSVC)
        target_sources(R6Studio PRIVATE resources/app.rc)
    else()
        set(R6_RC_OBJ ${CMAKE_CURRENT_BINARY_DIR}/app_rc.obj)
        add_custom_command(
            OUTPUT ${R6_RC_OBJ}
            COMMAND ${CMAKE_RC_COMPILER} -O coff -i app.rc -o ${R6_RC_OBJ}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/resources
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico
            COMMENT "Compiling Windows resources (icon, version info)"
            VERBATIM)
        target_sources(R6Studio PRIVATE ${R6_RC_OBJ})
    endif()
endif()
qt_add_resources(R6Studio "r6assets"
    PREFIX "/"
    FILES
        assets/icons/app_icon.png
        assets/icons/app/16.png
        assets/icons/app/20.png
        assets/icons/app/24.png
        assets/icons/app/32.png
        assets/icons/app/40.png
        assets/icons/app/48.png
        assets/icons/app/64.png
        data/pro_players/pro_players.json
        assets/fonts/SofiaSansR6-Regular.ttf
        assets/fonts/SofiaSansR6-Medium.ttf
        assets/fonts/SofiaSansR6-SemiBold.ttf
        assets/fonts/SofiaSansR6-Bold.ttf
        assets/fonts/SofiaSansR6-ExtraBold.ttf
        assets/fonts/SofiaSansR6Condensed-Bold.ttf
        assets/fonts/SofiaSansR6Condensed-ExtraBold.ttf
)
target_link_libraries(R6Studio PRIVATE r6core r6online Qt6::Widgets Qt6::Svg Qt6::Concurrent)
if(WIN32)
    target_link_libraries(R6Studio PRIVATE dwmapi psapi)
endif()
set_target_properties(R6Studio PROPERTIES OUTPUT_NAME "R6Studio")

# Ship the editable pro-player database next to the executable so new players
# can be added without rebuilding (data/pro_players/*.json is merged at runtime).
add_custom_command(TARGET R6Studio POST_BUILD
    # Start empty, so that a file taken out of data/ never stays in the app.
    COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_FILE_DIR:R6Studio>/data
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:R6Studio>/data/pro_players
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/data/pro_players/pro_players.json
            $<TARGET_FILE_DIR:R6Studio>/data/pro_players/pro_players.json
    # Creators and recommended configurations (folder based: add files, no code changes).
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/data/creators $<TARGET_FILE_DIR:R6Studio>/data/creators
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/data/recommended $<TARGET_FILE_DIR:R6Studio>/data/recommended)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
enable_testing()
qt_add_executable(r6studio_tests tests/test_main.cpp)
target_link_libraries(r6studio_tests PRIVATE r6core Qt6::Test)
target_compile_definitions(r6studio_tests PRIVATE
    R6_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(r6studio_tests PROPERTIES WIN32_EXECUTABLE OFF)
add_test(NAME r6studio_tests COMMAND r6studio_tests)

qt_add_executable(r6online_tests tests/test_online.cpp)
target_link_libraries(r6online_tests PRIVATE r6online Qt6::Test bcrypt)
target_include_directories(r6online_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/launcher)
set_target_properties(r6online_tests PROPERTIES WIN32_EXECUTABLE OFF)
add_test(NAME r6online_tests COMMAND r6online_tests)