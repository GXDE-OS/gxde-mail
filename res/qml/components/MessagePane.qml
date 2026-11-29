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
  // Messages in the folder, loaded or not.
  property int folderTotal
  readonly property string filterText: searchField.text.trim().toLowerCase()
  readonly property alias count: messageModel.count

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

  function matches(entry) {
    return filterText.length === 0 || entry.haystack.indexOf(filterText) >= 0
  }

  // Appends the entries the search lets through to messageModel.
  function show(entries) {
    const shown = []
    for (const entry of entries) {
      if (!matches(entry))
        continue
      modelIndexOfRow[entry.row] = messageModel.count + shown.length
      shown.push(entry)
    }
    if (shown.length > 0)
      messageModel.append(shown)
  }

  // Keeps messageModel in step with the controller.  A page loaded later is
  // only appended: just its messages are converted and parsed, and the
  // scroll position stays.
  function sync() {
    const generation = mailController.messagesGeneration
    const replaced = generation !== syncedGeneration
                     || mailController.messageCount < allRows.length
    if (replaced) {
      allRows = []
      modelIndexOfRow = []
      messageModel.clear()
      syncedGeneration = generation
    }

    const start = allRows.length
    const fresh = []
    const messages = mailController.messageSlice(start)
    for (let i = 0; i < messages.length; ++i) {
      const message = messages[i]
      const address = MailUtils.parseAddress(message.from)
      const entry = {
        row: start + i,
        messageId: message.id,
        subject: message.subject,
        senderName: address.name,
        senderEmail: address.email,
        date: message.date,
        haystack: (message.subject + "\n" + message.from).toLowerCase()
      }
      allRows.push(entry)
      fresh.push(entry)
    }
    show(fresh)
    syncCurrent()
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

      GXThemeIcon {
        anchors.left: parent.left
        anchors.leftMargin: 11
        anchors.verticalCenter: parent.verticalCenter
        width: 14
        height: 14
        name: "edit-find"
        fallbackName: "system-search"
        opacity: 0.5
        layer.enabled: MailStyle.dark
        layer.effect: MultiEffect {
          brightness: 0.75
        }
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
          if (currentIndex < 0)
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
          required property var date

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
                text: card.senderName || qsTr("(Unknown sender)")
                font.pixelSize: 14
                font.weight: card.selected ? Font.DemiBold : Font.Medium
                color: card.selected ? MailStyle.accent : MailStyle.text
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft

                Behavior on color {
                  ColorAnimation { duration: 180 }
                }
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
            onClicked: {
              list.forceActiveFocus()
              mailController.messageIndex = card.row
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
    }
  }

  // Empty state.
  ColumnLayout {
    anchors.centerIn: parent
    anchors.verticalCenterOffset: 40
    visible: messageModel.count === 0
    spacing: 10

    GXThemeIcon {
      Layout.alignment: Qt.AlignHCenter
      Layout.preferredWidth: 56
      Layout.preferredHeight: 56
      name: pane.filterText.length > 0 ? "edit-find" : "mail-folder-inbox"
      fallbackName: pane.filterText.length > 0 ? "system-search" : "mail-inbox"
      opacity: 0.3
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
