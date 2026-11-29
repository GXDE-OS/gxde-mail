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
 * Main window of GXDE Mail.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Layouts
import QtWebEngine

ApplicationWindow {
  id: window

  width: 1280
  height: 800
  minimumWidth: 960
  minimumHeight: 600
  visible: true
  title: qsTr("GXDE Mail")

  header: ToolBar {
    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: 8
      anchors.rightMargin: 8
      spacing: 8

      Label {
        text: qsTr("Account")
      }

      ComboBox {
        id: accountCombo

        Layout.preferredWidth: 280
        model: mailController.accounts
        textRole: "email"
        valueRole: "id"
        currentIndex: mailController.accountIndex
        onActivated: mailController.accountIndex = index
      }

      Button {
        text: qsTr("Sync")
        onClicked: mailController.refresh()
      }

      Button {
        text: qsTr("Reload")
        onClicked: mailController.reload()
      }

      BusyIndicator {
        running: mailController.busy
        visible: running
        implicitWidth: 22
        implicitHeight: 22
      }

      Item {
        Layout.fillWidth: true
      }

      Label {
        text: mailController.status
        opacity: 0.65
        elide: Text.ElideRight
        Layout.maximumWidth: 360
      }
    }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    SplitView {
      Layout.fillWidth: true
      Layout.fillHeight: true
      orientation: Qt.Horizontal

      Pane {
        SplitView.preferredWidth: 260
        SplitView.minimumWidth: 200
        padding: 0

        ListView {
          id: labelList

          anchors.fill: parent
          clip: true
          highlight: null
          model: mailController.labels

          onCountChanged: {
            if (mailController.labelIndex >= 0)
              positionViewAtIndex(mailController.labelIndex, ListView.Center)
          }

          Connections {
            target: mailController

            function onLabelIndexChanged() {
              if (mailController.labelIndex >= 0)
                labelList.positionViewAtIndex(mailController.labelIndex,
                                              ListView.Center)
            }
          }

          delegate: ItemDelegate {
            width: ListView.view.width
            highlighted: index === mailController.labelIndex
            onClicked: mailController.labelIndex = index

            contentItem: ColumnLayout {
              spacing: 1

              Label {
                text: modelData.path
                font.bold: true
                elide: Text.ElideRight
                Layout.fillWidth: true
              }

              Label {
                text: (modelData.role.length > 0 ? modelData.role + " · " : "")
                      + qsTr("%1 messages").arg(modelData.count)
                opacity: 0.55
                font.pixelSize: 11
                elide: Text.ElideRight
                Layout.fillWidth: true
              }
            }
          }

          ScrollBar.vertical: ScrollBar {}
        }

        Label {
          anchors.centerIn: parent
          visible: labelList.count === 0
          text: qsTr("No labels")
          opacity: 0.5
        }
      }

      Pane {
        SplitView.preferredWidth: 360
        SplitView.minimumWidth: 260
        padding: 0

        ListView {
          id: messageList

          anchors.fill: parent
          clip: true
          highlight: null
          model: mailController.messages

          onAtYEndChanged: {
            if (atYEnd && mailController.hasMoreMessages)
              mailController.loadMoreMessages()
          }

          delegate: ItemDelegate {
            width: ListView.view.width
            highlighted: index === mailController.messageIndex
            onClicked: mailController.messageIndex = index

            contentItem: ColumnLayout {
              spacing: 2

              Label {
                text: modelData.subject
                font.bold: true
                elide: Text.ElideRight
                Layout.fillWidth: true
              }

              Label {
                text: modelData.from
                opacity: 0.7
                elide: Text.ElideRight
                Layout.fillWidth: true
              }

              Label {
                text: modelData.dateText
                opacity: 0.5
                font.pixelSize: 11
              }
            }
          }

          ScrollBar.vertical: ScrollBar {}
        }

        Label {
          anchors.centerIn: parent
          visible: messageList.count === 0
          text: qsTr("No messages")
          opacity: 0.5
        }
      }

      Pane {
        SplitView.fillWidth: true
        padding: 0

        ColumnLayout {
          anchors.fill: parent
          spacing: 0

          ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.topMargin: 16
            Layout.bottomMargin: 12
            spacing: 4

            Label {
              text: mailController.subject.length > 0
                    ? mailController.subject : qsTr("Select a message")
              font.bold: true
              font.pixelSize: 18
              wrapMode: Text.Wrap
              Layout.fillWidth: true
            }

            Label {
              text: mailController.sender
              visible: text.length > 0
              opacity: 0.75
              elide: Text.ElideRight
              Layout.fillWidth: true
            }

            Label {
              text: mailController.dateText
              visible: text.length > 0
              opacity: 0.5
              font.pixelSize: 11
            }
          }

          Rectangle {
            Layout.fillWidth: true
            height: 1
            color: GxdePalette.frameBorder
          }

          WebEngineView {
            id: bodyView

            Layout.fillWidth: true
            Layout.fillHeight: true
            backgroundColor: GxdePalette.window
            settings.javascriptEnabled: false
            settings.pluginsEnabled: false
            settings.localContentCanAccessRemoteUrls: false
            settings.localContentCanAccessFileUrls: false
            settings.autoLoadImages: true

            onNavigationRequested: function(request) {
              const url = String(request.url)
              const scheme = url.substring(0, url.indexOf(":")).toLowerCase()
              if (scheme === "http" || scheme === "https"
                  || scheme === "mailto") {
                Qt.openUrlExternally(url)
                request.reject()
                return
              }

              request.accept()
            }

            Connections {
              target: mailController

              function onSelectedMessageChanged() {
                bodyView.loadHtml(mailController.bodyHtml, "about:blank")
              }
            }

            Component.onCompleted: loadHtml(mailController.bodyHtml,
                                            "about:blank")
          }
        }

        Label {
          anchors.centerIn: parent
          visible: mailController.bodyHtml.length === 0
          text: qsTr("No message body available")
          opacity: 0.5
        }
      }
    }
  }
}
