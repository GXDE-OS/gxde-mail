# Copyright (C) 2026 CharOfString <root@charofstring.cc>
#
# This program is free software: you can redistribute it and/or modify it under
# the terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version.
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

cmake_minimum_required(VERSION 3.25)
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
    Svg
    WebEngineQuick
    Widgets
  REQUIRED
)

# The keyring, for the passwords of the accounts added in GXDE Mail.
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
# Whether the session is GXDE-Wlcom's (src/utils/user_info).
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)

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

# What the mail window and the sync daemon share: the accounts, and MailSync.
add_library(gxde_mail_core STATIC
  src/models/account_configuration/account_configuration.cc
  src/models/account_configuration/account_configuration.h
  src/models/account_configuration/account_info.h
  src/utils/background_sync/background_sync.cc
  src/utils/background_sync/background_sync.h
  src/utils/goa_account_handler/goa_account_handler.cc
  src/utils/goa_account_handler/goa_account_handler.h
  src/utils/keyring_unlocker/keyring_unlocker.cc
  src/utils/keyring_unlocker/keyring_unlocker.h
  src/utils/local_account_store/local_account_store.cc
  src/utils/local_account_store/local_account_store.h
  src/utils/mailsync_handler/goa_token_server/goa_token_server.cc
  src/utils/mailsync_handler/goa_token_server/goa_token_server.h
  src/utils/mailsync_handler/mailsync_handler.cc
  src/utils/mailsync_handler/mailsync_handler.h
  src/utils/misc/misc.cc
  src/utils/misc/misc.h
  src/utils/signature_store/signature_store.cc
  src/utils/signature_store/signature_store.h
)
target_include_directories(gxde_mail_core PUBLIC ${PROJECT_SOURCE_DIR})
# Where an installed MailSync is looked for (see GXDE_MAIL_MAILSYNC below). A
# release build of MailSync exits at once unless its path holds "mailspring"
# (main.cpp), hence the directory name.
include(GNUInstallDirs)
set(GXDE_MAIL_MAILSYNC_DIR ${CMAKE_INSTALL_LIBEXECDIR}/gxde-mail/mailspring_sync)
target_compile_definitions(gxde_mail_core PRIVATE
  GXDE_MAIL_MAILSYNC_DIR="${CMAKE_INSTALL_PREFIX}/${GXDE_MAIL_MAILSYNC_DIR}")
target_link_libraries(gxde_mail_core
  PUBLIC
    Qt::Core
    Qt::DBus
    Qt::Gui
    Qt::Network
    Qt::Sql
  PRIVATE
    PkgConfig::LIBSECRET
)

# The mail window.
add_executable(gxde_mail
  src/main.cc
  res/qml.qrc
  res/translations.qrc
  res/data.qrc
  res/icons.qrc
  src/mail_controller/mail_controller.cc
  src/mail_controller/mail_controller.h
  src/mail_editor/message_editor.cc
  src/mail_editor/message_editor.h
  src/mail_signature/signature_manager.cc
  src/mail_signature/signature_manager.h
  src/utils/account_profile_store/account_profile_store.cc
  src/utils/account_profile_store/account_profile_store.h
  src/utils/user_info/dbus_def.h
  src/utils/user_info/gxde_wlcom.cc
  src/utils/user_info/gxde_wlcom.h
  src/utils/user_info/user_info.cc
  src/utils/user_info/user_info.h
  src/utils/daemon_client/daemon_client.cc
  src/utils/daemon_client/daemon_client.h
  src/utils/exposure_watcher/exposure_watcher.cc
  src/utils/exposure_watcher/exposure_watcher.h
  src/utils/online_sign_in/online_sign_in.cc
  src/utils/online_sign_in/online_sign_in.h
  src/utils/quit_watcher/quit_watcher.cc
  src/utils/quit_watcher/quit_watcher.h
  src/utils/mailto/mailto.cc
  src/utils/mailto/mailto.h
  src/utils/message_response/message_response.cc
  src/utils/message_response/message_response.h
  src/utils/mail_icon_provider/mail_icon_provider.cc
  src/utils/mail_icon_provider/mail_icon_provider.h
  src/utils/mail_providers/mail_providers.cc
  src/utils/mail_providers/mail_providers.h
)
target_link_libraries(gxde_mail
  Qt::Concurrent
  Qt::Core
  Qt::DBus
  Qt::Gui
  Qt::Network
  Qt::Qml
  Qt::Quick
  Qt::QuickControls2
  Qt::Sql
  Qt::Svg
  Qt::WebEngineQuick
  gxde_mail_core
  gxde_mail_translation_loader
  PkgConfig::WAYLAND_CLIENT
  absl::check
  absl::log
  absl::log_initialize
  absl::str_format
  absl::strings
)

