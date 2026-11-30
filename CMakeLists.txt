# Copyright (C) 2026 CharOfString <root@charofstring.cc>
#
# This program is free software: you can redistribute it and/or modify it under
# the terms of the GNU General Public License as published by the Free Software
# Foundation, version 3.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
# details.
#
# You should have received a copy of the GNU General Public License along with
# this program. If not, see <https://www.gnu.org/licenses/>.
# -----------------------------------------------------------------------------
# Main CMake configuration for GXDE Mail.

cmake_minimum_required(VERSION 4.3)
project(gxde_mail)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6
  COMPONENTS
    Concurrent
    Core
    DBus
    Gui
    Network
    Qml
    Quick
    QuickControls2
    Sql
    WebEngineQuick
    Widgets
  REQUIRED
)

# The keyring, for the passwords of the accounts added in GXDE Mail.
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)

set(ABSL_PROPAGATE_CXX_STD ON)
set(ABSL_BUILD_TESTING OFF)
set(ABSL_ENABLE_INSTALL OFF)
add_subdirectory(lib/abseil-cpp EXCLUDE_FROM_ALL)

# Translations: res/translations/translation.conf, read by TranslationLoader.
add_library(gxde_mail_translation_loader STATIC
  src/translation_loader/translation_loader.cc
  src/translation_loader/translation_loader.h
)
target_include_directories(gxde_mail_translation_loader
  PUBLIC ${PROJECT_SOURCE_DIR})
set_target_properties(gxde_mail_translation_loader PROPERTIES AUTOMOC ON)
target_link_libraries(gxde_mail_translation_loader
  PUBLIC
    Qt::Core
    Qt::Gui
    Qt::Widgets
  PRIVATE
    absl::check
    absl::log
    absl::str_format
    absl::strings
)

add_executable(gxde_mail
  src/main.cc
  res/qml.qrc
  res/translations.qrc
  res/data.qrc
  src/mail_controller/mail_controller.cc
  src/mail_controller/mail_controller.h
  src/mail_editor/message_editor.cc
  src/mail_editor/message_editor.h
  src/models/account_configuration/account_configuration.cc
  src/models/account_configuration/account_configuration.h
  src/models/account_configuration/account_info.h
  src/utils/exposure_watcher/exposure_watcher.cc
  src/utils/exposure_watcher/exposure_watcher.h
  src/utils/goa_account_handler/goa_account_handler.cc
  src/utils/goa_account_handler/goa_account_handler.h
  src/utils/keyring_unlocker/keyring_unlocker.cc
  src/utils/keyring_unlocker/keyring_unlocker.h
  src/utils/local_account_store/local_account_store.cc
  src/utils/local_account_store/local_account_store.h
  src/utils/mail_providers/mail_providers.cc
  src/utils/mail_providers/mail_providers.h
  src/utils/mailsync_handler/goa_token_server/goa_token_server.cc
  src/utils/mailsync_handler/goa_token_server/goa_token_server.h
  src/utils/mailsync_handler/mailsync_handler.cc
  src/utils/mailsync_handler/mailsync_handler.h
  src/utils/misc/misc.cc
  src/utils/misc/misc.h
)

target_link_libraries(gxde_mail
  PkgConfig::LIBSECRET
  Qt::Concurrent
  Qt::Core
  Qt::DBus
  Qt::Gui
  Qt::Network
  Qt::Qml
  Qt::Quick
  Qt::QuickControls2
  Qt::Sql
  Qt::WebEngineQuick
  gxde_mail_translation_loader
  absl::log
  absl::log_initialize
)

target_include_directories(gxde_mail PUBLIC ./)
