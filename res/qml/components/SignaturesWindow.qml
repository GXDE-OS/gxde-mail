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
 * Email signature manager window.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T

import GxdeMail

import "."

GXMainWindow {
  id: signaturesWindow

  property string selectedId: ""
  property bool loading: false
  property int defaultsRevision: 0

  readonly property var selected: {
    for (const signature of signatureManager.signatures) {
      if (signature.id === selectedId)
        return signature
    }
    return null
  }

  function select(id) {
    save()
    selectedId = id
    loading = true
    nameField.text = selected ? selected.name : ""
    body.text = selected ? selected.html : ""
    loading = false
  }

  function save() {
    saveTimer.stop()
    if (selected === null || loading)
      return
    signatureManager.updateSignature(selectedId, nameField.text.trim(),
                                     editor.hasText ? editor.html() : "")
  }

  function addSignature() {
    select(signatureManager.addSignature())
    nameField.forceActiveFocus()
    nameField.selectAll()
  }

  function insertImage(url) {
    const copy = signatureManager.importImage(url)
    if (copy.toString().length === 0)
      return
    body.forceActiveFocus()
    editor.insertImage(copy)
  }

  width: 860
  height: 620
  minimumWidth: 700
  minimumHeight: 500
  title: qsTr("Signatures")
  windowColor: MailStyle.chrome
  transientParent: null
  aboutActionVisible: false
  quitActionVisible: false
  backgroundActionVisible: false

  titlebar.iconName: "document-edit"
  titlebar.barHeight: MailStyle.titleBarHeight
  titlebar.backgroundTransparent: true
  titlebar.menuVisible: false

  Component.onCompleted: {
    if (signatureManager.signatures.length > 0)
      select(signatureManager.signatures[0].id)
  }

  onClosing: {
    save()
    Qt.callLater(signaturesWindow.destroy)
  }

  Connections {
    target: signatureManager

    function onDefaultsChanged() {
      ++signaturesWindow.defaultsRevision
    }
  }

  Timer {
    id: saveTimer

    interval: 300
    onTriggered: signaturesWindow.save()
  }

  MessageEditor {
    id: editor

    textDocument: body.textDocument
    cursorPosition: body.cursorPosition
    selectionStart: body.selectionStart
    selectionEnd: body.selectionEnd
  }

  FileDialog {
    id: imageDialog

    title: qsTr("Insert Image")
    nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.gif *.webp)")]
    onAccepted: signaturesWindow.insertImage(selectedFile)
  }

  Shortcut {
    sequences: [StandardKey.Bold]
    enabled: body.activeFocus
    onActivated: editor.setBold(!editor.bold)
  }

  Shortcut {
    sequences: [StandardKey.Italic]
    enabled: body.activeFocus
    onActivated: editor.setItalic(!editor.italic)
  }

  Shortcut {
    sequences: [StandardKey.Underline]
    enabled: body.activeFocus
    onActivated: editor.setUnderline(!editor.underline)
  }

  Shortcut {
    sequence: "Ctrl+K"
    enabled: body.activeFocus
    onActivated: linkPopup.edit()
  }

  component Line: Rectangle {
    Layout.fillWidth: true
    Layout.leftMargin: 16
    Layout.rightMargin: 16
    Layout.preferredHeight: 1
    color: MailStyle.border
  }

  Item {
    anchors.fill: parent

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // The signatures.
    Rectangle {
      id: sideBar

      anchors.left: parent.left
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      width: 230
      color: MailStyle.sideBar

      ColumnLayout {
        anchors.fill: parent
        anchors.bottomMargin: 10
        spacing: 0

        Item {
          Layout.fillWidth: true
          Layout.fillHeight: true
          Layout.topMargin: 4

          ListView {
            id: signatureList

            anchors.fill: parent
            clip: true
            model: signatureManager.signatures
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds

            delegate: T.AbstractButton {
              id: signatureRow

              required property var modelData

              readonly property bool current: modelData.id === signaturesWindow.selectedId

              width: ListView.view.width
              height: MailStyle.rowHeight + 6
              hoverEnabled: true
              onClicked: signaturesWindow.select(modelData.id)

              background: Rectangle {
                anchors.fill: parent
                anchors.leftMargin: MailStyle.rowMargin
                anchors.rightMargin: MailStyle.rowMargin
                radius: MailStyle.rowRadius
                color: signatureRow.current ? MailStyle.selected
                     : signatureRow.hovered ? MailStyle.hover
                     : "transparent"
              }

              contentItem: Item {
                GXThemeIcon {
                  id: rowIcon

                  anchors.left: parent.left
                  anchors.leftMargin: 28
                  anchors.verticalCenter: parent.verticalCenter
                  width: 16
                  height: 16
                  name: "document-edit"
                  fallbackName: "accessories-text-editor"
                }

                Label {
                  anchors.left: rowIcon.right
                  anchors.leftMargin: 12
                  anchors.right: parent.right
                  anchors.rightMargin: MailStyle.rowMargin + 8
                  anchors.verticalCenter: parent.verticalCenter
                  text: signatureRow.modelData.name || qsTr("Untitled")
                  font.pixelSize: 14
                  font.weight: signatureRow.current ? Font.DemiBold : Font.Normal
                  color: signatureRow.current ? MailStyle.accent : MailStyle.text
                  elide: Text.ElideRight
                  horizontalAlignment: Text.AlignLeft
                }
              }
            }
          }

          SmoothScroller {
            flickable: signatureList
          }
        }

        T.AbstractButton {
          id: addButton

          Layout.fillWidth: true
          Layout.preferredHeight: MailStyle.rowHeight + 6
          hoverEnabled: true
          text: qsTr("New Signature")
          onClicked: signaturesWindow.addSignature()

          background: Rectangle {
            anchors.fill: parent
            anchors.leftMargin: MailStyle.rowMargin
            anchors.rightMargin: MailStyle.rowMargin
            radius: MailStyle.rowRadius
            color: addButton.pressed ? MailStyle.buttonPress
                 : addButton.hovered ? MailStyle.hover
                 : "transparent"
          }

          contentItem: Item {
            GXThemeIcon {
              id: addIcon

              anchors.left: parent.left
              anchors.leftMargin: 28
              anchors.verticalCenter: parent.verticalCenter
              width: 16
              height: 16
              name: "list-add"
              fallbackName: "list-add-symbolic"
            }

            Label {
              anchors.left: addIcon.right
              anchors.leftMargin: 12
              anchors.right: parent.right
              anchors.rightMargin: MailStyle.rowMargin + 8
              anchors.verticalCenter: parent.verticalCenter
              text: addButton.text
              font.pixelSize: 14
              color: MailStyle.text
              elide: Text.ElideRight
              horizontalAlignment: Text.AlignLeft
            }
          }
        }
      }
    }

    CardCorner {
      anchors.left: card.left
      anchors.top: card.top
    }

    Rectangle {
      id: card

      anchors.left: sideBar.right
      anchors.right: parent.right
      anchors.rightMargin: -1
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      anchors.bottomMargin: -1
      topLeftRadius: LayoutMirroring.enabled ? 0 : MailStyle.cardRadius
      topRightRadius: LayoutMirroring.enabled ? MailStyle.cardRadius : 0
      color: MailStyle.content
      border.width: 1
      border.color: MailStyle.border

      // No signatures yet.
      ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 400)
        visible: signaturesWindow.selected === null
        spacing: 12

        GXThemeIcon {
          Layout.alignment: Qt.AlignHCenter
          Layout.preferredWidth: 56
          Layout.preferredHeight: 56
          name: "document-edit"
          fallbackName: "accessories-text-editor"
          opacity: 0.6
        }

        Label {
          Layout.fillWidth: true
          text: qsTr("No signatures yet")
          font.pixelSize: 18
          font.weight: Font.DemiBold
          color: MailStyle.text
          horizontalAlignment: Text.AlignHCenter
        }

        Label {
          Layout.fillWidth: true
          text: qsTr("Signatures are added to the end of the messages you write.")
          font.pixelSize: 13
          color: MailStyle.secondaryText
          wrapMode: Text.Wrap
          horizontalAlignment: Text.AlignHCenter
        }

        Button {
          Layout.alignment: Qt.AlignHCenter
          Layout.topMargin: 4
          text: qsTr("New Signature")
          highlighted: true
          onClicked: signaturesWindow.addSignature()
        }
      }

      ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        visible: signaturesWindow.selected !== null
        spacing: 0

        RowLayout {
          Layout.fillWidth: true
          Layout.preferredHeight: 52
          Layout.leftMargin: 16
          Layout.rightMargin: 10
          spacing: 10

          Label {
            text: qsTr("Name")
            font.pixelSize: 13
            color: MailStyle.secondaryText
          }

          TextField {
            id: nameField

            Layout.fillWidth: true
            font.pixelSize: 15
            font.weight: Font.Medium
            color: MailStyle.text
            selectByMouse: true
            background: null
            horizontalAlignment: TextInput.AlignLeft
            placeholderText: qsTr("Untitled")
            onTextEdited: saveTimer.restart()
            Keys.onReturnPressed: body.forceActiveFocus()
            Keys.onEnterPressed: body.forceActiveFocus()
          }

          IconButton {
            iconName: "edit-delete"
            fallbackIconName: "user-trash"
            toolTip: qsTr("Delete this signature")
            onClicked: deleteDialog.open()
          }
        }

        Line { }

        Row {
          Layout.leftMargin: 10
          Layout.topMargin: 6
          Layout.bottomMargin: 2
          spacing: 2

          FormatBar {
            editor: editor
            onLinkRequested: linkPopup.edit()
          }

          Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 16
            color: MailStyle.border
          }

          IconButton {
            iconName: "insert-image"
            fallbackIconName: "image-x-generic"
            toolTip: qsTr("Insert image")
            onClicked: imageDialog.open()
          }
        }

        Item {
          Layout.fillWidth: true
          Layout.fillHeight: true

          Flickable {
            id: bodyFlick

            anchors.fill: parent
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            TextArea.flickable: TextArea {
              id: body

              textFormat: TextEdit.RichText
              wrapMode: TextEdit.Wrap
              leftPadding: 16
              rightPadding: 16
              topPadding: 8
              bottomPadding: 16
              font.pixelSize: 14
              color: MailStyle.text
              placeholderText: qsTr("Write your signature…")
              placeholderTextColor: MailStyle.tertiaryText
              selectByMouse: true
              persistentSelection: true
              background: null
              onTextChanged: {
                if (!signaturesWindow.loading)
                  saveTimer.restart()
              }
            }

            ScrollBar.vertical: ScrollBar { }
          }

          SmoothScroller {
            flickable: bodyFlick
          }
        }

        Line { }

        ColumnLayout {
          Layout.fillWidth: true
          Layout.leftMargin: 16
          Layout.rightMargin: 16
          Layout.topMargin: 10
          Layout.bottomMargin: 12
          spacing: 4

          Label {
            text: qsTr("Use by default")
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: MailStyle.text
          }

          Label {
            Layout.fillWidth: true
            visible: mailController.accounts.length === 0
            text: qsTr("Add an account to set a default signature.")
            font.pixelSize: 12
            color: MailStyle.tertiaryText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }

          Repeater {
            model: mailController.accounts

            delegate: RowLayout {
              id: accountRow

              required property var modelData

              Layout.fillWidth: true
              spacing: 12

              LetterAvatar {
                Layout.preferredWidth: 22
                Layout.preferredHeight: 22
                name: accountRow.modelData.name || accountRow.modelData.email
                colorKey: accountRow.modelData.email
              }

              Label {
                Layout.fillWidth: true
                text: accountRow.modelData.email
                font.pixelSize: 13
                color: MailStyle.text
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignLeft
              }

              CheckBox {
                text: qsTr("New messages")
                checked: signaturesWindow.defaultsRevision >= 0
                         && signatureManager.defaultSignature(accountRow.modelData.id, false)
                            === signaturesWindow.selectedId
                onToggled: signatureManager.setDefaultSignature(
                               accountRow.modelData.id, false,
                               checked ? signaturesWindow.selectedId : "")
              }

              CheckBox {
                text: qsTr("Replies and forwards")
                checked: signaturesWindow.defaultsRevision >= 0
                         && signatureManager.defaultSignature(accountRow.modelData.id, true)
                            === signaturesWindow.selectedId
                onToggled: signatureManager.setDefaultSignature(
                               accountRow.modelData.id, true,
                               checked ? signaturesWindow.selectedId : "")
              }
            }
          }

          Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            visible: signatureManager.error.length > 0
            text: signatureManager.error
            font.pixelSize: 12
            color: MailStyle.danger
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }
        }
      }

      LinkPopup {
        id: linkPopup

        editor: editor
        textArea: body
      }
    }
  }

  Dialog {
    id: deleteDialog

    width: 380
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Delete “%1”?").arg(signaturesWindow.selected
                                    ? (signaturesWindow.selected.name || qsTr("Untitled")) : "")
    standardButtons: Dialog.Cancel | Dialog.Discard
    Component.onCompleted: {
      standardButton(Dialog.Cancel).text = qsTr("Cancel")
      standardButton(Dialog.Discard).text = qsTr("Delete")
    }
    onDiscarded: {
      close()
      saveTimer.stop()
      const removed = signaturesWindow.selectedId
      signaturesWindow.selectedId = ""
      signatureManager.removeSignature(removed)
      signaturesWindow.select(signatureManager.signatures.length > 0
                              ? signatureManager.signatures[0].id : "")
    }

    contentItem: Label {
      text: qsTr("This can’t be undone.")
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }
}
