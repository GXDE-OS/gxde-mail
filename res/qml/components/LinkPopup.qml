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
 * Where a link in rich text is added or changed: the text to show, unless a
 * selection is linked, and the address.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import GxdeMail

import "."
import "MailUtils.js" as MailUtils

Popup {
  id: popup

  required property MessageEditor editor
  required property Item textArea

  function edit() {
    linkUrl.text = editor.link
    linkText.text = ""
    open()
    linkUrl.forceActiveFocus()
  }

  function apply() {
    let url = linkUrl.text.trim()
    if (url.length === 0)
      return

    if (!/^[a-z][a-z0-9+.-]*:/i.test(url))
      url = (MailUtils.isValidEmail(url) ? "mailto:" : "https://") + url
    editor.insertLink(url, linkText.text)
    close()
  }

  anchors.centerIn: parent
  width: 380
  padding: 16
  modal: true
  focus: true
  onClosed: textArea.forceActiveFocus()

  background: Rectangle {
    radius: 10
    color: MailStyle.dark ? "#2e2e31" : "#ffffff"
    border.width: 1
    border.color: MailStyle.border
  }

  contentItem: ColumnLayout {
    spacing: 10

    Label {
      text: popup.editor.link.length > 0 ? qsTr("Edit Link") : qsTr("Insert Link")
      font.pixelSize: 15
      font.weight: Font.DemiBold
      color: MailStyle.text
    }

    TextField {
      id: linkText

      Layout.fillWidth: true
      // A selection is linked as it is.
      visible: popup.editor.selectedText.length === 0
      placeholderText: qsTr("Text to show")
      selectByMouse: true
      onAccepted: popup.apply()
    }

    TextField {
      id: linkUrl

      Layout.fillWidth: true
      placeholderText: qsTr("Web address or mail address")
      selectByMouse: true
      onAccepted: popup.apply()
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.topMargin: 4
      spacing: 8

      Item {
        Layout.fillWidth: true
      }

      Button {
        text: qsTr("Cancel")
        onClicked: popup.close()
      }

      Button {
        text: qsTr("Apply")
        highlighted: true
        enabled: linkUrl.text.trim().length > 0
        onClicked: popup.apply()
      }
    }
  }
}
