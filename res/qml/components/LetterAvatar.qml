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
 * Round avatar showing the first letter of a name.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

import QtQuick

import "MailUtils.js" as MailUtils

Rectangle {
  id: avatar

  property string name
  // Picks the color; the address keeps it stable across display names.
  property string colorKey: name
  // A round picture instead of the letter, if any.
  property string source
  readonly property bool pictured: picture.status === Image.Ready

  implicitWidth: 36
  implicitHeight: 36
  radius: width / 2
  color: pictured ? "transparent" : MailUtils.avatarColor(colorKey)
  antialiasing: true

  gradient: pictured ? null : letterGradient

  Gradient {
    id: letterGradient

    GradientStop { position: 0; color: Qt.lighter(avatar.color, 1.12) }
    GradientStop { position: 1; color: avatar.color }
  }

  Image {
    id: picture

    anchors.fill: parent
    source: avatar.source
    sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
    sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
    smooth: true
    mipmap: true
    asynchronous: true
  }

  Text {
    anchors.centerIn: parent
    visible: !avatar.pictured
    text: MailUtils.initial(avatar.name)
    color: "#ffffff"
    font.pixelSize: Math.round(avatar.height * 0.42)
    font.weight: Font.DemiBold
  }
}
