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
 * The message list of the current folder, with its search field.  It has no
 * background of its own: it lies on the content card.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Effects
import QtQuick.Layouts

import "."
import "MailUtils.js" as MailUtils

Item {
  id: pane

  property string folderTitle
  property string folderRole
  readonly property bool outgoingFolder: folderRole === "sent" || folderRole === "drafts"
  // The name a label or folder is shown by.
  property var labelTitle: label => label.name
  // Messages in the folder, loaded or not.
  property int folderTotal
  readonly property string filterText: searchField.text.trim().toLowerCase()
  readonly property alias count: messageModel.count

  // The selected message is to be answered; kind as MailController.respond()
  // takes it.
  signal respondRequested(string kind)

  function focusList() {
    list.forceActiveFocus()
  }

  function focusSearch() {
    searchField.forceActiveFocus()
    searchField.selectAll()
  }

  // Moves the selection by delta rows of the list.
  function step(delta) {
    if (messageModel.count === 0)
      return
    const current = list.currentIndex < 0 ? (delta > 0 ? -1 : messageModel.count) : list.currentIndex
    const next = Math.max(0, Math.min(messageModel.count - 1, current + delta))
    mailController.messageIndex = messageModel.get(next).row
  }

  // Every message the controller handed over, parsed once.  Each entry is
  // also a messageModel row; haystack is what the search looks in.
  property var allRows: []
  property int syncedGeneration: -1
  // For each controller row, its index in messageModel; undefined when the
  // search hides it.
  property var modelIndexOfRow: []
  // True while sync() updates list.currentIndex from a background reload so
  // the viewport stays wherever the user scrolled.
  property bool suppressScrollOnCurrent: false

  function matches(entry) {
    return filterText.length === 0 || entry.haystack.indexOf(filterText) >= 0
  }

  function buildEntry(message, row) {
    const address = MailUtils.parseAddress(message.from)
    const recipientText = MailUtils.recipientSummary(
        message.to, message.cc, message.bcc)
    return {
      row: row,
      messageId: message.id,
      subject: message.subject,
      senderName: address.name,
      senderEmail: address.email,
      recipientText: recipientText,
      date: message.date,
      hasAttachments: Boolean(message.hasAttachments),
      labels: message.labels,
      folderIds: message.folderIds,
      haystack: (message.subject + "\n" + message.from + "\n"
                 + (message.to || "") + "\n" + (message.cc || "") + "\n"
                 + (message.bcc || "")).toLowerCase()
    }
  }

  function modelRow(entry) {
    return {
      row: entry.row,
      messageId: entry.messageId,
      subject: entry.subject,
      senderName: entry.senderName,
      senderEmail: entry.senderEmail,
      recipientText: entry.recipientText,
      date: entry.date,
      hasAttachments: entry.hasAttachments
    }
  }

  // Appends the entries the search lets through to messageModel; without
  // their lists, which a ListModel cannot hold.
  function show(entries) {
    const shown = []
    for (const entry of entries) {
      if (!matches(entry))
        continue
      modelIndexOfRow[entry.row] = messageModel.count + shown.length
      shown.push(modelRow(entry))
    }
    if (shown.length > 0)
      messageModel.append(shown)
  }

  function diffModel(shown) {
    const targetIds = {}
    for (let i = 0; i < shown.length; ++i)
      targetIds[shown[i].messageId] = true

    for (let i = messageModel.count - 1; i >= 0; --i) {
      if (!targetIds[messageModel.get(i).messageId])
        messageModel.remove(i)
    }

    for (let i = 0; i < shown.length; ++i) {
      const target = shown[i]
      if (i < messageModel.count && messageModel.get(i).messageId === target.messageId) {
        const cur = messageModel.get(i)
        if (cur.row !== target.row || cur.subject !== target.subject
            || cur.senderName !== target.senderName
            || cur.senderEmail !== target.senderEmail
            || cur.recipientText !== target.recipientText
            || cur.date !== target.date
            || cur.hasAttachments !== target.hasAttachments) {
          messageModel.set(i, target)
        }
        continue
      }
      let found = -1
      for (let j = i + 1; j < messageModel.count; ++j) {
        if (messageModel.get(j).messageId === target.messageId) {
          found = j
          break
        }
      }
      if (found >= 0) {
        messageModel.move(found, i, 1)
        messageModel.set(i, target)
      } else {
        messageModel.insert(i, target)
      }
    }

    while (messageModel.count > shown.length)
      messageModel.remove(messageModel.count - 1)
  }

  // Keeps messageModel in step with the controller.  A page loaded later is
  // only appended; updates within the same folder are diffed in place so the
  // list does not clear or jump during sync.
  function sync() {
    const generation = mailController.messagesGeneration
    const replaced = generation !== syncedGeneration
    if (replaced) {
      allRows = []
      modelIndexOfRow = []
      messageModel.clear()
      syncedGeneration = generation

      const messages = mailController.messageSlice(0)
      const fresh = []
      for (let i = 0; i < messages.length; ++i) {
        const entry = buildEntry(messages[i], i)
        allRows.push(entry)
        fresh.push(entry)
      }
      show(fresh)
      syncCurrent()
      return
    }

    const messages = mailController.messageSlice(0)
    let appendOnly = messages.length >= allRows.length
    if (appendOnly) {
      for (let i = 0; i < allRows.length; ++i) {
        const m = messages[i]
        const r = allRows[i]
        const addr = MailUtils.parseAddress(m.from)
        const recip = MailUtils.recipientSummary(m.to, m.cc, m.bcc)
        if (m.id !== r.messageId || m.subject !== r.subject
            || m.date !== r.date || addr.email !== r.senderEmail
            || addr.name !== r.senderName || recip !== r.recipientText
            || Boolean(m.hasAttachments) !== r.hasAttachments) {
          appendOnly = false
          break
        }
        r.labels = m.labels
        r.folderIds = m.folderIds
      }
    }

    if (appendOnly) {
      const start = allRows.length
      const fresh = []
      for (let i = start; i < messages.length; ++i) {
        const entry = buildEntry(messages[i], i)
        allRows.push(entry)
        fresh.push(entry)
      }
      show(fresh)
      suppressScrollOnCurrent = true
      syncCurrent()
      suppressScrollOnCurrent = false
      return
    }

    // Same folder changed in the middle/top (e.g. new mail arrived during sync).
    const atTop = list.contentY <= list.originY + 2
    const savedY = list.contentY
    let anchorId = ""
    let anchorDelta = 0
    if (!atTop && messageModel.count > 0) {
      let anchorIdx = list.indexAt(list.contentX + 8, list.contentY + 8)
      if (anchorIdx < 0)
        anchorIdx = Math.max(0, Math.min(messageModel.count - 1,
                                         Math.floor((list.contentY - list.originY) / 64)))
      anchorId = messageModel.get(anchorIdx).messageId
      anchorDelta = (list.originY + anchorIdx * 64) - list.contentY
    }

    allRows = []
    modelIndexOfRow = []
    const shown = []
    const shownIndexById = {}
    for (let i = 0; i < messages.length; ++i) {
      const entry = buildEntry(messages[i], i)
      allRows.push(entry)
      if (matches(entry)) {
        modelIndexOfRow[entry.row] = shown.length
        shownIndexById[entry.messageId] = shown.length
        shown.push(modelRow(entry))
      }
    }
    diffModel(shown)

    suppressScrollOnCurrent = true
    syncCurrent()
    suppressScrollOnCurrent = false

    if (atTop) {
      list.contentY = list.originY
    } else if (anchorId.length > 0 && shownIndexById[anchorId] !== undefined) {
      const maxY = Math.max(list.originY, list.originY + list.contentHeight - list.height)
      list.contentY = Math.max(list.originY,
                               Math.min(maxY, list.originY + shownIndexById[anchorId] * 64 - anchorDelta))
    } else {
      const maxY = Math.max(list.originY, list.originY + list.contentHeight - list.height)
      list.contentY = Math.max(list.originY, Math.min(maxY, savedY))
    }
  }

  // The search changed: list the cached entries again.
  function refilter() {
    modelIndexOfRow = []
    messageModel.clear()
    show(allRows)
    syncCurrent()
  }

  function syncCurrent() {
    const index = modelIndexOfRow[mailController.messageIndex]
    list.currentIndex = index === undefined ? -1 : index
  }

  // Asks for the next page while about ten rows are still left to scroll.
  function maybeLoadMore() {
    if (list.count > 0 && mailController.hasMoreMessages
        && list.contentY + list.height > list.originY + list.contentHeight - 640)
      mailController.loadMoreMessages()
  }

  // The labels a message can have, Gmail's: the user's, Inbox and
  // Important.  Each with the index the controller knows it by.
  readonly property var labelChoices: {
    const rank = role => role === "inbox" ? 0 : role === "important" ? 1 : 2
    const choices = []
    const labels = mailController.labels
    for (let i = 0; i < labels.length; ++i) {
      const label = labels[i]
      if (label.source === "label" && (!label.role || rank(label.role) < 2))
        choices.push({ row: i, label: label })
    }
    choices.sort((a, b) => rank(a.label.role) - rank(b.label.role)
                           || a.label.name.localeCompare(b.label.name))
    return choices
  }

  // The folders a message can be moved to, but the one shown.
  readonly property var folderChoices: {
    const choices = []
    const labels = mailController.labels
    for (let i = 0; i < labels.length; ++i) {
      const label = labels[i]
      if (label.source === "folder" && i !== mailController.labelIndex
          && label.role !== "all" && label.role !== "drafts")
        choices.push({ row: i, label: label })
    }
    choices.sort((a, b) => MailUtils.roleRank(a.label.role) - MailUtils.roleRank(b.label.role)
                           || a.label.name.localeCompare(b.label.name))
    return choices
  }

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

  // At (x, y) in item: where the click was.
  function openMessageMenu(row, item, x, y) {
    // Again, so that the items are made anew, with the labels it has now.
    messageMenu.message = null
    messageMenu.message = allRows[row]
    // Labels are Gmail's; the other servers have folders alone.
    const labelsAt = messageMenu.answerItems
    const labelsShown = messageMenu.menuAt(labelsAt) === labelsMenu
    if (mailController.usesLabels && !labelsShown)
      messageMenu.insertMenu(labelsAt, labelsMenu)
    else if (!mailController.usesLabels && labelsShown)
      messageMenu.takeMenu(labelsAt)
    popupAt(messageMenu, item, x, y)
  }

  onFilterTextChanged: refilter()
  Component.onCompleted: sync()

  Connections {
    target: mailController

    function onMessagesChanged() {
      pane.sync()
    }

    function onMessageIndexChanged() {
      pane.syncCurrent()
    }
  }

  ListModel {
    id: messageModel
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    // Header.
    RowLayout {
      Layout.fillWidth: true
      Layout.preferredHeight: MailStyle.headerHeight - 1
      Layout.leftMargin: 20
      Layout.rightMargin: 16
      spacing: 8

      Label {
        Layout.fillWidth: true
        text: pane.folderTitle
        font.pixelSize: 16
        font.weight: Font.Bold
        color: MailStyle.text
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignLeft
      }

      Label {
        text: pane.filterText.length > 0
              ? qsTr("%n result(s)", "", messageModel.count)
              : qsTr("%n message(s)", "", pane.folderTotal)
        font.pixelSize: 12
        color: MailStyle.tertiaryText
        visible: pane.filterText.length > 0 || pane.folderTotal > 0
      }
    }

    Rectangle {
      Layout.fillWidth: true
      Layout.preferredHeight: 1
      color: MailStyle.border
    }

    TextField {
      id: searchField

      Layout.fillWidth: true
      Layout.leftMargin: MailStyle.rowMargin
      Layout.rightMargin: MailStyle.rowMargin
      Layout.topMargin: 10
      Layout.bottomMargin: 6
      Layout.preferredHeight: 32
      // The search icon sits at the start, the clear button at the end.
      readonly property real startPadding: 32
      readonly property real endPadding: clearButton.visible ? 30 : 10
      leftPadding: LayoutMirroring.enabled ? endPadding : startPadding
      rightPadding: LayoutMirroring.enabled ? startPadding : endPadding
      font.pixelSize: 13
      color: MailStyle.text
      placeholderText: qsTr("Search subject or sender")
      selectByMouse: true
      Keys.onEscapePressed: {
        text = ""
        pane.focusList()
      }
      Keys.onDownPressed: pane.focusList()

      background: Rectangle {
        radius: 8
        color: MailStyle.field
        border.width: searchField.activeFocus ? 1 : 0
        border.color: MailStyle.accent
      }

      MailIcon {
        anchors.left: parent.left
        anchors.leftMargin: 11
        anchors.verticalCenter: parent.verticalCenter
        width: 14
        height: 14
        name: "search"
        color: searchField.activeFocus ? MailStyle.accent : MailStyle.tertiaryText
      }

      MouseArea {
        id: clearButton

        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        visible: searchField.text.length > 0
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: searchField.text = ""

        GXThemeIcon {
          anchors.fill: parent
          name: "edit-clear"
          fallbackName: "window-close"
          opacity: clearButton.containsMouse ? 0.9 : 0.45
          layer.enabled: MailStyle.dark
          layer.effect: MultiEffect {
            brightness: 0.75
          }
        }
      }
    }

    Item {
      Layout.fillWidth: true
      Layout.fillHeight: true

      ListView {
        id: list

        anchors.fill: parent
        clip: true
        focus: true
        model: messageModel
        currentIndex: -1
        boundsBehavior: Flickable.StopAtBounds

        // The selection slides from the old message to the new one.
        highlightFollowsCurrentItem: true
        highlightMoveDuration: 220
        highlightMoveVelocity: -1
        highlightResizeDuration: 0
        highlight: Item {
          visible: list.currentIndex >= 0

          Rectangle {
            anchors.fill: parent
            anchors.leftMargin: MailStyle.rowMargin
            anchors.rightMargin: MailStyle.rowMargin
            anchors.topMargin: 1
            anchors.bottomMargin: 1
            radius: MailStyle.rowRadius
            color: MailStyle.selected
          }
        }

        onContentYChanged: pane.maybeLoadMore()
        onCountChanged: Qt.callLater(pane.maybeLoadMore)
        onCurrentIndexChanged: {
          if (currentIndex < 0 || pane.suppressScrollOnCurrent)
            return
          const item = itemAtIndex(currentIndex)
          if (item)
            scroller.ensureVisible(item.y, item.y + item.height)
          else
            positionViewAtIndex(currentIndex, ListView.Contain)
        }

        Keys.onUpPressed: pane.step(-1)
        Keys.onDownPressed: pane.step(1)
        Keys.onPressed: event => {
          if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            const rows = Math.max(1, Math.floor(height / 64))
            pane.step(event.key === Qt.Key_PageUp ? -rows : rows)
            event.accepted = true
          } else if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            pane.step(event.key === Qt.Key_Home ? -messageModel.count : messageModel.count)
            event.accepted = true
          }
        }

        ScrollBar.vertical: ScrollBar { }

        delegate: Item {
          id: card

          required property int index
          required property int row
          required property string subject
          required property string senderName
          required property string senderEmail
          required property string recipientText
          required property var date
          required property bool hasAttachments

          readonly property bool selected: ListView.isCurrentItem

          width: ListView.view.width
          height: 64

          // Hover only; the selection is the list's highlight.
          Rectangle {
            anchors.fill: parent
            anchors.leftMargin: MailStyle.rowMargin
            anchors.rightMargin: MailStyle.rowMargin
            anchors.topMargin: 1
            anchors.bottomMargin: 1
            radius: MailStyle.rowRadius
            color: MailStyle.hover
            opacity: cardMouse.containsMouse && !card.selected ? 1 : 0

            Behavior on opacity {
              NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
            }
          }

          ColumnLayout {
            anchors.left: parent.left
            anchors.leftMargin: MailStyle.rowMargin + 12
            anchors.right: parent.right
            anchors.rightMargin: MailStyle.rowMargin + 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            RowLayout {
              Layout.fillWidth: true
              spacing: 8

              Label {
                Layout.fillWidth: true
                text: pane.outgoingFolder
                      ? (card.recipientText.length > 0
                         ? qsTr("To: %1").arg(card.recipientText)
                         : qsTr("(No recipients)"))
                      : (card.senderName || qsTr("(Unknown sender)"))
                font.pixelSize: 14
                font.weight: card.selected ? Font.DemiBold : Font.Medium
                color: card.selected ? MailStyle.accent : MailStyle.text
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft

                Behavior on color {
                  ColorAnimation { duration: 180 }
                }
              }

              MailIcon {
                Layout.preferredWidth: 13
                Layout.preferredHeight: 13
                visible: card.hasAttachments
                name: "attachment"
                color: card.selected ? MailStyle.accent : MailStyle.tertiaryText
              }

              Label {
                text: MailUtils.shortDate(card.date, Qt.locale(), qsTr("Yesterday"))
                font.pixelSize: 11
                color: card.selected ? MailStyle.accent : MailStyle.secondaryText

                Behavior on color {
                  ColorAnimation { duration: 180 }
                }
              }
            }

            Label {
              Layout.fillWidth: true
              text: card.subject || qsTr("(No subject)")
              font.pixelSize: 13
              font.italic: !card.subject
              color: card.subject ? MailStyle.secondaryText : MailStyle.tertiaryText
              elide: Text.ElideRight
              horizontalAlignment: Text.AlignLeft
            }
          }

          MouseArea {
            id: cardMouse

            anchors.fill: parent
            anchors.leftMargin: MailStyle.rowMargin
            anchors.rightMargin: MailStyle.rowMargin
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => {
              list.forceActiveFocus()
              mailController.messageIndex = card.row
              if (mouse.button === Qt.RightButton)
                pane.openMessageMenu(card.row, cardMouse, mouse.x, mouse.y)
            }
          }
        }

        footer: Item {
          width: ListView.view.width
          height: mailController.hasMoreMessages && list.count > 0 ? 44 : 0
          visible: height > 0

          BusyIndicator {
            anchors.centerIn: parent
            width: 20
            height: 20
            running: parent.visible
          }
        }
      }

      SmoothScroller {
        id: scroller

        flickable: list
      }

      // In messageMenu, for Gmail accounts; see openMessageMenu().
      Menu {
        id: labelsMenu

        title: qsTr("Labels")
        enabled: pane.labelChoices.length > 0

        Instantiator {
          model: messageMenu.message ? pane.labelChoices : []
          onObjectAdded: (index, object) => labelsMenu.insertItem(index, object)
          onObjectRemoved: (index, object) => labelsMenu.removeItem(object)

          MenuItem {
            required property var modelData

            text: pane.labelTitle(modelData.label)
            checkable: true
            checked: messageMenu.message !== null
                     && messageMenu.message.labels.indexOf(modelData.label.key) >= 0
            onTriggered: mailController.setMessageLabel(messageMenu.message.messageId,
                                                        modelData.row, checked)
          }
        }
      }

      Menu {
        id: messageMenu

        // An entry of allRows.
        property var message: null
        // The items before the labels: those that answer the message, which
        // the click selected, and the line under them.
        readonly property int answerItems: 4

        MenuItem {
          text: qsTr("Reply")
          enabled: mailController.canRespond
          onTriggered: pane.respondRequested("reply")
        }

        MenuItem {
          text: qsTr("Reply All")
          enabled: mailController.canRespond
          onTriggered: pane.respondRequested("replyAll")
        }

        MenuItem {
          text: qsTr("Forward")
          enabled: mailController.canRespond
          onTriggered: pane.respondRequested("forward")
        }

        MenuSeparator { }

        Menu {
          id: moveMenu

          title: qsTr("Move To")
          enabled: pane.folderChoices.length > 0

          Instantiator {
            model: messageMenu.message ? pane.folderChoices : []
            onObjectAdded: (index, object) => moveMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => moveMenu.removeItem(object)

            MenuItem {
              required property var modelData

              text: pane.labelTitle(modelData.label)
              onTriggered: mailController.moveMessage(messageMenu.message.messageId,
                                                      modelData.row)
            }
          }
        }
      }
    }
  }

  // Empty state.
  ColumnLayout {
    anchors.centerIn: parent
    anchors.verticalCenterOffset: 40
    visible: messageModel.count === 0
    spacing: 10

    MailIcon {
      Layout.alignment: Qt.AlignHCenter
      Layout.preferredWidth: 56
      Layout.preferredHeight: 56
      name: pane.filterText.length > 0 ? "search" : "inbox"
      color: MailStyle.tertiaryText
      opacity: 0.6
    }

    Label {
      Layout.alignment: Qt.AlignHCenter
      text: mailController.busy ? qsTr("Loading messages…")
          : pane.filterText.length > 0 ? qsTr("No matching messages")
          : qsTr("This folder is empty")
      color: MailStyle.tertiaryText
    }
  }
}
