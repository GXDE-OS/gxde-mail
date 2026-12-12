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
 * Shows the selected message.  It lies on the content card, like the
 * message list.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Dialogs
import QtQuick.Layouts
import QtWebEngine

import GxdeMail

import "."
import "MailUtils.js" as MailUtils

Item {
  id: pane

  readonly property bool hasMessage: mailController.messageIndex >= 0
  readonly property var address: MailUtils.parseAddress(mailController.sender)
  // Hides the body for a moment; see the ExposureWatcher.
  property bool redrawingBody: false

  // The message is to be answered; kind as MailController.respond() takes it.
  signal respondRequested(string kind)

  // Links in mail open outside, in the browser or the mail program.
  function openLink(url) {
    const scheme = url.substring(0, url.indexOf(":")).toLowerCase()
    if (scheme === "http" || scheme === "https" || scheme === "mailto") {
      Qt.openUrlExternally(url)
      return true
    }
    return false
  }

  // Where the body's menu opens.  Wayland opens a menu at the bottom left of
  // its parent, not at the place asked: the parent is this point, moved to
  // the click.  So is it for WebEngine's own menu, which this one stands for.
  Item {
    id: menuAnchor

    width: 1
    height: 1
  }

  // Exposure watcher watches if window is back on sight. If yes, refresh Chromium.
  // Prevents email render blacks out from resuming.
  ExposureWatcher {
    window: pane.Window.window

    onReexposed: {
      pane.redrawingBody = true
      pane.redrawingBody = false
    }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0
    visible: pane.hasMessage

    // Header: the subject, like the conversation title of the other GXDE apps.
    Item {
      Layout.fillWidth: true
      Layout.preferredHeight: MailStyle.headerHeight - 1

      Label {
        id: subjectLabel

        anchors.left: parent.left
        anchors.leftMargin: 28
        anchors.right: actions.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: mailController.subject || qsTr("(No subject)")
        font.pixelSize: 16
        font.weight: Font.Bold
        color: MailStyle.text
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignLeft

        HoverHandler {
          id: subjectHover
        }

        ToolTip.visible: subjectHover.hovered && truncated
        ToolTip.delay: 600
        ToolTip.text: text
      }

      Row {
        id: actions

        anchors.right: parent.right
        anchors.rightMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        IconButton {
          mailIcon: "reply"
          iconSize: 18
          enabled: mailController.canRespond
          toolTip: qsTr("Reply") + " (Ctrl+R)"
          onClicked: pane.respondRequested("reply")
        }

        IconButton {
          mailIcon: "reply_all"
          iconSize: 18
          enabled: mailController.canRespond
          toolTip: qsTr("Reply All") + " (Ctrl+Shift+R)"
          onClicked: pane.respondRequested("replyAll")
        }

        IconButton {
          mailIcon: "forward"
          iconSize: 18
          enabled: mailController.canRespond
          toolTip: qsTr("Forward") + " (Ctrl+L)"
          onClicked: pane.respondRequested("forward")
        }
      }
    }

    Rectangle {
      Layout.fillWidth: true
      Layout.preferredHeight: 1
      color: MailStyle.border
    }

    // Sender.
    RowLayout {
      Layout.fillWidth: true
      Layout.leftMargin: 28
      Layout.rightMargin: 24
      Layout.topMargin: 18
      Layout.bottomMargin: 10
      spacing: 12

      LetterAvatar {
        Layout.preferredWidth: 38
        Layout.preferredHeight: 38
        name: pane.address.name
        colorKey: pane.address.email || pane.address.name
      }

      ColumnLayout {
        Layout.fillWidth: true
        spacing: 3

        Label {
          Layout.fillWidth: true
          text: pane.address.name || qsTr("(Unknown sender)")
          font.pixelSize: 14
          font.weight: Font.DemiBold
          color: MailStyle.text
          elide: Text.ElideRight
          horizontalAlignment: Text.AlignLeft
        }

        Label {
          Layout.fillWidth: true
          text: pane.address.email
          visible: text.length > 0 && text !== pane.address.name
          font.pixelSize: 12
          color: MailStyle.tertiaryText
          elide: Text.ElideRight
          horizontalAlignment: Text.AlignLeft
        }
      }

      Label {
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: 2
        text: mailController.date > 0 ? MailUtils.longDate(mailController.date, Qt.locale())
                                      : mailController.dateText
        font.pixelSize: 12
        color: MailStyle.tertiaryText
      }
    }

    // Envelope addresses: From, To, Cc, Bcc.
    GridLayout {
      Layout.fillWidth: true
      Layout.leftMargin: 28
      Layout.rightMargin: 24
      Layout.bottomMargin: 10
      visible: mailController.sender.length > 0 || mailController.to.length > 0
               || mailController.cc.length > 0 || mailController.bcc.length > 0
      columns: 2
      columnSpacing: 10
      rowSpacing: 3

      Label {
        Layout.alignment: Qt.AlignTop
        visible: mailController.sender.length > 0
        text: qsTr("From:")
        font.pixelSize: 12
        color: MailStyle.tertiaryText
      }

      Label {
        Layout.fillWidth: true
        visible: mailController.sender.length > 0
        text: mailController.sender
        font.pixelSize: 12
        color: MailStyle.secondaryText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
      }

      Label {
        Layout.alignment: Qt.AlignTop
        visible: mailController.to.length > 0
        text: qsTr("To:")
        font.pixelSize: 12
        color: MailStyle.tertiaryText
      }

      Label {
        Layout.fillWidth: true
        visible: mailController.to.length > 0
        text: mailController.to
        font.pixelSize: 12
        color: MailStyle.secondaryText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
      }

      Label {
        Layout.alignment: Qt.AlignTop
        visible: mailController.cc.length > 0
        text: qsTr("Cc:")
        font.pixelSize: 12
        color: MailStyle.tertiaryText
      }

      Label {
        Layout.fillWidth: true
        visible: mailController.cc.length > 0
        text: mailController.cc
        font.pixelSize: 12
        color: MailStyle.secondaryText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
      }

      Label {
        Layout.alignment: Qt.AlignTop
        visible: mailController.bcc.length > 0
        text: qsTr("Bcc:")
        font.pixelSize: 12
        color: MailStyle.tertiaryText
      }

      Label {
        Layout.fillWidth: true
        visible: mailController.bcc.length > 0
        text: mailController.bcc
        font.pixelSize: 12
        color: MailStyle.secondaryText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
      }
    }

    // Attachments of the selected message.
    Flow {
      Layout.fillWidth: true
      Layout.leftMargin: 28
      Layout.rightMargin: 24
      Layout.topMargin: 2
      Layout.bottomMargin: 12
      visible: mailController.attachments.length > 0
      spacing: 8

      Repeater {
        model: mailController.attachments

        delegate: Rectangle {
          id: attachmentChip

          required property var modelData

          width: Math.min(attachmentRow.implicitWidth + 16, 300)
          height: 44
          radius: 8
          color: attachmentMouse.containsMouse && modelData.downloaded
                 ? MailStyle.hover : MailStyle.field
          border.width: 1
          border.color: MailStyle.border
          opacity: modelData.downloaded ? 1 : 0.6

          MouseArea {
            id: attachmentMouse

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: modelData.downloaded ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: {
              if (modelData.downloaded && !mailController.openAttachment(modelData.path)) {
                attachmentErrorDialog.error = qsTr("Could not open “%1”.").arg(modelData.name)
                attachmentErrorDialog.open()
              }
            }
          }

          RowLayout {
            id: attachmentRow

            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 6
            spacing: 8

            GXThemeIcon {
              Layout.preferredWidth: 24
              Layout.preferredHeight: 24
              name: attachmentChip.modelData.iconName
              fallbackName: attachmentChip.modelData.fallbackIconName || "text-x-generic"
            }

            ColumnLayout {
              Layout.fillWidth: true
              Layout.maximumWidth: 200
              spacing: 0

              Label {
                Layout.fillWidth: true
                text: attachmentChip.modelData.name
                font.pixelSize: 13
                color: MailStyle.text
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignLeft
              }

              Label {
                Layout.fillWidth: true
                text: attachmentChip.modelData.downloaded
                      ? attachmentChip.modelData.sizeText
                      : qsTr("Not cached")
                font.pixelSize: 11
                color: MailStyle.tertiaryText
                horizontalAlignment: Text.AlignLeft
              }
            }

            IconButton {
              implicitWidth: 24
              implicitHeight: 24
              enabled: attachmentChip.modelData.downloaded
              iconName: "document-save"
              fallbackIconName: "folder-download"
              iconSize: 14
              toolTip: qsTr("Save As…")
              onClicked: {
                saveDialog.sourcePath = attachmentChip.modelData.path
                saveDialog.selectedFile = mailController.suggestedSaveUrl(
                    attachmentChip.modelData.name)
                saveDialog.open()
              }
            }
          }

          ToolTip.visible: attachmentMouse.containsMouse
          ToolTip.delay: 600
          ToolTip.text: attachmentChip.modelData.name
        }
      }
    }

    // The body.  Mail is written for a white page, so it gets a white sheet
    // where the card is not plain white: the dark theme, or a background
    // picture showing through.
    Rectangle {
      Layout.fillWidth: true
      Layout.fillHeight: true
      Layout.leftMargin: MailStyle.bodySheet ? 20 : 12
      Layout.rightMargin: MailStyle.bodySheet ? 20 : 4
      Layout.bottomMargin: MailStyle.bodySheet ? 20 : 0
      radius: MailStyle.bodySheet ? 10 : 0
      color: "#ffffff"

      WebEngineView {
        id: bodyView

        anchors.fill: parent
        anchors.margins: MailStyle.bodySheet ? 8 : 0
        backgroundColor: "#ffffff"
        readonly property bool hasBody: String(mailController.bodyUrl).length > 0
        visible: hasBody && !pane.redrawingBody
        url: hasBody ? mailController.bodyUrl : "about:blank"
        settings.javascriptEnabled: false
        settings.pluginsEnabled: false
        settings.localContentCanAccessRemoteUrls: false
        settings.localContentCanAccessFileUrls: false
        settings.autoLoadImages: true

        onNavigationRequested: function(request) {
          if (pane.openLink(String(request.url))) {
            request.reject()
            return
          }
          request.accept()
        }

        onContextMenuRequested: function(request) {
          request.accepted = true
          bodyMenu.link = String(request.linkUrl)
          bodyMenu.image = request.mediaType === ContextMenuRequest.MediaTypeImage
          bodyMenu.selection = request.selectedText.length > 0
          const point = bodyView.mapToItem(pane, request.position.x, request.position.y)
          menuAnchor.x = point.x
          menuAnchor.y = point.y
          bodyMenu.popup(menuAnchor, 0, 0)
        }
      }

      ColumnLayout {
        anchors.centerIn: parent
        visible: !bodyView.hasBody
        spacing: 10

        // The body comes from the server; the icon breathes meanwhile.
        MailIcon {
          Layout.alignment: Qt.AlignHCenter
          Layout.preferredWidth: 40
          Layout.preferredHeight: 40
          visible: mailController.bodyFetching
          name: "downloading_email"
          color: MailStyle.accent

          SequentialAnimation on opacity {
            running: mailController.bodyFetching
            loops: Animation.Infinite
            NumberAnimation { from: 1; to: 0.35; duration: 700; easing.type: Easing.InOutSine }
            NumberAnimation { from: 0.35; to: 1; duration: 700; easing.type: Easing.InOutSine }
          }
        }

        BusyIndicator {
          Layout.alignment: Qt.AlignHCenter
          Layout.preferredWidth: 28
          Layout.preferredHeight: 28
          running: mailController.busy && !mailController.bodyFetching
          visible: running
        }

        Label {
          Layout.alignment: Qt.AlignHCenter
          text: mailController.bodyFetching ? qsTr("Downloading the message…")
              : mailController.busy ? qsTr("Loading message…")
              : qsTr("No message body available")
          color: "#8e8e90"
        }
      }
    }
  }

  // Nothing selected.
  ColumnLayout {
    anchors.centerIn: parent
    visible: !pane.hasMessage
    spacing: 12

    MailIcon {
      Layout.alignment: Qt.AlignHCenter
      Layout.preferredWidth: 88
      Layout.preferredHeight: 88
      name: "mail_opened"
      color: MailStyle.tertiaryText
      opacity: 0.6
    }

    Label {
      Layout.alignment: Qt.AlignHCenter
      text: qsTr("Select a message to read")
      font.pixelSize: 15
      color: MailStyle.secondaryText
    }

    Label {
      Layout.alignment: Qt.AlignHCenter
      text: qsTr("↑ ↓ to move between messages · Ctrl+F to search")
      font.pixelSize: 12
      color: MailStyle.tertiaryText
    }
  }

  Menu {
    id: bodyMenu

    // What was clicked.
    property string link
    property bool image: false
    property bool selection: false

    MenuItem {
      text: qsTr("Open Link")
      visible: bodyMenu.link.length > 0
      height: visible ? implicitHeight : 0
      onTriggered: pane.openLink(bodyMenu.link)
    }

    MenuItem {
      text: qsTr("Copy Link")
      visible: bodyMenu.link.length > 0
      height: visible ? implicitHeight : 0
      onTriggered: bodyView.triggerWebAction(WebEngineView.CopyLinkToClipboard)
    }

    MenuItem {
      text: qsTr("Copy Image")
      visible: bodyMenu.image
      height: visible ? implicitHeight : 0
      onTriggered: bodyView.triggerWebAction(WebEngineView.CopyImageToClipboard)
    }

    MenuSeparator {
      visible: bodyMenu.link.length > 0 || bodyMenu.image
      height: visible ? implicitHeight : 0
    }

    MenuItem {
      text: qsTr("Copy")
      enabled: bodyMenu.selection
      onTriggered: bodyView.triggerWebAction(WebEngineView.Copy)
    }

    MenuItem {
      text: qsTr("Select All")
      onTriggered: bodyView.triggerWebAction(WebEngineView.SelectAll)
    }
  }

  FileDialog {
    id: saveDialog

    property string sourcePath: ""

    title: qsTr("Save Attachment")
    fileMode: FileDialog.SaveFile
    onAccepted: {
      const error = mailController.saveAttachment(sourcePath, selectedFile)
      if (error.length > 0) {
        attachmentErrorDialog.error = error
        attachmentErrorDialog.open()
      }
    }
  }

  Dialog {
    id: attachmentErrorDialog

    property string error

    width: 400
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Attachment")
    standardButtons: Dialog.Ok
    Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("OK")

    contentItem: Label {
      text: attachmentErrorDialog.error
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }
}
