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
 * A flat button showing a theme icon, and optionally a text after it.  It does
 * not take the focus, so the editor keeps the cursor and the selection.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Effects
import QtQuick.Templates as T

import "."

T.AbstractButton {
  id: control

  property string iconName
  property string fallbackIconName
  // A line icon (MailIcon) in place of the theme icon.
  property string mailIcon
  property color iconColor: control.checked ? MailStyle.accent : control.textColor
  property int iconSize: 16
  property string toolTip
  property color textColor: MailStyle.text
  // The label of the text, e.g. to style a letter shown instead of an icon.
  readonly property alias label: textLabel

  implicitWidth: Math.max(30, implicitContentWidth + leftPadding + rightPadding)
  implicitHeight: 30
  leftPadding: text.length > 0 ? 8 : 7
  rightPadding: text.length > 0 ? 10 : 7
  hoverEnabled: true
  focusPolicy: Qt.NoFocus

  background: Rectangle {
    radius: 6
    color: control.checked ? MailStyle.selected
         : control.pressed ? MailStyle.buttonPress
         : control.hovered ? MailStyle.hover
         : "transparent"

    Behavior on color {
      ColorAnimation { duration: 120 }
    }
  }

  contentItem: Row {
    spacing: 6
    opacity: control.enabled ? 1 : 0.35

    MailIcon {
      anchors.verticalCenter: parent.verticalCenter
      width: control.iconSize
      height: control.iconSize
      visible: control.mailIcon.length > 0
      name: control.mailIcon
      color: control.iconColor
      opacity: control.checked || control.hovered ? 1 : 0.8
    }

    GXThemeIcon {
      anchors.verticalCenter: parent.verticalCenter
      width: control.iconSize
      height: control.iconSize
      visible: control.iconName.length > 0 && control.mailIcon.length === 0
      name: control.iconName
      fallbackName: control.fallbackIconName
      opacity: control.checked || control.hovered ? 1 : 0.8
      // Theme glyphs are dark; the dark theme lightens them.
      layer.enabled: MailStyle.dark
      layer.effect: MultiEffect {
        brightness: 0.75
      }
    }

    Label {
      id: textLabel

      anchors.verticalCenter: parent.verticalCenter
      visible: control.text.length > 0
      text: control.text
      font.pixelSize: 13
      color: control.textColor
    }
  }

  ToolTip.visible: hovered && toolTip.length > 0
  ToolTip.delay: 600
  ToolTip.text: toolTip
}
