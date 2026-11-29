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
    REQUIRED
)

add_executable(gxde_mail
    src/main.cc
    res/qml.qrc
    src/controllers/mail_controller.cc
    src/controllers/mail_controller.h
    src/models/account_configuration/account_configuration.h
    src/models/account_configuration/account_info.h
        src/models/account_configuration/account_configuration.cc
        src/utils/goa_account_handler/goa_account_handler.cc
        src/utils/goa_account_handler/goa_account_handler.h
        src/utils/mailsync_handler/goa_token_server/goa_token_server.cc
        src/utils/mailsync_handler/goa_token_server/goa_token_server.h
        src/utils/mailsync_handler/mailsync_handler.cc
        src/utils/mailsync_handler/mailsync_handler.h
        src/utils/misc/misc.cc
        src/utils/misc/misc.h
        src/translation_loader/translation_loader.cc
        src/translation_loader/translation_loader.h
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
    Qt::WebEngineQuick
)

target_include_directories(gxde_mail PUBLIC ./)
