# Copyright (C) 2026 CharOfString <root@charofstring.cc>
#
# This program is free software: you can redistribute it and/or modify it under
# the terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
# FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
# details.
#
# You should have received a copy of the GNU General Public License along with
# this program. If not, see <https://www.gnu.org/licenses/>.
# ------------------------------------------------------------------------------
# GXTK7, the QML style of GXDE Mail (QtQuick.Controls.Gxde).
#
# GXDE Mail uses the GXTK7 of the system. Where the system has none, e.g. on
# Deepin, GXTK7 is downloaded and built at a fixed commit, with gxde-bernese
# when the system lacks that too, and installed for GXDE Mail alone in
# <libdir>/gxde-mail/qml, which the window imports from first.
#
#   GXDE_MAIL_GXTK  AUTO (the default) uses the system's GXTK7 when it has one
#                   and builds it otherwise; SYSTEM and FETCH force either.
#
# Sets GXDE_MAIL_GXTK_BUNDLED, and when it is on, the target gxde_mail_gxtk and
# GXDE_MAIL_QML_DIR, the install directory relative to the prefix.

set(GXDE_MAIL_GXTK "AUTO" CACHE STRING
  "Where GXTK7 comes from: AUTO, SYSTEM or FETCH")
set_property(CACHE GXDE_MAIL_GXTK PROPERTY STRINGS AUTO SYSTEM FETCH)

set(GXDE_MAIL_GXTK_GIT "https://github.com/GXDE-OS/GXTK7.git" CACHE STRING
  "GXTK7 repository, used when it is built")
set(GXDE_MAIL_GXTK_COMMIT "9efddb1c1d8c7559917ed2ef5d76672efeeb457f"
  CACHE STRING "GXTK7 commit built (0.1.4-2)")
set(GXDE_MAIL_BERNESE_GIT "https://github.com/GXDE-OS/gxde-bernese.git"
  CACHE STRING "gxde-bernese repository, used when it is built")
set(GXDE_MAIL_BERNESE_COMMIT "cf9d4f151bf79b1d6fb4df791f46e3ab66aafe80"
  CACHE STRING "gxde-bernese commit built (0.1.1)")

set(_gxtk_system_qmldir
  "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}/QtQuick/Controls/Gxde/qmldir")

if(GXDE_MAIL_GXTK STREQUAL "SYSTEM")
  set(GXDE_MAIL_GXTK_BUNDLED OFF)
elseif(GXDE_MAIL_GXTK STREQUAL "FETCH")
  set(GXDE_MAIL_GXTK_BUNDLED ON)
elseif(GXDE_MAIL_GXTK STREQUAL "AUTO")
  if(EXISTS "${_gxtk_system_qmldir}")
    set(GXDE_MAIL_GXTK_BUNDLED OFF)
  else()
    set(GXDE_MAIL_GXTK_BUNDLED ON)
  endif()
else()
  message(FATAL_ERROR "GXDE_MAIL_GXTK must be AUTO, SYSTEM or FETCH")
endif()

if(NOT GXDE_MAIL_GXTK_BUNDLED)
  if(NOT EXISTS "${_gxtk_system_qmldir}")
    message(WARNING "GXTK7 is not installed (${_gxtk_system_qmldir}); "
      "GXDE Mail needs it to run.")
  endif()
  message(STATUS "GXTK7: the system's")
  return()
endif()

include(ExternalProject)

set(_gxtk_stage "${CMAKE_BINARY_DIR}/gxtk")
# Both are built like GXDE Mail, with the same compilers; their own install
# rules put them in the stage, from which GXDE Mail installs what it needs.
set(_gxtk_cmake_args
  -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
  -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
  -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
  -DCMAKE_INSTALL_PREFIX=${_gxtk_stage}
  -DCMAKE_INSTALL_LIBDIR=lib
  -DCMAKE_PREFIX_PATH=${_gxtk_stage}
)

set(_gxtk_depends)
find_package(GxdeBerneseQt6 0.1.1 QUIET)
if(GxdeBerneseQt6_FOUND)
  message(STATUS "GXTK7: built here, with the system's gxde-bernese")
  set(GXDE_MAIL_BERNESE_BUNDLED OFF)
else()
  message(STATUS "GXTK7: built here, with gxde-bernese")
  set(GXDE_MAIL_BERNESE_BUNDLED ON)
  ExternalProject_Add(gxde_mail_bernese
    GIT_REPOSITORY "${GXDE_MAIL_BERNESE_GIT}"
    GIT_TAG "${GXDE_MAIL_BERNESE_COMMIT}"
    GIT_SHALLOW OFF
    UPDATE_DISCONNECTED ON
    PREFIX "${CMAKE_BINARY_DIR}/gxtk-build/bernese"
    CMAKE_ARGS ${_gxtk_cmake_args} -DBUILD_TESTING=OFF
  )
  list(APPEND _gxtk_depends gxde_mail_bernese)
endif()

ExternalProject_Add(gxde_mail_gxtk_build
  GIT_REPOSITORY "${GXDE_MAIL_GXTK_GIT}"
  GIT_TAG "${GXDE_MAIL_GXTK_COMMIT}"
  GIT_SHALLOW OFF
  UPDATE_DISCONNECTED ON
  PREFIX "${CMAKE_BINARY_DIR}/gxtk-build/gxtk7"
  DEPENDS ${_gxtk_depends}
  CMAKE_ARGS ${_gxtk_cmake_args} -DGXTK7_BUILD_EXAMPLES=OFF
  # Its style library finds gxde-bernese beside it; GXTK7 sets this only on
  # the QML plugin.
  CMAKE_CACHE_ARGS -DCMAKE_INSTALL_RPATH:STRING=$ORIGIN
)
ExternalProject_Get_Property(gxde_mail_gxtk_build SOURCE_DIR)
set(_gxtk_source "${SOURCE_DIR}")

add_custom_target(gxde_mail_gxtk ALL DEPENDS gxde_mail_gxtk_build)

set(GXDE_MAIL_QML_DIR "${CMAKE_INSTALL_LIBDIR}/gxde-mail/qml")
install(DIRECTORY "${_gxtk_stage}/${QT6_INSTALL_QML}/"
  DESTINATION "${GXDE_MAIL_QML_DIR}" USE_SOURCE_PERMISSIONS)
if(GXDE_MAIL_BERNESE_BUNDLED)
  # Beside the style plugin, which finds it through its $ORIGIN RUNPATH.
  install(DIRECTORY "${_gxtk_stage}/lib/"
    DESTINATION "${GXDE_MAIL_QML_DIR}/QtQuick/Controls/Gxde"
    USE_SOURCE_PERMISSIONS
    FILES_MATCHING PATTERN "libgxde-bernese-qt6.so.*"
    PATTERN "cmake" EXCLUDE
    PATTERN "pkgconfig" EXCLUDE
    PATTERN "qt6" EXCLUDE)
  install(FILES "${_gxtk_stage}/share/doc/gxde-bernese/LICENSE"
    DESTINATION "${GXDE_MAIL_DOCDIR}/LICENSES" RENAME gxde-bernese.txt)
endif()
install(FILES "${_gxtk_source}/COPYING"
  DESTINATION "${GXDE_MAIL_DOCDIR}/LICENSES" RENAME gxtk7.txt)
install(FILES "${_gxtk_source}/libs/qwindowkit/LICENSE"
  DESTINATION "${GXDE_MAIL_DOCDIR}/LICENSES" RENAME qwindowkit.txt)
