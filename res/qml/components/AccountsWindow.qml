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
 * Account manager main.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Layouts
import QtQuick.Templates as T

import "."
import "MailUtils.js" as MailUtils

GXMainWindow {
  id: accountsWindow

  property string selectedId: ""
  property bool adding: false
  // Adding a Google or Outlook account (OnlineSignInPage).
  property bool signingIn: false
  property string addedEmail: ""
  property string addedId: ""

  readonly property var selected: {
    for (const account of mailController.accounts) {
      if (account.id === selectedId)
        return account
    }
    return null
  }

  readonly property int selectedIndex: {
    if (adding || signingIn)
      return -1
    const accounts = mailController.accounts
    for (let i = 0; i < accounts.length; ++i) {
      if (accounts[i].id === selectedId)
        return i
    }
    return -1
  }

  readonly property string pageKey: signingIn ? "+online" : adding ? "+imap" : selectedId

  onPageKeyChanged: pageIn.restart()

  function select(id) {
    adding = false
    signingIn = false
    selectedId = id
    editor.load(selected && selected.local ? mailController.accountSettings(id) : null)
  }

  function startAdding() {
    selectedId = ""
    signingIn = false
    adding = true
    editor.load(null)
    editor.focusFirst()
  }

  // kind: as OnlineSignInPage's, or "" to keep the one chosen.
  function startSigningIn(kind) {
    selectedId = ""
    adding = false
    signingIn = true
    signInPage.choose(kind || signInPage.kind)
  }

  width: 860
  height: 640
  minimumWidth: 700
  minimumHeight: 520
  title: qsTr("Accounts")
  windowColor: MailStyle.chrome
  transientParent: null
  aboutActionVisible: false
  quitActionVisible: false
  backgroundActionVisible: false

  titlebar.iconName: themeMailIcon
  titlebar.iconSource: themeMailIcon ? "" : "qrc:/icons/app/icon-512x512.png"
  titlebar.barHeight: MailStyle.titleBarHeight
  titlebar.backgroundTransparent: true
  titlebar.menuVisible: false

  Component.onCompleted: {
    if (mailController.accounts.length > 0)
      select(mailController.accounts[Math.max(0, mailController.accountIndex)].id)
    else if (onlineSignIn.available)
      startSigningIn("")
    else
      startAdding()
  }

  onClosing: {
    // Nobody is left to finish it, and GNOME's own sign-in would wait.
    if (onlineSignIn.state === "browser")
      onlineSignIn.cancel()
    Qt.callLater(accountsWindow.destroy)
  }

  Connections {
    target: mailController

    function onOnlineAccountAdded(accountId) {
      accountsWindow.addedId = accountId
    }

    function onAccountsChanged() {
      for (const account of mailController.accounts) {
        if (accountsWindow.addedEmail.length > 0
            && account.email.toLowerCase() === accountsWindow.addedEmail) {
          accountsWindow.addedEmail = ""
          accountsWindow.select(account.id)
          editor.showNotice(qsTr("The account is added; its mail is being synced."), false)
          return
        }
        if (accountsWindow.addedId.length > 0 && account.id === accountsWindow.addedId) {
          accountsWindow.addedId = ""
          accountsWindow.select(account.id)
          return
        }
      }
      // The shown account went away, e.g. removed.
      if (!accountsWindow.adding && !accountsWindow.signingIn
          && accountsWindow.selected === null) {
        if (mailController.accounts.length > 0)
          accountsWindow.select(mailController.accounts[0].id)
        else
          accountsWindow.startAdding()
      }
    }
  }

  // An action at the foot of the account list.
  component SideButton: T.AbstractButton {
    id: sideButton

    // A line icon (MailIcon).
    property string mailIcon
    property bool current: false

    Layout.fillWidth: true
    Layout.preferredHeight: MailStyle.rowHeight + 6
    hoverEnabled: true

    background: Item {
      anchors.fill: parent
      anchors.leftMargin: MailStyle.rowMargin
      anchors.rightMargin: MailStyle.rowMargin

      Rectangle {
        anchors.fill: parent
        radius: MailStyle.rowRadius
        color: sideButton.pressed ? MailStyle.buttonPress : MailStyle.hover
        opacity: sideButton.hovered && !sideButton.current ? 1 : 0

        Behavior on opacity {
          NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
        }
      }

      Rectangle {
        anchors.fill: parent
        radius: MailStyle.rowRadius
        color: MailStyle.selected
        opacity: sideButton.current ? 1 : 0

        Behavior on opacity {
          NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
        }
      }
    }

    contentItem: Item {
      MailIcon {
        id: sideIcon

        anchors.left: parent.left
        anchors.leftMargin: 28
        anchors.verticalCenter: parent.verticalCenter
        name: sideButton.mailIcon
        color: sideButton.current ? MailStyle.accent : MailStyle.text
      }

      Label {
        anchors.left: sideIcon.right
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: MailStyle.rowMargin + 8
        anchors.verticalCenter: parent.verticalCenter
        text: sideButton.text
        font.pixelSize: 14
        color: sideButton.current ? MailStyle.accent : MailStyle.text
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignLeft

        Behavior on color {
          ColorAnimation { duration: 180 }
        }
      }
    }
  }

  Item {
    anchors.fill: parent

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // The accounts.
    Rectangle {
      id: sideBar

      anchors.left: parent.left
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      width: 250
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
            id: accountList

            anchors.fill: parent
            clip: true
            model: mailController.accounts
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            currentIndex: accountsWindow.selectedIndex
            highlightFollowsCurrentItem: false

            highlight: Item {
              id: accountHighlight

              readonly property Item target: ListView.view ? ListView.view.currentItem : null

              width: ListView.view ? ListView.view.width : 0
              height: 54
              opacity: target !== null ? 1 : 0

              Binding on y {
                when: accountHighlight.target !== null
                value: accountHighlight.target ? accountHighlight.target.y : 0
                restoreMode: Binding.RestoreNone
              }

              Behavior on y {
                enabled: accountHighlight.opacity > 0.05
                NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
              }

              Behavior on opacity {
                NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
              }

              Rectangle {
                anchors.fill: parent
                anchors.leftMargin: MailStyle.rowMargin
                anchors.rightMargin: MailStyle.rowMargin
                radius: MailStyle.rowRadius
                color: MailStyle.selected
              }
            }

            delegate: T.AbstractButton {
              id: accountRow

              required property var modelData

              readonly property bool current: !accountsWindow.adding
                                              && !accountsWindow.signingIn
                                              && modelData.id === accountsWindow.selectedId

              width: ListView.view.width
              height: 54
              hoverEnabled: true
              onClicked: accountsWindow.select(modelData.id)

              background: Rectangle {
                anchors.fill: parent
                anchors.leftMargin: MailStyle.rowMargin
                anchors.rightMargin: MailStyle.rowMargin
                radius: MailStyle.rowRadius
                color: MailStyle.hover
                opacity: accountRow.hovered && !accountRow.current ? 1 : 0

                Behavior on opacity {
                  NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
                }
              }

              contentItem: Item {
                LetterAvatar {
                  id: rowAvatar

                  anchors.left: parent.left
                  anchors.leftMargin: 20
                  anchors.verticalCenter: parent.verticalCenter
                  width: 32
                  height: 32
                  name: MailUtils.accountName(accountRow.modelData) || accountRow.modelData.email
                  colorKey: accountRow.modelData.email
                  source: accountRow.modelData.avatar
                }

                Column {
                  anchors.left: rowAvatar.right
                  anchors.leftMargin: 10
                  anchors.right: parent.right
                  anchors.rightMargin: MailStyle.rowMargin + 8
                  anchors.verticalCenter: parent.verticalCenter
                  spacing: 2

                  Label {
                    width: parent.width
                    text: MailUtils.accountName(accountRow.modelData) || accountRow.modelData.email
                    font.pixelSize: 13
                    font.weight: accountRow.current ? Font.DemiBold : Font.Normal
                    color: accountRow.current ? MailStyle.accent : MailStyle.text
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft

                    Behavior on color {
                      ColorAnimation { duration: 180 }
                    }
                  }

                  Label {
                    width: parent.width
                    text: MailUtils.accountName(accountRow.modelData)
                          ? accountRow.modelData.email
                          : accountRow.modelData.local ? qsTr("IMAP and SMTP")
                          : qsTr("GNOME Online Account")
                    font.pixelSize: 11
                    color: MailStyle.secondaryText
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft
                  }
                }
              }
            }
          }

          SmoothScroller {
            flickable: accountList
          }
        }

        // Its settings add the accounts it signs in to with OAuth2, such as
        // Gmail and Exchange, and change or remove them.
        SideButton {
          visible: mailController.onlineAccountsAvailable
          mailIcon: "goa_connector"
          text: qsTr("Manage GNOME Online Accounts")
          onClicked: mailController.openOnlineAccounts()
        }

        SideButton {
          visible: onlineSignIn.available
          mailIcon: "add_online_account"
          text: qsTr("Add Google or Outlook")
          current: accountsWindow.signingIn
          onClicked: accountsWindow.startSigningIn("")
        }

        SideButton {
          mailIcon: "add"
          text: qsTr("Add IMAP/SMTP Account")
          current: accountsWindow.adding
          onClicked: accountsWindow.startAdding()
        }
      }
    }

    CardCorner {
      anchors.left: card.left
      anchors.top: card.top
    }

    // The account shown.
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

      ParallelAnimation {
        id: pageIn

        NumberAnimation {
          target: pages
          property: "opacity"
          from: 0
          to: 1
          duration: 200
          easing.type: Easing.OutQuad
        }

        NumberAnimation {
          target: pageShift
          property: "y"
          from: 12
          to: 0
          duration: 260
          easing.type: Easing.OutCubic
        }
      }

      Item {
        id: pages

        anchors.fill: parent
        anchors.margins: 1
        clip: true
        transform: Translate { id: pageShift }

        // A GNOME Online Accounts account: shown, and how GXDE Mail shows it.
        // 32 and 24 from the card, whose border is outside the pages.
        ColumnLayout {
          x: 31
          y: 23
          width: Math.min(parent.width - 62, 600)
          visible: !accountsWindow.adding && !accountsWindow.signingIn
                   && accountsWindow.selected !== null && !accountsWindow.selected.local
          spacing: 10

          Label {
            Layout.fillWidth: true
            text: accountsWindow.selected ? accountsWindow.selected.email : ""
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: MailStyle.text
            horizontalAlignment: Text.AlignLeft
            elide: Text.ElideMiddle
          }

          Label {
            Layout.fillWidth: true
            text: qsTr("This account comes from GNOME Online Accounts; change or remove it in the Online Accounts settings.")
            font.pixelSize: 13
            color: MailStyle.secondaryText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }

          Button {
            Layout.topMargin: 4
            visible: mailController.onlineAccountsAvailable
            text: qsTr("Open Online Accounts")
            onClicked: mailController.openOnlineAccounts()
          }

          Label {
            Layout.fillWidth: true
            Layout.topMargin: 18
            text: qsTr("In GXDE Mail")
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: MailStyle.text
            horizontalAlignment: Text.AlignLeft
          }

          AccountProfile {
            Layout.fillWidth: true
            account: accountsWindow.selected && !accountsWindow.selected.local
                     ? accountsWindow.selected : null
          }
        }

        OnlineSignInPage {
          id: signInPage

          anchors.fill: parent
          visible: accountsWindow.signingIn
        }

        AccountEditor {
          id: editor

          anchors.fill: parent
          visible: accountsWindow.adding
                   || (accountsWindow.selected !== null && accountsWindow.selected.local)
          syncError: accountsWindow.selected && !accountsWindow.adding
                     ? (accountsWindow.selected.error || "") : ""
          account: !accountsWindow.adding ? accountsWindow.selected : null

          onAdded: email => accountsWindow.addedEmail = email.toLowerCase()
          onSignInOnline: kind => accountsWindow.startSigningIn(kind)
          onRemoved: {
            accountsWindow.selectedId = ""
            accountsWindow.adding = false
          }
        }
      }
    }
  }
}
