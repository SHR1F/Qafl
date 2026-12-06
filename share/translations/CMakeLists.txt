#  Copyright (C) 2025 KeePassXC Team <team@keepassxc.org>
#  Copyright (C) 2014 Felix Geyer <debfx@fobos.de>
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

file(GLOB TRANSLATION_FILES *.ts)
message(STATUS "Including translations...\n")

qt6_add_translation(QM_FILES ${TRANSLATION_FILES})

# QAFL-HOOK: use one source catalog for English and the en_US fallback.
set(english_qm "${CMAKE_CURRENT_BINARY_DIR}/keepassxc_en.qm")
set(english_us_qm "${CMAKE_CURRENT_BINARY_DIR}/keepassxc_en_US.qm")
add_custom_command(OUTPUT "${english_us_qm}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${english_qm}" "${english_us_qm}"
    DEPENDS "${english_qm}"
    VERBATIM)
list(APPEND QM_FILES "${english_us_qm}")

if(WIN32)
    file(GLOB QTBASE_TRANSLATIONS ${Qt6_PREFIX}/translations/qtbase_*.qm)
elseif(APPLE OR KEEPASSXC_DIST_APPIMAGE)
    file(GLOB QTBASE_TRANSLATIONS
            /usr/share/qt/translations/qtbase_*.qm
            ${Qt6_PREFIX}/translations/qtbase_*.qm
            ${Qt6_PREFIX}/translations/Qt6/qtbase_*.qm)
endif()
set(QM_FILES ${QM_FILES} ${QTBASE_TRANSLATIONS})

install(FILES ${QM_FILES} DESTINATION ${DATA_INSTALL_DIR}/translations)

# QAFL-HOOK: keep build/src/share/translations synced with freshly compiled .qm files on Windows
# so running Qafl.exe directly from build/src/ never loads stale translations (Resources.cpp checks ./share first).
set(QAFL_SYNCED_QM_FILES "")
if(WIN32)
    set(QAFL_SRC_TRANSLATIONS_DIR "${CMAKE_BINARY_DIR}/src/share/translations")
    foreach(qm_file ${QM_FILES})
        get_filename_component(qm_name "${qm_file}" NAME)
        set(synced_qm "${QAFL_SRC_TRANSLATIONS_DIR}/${qm_name}")
        add_custom_command(OUTPUT "${synced_qm}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${QAFL_SRC_TRANSLATIONS_DIR}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${qm_file}" "${synced_qm}"
            DEPENDS "${qm_file}"
            VERBATIM)
        list(APPEND QAFL_SYNCED_QM_FILES "${synced_qm}")
    endforeach()
endif()

add_custom_target(translations DEPENDS ${QM_FILES} ${QAFL_SYNCED_QM_FILES})
add_dependencies(${PROGNAME} translations)
