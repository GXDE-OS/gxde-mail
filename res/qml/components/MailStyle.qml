/*
 * Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program. If not, see <https://www.gnu.org/licenses/>.
 * -----------------------------------------------------------------------------
 * Colors and metrics of the GXDE Mail window: a light gray chrome (title bar
 * and side bar) around a white content card, like the other GXDE apps.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

pragma Singleton

import QtQuick
import QtQuick.Controls.Gxde

QtObject {
  readonly property bool dark: GxdeTheme.isDark
  // A window background picture is set (title bar menu, "Set Window
  // Background"); main.qml keeps this up to date.  The picture then shows
  // through the side bar and, dimmed, through the content card.
  property bool pictureBackground: false

  // Title bar and side bar.
  readonly property color chrome: dark ? "#252527" : "#f7f7f8"
  // Over a picture: a light veil, so text stays readable on busy parts.
  readonly property color sideBar: pictureBackground
                                   ? (dark ? "#59202022" : "#61f7f7f8")
                                   : chrome
  // The card holding the message list and the reader.
  readonly property color content: pictureBackground
                                   ? (dark ? "#c71c1c1e" : "#d1ffffff")
                                   : (dark ? "#1c1c1e" : "#ffffff")
  // Mail bodies sit on a white sheet where the card is not plain white.
  readonly property bool bodySheet: dark || pictureBackground
  readonly property color border: dark ? "#14ffffff" : "#e0e0e0"

  // Over a picture every surface is see-through, so none of them looks
  // pasted on.
  readonly property color button: pictureBackground
                                  ? (dark ? "#992e2e31" : "#b3ffffff")
                                  : (dark ? "#2e2e31" : "#ffffff")
  readonly property color buttonHover: pictureBackground
                                       ? (dark ? "#b338383b" : "#d9ffffff")
                                       : (dark ? "#38383b" : "#fafafa")
  readonly property color buttonPress: pictureBackground
                                       ? (dark ? "#802a2a2d" : "#99f0f0f1")
                                       : (dark ? "#2a2a2d" : "#f0f0f1")
  readonly property color buttonBorder: pictureBackground
                                        ? (dark ? "#1fffffff" : "#14000000")
                                        : (dark ? "#1fffffff" : "#e5e5e5")

  readonly property color hover: pictureBackground
                                 ? (dark ? "#1affffff" : "#12000000")
                                 : (dark ? "#10ffffff" : "#ededee")
  readonly property color selected: pictureBackground
                                    ? (dark ? "#472ca7f8" : "#382ca7f8")
                                    : (dark ? "#332ca7f8" : "#d3ebfc")
  readonly property color accent: dark ? "#4cb5fa" : "#2ca7f8"
  // Filled accent buttons, such as Send.
  readonly property color accentHover: dark ? "#64bffb" : "#45b2f9"
  readonly property color accentPress: dark ? "#2ca7f8" : "#1793e6"
  // Invalid input and destructive actions.
  readonly property color danger: dark ? "#ff6b6b" : "#e5484d"
  readonly property color dangerSoft: dark ? "#33ff6b6b" : "#1ae5484d"
  readonly property color warningSoft: dark ? "#33f5a623" : "#1af5a623"

  readonly property color text: dark ? "#e8e8e8" : "#1f1f1f"
  readonly property color secondaryText: dark ? "#a3a3a6" : "#5f5f60"
  readonly property color tertiaryText: dark ? "#77777a" : "#8e8e90"

  readonly property color field: pictureBackground
                                 ? (dark ? "#14ffffff" : "#0f000000")
                                 : (dark ? "#10ffffff" : "#f3f3f4")

  readonly property int titleBarHeight: 40
  readonly property int sideBarWidth: 260
  readonly property int headerHeight: 48
  readonly property int rowHeight: 34
  readonly property int rowMargin: 10
  readonly property int rowRadius: 6
  readonly property int cardRadius: 10
}