# The sync daemon: runs MailSync for every account and tells of new mail.
add_executable(gxde_mail_daemon
  src/mail_daemon/main.cc
  res/translations.qrc
  src/mail_daemon/account_sync/account_sync.cc
  src/mail_daemon/account_sync/account_sync.h
  src/mail_daemon/sync_daemon/sync_daemon.cc
  src/mail_daemon/sync_daemon/sync_daemon.h
)
target_link_libraries(gxde_mail_daemon
  Qt::Concurrent
  Qt::Core
  Qt::DBus
  Qt::Sql
  gxde_mail_core
  gxde_mail_translation_loader
  absl::log
  absl::log_initialize
)

# The programs are gxde-mail and gxde-mail-daemon.
set_target_properties(gxde_mail PROPERTIES OUTPUT_NAME gxde-mail)
set_target_properties(gxde_mail_daemon PROPERTIES OUTPUT_NAME gxde-mail-daemon)
install(TARGETS gxde_mail gxde_mail_daemon
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES res/gxde-mail.desktop
  DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES res/icons/app/icon.svg
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
  RENAME gxde-mail.svg)
install(FILES res/icons/app/icon-512x512.png
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps
  RENAME gxde-mail.png)
install(FILES res/icons/app/icon-512x512.png
  DESTINATION ${CMAKE_INSTALL_DATADIR}/pixmaps
  RENAME gxde-mail.png)
# Starts the daemon at login; the setting in the window overrides it with an
# entry in ~/.config/autostart.
install(FILES res/gxde-mail-daemon.desktop
  DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart)
# Starts the daemon when the window calls it.
configure_file(res/org.gxde.Mail.Daemon.service.in
  org.gxde.Mail.Daemon.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.gxde.Mail.Daemon.service
  DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)

# The license of GXDE Mail, and those of the third-party works in it (NOTICE).
set(GXDE_MAIL_DOCDIR ${CMAKE_INSTALL_DATADIR}/doc/gxde-mail)
install(FILES COPYING NOTICE DESTINATION ${GXDE_MAIL_DOCDIR})
install(DIRECTORY LICENSES DESTINATION ${GXDE_MAIL_DOCDIR})

include(cmake/GxdeMailGxtk.cmake)
if(GXDE_MAIL_GXTK_BUNDLED)
  target_compile_definitions(gxde_mail PRIVATE
    GXDE_MAIL_QML_DIR="${CMAKE_INSTALL_PREFIX}/${GXDE_MAIL_QML_DIR}")
endif()

# A MailSync built apart (lib/make-mailsync, or lib/README.md): installed
# with the time zone files it reads from beside it.
set(GXDE_MAIL_MAILSYNC "" CACHE FILEPATH "MailSync program to install")
if(GXDE_MAIL_MAILSYNC)
  install(PROGRAMS "${GXDE_MAIL_MAILSYNC}" DESTINATION ${GXDE_MAIL_MAILSYNC_DIR}
    RENAME mailsync)
  install(DIRECTORY lib/mailspring_sync/Vendor/icu-tzdata/
    DESTINATION ${GXDE_MAIL_MAILSYNC_DIR}/icu-tzdata
    FILES_MATCHING PATTERN "*.res")
endif()
