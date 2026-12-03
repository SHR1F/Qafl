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
# Qafl: motion engine (DESIGN.md section 14).
add_unit_test(NAME testqaflmotion SOURCES TestQaflMotion.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testqaflperf SOURCES TestQaflPerf.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: measure Qafl interaction latency
set_tests_properties(testqaflperf PROPERTIES RUN_SERIAL TRUE) # QAFL-HOOK: isolate timing and native focus
# Qafl: icon theme (DESIGN.md section 6).
add_unit_test(NAME testqaflicons SOURCES TestQaflIcons.cpp LIBS ${TEST_LIBRARIES})
add_unit_test(NAME testqafllayout SOURCES TestQaflLayout.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Qafl layout test
add_dependencies(testqafllayout translations) # QAFL-HOOK: exercise installed UI languages in layout tests
# The native shortcut overlay switches appearance and keyboard layouts. Run it
# in a fresh process instead of sharing the retained hidden MainWindow fixtures.
# Discover the other cases from the source so newly added tests still run.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/TestQaflShell.cpp" qafl_shell_declarations
     REGEX "^    void test[A-Za-z0-9_]+[(][)]")
set(qafl_shell_cases "")
foreach(declaration IN LISTS qafl_shell_declarations)
    string(REGEX MATCH "test[A-Za-z0-9_]+" testcase "${declaration}")
    if(NOT testcase MATCHES "_data$" AND NOT testcase STREQUAL "testKeyboardShortcutsOverlay")
        list(APPEND qafl_shell_cases "${testcase}")
    endif()
endforeach()
if(NOT qafl_shell_cases)
    message(FATAL_ERROR "Qafl shell cases were not discovered")
endif()
add_unit_test(NAME testqaflshell SOURCES TestQaflShell.cpp LIBS ${TEST_LIBRARIES} ARGS ${qafl_shell_cases})
add_test(NAME testqaflshell-shortcuts COMMAND testqaflshell testKeyboardShortcutsOverlay)
get_property(qafl_shell_test_env TEST testqaflshell PROPERTY ENVIRONMENT)
set_tests_properties(testqaflshell-shortcuts PROPERTIES ENVIRONMENT "${qafl_shell_test_env}")
add_dependencies(testqaflshell translations) # QAFL-HOOK: exercise Arabic shell translations
add_unit_test(NAME testqafltype SOURCES TestQaflType.cpp LIBS ${TEST_LIBRARIES})
target_compile_definitions(testqafltype PRIVATE QAFL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_unit_test(NAME testqaflcommandpalette SOURCES TestQaflCommandPalette.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: Qafl quick search test
add_dependencies(testqaflcommandpalette translations) # QAFL-HOOK: exercise Arabic palette translations
add_unit_test(NAME testqaflwelcome SOURCES TestQaflWelcome.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test Qafl onboarding
add_unit_test(NAME testqaflnewvault SOURCES TestQaflNewVault.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl new-vault steps
add_dependencies(testqaflnewvault translations) # QAFL-HOOK: exercise Arabic new-vault translations
add_unit_test(NAME testqaflemergencysheet SOURCES TestQaflEmergencySheet.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl emergency sheet
add_dependencies(testqaflemergencysheet translations) # QAFL-HOOK: exercise Arabic emergency sheet translations
add_unit_test(NAME testqaflwatchtower SOURCES TestQaflWatchtower.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl Watchtower page
add_dependencies(testqaflwatchtower translations) # QAFL-HOOK: exercise Arabic Watchtower translations
add_unit_test(NAME testqaflsafetysummary SOURCES TestQaflSafetySummary.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test the Qafl account safety summary
add_dependencies(testqaflsafetysummary translations) # QAFL-HOOK: exercise Arabic safety summary translations
add_unit_test(NAME testqafldialogs SOURCES TestQaflDialogs.cpp LIBS ${TEST_LIBRARIES}) # QAFL-HOOK: test Qafl generator and settings
add_dependencies(testqafldialogs translations) # QAFL-HOOK: exercise Arabic dialog translations
add_dependencies(testqaflwelcome translations) # QAFL-HOOK: exercise Arabic onboarding translations
add_unit_test(NAME testqaflbrand SOURCES TestQaflBrand.cpp LIBS ${TEST_LIBRARIES})
target_compile_definitions(testqaflbrand PRIVATE QAFL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_dependencies(testqaflbrand translations)
add_unit_test(NAME testqaflmenus SOURCES TestQaflMenus.cpp LIBS ${TEST_LIBRARIES})
add_dependencies(testqaflmenus translations)

file(GLOB_RECURSE ATTACHMENTS_TEST_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/attachments/*.cpp)
add_unit_test(NAME testguiattachments SOURCES ${ATTACHMENTS_TEST_SOURCES} LIBS ${TEST_LIBRARIES})
include_directories(testguiattachments PRIVATE ${PROJECT_SOURCE_DIR}/src/gui/entry)

if(KPXC_FEATURE_BROWSER)
    add_unit_test(NAME testguibrowser SOURCES TestGuiBrowser.cpp ../util/TemporaryFile.cpp LIBS ${TEST_LIBRARIES})
endif()

if(KPXC_FEATURE_FDOSECRETS)
    add_unit_test(NAME testguifdosecrets
                  SOURCES TestGuiFdoSecrets.cpp ../util/TemporaryFile.cpp ../util/FdoSecretsProxy.cpp
                  LIBS ${TEST_LIBRARIES}
                  LAUNCHER dbus-run-session --config-file ${CMAKE_CURRENT_SOURCE_DIR}/../data/dbus/session.conf -- sh -c "exec ./$0")
endif()
