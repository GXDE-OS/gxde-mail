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
 * Adds a Google or Outlook account to GNOME Online Accounts (onlineSignIn).
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Layouts
import QtQuick.Templates as T

import "."

Item {
  id: page

  // "google", "outlook" or "outlookWork".
  property string kind: onlineSignIn.googleAvailable ? "google" : "outlook"
  readonly property bool busy: onlineSignIn.state.length > 0
  // How the last sign-in ended.
  property string message: ""
  property bool failed: false

  function choose(chosen) {
    if (!busy && (chosen !== "google" || onlineSignIn.googleAvailable))
      kind = chosen
    message = ""
  }

  Connections {
    target: onlineSignIn

    function onFailed(message) {
      page.message = message
      page.failed = true
    }

    function onAdded(accountId) {
      page.message = qsTr("The account is added; its mail is being synced.")
      page.failed = false
    }
  }

  // An account kind to sign in to.
  component Choice: T.AbstractButton {
    id: choice

    property string kindName
    property string mailIcon
    property string description

    readonly property bool current: page.kind === kindName

    Layout.fillWidth: true
    implicitHeight: 60
    hoverEnabled: true
    onClicked: page.choose(kindName)

    background: Rectangle {
      id: choiceBackground

      radius: 8
      color: choice.current ? MailStyle.selected
           : choice.hovered && choice.enabled ? MailStyle.hover
           : MailStyle.field
      border.width: 1
      border.color: choice.current ? MailStyle.accent : color

      Behavior on color {
        ColorAnimation { duration: 150 }
      }

      Behavior on border.color {
        ColorAnimation { duration: 180 }
      }
    }

    contentItem: RowLayout {
      spacing: 12
      opacity: choice.enabled ? 1 : 0.5

      MailIcon {
        Layout.leftMargin: 16
        Layout.preferredWidth: 22
        Layout.preferredHeight: 22
        name: choice.mailIcon
        color: choice.current ? MailStyle.accent : MailStyle.text
      }

      ColumnLayout {
        Layout.fillWidth: true
        Layout.rightMargin: 16
        spacing: 2

        Label {
          Layout.fillWidth: true
          text: choice.text
          font.pixelSize: 14
          font.weight: Font.DemiBold
          color: choice.current ? MailStyle.accent : MailStyle.text
          elide: Text.ElideRight
          horizontalAlignment: Text.AlignLeft

          Behavior on color {
            ColorAnimation { duration: 180 }
          }
        }

        Label {
          Layout.fillWidth: true
          text: choice.description
          font.pixelSize: 12
          color: MailStyle.secondaryText
          elide: Text.ElideRight
          horizontalAlignment: Text.AlignLeft
        }
      }
    }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    Item {
      Layout.fillWidth: true
      Layout.fillHeight: true

      Flickable {
        id: flickable

        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: form.implicitHeight + 48
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar { }

        ColumnLayout {
          id: form

          x: 32
          y: 24
          width: Math.min(flickable.width - 64, 600)
          spacing: 10
          enabled: !page.busy

          Label {
            Layout.fillWidth: true
            text: qsTr("Add a Google or Outlook Account")
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: MailStyle.text
            horizontalAlignment: Text.AlignLeft
          }

          Label {
            Layout.fillWidth: true
            text: qsTr("The account is added to GNOME Online Accounts, where other apps can use it too.")
            font.pixelSize: 13
            color: MailStyle.secondaryText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }

          Choice {
            Layout.topMargin: 8
            kindName: "google"
            mailIcon: "google_account"
            text: qsTr("Google")
            description: onlineSignIn.googleAvailable
                         ? qsTr("Gmail and Google Workspace")
                         : qsTr("Not offered by GNOME Online Accounts on this computer")
            enabled: onlineSignIn.googleAvailable
          }

          Choice {
            kindName: "outlook"
            mailIcon: "outlook_account"
            text: qsTr("Outlook")
            description: qsTr("Outlook.com, Hotmail and Microsoft 365")
          }

          Choice {
            kindName: "outlookWork"
            mailIcon: "work_account"
            text: qsTr("Outlook for Work or School")
            description: qsTr("With the tenant or client ID of your organization")
          }

          GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: page.kind === "outlookWork"
            onVisibleChanged: if (visible) workFieldsIn.restart()
            columns: 2

            NumberAnimation on opacity {
              id: workFieldsIn

              running: false
              from: 0
              to: 1
              duration: 180
              easing.type: Easing.OutQuad
            }

            columnSpacing: 16
            rowSpacing: 10

            Label {
              text: qsTr("Tenant ID")
              font.pixelSize: 13
              color: MailStyle.secondaryText
              horizontalAlignment: Text.AlignLeft
            }

            TextField {
              id: tenantField

              Layout.fillWidth: true
              placeholderText: qsTr("Optional")
              inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            }

            Label {
              text: qsTr("Client ID")
              font.pixelSize: 13
              color: MailStyle.secondaryText
              horizontalAlignment: Text.AlignLeft
            }

            TextField {
              id: clientField

              Layout.fillWidth: true
              placeholderText: qsTr("Optional")
              inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            }

            Item { }

            Label {
              Layout.fillWidth: true
              text: qsTr("Leave them empty unless your organization gives them to you.")
              font.pixelSize: 12
              color: MailStyle.secondaryText
              wrapMode: Text.Wrap
              horizontalAlignment: Text.AlignLeft
            }
          }

          Label {
            Layout.fillWidth: true
            Layout.topMargin: 8
            text: qsTr("Signing in is provided by GNOME Online Accounts, so the sign-in page will say you are signing in to GNOME.")
            font.pixelSize: 12
            color: MailStyle.secondaryText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }
        }
      }

      SmoothScroller {
        flickable: flickable
      }
    }

    Rectangle {
      Layout.fillWidth: true
      Layout.preferredHeight: 1
      color: MailStyle.border
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.margins: 12
      Layout.leftMargin: 20
      Layout.rightMargin: 20
      spacing: 10

      BusyIndicator {
        Layout.preferredWidth: 18
        Layout.preferredHeight: 18
        running: page.busy
        visible: running
      }

      Label {
        Layout.fillWidth: true
        text: onlineSignIn.state === "browser" ? qsTr("Finish signing in in the browser.")
            : onlineSignIn.state === "adding" ? qsTr("Adding the account…")
            : page.message
        font.pixelSize: 13
        color: page.failed && !page.busy ? MailStyle.danger : MailStyle.secondaryText
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignLeft
      }

      // For a browser other than the default one.
      Button {
        visible: onlineSignIn.state === "browser"
        text: qsTr("Copy Link")
        onClicked: {
          onlineSignIn.copyLink()
          text = qsTr("Copied")
        }
        onVisibleChanged: text = qsTr("Copy Link")
      }

      Button {
        visible: onlineSignIn.state === "browser"
        text: qsTr("Cancel")
        onClicked: onlineSignIn.cancel()
      }

      Button {
        visible: !page.busy
        highlighted: true
        text: qsTr("Sign In")
        onClicked: onlineSignIn.start(page.kind, tenantField.text, clientField.text)
      }
    }
  }
}
