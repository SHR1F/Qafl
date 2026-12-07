#  Copyright (C) 2026 Qafl contributors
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

if(KPXC_FEATURE_NETWORK)
    set(QAFL_GDRIVE_CLIENT_ID "" CACHE STRING "Optional build-time Google Drive OAuth desktop Client ID")
    set(QAFL_GDRIVE_CLIENT_SECRET "" CACHE STRING "Optional build-time Google Drive OAuth desktop Client Secret")
    set(QAFL_DROPBOX_CLIENT_ID "" CACHE STRING "Optional build-time Dropbox OAuth desktop Client ID")
    set(QAFL_ONEDRIVE_CLIENT_ID "" CACHE STRING "Optional build-time OneDrive OAuth desktop Client ID")
    include("${CMAKE_SOURCE_DIR}/cmake/QaflOAuthConfig.cmake" OPTIONAL)

    set(cloud_SOURCES
            BackupHistory.cpp
            CloudSyncEngine.cpp
            CloudSyncManager.cpp
            DropboxProvider.cpp
            GoogleDriveProvider.cpp
            ICloudProvider.h
            OAuthLoopback.cpp
            OneDriveProvider.cpp
            SyncedFolderProvider.cpp
            TokenStore.cpp
            WebDavProvider.cpp)

    add_library(qafl_cloud STATIC ${cloud_SOURCES})
    target_include_directories(qafl_cloud PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(qafl_cloud PRIVATE
            QAFL_GDRIVE_CLIENT_ID="${QAFL_GDRIVE_CLIENT_ID}"
            QAFL_GDRIVE_CLIENT_SECRET="${QAFL_GDRIVE_CLIENT_SECRET}"
            QAFL_DROPBOX_CLIENT_ID="${QAFL_DROPBOX_CLIENT_ID}"
            QAFL_ONEDRIVE_CLIENT_ID="${QAFL_ONEDRIVE_CLIENT_ID}")
    target_link_libraries(qafl_cloud
            PUBLIC
            keepassxc_core
            Qt6::Core
            Qt6::Gui
            Qt6::Network
            ${BOTAN_LIBRARIES})

    if(WIN32)
        target_link_libraries(qafl_cloud PRIVATE crypt32 advapi32)
    endif()
endif()
