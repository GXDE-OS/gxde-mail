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
 * The formatting tools above the message body.  The buttons show the format
 * at the cursor, and apply to the selection or to the text typed next.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde

import GxdeMail

import "."

Row {
  id: bar

  required property MessageEditor editor

  signal linkRequested()

  component Separator: Rectangle {
    anchors.verticalCenter: parent.verticalCenter
    width: 1
    height: 16
    color: MailStyle.border
  }

  spacing: 2

  // Letters rather than the theme icons, which some themes draw alike.
  component LetterButton: IconButton {
    implicitWidth: 30
    leftPadding: 0
    rightPadding: 0
    label.font.pixelSize: 15
    label.font.family: "serif"
    label.width: 30
    label.horizontalAlignment: Text.AlignHCenter
  }

  LetterButton {
    text: "B"
    label.font.bold: true
    toolTip: qsTr("Bold (Ctrl+B)")
    checked: bar.editor.bold
    onClicked: bar.editor.setBold(!bar.editor.bold)
  }

  LetterButton {
    text: "I"
    label.font.italic: true
    toolTip: qsTr("Italic (Ctrl+I)")
    checked: bar.editor.italic
    onClicked: bar.editor.setItalic(!bar.editor.italic)
  }

  LetterButton {
    text: "U"
    label.font.underline: true
    toolTip: qsTr("Underline (Ctrl+U)")
    checked: bar.editor.underline
    onClicked: bar.editor.setUnderline(!bar.editor.underline)
  }

  LetterButton {
    text: "S"
    label.font.strikeout: true
    toolTip: qsTr("Strikethrough")
    checked: bar.editor.strikeout
    onClicked: bar.editor.setStrikeout(!bar.editor.strikeout)
  }

  Separator { }

  IconButton {
    id: colorButton

    iconName: "format-text-color"
    toolTip: qsTr("Text color")
    checked: colorPopup.opened
    onClicked: colorPopup.open()

    // The color at the cursor.
    Rectangle {
      anchors.horizontalCenter: parent.horizontalCenter
      anchors.bottom: parent.bottom
      anchors.bottomMargin: 4
      width: 14
      height: 3
      radius: 1.5
      color: bar.editor.textColor.valid ? bar.editor.textColor : MailStyle.text
    }

    Popup {
      id: colorPopup

      readonly property var colors: ["#5f5f60", "#e5484d", "#f5a623", "#30a46c",
                                     "#12a594", "#1a73d1", "#8e4ec6", "#d6409f"]

      y: parent.height + 4
      padding: 8

      background: Rectangle {
        radius: 8
        color: MailStyle.dark ? "#2e2e31" : "#ffffff"
        border.width: 1
        border.color: MailStyle.border
      }

      contentItem: Grid {
        columns: 5
        spacing: 6

        // The default color: the one of the theme.
        Rectangle {
          width: 24
          height: 24
          radius: 12
          color: "transparent"
          border.width: 1
          border.color: MailStyle.tertiaryText

          Rectangle {
            anchors.centerIn: parent
            width: 1.5
            height: 20
            rotation: 45
            color: MailStyle.danger
          }

          MouseArea {
            id: defaultMouse

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
              bar.editor.resetTextColor()
              colorPopup.close()
            }
          }

          ToolTip.visible: defaultMouse.containsMouse
          ToolTip.delay: 400
          ToolTip.text: qsTr("Default color")
        }

        Repeater {
          model: colorPopup.colors

          delegate: Rectangle {
            id: swatch

            required property string modelData

            width: 24
            height: 24
            radius: 12
            color: modelData
            border.width: swatchMouse.containsMouse ? 2 : 0
            border.color: MailStyle.dark ? "#ffffff" : "#1f1f1f"

            MouseArea {
              id: swatchMouse

              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onClicked: {
                bar.editor.setTextColor(swatch.modelData)
                colorPopup.close()
              }
            }
          }
        }
      }
    }
  }

  Separator { }

  IconButton {
    iconName: "format-list-unordered"
    toolTip: qsTr("Bulleted list")
    checked: bar.editor.listStyle === 1
    onClicked: bar.editor.toggleList(1)
  }

  IconButton {
    iconName: "format-list-ordered"
    toolTip: qsTr("Numbered list")
    checked: bar.editor.listStyle === 2
    onClicked: bar.editor.toggleList(2)
  }

  IconButton {
    iconName: "format-indent-less"
    toolTip: qsTr("Decrease indent")
    onClicked: bar.editor.indent(-1)
  }

  IconButton {
    iconName: "format-indent-more"
    toolTip: qsTr("Increase indent")
    onClicked: bar.editor.indent(1)
  }

  Separator { }

  IconButton {
    iconName: "insert-link"
    toolTip: qsTr("Link (Ctrl+K)")
    checked: bar.editor.link.length > 0
    onClicked: bar.linkRequested()
  }

  IconButton {
    iconName: "edit-clear-all"
    fallbackIconName: "edit-clear"
    toolTip: qsTr("Clear formatting")
    onClicked: bar.editor.clearFormatting()
  }
}
