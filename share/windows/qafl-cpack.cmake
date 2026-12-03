# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
# Qafl's Windows package configuration, loaded by CPack for each generator.
if(NOT (CPACK_GENERATOR STREQUAL "WIX" OR CPACK_GENERATOR STREQUAL "ZIP"))
    return()
endif()

list(GET CPACK_INSTALL_CMAKE_PROJECTS 0 qafl_build_dir)
get_filename_component(qafl_source_dir "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(qafl_package_dir "${CPACK_PACKAGE_DIRECTORY}/qafl-packaging")

# Keep the upstream license files byte-for-byte in the package.
foreach(license IN ITEMS COPYING LICENSE.GPL-2 LICENSE.GPL-3)
    configure_file("${qafl_source_dir}/${license}" "${qafl_package_dir}/licenses/${license}" COPYONLY)
endforeach()
list(APPEND CPACK_INSTALLED_DIRECTORIES "${qafl_package_dir}/licenses" "share/licenses")

if(CPACK_GENERATOR STREQUAL "WIX")
    set(CPACK_WIX_VERSION 3)
    set(CPACK_RESOURCE_FILE_LICENSE "${qafl_package_dir}/Qafl-license.txt")
    file(READ "${qafl_source_dir}/LICENSE.GPL-2" gpl2)
    file(WRITE "${CPACK_RESOURCE_FILE_LICENSE}"
        "Qafl password manager\n"
        "Qafl is a fork of KeePassXC. Copyright (C) 2016-2023 KeePassXC Team and contributors.\n\n"
        "Qafl is licensed under the GNU General Public License, version 2 or (at your option) version 3.\n"
        "The installed share/licenses folder contains both GPL versions and the full credits in COPYING.\n\n"
        "${gpl2}")

    # WiX cannot link shortcuts whose file IDs are missing from a docs-free build.
    load_cache("${qafl_build_dir}" READ_WITH_PREFIX qafl_cache_ KPXC_FEATURE_DOCS)
    if(NOT DEFINED qafl_cache_KPXC_FEATURE_DOCS)
        message(FATAL_ERROR "Cannot determine KPXC_FEATURE_DOCS for the Qafl package in ${qafl_build_dir}")
    endif()
    if(NOT qafl_cache_KPXC_FEATURE_DOCS)
        file(READ "${CPACK_WIX_TEMPLATE}" wix_template)
        string(REGEX REPLACE "[ \t]*<Shortcut Id=\"(GettingStartedShortcut|UserGuideShortcut)\"[^>]*[/]>\r?\n" ""
            wix_template "${wix_template}")
        if(wix_template MATCHES "CM_FP_share\\.docs\\.")
            message(FATAL_ERROR "The Qafl WiX template still references offline help files with docs disabled")
        endif()
        set(CPACK_WIX_TEMPLATE "${qafl_package_dir}/qafl-wix-no-docs.xml")
        file(WRITE "${CPACK_WIX_TEMPLATE}" "${wix_template}")
    endif()
endif()
