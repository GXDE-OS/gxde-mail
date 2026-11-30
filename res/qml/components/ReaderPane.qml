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

  function loadBody() {
    bodyView.loadHtml(mailController.bodyHtml, "about:blank")
  }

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

  Connections {
    target: mailController

    function onSelectedMessageChanged() {
      pane.loadBody()
    }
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
        anchors.right: parent.right
        anchors.rightMargin: 20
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
        visible: mailController.bodyHtml.length > 0 && !pane.redrawingBody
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

        Component.onCompleted: pane.loadBody()
      }

      ColumnLayout {
        anchors.centerIn: parent
        visible: mailController.bodyHtml.length === 0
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
}
