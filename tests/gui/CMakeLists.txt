#  Copyright (C) 2011 Felix Geyer <debfx@fobos.de>
#
#  This program is free software: you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation, either version 2 or (at your option)
#  version 3 of the License.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program.  If not, see <http://www.gnu.org/licenses/>.

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/..)

add_unit_test(NAME testgui SOURCES TestGui.cpp ../util/TemporaryFile.cpp ../mock/MockRemoteProcess.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testguipixmaps SOURCES TestGuiPixmaps.cpp LIBS ${TEST_LIBRARIES})
# Qafl: new-vault security defaults must stay identical to upstream (DESIGN.md section 15).
add_unit_test(NAME testqaflnewvaultdefaults SOURCES TestQaflNewVaultDefaults.cpp ../util/TemporaryFile.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testqafldefaults SOURCES TestQaflDefaults.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: new-install defaults (Balanced density) keep existing users' settings
# Qafl: motion engine (DESIGN.md section 14).
add_unit_test(NAME testqaflmotion SOURCES TestQaflMotion.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testqaflrows SOURCES TestQaflRows.cpp LIBS ${TEST_LIBRARIES})
# Qafl: the door, how it opens and what must not move (DESIGN.md section 14).
add_unit_test(NAME testqafldoor SOURCES TestQaflDoor.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testqaflperf SOURCES TestQaflPerf.cpp ../util/QaflBenchVault.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: measure Qafl interaction latency
set_tests_properties(testqaflperf PROPERTIES RUN_SERIAL TRUE) # QAFL-HOOK: isolate timing and native focus
add_unit_test(NAME testqaflunlockperf SOURCES TestQaflUnlockPerf.cpp LIBS ${TEST_LIBRARIES} Qt6::Concurrent) # QAFL-HOOK: async unlock & performance regression tests
# Qafl: icon theme (DESIGN.md section 6).
add_unit_test(NAME testqaflicons SOURCES TestQaflIcons.cpp LIBS ${TEST_LIBRARIES})
# Qafl: the real logo everywhere, small version at 16 to 24 px, never a typed letter.
add_unit_test(NAME testqafllogo SOURCES TestQaflLogo.cpp LIBS ${TEST_LIBRARIES})
target_compile_definitions(testqafllogo PRIVATE QAFL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(KPXC_FEATURE_NETWORK)
    add_unit_test(NAME testqaflsitelogos SOURCES TestQaflSiteLogos.cpp LIBS ${TEST_LIBRARIES})
    add_unit_test(NAME testqaflupdater SOURCES TestQaflUpdater.cpp LIBS ${TEST_LIBRARIES} Qt6::Network) # QAFL-HOOK: SHA-256 verified auto-updater tests
endif()
if(WIN32)
    add_unit_test(NAME testqaflwindowshello SOURCES TestQaflWindowsHello.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: DPAPI session-bound Windows Hello & preset tests
endif()
add_unit_test(NAME testqafllayout SOURCES TestQaflLayout.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Qafl layout test
add_dependencies(testqafllayout translations) # QAFL-HOOK: exercise installed UI languages in layout tests
add_unit_test(NAME testqafltypecards SOURCES TestQaflTypeCards.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Qafl type-aware visual cards test
# The shell tests retain MainWindow fixtures until QtTest exits. Run each case
# in a fresh process so native Qt theme changes and deferred UI callbacks do not
# visit all the hidden windows retained by prior cases. QtTest still runs all
# data rows for each case. Discover new test slots from the fixture.
set(qafl_shell_source "${CMAKE_CURRENT_SOURCE_DIR}/TestQaflShell.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${qafl_shell_source}")
file(STRINGS "${qafl_shell_source}" qafl_shell_declarations
     REGEX "^    void test[A-Za-z0-9_]+[(][)]")
set(qafl_shell_cases "")
foreach(declaration IN LISTS qafl_shell_declarations)
    string(REGEX MATCH "test[A-Za-z0-9_]+" testcase "${declaration}")
    if(NOT testcase MATCHES "_data$")
        list(APPEND qafl_shell_cases "${testcase}")
    endif()
endforeach()
if(NOT qafl_shell_cases)
    message(FATAL_ERROR "Qafl shell cases were not discovered")
endif()
list(POP_FRONT qafl_shell_cases first_qafl_shell_case)
add_unit_test(NAME testqaflshell SOURCES TestQaflShell.cpp LIBS ${TEST_LIBRARIES} ARGS "${first_qafl_shell_case}")
set_tests_properties(testqaflshell PROPERTIES TIMEOUT 240)
foreach(testcase IN LISTS qafl_shell_cases)
    set(shell_test "testqaflshell-${testcase}")
    add_test(NAME "${shell_test}" COMMAND testqaflshell
             -o "${CMAKE_BINARY_DIR}/Testing/Temporary/qtest/${shell_test}.txt,txt" -o -,txt "${testcase}")
    set(shell_config_dir "${CMAKE_BINARY_DIR}/Testing/Temporary/qafl-config/${shell_test}")
    set_tests_properties("${shell_test}" PROPERTIES TIMEOUT 240 ENVIRONMENT
        "LANG=en_US.UTF-8;QAFL_NO_MOTION=1;KPXC_CONFIG=${shell_config_dir}/roaming/keepassxc.ini;KPXC_CONFIG_LOCAL=${shell_config_dir}/local/keepassxc.ini")
endforeach()
add_dependencies(testqaflshell translations) # QAFL-HOOK: exercise Arabic shell translations
add_unit_test(NAME testqafltype SOURCES TestQaflType.cpp LIBS ${TEST_LIBRARIES})
target_compile_definitions(testqafltype PRIVATE QAFL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_unit_test(NAME testqaflitemheader SOURCES TestQaflItemHeader.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: item header and field card details from the December 2026 audit
target_compile_definitions(testqaflitemheader PRIVATE QAFL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_unit_test(NAME testqaflcommandpalette SOURCES TestQaflCommandPalette.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Qafl quick search test
add_dependencies(testqaflcommandpalette translations) # QAFL-HOOK: exercise Arabic palette translations
add_unit_test(NAME testqaflquickaccess SOURCES TestQaflQuickAccess.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Ctrl+Shift+Space quick access test
add_unit_test(NAME testqaflwelcome SOURCES TestQaflWelcome.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test Qafl onboarding
add_unit_test(NAME testqaflnewvault SOURCES TestQaflNewVault.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl new-vault steps
add_dependencies(testqaflnewvault translations) # QAFL-HOOK: exercise Arabic new-vault translations
add_unit_test(NAME testqaflemergencysheet SOURCES TestQaflEmergencySheet.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl emergency sheet
add_dependencies(testqaflemergencysheet translations) # QAFL-HOOK: exercise Arabic emergency sheet translations
add_unit_test(NAME testqaflwatchtower SOURCES TestQaflWatchtower.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl Watchtower page
add_dependencies(testqaflwatchtower translations) # QAFL-HOOK: exercise Arabic Watchtower translations
add_unit_test(NAME testqaflpolish SOURCES TestQaflPolish.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: small visual bugs from the December 2026 desktop audit
add_unit_test(NAME testqaflsafetysummary SOURCES TestQaflSafetySummary.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl account safety summary
add_dependencies(testqaflsafetysummary translations) # QAFL-HOOK: exercise Arabic safety summary translations
add_unit_test(NAME testqafldialogs SOURCES TestQaflDialogs.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test Qafl generator and settings
add_dependencies(testqafldialogs translations) # QAFL-HOOK: exercise Arabic dialog translations
add_unit_test(NAME testqaflmessagebox SOURCES TestQaflMessageBox.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: standard message box button texts
add_dependencies(testqaflwelcome translations) # QAFL-HOOK: exercise Arabic onboarding translations
add_unit_test(NAME testqaflbrand SOURCES TestQaflBrand.cpp LIBS ${TEST_LIBRARIES})
target_compile_definitions(testqaflbrand PRIVATE QAFL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_dependencies(testqaflbrand translations)
add_unit_test(NAME testqaflmenus SOURCES TestQaflMenus.cpp LIBS ${TEST_LIBRARIES})
add_dependencies(testqaflmenus translations)
add_unit_test(NAME testqaflcockpit SOURCES TestQaflCockpit.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test Qafl credential cockpit
add_dependencies(testqaflcockpit translations)
add_unit_test(NAME testqafllivetheme SOURCES TestQaflLiveTheme.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: pixel-verify live theme switching across mixed panes
add_dependencies(testqafllivetheme translations)
add_unit_test(NAME testqaflthemeswitch SOURCES TestQaflThemeSwitch.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Light/Dark/Match Windows round trips repaint the whole window chrome
add_unit_test(NAME testqaflpixels SOURCES TestQaflPixels.cpp ../util/QaflBenchVault.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: golden pixel regression + 125% zoom growth
target_compile_definitions(testqaflpixels PRIVATE QAFL_GOLDEN_DIR="${CMAKE_BINARY_DIR}/qafl-golden")
add_dependencies(testqaflpixels translations)
set_tests_properties(testqaflpixels PROPERTIES RUN_SERIAL TRUE TIMEOUT 900 ENVIRONMENT "QAFL_NO_MOTION=1")

file(GLOB_RECURSE ATTACHMENTS_TEST_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/attachments/*.cpp)
add_unit_test(NAME testguiattachments SOURCES ${ATTACHMENTS_TEST_SOURCES} LIBS ${TEST_LIBRARIES})
include_directories(testguiattachments PRIVATE ${PROJECT_SOURCE_DIR}/src/gui/entry)

if(KPXC_FEATURE_BROWSER)
    add_unit_test(NAME testguibrowser SOURCES TestGuiBrowser.cpp ../util/TemporaryFile.cpp LIBS ${TEST_LIBRARIES})
    add_unit_test(NAME testqaflenrolltotp SOURCES TestQaflEnrollTotp.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: browser TOTP enrollment tests
    add_dependencies(testqaflenrolltotp translations)
    add_unit_test(NAME testqaflbrowserhub SOURCES TestQaflBrowserHub.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Browser & passkeys hub + QR 2FA tests
    add_dependencies(testqaflbrowserhub translations)
endif()

if(KPXC_FEATURE_FDOSECRETS)
    add_unit_test(NAME testguifdosecrets
                  SOURCES TestGuiFdoSecrets.cpp ../util/TemporaryFile.cpp ../util/FdoSecretsProxy.cpp
                  LIBS ${TEST_LIBRARIES}
                  LAUNCHER dbus-run-session --config-file ${CMAKE_CURRENT_SOURCE_DIR}/../data/dbus/session.conf -- sh -c "exec ./$0")
endif()
add_unit_test(NAME testqaflitemview SOURCES TestQaflItemView.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: item view hides empty fields, clean website link, compact sync status

# Qafl: Settings audit. Changes every setting and checks it is kept after closing Settings and after a restart.
add_unit_test(NAME testqaflsettingsaudit SOURCES TestQaflSettingsAudit.cpp LIBS ${TEST_LIBRARIES})

# Qafl: every small window and question, for their shape and their pictures.
add_unit_test(NAME testqaflwindows SOURCES TestQaflWindows.cpp LIBS ${TEST_LIBRARIES})

# Qafl: a folder in its own small window.
add_unit_test(NAME testqaflfolder SOURCES TestQaflFolder.cpp LIBS ${TEST_LIBRARIES})

# Qafl: a pasted message sorted into fields.
add_unit_test(NAME testqaflpaste SOURCES TestQaflPaste.cpp LIBS ${TEST_LIBRARIES})

# Qafl: taking a delete back.
add_unit_test(NAME testqaflundo SOURCES TestQaflUndo.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testqafldoortrouble SOURCES TestQaflDoorTrouble.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: a vault whose file is away or damaged

# Qafl: design capture tool for the desktop audits. Skips unless QAFL_SCREENS_OUT is set.
add_unit_test(NAME testqaflscreens SOURCES TestQaflScreens.cpp LIBS ${TEST_LIBRARIES})
