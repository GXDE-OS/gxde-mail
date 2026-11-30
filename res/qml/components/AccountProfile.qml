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
 * How an account is shown in GXDE Mail: its picture and its name, which only
 * GXDE Mail shows.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Dialogs
import QtQuick.Layouts

import "."
import "MailUtils.js" as MailUtils

RowLayout {
  id: profile

  // An entry of mailController.accounts.
  property var account: null
  readonly property string accountId: account ? account.id : ""
  // The account's own name, shown when it has none of the user's.
  readonly property string ownName: !account ? ""
      : account.name && account.name !== account.email ? account.name : account.email

  function save() {
    if (!account || nameField.text.trim() === account.displayName)
      return
    error.text = mailController.setAccountDisplayName(accountId, nameField.text)
  }

  function setPicture(file) {
    error.text = mailController.setAccountAvatar(accountId, file)
  }

  function reset() {
    nameField.text = account ? account.displayName : ""
    error.text = ""
  }

  // Not each time the accounts change, which would undo what is being typed.
  onAccountIdChanged: reset()
  Component.onCompleted: reset()

  spacing: 18

  LetterAvatar {
    id: avatar

    Layout.alignment: Qt.AlignTop
    Layout.preferredWidth: 72
    Layout.preferredHeight: 72
    name: profile.account ? (MailUtils.accountName(profile.account) || profile.account.email)
                          : ""
    colorKey: profile.account ? profile.account.email : ""
    source: profile.account ? profile.account.avatar : ""

    HoverHandler {
      id: avatarHover

      cursorShape: Qt.PointingHandCursor
    }

    TapHandler {
      onTapped: pictureDialog.open()
    }

    ToolTip.visible: avatarHover.hovered
    ToolTip.delay: 500
    ToolTip.text: qsTr("Choose Picture…")
  }

  ColumnLayout {
    Layout.fillWidth: true
    spacing: 6

    Label {
      Layout.fillWidth: true
      text: qsTr("Display name")
      font.pixelSize: 13
      color: MailStyle.secondaryText
      horizontalAlignment: Text.AlignLeft
    }

    TextField {
      id: nameField

      Layout.fillWidth: true
      placeholderText: profile.ownName
      onEditingFinished: profile.save()
    }

    Label {
      Layout.fillWidth: true
      text: qsTr("Only shown in GXDE Mail; the name recipients see stays as it is.")
      font.pixelSize: 12
      color: MailStyle.tertiaryText
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }

    RowLayout {
      Layout.topMargin: 4
      spacing: 8

      Button {
        text: qsTr("Choose Picture…")
        onClicked: pictureDialog.open()
      }

      Button {
        visible: profile.account !== null && profile.account.ownAvatar
        text: qsTr("Remove Picture")
        onClicked: profile.setPicture("")
      }
    }

    Label {
      id: error

      Layout.fillWidth: true
      visible: text.length > 0
      font.pixelSize: 12
      color: MailStyle.danger
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }

  FileDialog {
    id: pictureDialog

    title: qsTr("Choose Picture")
    nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.gif *.webp)")]
    onAccepted: profile.setPicture(selectedFile)
  }
}
