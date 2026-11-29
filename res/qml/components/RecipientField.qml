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
 * A row of recipients (To, Cc or Bcc).  Typed or pasted addresses become chips
 * at a comma, a semicolon, Enter or Tab, and contacts are suggested while
 * typing.  Backspace in the empty field takes the last chip back for editing.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Layouts

import "."
import "MailUtils.js" as MailUtils

FocusScope {
  id: field

  property string label
  property int labelWidth: 64
  // [{ name, email, refs }], the most used first.
  property var contacts: []
  // Lower case addresses not to suggest, e.g. those in the other rows.
  property var taken: ({})
  // Items at the end of the row, such as the Cc and Bcc toggles.
  default property alias trailing: trailingRow.data

  readonly property int count: chips.count
  readonly property bool hasInvalid: invalidCount > 0
  readonly property bool editing: input.text.trim().length > 0
  property int invalidCount: 0

  // The recipients, the text being typed included.
  function recipients() {
    commit(true)
    const result = []
    for (let i = 0; i < chips.count; ++i) {
      const chip = chips.get(i)
      result.push({ name: chip.name, email: chip.email })
    }
    return result
  }

  function emails() {
    const result = []
    for (let i = 0; i < chips.count; ++i)
      result.push(chips.get(i).email.toLowerCase())
    return result
  }

  function focusInput() {
    input.forceActiveFocus()
  }

  function add(name, email) {
    const lower = email.toLowerCase()
    for (let i = 0; i < chips.count; ++i) {
      if (chips.get(i).email.toLowerCase() === lower)
        return
    }
    const valid = MailUtils.isValidEmail(email)
    chips.append({ name: name, email: email, valid: valid })
    if (!valid)
      ++invalidCount
  }

  function remove(index) {
    if (!chips.get(index).valid)
      --invalidCount
    chips.remove(index)
  }

  // Turns the typed text into chips; all also takes the unfinished part.
  function commit(all) {
    const parsed = MailUtils.parseRecipients(input.text, all)
    for (const recipient of parsed.recipients)
      add(recipient.name, recipient.email)
    if (parsed.recipients.length > 0 || all)
      input.text = parsed.rest.replace(/^\s+/, "")
  }

  function pick(contact) {
    add(contact.name || "", contact.email)
    input.text = ""
  }

  // Takes a chip back into the text field.
  function edit(index) {
    const chip = chips.get(index)
    const text = chip.name ? "\"" + chip.name + "\" <" + chip.email + ">" : chip.email
    remove(index)
    commit(true)
    input.text = text
    input.cursorPosition = text.length
    input.forceActiveFocus()
  }

  implicitHeight: Math.max(44, flow.implicitHeight + 16)

  ListModel {
    id: chips
  }

  Label {
    id: rowLabel

    anchors.left: parent.left
    anchors.leftMargin: 16
    y: 14
    width: field.labelWidth - 16
    text: field.label
    font.pixelSize: 13
    color: MailStyle.secondaryText
    horizontalAlignment: Text.AlignLeft
  }

  Flow {
    id: flow

    anchors.left: parent.left
    anchors.leftMargin: field.labelWidth
    anchors.right: trailingRow.left
    anchors.rightMargin: 8
    anchors.top: parent.top
    anchors.topMargin: 8
    spacing: 6

    Repeater {
      id: chipRepeater

      model: chips

      delegate: Rectangle {
        id: chip

        required property int index
        required property string name
        required property string email
        required property bool valid

        height: 28
        width: chipRow.implicitWidth + 10
        radius: height / 2
        color: !valid ? MailStyle.dangerSoft
             : chipMouse.containsMouse ? MailStyle.hover
             : MailStyle.field
        border.width: valid ? 0 : 1
        border.color: MailStyle.danger

        MouseArea {
          id: chipMouse

          anchors.fill: parent
          hoverEnabled: true
          onDoubleClicked: field.edit(chip.index)
        }

        Row {
          id: chipRow

          anchors.left: parent.left
          anchors.leftMargin: 4
          anchors.verticalCenter: parent.verticalCenter
          spacing: 6

          LetterAvatar {
            anchors.verticalCenter: parent.verticalCenter
            width: 20
            height: 20
            name: chip.name || chip.email
            colorKey: chip.email
            visible: chip.valid
          }

          Label {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, 240)
            leftPadding: chip.valid ? 0 : 6
            text: chip.name || chip.email
            font.pixelSize: 13
            color: chip.valid ? MailStyle.text : MailStyle.danger
            elide: Text.ElideRight
          }

          IconButton {
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 20
            implicitHeight: 20
            leftPadding: 3
            rightPadding: 3
            iconName: "window-close"
            fallbackIconName: "edit-delete"
            iconSize: 10
            onClicked: field.remove(chip.index)
          }
        }

        ToolTip.visible: chipMouse.containsMouse
        ToolTip.delay: 500
        ToolTip.text: !valid ? qsTr("“%1” is not a valid address").arg(email)
                    : name ? name + " <" + email + ">" : email
      }
    }

    TextField {
      id: input

      readonly property Item lastChip: chips.count > 0
                                       ? chipRepeater.itemAt(chips.count - 1) : null
      readonly property real rest: lastChip ? flow.width - lastChip.x - lastChip.width
                                              - flow.spacing
                                            : flow.width

      focus: true
      width: rest >= 140 ? rest : flow.width
      height: 28
      leftPadding: 2
      rightPadding: 2
      topPadding: 0
      bottomPadding: 0
      font.pixelSize: 13
      color: MailStyle.text
      selectByMouse: true
      background: null
      horizontalAlignment: TextInput.AlignLeft

      onTextChanged: {
        if (/[,;\n]/.test(text))
          field.commit(false)
        suggestions.index = 0
      }
      onActiveFocusChanged: {
        if (!activeFocus)
          field.commit(true)
      }

      Keys.onPressed: event => {
        const showing = suggestionPopup.opened && suggestions.items.length > 0
        switch (event.key) {
        case Qt.Key_Down:
          if (showing) {
            suggestions.index = Math.min(suggestions.index + 1, suggestions.items.length - 1)
            event.accepted = true
          }
          break
        case Qt.Key_Up:
          if (showing) {
            suggestions.index = Math.max(suggestions.index - 1, 0)
            event.accepted = true
          }
          break
        case Qt.Key_Return:
        case Qt.Key_Enter:
          if (showing)
            field.pick(suggestions.items[suggestions.index])
          else
            field.commit(true)
          event.accepted = true
          break
        case Qt.Key_Tab:
          // Picks the suggestion; otherwise the text becomes a chip and the
          // focus moves on.
          if (showing) {
            field.pick(suggestions.items[suggestions.index])
            event.accepted = true
          } else {
            field.commit(true)
          }
          break
        case Qt.Key_Escape:
          if (showing) {
            suggestionPopup.dismissed = true
            event.accepted = true
          }
          break
        case Qt.Key_Backspace:
          if (text.length === 0 && chips.count > 0) {
            field.edit(chips.count - 1)
            event.accepted = true
          }
          break
        }
      }
    }
  }

  Row {
    id: trailingRow

    anchors.right: parent.right
    anchors.rightMargin: 10
    y: 8
    height: 28
    spacing: 2
  }

  // The rest of the row focuses the text field.
  MouseArea {
    anchors.fill: parent
    z: -1
    cursorShape: Qt.IBeamCursor
    onClicked: input.forceActiveFocus()
  }

  QtObject {
    id: suggestions

    property int index: 0
    readonly property var items: input.activeFocus && !suggestionPopup.dismissed
                                 ? MailUtils.suggestContacts(field.contacts, input.text,
                                                             field.taken, 6)
                                 : []
  }

  Popup {
    id: suggestionPopup

    // Escape hides the list until the text changes.
    property bool dismissed: false

    x: flow.x + (input.x > 0 ? Math.min(input.x, flow.width - width) : 0)
    y: flow.y + input.y + input.height + 6
    width: Math.min(380, field.width - flow.x - 10)
    padding: 4
    visible: suggestions.items.length > 0
    focus: false
    closePolicy: Popup.NoAutoClose

    Connections {
      target: input

      function onTextChanged() {
        suggestionPopup.dismissed = false
      }
    }

    background: Rectangle {
      radius: 8
      color: MailStyle.dark ? "#2e2e31" : "#ffffff"
      border.width: 1
      border.color: MailStyle.border
    }

    contentItem: Column {
      Repeater {
        model: suggestions.items

        delegate: Rectangle {
          id: suggestion

          required property var modelData
          required property int index

          width: suggestionPopup.availableWidth
          height: 46
          radius: 6
          color: index === suggestions.index ? MailStyle.selected
               : suggestionMouse.containsMouse ? MailStyle.hover
               : "transparent"

          MouseArea {
            id: suggestionMouse

            anchors.fill: parent
            hoverEnabled: true
            onEntered: suggestions.index = suggestion.index
            // On press, before the click could move the focus.
            onPressed: field.pick(suggestion.modelData)
          }

          RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 10

            LetterAvatar {
              Layout.preferredWidth: 30
              Layout.preferredHeight: 30
              name: suggestion.modelData.name || suggestion.modelData.email
              colorKey: suggestion.modelData.email
            }

            ColumnLayout {
              Layout.fillWidth: true
              spacing: 1

              Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: suggestion.modelData.name || ""
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: MailStyle.text
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
              }

              Label {
                Layout.fillWidth: true
                text: suggestion.modelData.email
                font.pixelSize: 12
                color: MailStyle.secondaryText
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
              }
            }
          }
        }
      }
    }
  }
}
