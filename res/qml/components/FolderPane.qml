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
 * Left side bar: the sync button, the folders and the account.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Templates as T

import "."
import "MailUtils.js" as MailUtils

Rectangle {
  id: pane

  // Where a context menu opens.  Wayland opens a menu at the bottom left of
  // its parent, not at the place asked, nor at the cursor: the parent is this
  // point, moved to the click.
  Item {
    id: menuAnchor

    width: 1
    height: 1
  }

  // Opens menu at (x, y) in item.
  function popupAt(menu, item, x, y) {
    const point = item.mapToItem(pane, x, y)
    menuAnchor.x = point.x
    menuAnchor.y = point.y
    menu.popup(menuAnchor, 0, 0)
  }

  signal composeRequested()
  signal manageAccountsRequested()
  // Creating, renaming or deleting a label or folder could not start.
  signal changeFailed(string title, string error)

  readonly property var currentAccount: mailController.accountIndex >= 0
                                        ? mailController.accounts[mailController.accountIndex]
                                        : null
  // GOA often sets the name to the address itself.
  readonly property string accountName: currentAccount && currentAccount.name
                                        && currentAccount.name !== currentAccount.email
                                        ? currentAccount.name : ""

  // The labels sorted for display: system folders first, then user labels.
  // Each entry keeps the index the controller knows it by.
  readonly property var folders: {
    const labels = mailController.labels
    const rows = []
    for (let i = 0; i < labels.length; ++i) {
      const label = labels[i]
      rows.push({
        row: i,
        label: label,
        system: label.role.length > 0,
        rank: MailUtils.roleRank(label.role)
      })
    }
    rows.sort((a, b) => {
      if (a.system !== b.system)
        return a.system ? -1 : 1
      if (a.system)
        return a.rank - b.rank
      return a.label.name.localeCompare(b.label.name)
    })
    return rows
  }

  function folderTitle(label) {
    switch (label.role) {
    case "inbox": return qsTr("Inbox")
    case "unread": return qsTr("Unread")
    case "sent": return qsTr("Sent")
    case "drafts": return qsTr("Drafts")
    case "trash": return qsTr("Trash")
    case "spam": return qsTr("Spam")
    case "starred": return qsTr("Starred")
    case "important": return qsTr("Important")
    case "all": return qsTr("All Mail")
    case "archive": return qsTr("Archive")
    case "snoozed": return qsTr("Snoozed")
    }
    return MailUtils.labelLeaf(label.name)
  }

  // The delegate of the checked folder; the highlight follows it.
  property Item checkedEntry: null

  // Gmail has labels, the other servers folders.
  function newTitle() {
    return mailController.usesLabels ? qsTr("New Label") : qsTr("New Folder")
  }

  function createFolder() {
    nameDialog.labelRow = -1
    nameDialog.open()
  }

  function renameFolder(row) {
    nameDialog.labelRow = row
    nameDialog.open()
  }

  function deleteFolder(row) {
    deleteDialog.labelRow = row
    deleteDialog.open()
  }

  function positionAtCurrent() {
    for (let i = 0; i < folders.length; ++i) {
      if (folders[i].row === mailController.labelIndex) {
        const item = folderList.itemAtIndex(i)
        if (item)
          folderScroller.ensureVisible(item.y + item.rowOffset,
                                       item.y + item.rowOffset + MailStyle.rowHeight)
        else
          folderList.positionViewAtIndex(i, ListView.Contain)
        return
      }
    }
  }

  color: MailStyle.sideBar

  Connections {
    target: mailController

    function onLabelIndexChanged() {
      pane.positionAtCurrent()
    }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    // Compose and Sync, as rows like the folders: no background, a light gray
    // one under the mouse.
    component ActionRow: T.AbstractButton {
      id: actionRow

      property string mailIcon
      property color iconColor: MailStyle.text
      property string toolTip
      // The icon turns while it is so.
      property bool busy: false

      Layout.fillWidth: true
      Layout.preferredHeight: MailStyle.rowHeight
      hoverEnabled: true

      background: Rectangle {
        anchors.fill: parent
        anchors.leftMargin: MailStyle.rowMargin
        anchors.rightMargin: MailStyle.rowMargin
        radius: MailStyle.rowRadius
        color: actionRow.pressed ? MailStyle.buttonPress : MailStyle.hover
        opacity: actionRow.hovered || actionRow.pressed ? 1 : 0

        Behavior on opacity {
          NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
        }
      }

      contentItem: Item {
        MailIcon {
          id: actionIcon

          anchors.left: parent.left
          anchors.leftMargin: 24
          anchors.verticalCenter: parent.verticalCenter
          name: actionRow.mailIcon
          color: actionRow.busy ? MailStyle.secondaryText : actionRow.iconColor

          RotationAnimator on rotation {
            running: actionRow.busy
            from: 0
            to: 360
            duration: 1000
            loops: Animation.Infinite
            // Ends upright, rather than where it was.
            onRunningChanged: {
              if (!running)
                actionIcon.rotation = 0
            }
          }
        }

        Label {
          anchors.left: actionIcon.right
          anchors.leftMargin: 10
          anchors.right: parent.right
          anchors.rightMargin: MailStyle.rowMargin + 8
          anchors.verticalCenter: parent.verticalCenter
          text: actionRow.text
          font.pixelSize: 14
          color: actionRow.busy ? MailStyle.secondaryText : MailStyle.text
          elide: Text.ElideRight
          horizontalAlignment: Text.AlignLeft
        }
      }

      ToolTip.visible: hovered && toolTip.length > 0
      ToolTip.delay: 600
      ToolTip.text: toolTip
    }

    ActionRow {
      text: qsTr("Compose")
      mailIcon: "compose_email"
      toolTip: qsTr("Write a new message (Ctrl+N)")
      onClicked: pane.composeRequested()
    }

    // While it runs, the row tells what the sync is doing.
    ActionRow {
      text: mailController.busy && mailController.status.length > 0
            ? mailController.status : qsTr("Sync")
      mailIcon: "sync_email"
      toolTip: qsTr("Sync with the server (F5)")
      busy: mailController.busy
      enabled: !mailController.busy
      onClicked: mailController.refresh()
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.leftMargin: 14
      Layout.rightMargin: MailStyle.rowMargin + 2
      Layout.topMargin: 22 - 4
      Layout.bottomMargin: 8 - 4
      spacing: 0

      Label {
        Layout.fillWidth: true
        text: qsTr("Folders")
        font.pixelSize: 14
        color: MailStyle.secondaryText
        horizontalAlignment: Text.AlignLeft
      }

      IconButton {
        implicitWidth: 24
        implicitHeight: 24
        leftPadding: 4
        rightPadding: 4
        mailIcon: "add"
        iconSize: 14
        iconColor: MailStyle.secondaryText
        visible: pane.currentAccount !== null
        toolTip: pane.newTitle()
        onClicked: pane.createFolder()
      }
    }

    Item {
      Layout.fillWidth: true
      Layout.fillHeight: true

      ListView {
        id: folderList

        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: pane.folders
        onCountChanged: Qt.callLater(pane.positionAtCurrent)

        ScrollBar.vertical: ScrollBar { }

        // The selection, with its mark; slides from folder to folder.  It has
        // to scroll with the rows, so it lives in the content item, under the
        // delegates; an item declared in a ListView would not scroll.
        Item {
          id: folderHighlight

          readonly property Item target: pane.checkedEntry

          parent: folderList.contentItem
          x: 0
          y: target ? target.y + target.rowOffset : 0
          z: 0
          width: folderList.width
          height: MailStyle.rowHeight
          visible: target !== null

          Behavior on y {
            NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
          }

          Rectangle {
            anchors.fill: parent
            anchors.leftMargin: MailStyle.rowMargin
            anchors.rightMargin: MailStyle.rowMargin
            radius: MailStyle.rowRadius
            color: MailStyle.selected
          }

          Rectangle {
            anchors.left: parent.left
            anchors.leftMargin: MailStyle.rowMargin
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 16
            radius: 1.5
            color: MailStyle.accent
          }
        }

        delegate: Item {
          id: entry

          required property var modelData
          required property int index

          readonly property var label: modelData.label
          readonly property bool startsGroup: index > 0
                                             && pane.folders[index - 1].system !== modelData.system
          readonly property bool checked: modelData.row === mailController.labelIndex
          readonly property var icons: MailUtils.roleIcon(label.role)
          readonly property string mailIcon: modelData.system
                                             ? MailUtils.roleMailIcon(label.role) : ""
          readonly property real rowOffset: row.y

          onCheckedChanged: {
            if (checked)
              pane.checkedEntry = entry
          }
          Component.onCompleted: {
            if (checked)
              pane.checkedEntry = entry
          }

          z: 1
          width: ListView.view.width
          height: (startsGroup ? groupHeader.height : 0) + MailStyle.rowHeight

          Label {
            id: groupHeader

            anchors.left: parent.left
            anchors.leftMargin: 14
            visible: entry.startsGroup
            height: visible ? 52 : 0
            topPadding: 22
            text: qsTr("Labels")
            font.pixelSize: 14
            color: MailStyle.secondaryText
          }

          Item {
            id: row

            y: entry.startsGroup ? groupHeader.height : 0
            width: parent.width
            height: MailStyle.rowHeight

            // Hover only; the selection is folderHighlight.
            Rectangle {
              anchors.fill: parent
              anchors.leftMargin: MailStyle.rowMargin
              anchors.rightMargin: MailStyle.rowMargin
              radius: MailStyle.rowRadius
              color: MailStyle.hover
              opacity: rowMouse.containsMouse && !entry.checked ? 1 : 0

              Behavior on opacity {
                NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
              }
            }

            // The folders with a role; the selected one in the accent color,
            // like its name.
            MailIcon {
              anchors.left: parent.left
              anchors.leftMargin: 24
              anchors.verticalCenter: parent.verticalCenter
              visible: entry.mailIcon.length > 0
              name: entry.mailIcon
              color: entry.checked ? MailStyle.accent : MailStyle.secondaryText
            }

            GXThemeIcon {
              id: folderIcon

              anchors.left: parent.left
              anchors.leftMargin: 24 + 12 * (entry.modelData.system
                                             ? 0 : MailUtils.labelDepth(entry.label.name))
              anchors.verticalCenter: parent.verticalCenter
              width: 16
              height: 16
              // Keeps the place of the line icon, which has none of its own.
              opacity: entry.mailIcon.length > 0 ? 0 : entry.checked ? 1 : 0.8
              name: entry.icons[0]
              fallbackName: entry.icons[1]
              // Theme glyphs are dark; the dark theme lightens the plain ones.
              layer.enabled: MailStyle.dark && entry.modelData.system
              layer.effect: MultiEffect {
                brightness: 0.75
              }
            }

            Label {
              anchors.left: folderIcon.right
              anchors.leftMargin: 10
              anchors.right: countLabel.left
              anchors.rightMargin: 6
              anchors.verticalCenter: parent.verticalCenter
              text: pane.folderTitle(entry.label)
              font.pixelSize: 14
              font.weight: entry.checked ? Font.DemiBold : Font.Normal
              color: entry.checked ? MailStyle.accent : MailStyle.text
              elide: Text.ElideRight
              horizontalAlignment: Text.AlignLeft

              Behavior on color {
                ColorAnimation { duration: 180 }
              }
            }

            Label {
              id: countLabel

              anchors.right: parent.right
              anchors.rightMargin: MailStyle.rowMargin + 8
              anchors.verticalCenter: parent.verticalCenter
              text: entry.label.count > 0 ? entry.label.count : ""
              font.pixelSize: 11
              color: entry.checked ? MailStyle.accent : MailStyle.secondaryText

              Behavior on color {
                ColorAnimation { duration: 180 }
              }
            }

            MouseArea {
              id: rowMouse

              anchors.fill: parent
              anchors.leftMargin: MailStyle.rowMargin
              anchors.rightMargin: MailStyle.rowMargin
              hoverEnabled: true
              acceptedButtons: Qt.LeftButton | Qt.RightButton
              onClicked: mouse => {
                if (mouse.button === Qt.RightButton) {
                  folderMenu.labelRow = entry.modelData.row
                  folderMenu.editable = !entry.modelData.system
                                        && entry.label.source !== "unread"
                  pane.popupAt(folderMenu, rowMouse, mouse.x, mouse.y)
                } else {
                  mailController.labelIndex = entry.modelData.row
                }
              }
            }

            ToolTip.visible: rowMouse.containsMouse && !entry.modelData.system
            ToolTip.delay: 800
            ToolTip.text: entry.label.name
          }
        }

        // A folder's; those with a role are the server's own, and stay.
        Menu {
          id: folderMenu

          property int labelRow: -1
          property bool editable: false

          MenuItem {
            text: pane.newTitle() + "…"
            onTriggered: pane.createFolder()
          }

          MenuSeparator { }

          MenuItem {
            text: qsTr("Rename…")
            enabled: folderMenu.editable
            onTriggered: pane.renameFolder(folderMenu.labelRow)
          }

          MenuItem {
            text: qsTr("Delete…")
            enabled: folderMenu.editable
            onTriggered: pane.deleteFolder(folderMenu.labelRow)
          }
        }

        Label {
          anchors.centerIn: parent
          visible: folderList.count === 0
          text: mailController.busy ? qsTr("Loading…") : qsTr("No folders")
          color: MailStyle.tertiaryText
        }
      }

      SmoothScroller {
        id: folderScroller

        flickable: folderList
      }
    }

    // The account, at the place of "Settings" in the other GXDE apps; a
    // click lists the other accounts.
    T.AbstractButton {
      id: accountButton

      Layout.fillWidth: true
      Layout.leftMargin: MailStyle.rowMargin
      Layout.rightMargin: MailStyle.rowMargin
      Layout.topMargin: 6
      Layout.bottomMargin: 8
      Layout.preferredHeight: 52
      hoverEnabled: true
      // Without an account, a click goes to adding one.
      onClicked: {
        if (mailController.accounts.length === 0)
          pane.manageAccountsRequested()
        else
          accountMenu.popup(accountButton, 0, -accountMenu.implicitHeight - 4)
      }

      background: Rectangle {
        radius: 8
        color: accountButton.pressed ? MailStyle.buttonPress
             : accountButton.hovered ? MailStyle.hover
             : "transparent"
      }

      contentItem: RowLayout {
        spacing: 10

        Item {
          Layout.leftMargin: 6
          Layout.preferredWidth: 36
          Layout.preferredHeight: 36

          LetterAvatar {
            anchors.fill: parent
            name: pane.accountName || (pane.currentAccount ? pane.currentAccount.email : "?")
            colorKey: pane.currentAccount ? pane.currentAccount.email : ""
          }

          // Sync state: green when fine, red when the last sync failed.
          Rectangle {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: -1
            width: 11
            height: 11
            radius: 5.5
            visible: pane.currentAccount !== null && !mailController.busy
            color: pane.currentAccount && pane.currentAccount.error ? "#ff5a5a" : "#3fc77a"
            border.width: 2
            border.color: MailStyle.chrome
          }
        }

        ColumnLayout {
          Layout.fillWidth: true
          spacing: 1

          Label {
            Layout.fillWidth: true
            text: pane.accountName || (pane.currentAccount ? pane.currentAccount.email
                                                           : qsTr("No account"))
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: MailStyle.text
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignLeft
          }

          Label {
            Layout.fillWidth: true
            text: !pane.currentAccount ? qsTr("Click to add an account")
                : pane.accountName ? pane.currentAccount.email
                : pane.currentAccount.local ? qsTr("IMAP and SMTP")
                : qsTr("GNOME Online Account")
            font.pixelSize: 11
            color: MailStyle.secondaryText
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignLeft
          }
        }

        MailIcon {
          Layout.rightMargin: 8
          Layout.preferredWidth: 12
          Layout.preferredHeight: 12
          visible: mailController.accounts.length > 0
          name: "account_pop_up_menu_chevron_up"
          color: MailStyle.secondaryText
        }
      }

      ToolTip.visible: hovered && pane.currentAccount !== null
      ToolTip.delay: 600
      ToolTip.text: !pane.currentAccount ? ""
                  : pane.currentAccount.error
                    ? "%1\n%2".arg(pane.currentAccount.email).arg(pane.currentAccount.error)
                    : pane.currentAccount.email

      Menu {
        id: accountMenu

        Instantiator {
          model: mailController.accounts
          onObjectAdded: (index, object) => accountMenu.insertItem(index, object)
          onObjectRemoved: (index, object) => accountMenu.removeItem(object)

          MenuItem {
            required property var modelData
            required property int index

            text: modelData.name && modelData.name !== modelData.email
                  ? "%1 <%2>".arg(modelData.name).arg(modelData.email)
                  : modelData.email
            checkable: true
            checked: index === mailController.accountIndex
            onTriggered: mailController.accountIndex = index
          }
        }

        MenuSeparator { }

        MenuItem {
          text: qsTr("Manage Accounts…")
          onTriggered: pane.manageAccountsRequested()
        }
      }
    }
  }

  // A new label or folder, or a new name for one.
  Dialog {
    id: nameDialog

    // The label renamed; -1 for a new one.
    property int labelRow: -1
    readonly property var renamed: labelRow >= 0 && labelRow < mailController.labels.length
                                   ? mailController.labels[labelRow] : null
    readonly property string name: nameField.text.trim()
    // Why the name cannot be: empty, or another's.
    readonly property string problem: {
      if (name.length === 0)
        return " "
      if (renamed && name === renamed.name)
        return ""
      for (const label of mailController.labels) {
        if (label.name === name)
          return qsTr("“%1” is there already.").arg(name)
      }
      return ""
    }

    width: 400
    anchors.centerIn: Overlay.overlay
    modal: true
    title: renamed ? qsTr("Rename “%1”").arg(pane.folderTitle(renamed)) : pane.newTitle()
    standardButtons: Dialog.Cancel | Dialog.Ok
    Component.onCompleted: {
      standardButton(Dialog.Cancel).text = qsTr("Cancel")
      standardButton(Dialog.Ok).enabled = Qt.binding(() => problem.length === 0)
    }
    onAboutToShow: {
      standardButton(Dialog.Ok).text = renamed ? qsTr("Rename") : qsTr("Create")
      nameField.text = renamed ? renamed.name : ""
      nameField.selectAll()
      nameField.forceActiveFocus()
    }
    onAccepted: {
      const error = renamed ? mailController.renameFolder(labelRow, name)
                            : mailController.createFolder(name)
      if (error.length > 0)
        pane.changeFailed(renamed ? qsTr("Could not rename “%1”").arg(renamed.name)
                                  : qsTr("Could not create “%1”").arg(name), error)
    }

    contentItem: ColumnLayout {
      spacing: 8

      TextField {
        id: nameField

        Layout.fillWidth: true
        selectByMouse: true
        placeholderText: qsTr("Name")
        onAccepted: {
          if (nameDialog.problem.length === 0)
            nameDialog.accept()
        }
      }

      Label {
        Layout.fillWidth: true
        text: nameDialog.problem.trim().length > 0 ? nameDialog.problem
            : qsTr("A “/” puts it inside another, as in “Work/Reports”.")
        color: nameDialog.problem.trim().length > 0 ? MailStyle.danger : MailStyle.secondaryText
        font.pixelSize: 12
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignLeft
      }
    }
  }

  Dialog {
    id: deleteDialog

    property int labelRow: -1
    readonly property var label: labelRow >= 0 && labelRow < mailController.labels.length
                                 ? mailController.labels[labelRow] : null

    width: 400
    anchors.centerIn: Overlay.overlay
    modal: true
    title: label ? qsTr("Delete “%1”?").arg(label.name) : ""
    standardButtons: Dialog.Cancel | Dialog.Discard
    Component.onCompleted: {
      standardButton(Dialog.Cancel).text = qsTr("Cancel")
      standardButton(Dialog.Discard).text = qsTr("Delete")
    }
    onDiscarded: {
      close()
      const error = mailController.deleteFolder(labelRow)
      if (error.length > 0)
        pane.changeFailed(qsTr("Could not delete “%1”").arg(label.name), error)
    }

    contentItem: Label {
      // A Gmail label leaves the mail; a folder goes with it.
      text: deleteDialog.label && deleteDialog.label.source === "label"
            ? qsTr("The label is taken off its messages, which stay in All Mail.")
            : qsTr("The messages in it, and the folders inside it, are deleted from the server too.  This can’t be undone.")
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }
}
