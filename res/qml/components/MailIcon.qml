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
 * One of the line icons in res/icons/tabler, drawn in a color, sharp at the
 * scale of the screen.
 */

import QtQuick

import "."

Image {
  id: icon

  // The file name, without .svg.
  property string name
  property color color: MailStyle.text
  // On the 24 px grid of the icons; big ones get thinner lines, so that they
  // do not look heavy.
  property real strokeWidth: width <= 20 ? 2 : width <= 40 ? 1.75 : 1.25

  width: 16
  height: 16
  sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio),
                      Math.ceil(height * Screen.devicePixelRatio))
  source: name.length > 0
          ? "image://mailicon/" + name + "?color=" + encodeURIComponent(color.toString())
            + "&stroke=" + strokeWidth
          : ""
  fillMode: Image.PreserveAspectFit
  smooth: true
}
