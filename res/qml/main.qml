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
 * Main window of GXDE Mail: the title bar and the side bar share one gray
 * chrome, and the message list and the reader lie on a white card.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import Qt.labs.platform as Platform

import "components"

GXMainWindow {
  id: window

  // A change to the labels, folders or messages failed.
  function showChangeError(title, error) {
    changeErrorDialog.title = title
    changeErrorDialog.error = error
    changeErrorDialog.open()
  }

  // Brings the window back from the tray.
  function showWindow() {
    window.show()
    window.raise()
    window.requestActivate()
  }

  // A click on the tray icon hides the window when it is up, and shows it
  // when it is in the tray.
  function toggleWindow() {
    if (window.visible && window.visibility !== Window.Minimized)
      window.hide()
    else
      showWindow()
  }

  // Opens a window for a new message.
  function compose() {
    const composer = composeComponent.createObject(window)
    composer.show()
    composer.requestActivate()
    return composer
  }

  // Opens a window for the answer to the message shown: kind is "reply",
  // "replyAll" or "forward".
  function respond(kind) {
    const draft = mailController.respond(kind)
    if (draft.to !== undefined)
      compose().respond(draft)
  }

  // The accounts window; one at a time.
  property var accountsWindow: null
  property bool awaitingAccount: false

  function manageAccounts() {
    if (!accountsWindow) {
      accountsWindow = accountsComponent.createObject(window)
      accountsWindow.closing.connect(() => {
        window.accountsWindow = null
        // Closed without adding one: there is nothing to show.
        if (window.awaitingAccount && !window.visible
            && mailController.accounts.length === 0)
          Qt.quit()
      })
    }
    accountsWindow.show()
    accountsWindow.raise()
    accountsWindow.requestActivate()
  }

  // The first window: this one, or the accounts window when there is no
  // account yet.
  function showFirstWindow() {
    if (mailController.accounts.length > 0) {
      showWindow()
      return
    }
    awaitingAccount = !window.visible
    manageAccounts()
  }

  property var signaturesWindow: null

  function manageSignatures() {
    if (!signaturesWindow) {
      signaturesWindow = signaturesComponent.createObject(window)
      signaturesWindow.closing.connect(() => window.signaturesWindow = null)
    }
    signaturesWindow.show()
    signaturesWindow.raise()
    signaturesWindow.requestActivate()
  }

  function currentFolderTitle() {
    const index = mailController.labelIndex
    if (index < 0 || index >= mailController.labels.length)
      return qsTr("Mail")
    return folderPane.folderTitle(mailController.labels[index])
  }

  width: 1320
  height: 860
  minimumWidth: 1000
  minimumHeight: 620
  // Shown once the accounts are known; see showFirstWindow().
  visible: false
  title: qsTr("GXDE Mail")
  windowColor: MailStyle.chrome

  // The tray icon keeps the application alive: closing the window puts it in
  // the tray instead of quitting.  Without a tray there would be no way back,
  // so closing quits as it did before.
  onClosing: close => {
    // Quitting closes the window too: from the title bar menu, the tray or
    // the session ending.
    if (quitWatcher.quitting)
      return
    if (!tray.available) {
      Qt.quit()
      return
    }
    close.accepted = false
    window.hide()
  }

  // Too small for the icon of GXDE Mail to read: the theme's mail icon, where
  // the theme has one.
  titlebar.iconName: themeMailIcon
  titlebar.iconSource: themeMailIcon ? "" : "qrc:/icons/app/icon-512x512.png"
  titlebar.barHeight: MailStyle.titleBarHeight
  titlebar.backgroundTransparent: true
  titlebar.menu: Menu {
    MenuItem {
      text: qsTr("New Message")
      onTriggered: window.compose()
    }

    MenuItem {
      text: qsTr("Sync Now")
      enabled: !mailController.busy
      onTriggered: mailController.refresh()
    }

    MenuItem {
      text: qsTr("Reload From Cache")
      enabled: !mailController.busy
      onTriggered: mailController.reload()
    }

    MenuSeparator { }

    MenuItem {
      text: qsTr("Accounts…")
      onTriggered: window.manageAccounts()
    }

    MenuItem {
      text: qsTr("Signatures…")
      onTriggered: window.manageSignatures()
    }

    // The daemon goes on receiving mail, and telling of it, with the window
    // closed, and starts at login.
    MenuItem {
      text: qsTr("Receive Mail in the Background")
      checkable: true
      checked: mailController.backgroundSync
      onTriggered: mailController.backgroundSync = checked
    }

    MenuSeparator { }

    // Inline theme choices instead of a submenu: the titlebar menu sits at
    // the top-right edge, where a cascading submenu overflows off-screen when
    // the window is maximized or fullscreen.
    MenuItem {
      text: qsTr("Theme")
      enabled: false
    }

    MenuItem {
      text: qsTr("Light")
      checkable: true
      checked: !GxdeTheme.followSystem && !GxdeTheme.isDark
      onTriggered: {
        GxdeTheme.followSystem = false
        GxdeTheme.isDark = false
      }
    }

    MenuItem {
      text: qsTr("Dark")
      checkable: true
      checked: !GxdeTheme.followSystem && GxdeTheme.isDark
      onTriggered: {
        GxdeTheme.followSystem = false
        GxdeTheme.isDark = true
      }
    }

    MenuItem {
      text: qsTr("System")
      checkable: true
      checked: GxdeTheme.followSystem
      onTriggered: GxdeTheme.followSystem = true
    }

    MenuSeparator { }
  }

  aboutDialog.productIconName: ""
  aboutDialog.productIconSource: "qrc:/icons/app/icon-512x512.png"

  Binding {
    target: MailStyle
    property: "pictureBackground"
    value: window.windowBackground.isSet
  }
  aboutDialog.description: qsTr("A mail client for GXDE, built on GNOME Online Accounts and Mailspring Sync.")
  aboutDialog.license: qsTr("GXDE Mail is released under the GNU GPL, version 3 or later.")

  Timer {
    interval: 6000
    running: !mailController.loaded
    onTriggered: window.showWindow()
  }

  Connections {
    target: mailController


    function onActivateRequested() {
      if (mailController.loaded)
        window.showFirstWindow()
      else
        window.showWindow()
    }

    function onLoadedChanged() {
      window.showFirstWindow()
    }

    function onAccountsChanged() {
      if (!window.awaitingAccount || mailController.accounts.length === 0)
        return
      window.awaitingAccount = false
      window.show()
      if (window.accountsWindow)
        window.accountsWindow.raise()
    }

    // A mailto: link was opened with GXDE Mail.
    function onComposeRequested(draft) {
      window.compose().fill(draft)
    }

    function onSendFinished(id, sent, error) {
      if (sent)
        toast.show(qsTr("Message sent"))
    }

    function onChangeFailed(title, error) {
      window.showChangeError(title, error)
    }
  }

  Component {
    id: composeComponent

    ComposeWindow {
      onSignaturesRequested: window.manageSignatures()
    }
  }

  Component {
    id: signaturesComponent

    SignaturesWindow { }
  }

  Component {
    id: accountsComponent

    AccountsWindow { }
  }

  Shortcut {
    sequences: [StandardKey.New]
    onActivated: window.compose()
  }

  Shortcut {
    sequences: [StandardKey.Find]
    onActivated: messagePane.focusSearch()
  }

  Shortcut {
    // Not StandardKey.Refresh, which is Ctrl+R too on some desktops.
    sequence: "F5"
    enabled: !mailController.busy
    onActivated: mailController.refresh()
  }

  Shortcut {
    sequence: "Ctrl+R"
    enabled: mailController.canRespond
    onActivated: window.respond("reply")
  }

  Shortcut {
    sequence: "Ctrl+Shift+R"
    enabled: mailController.canRespond
    onActivated: window.respond("replyAll")
  }

  Shortcut {
    sequence: "Ctrl+L"
    enabled: mailController.canRespond
    onActivated: window.respond("forward")
  }

  Item {
    anchors.fill: parent

    // Right-to-left languages (QT_LAYOUT_DIRECTION in the translations) get
    // the whole layout mirrored: the side bar on the right, and so on.
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    FolderPane {
      id: folderPane

      onComposeRequested: window.compose()
      onManageAccountsRequested: window.manageAccounts()
      onChangeFailed: (title, error) => window.showChangeError(title, error)

      anchors.left: parent.left
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      width: MailStyle.sideBarWidth
    }

    CardCorner {
      anchors.left: card.left
      anchors.top: card.top
    }

    // The content card.  Only its rounded top corner next to the side bar
    // and the edges along the side bar and the title bar show; the others
    // run under the window frame.
    Rectangle {
      id: card

      anchors.left: folderPane.right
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

      SplitView {
        // SplitView does not mirror: right to left, put the message list
        // next to the side bar by moving the reader to the front.
        Component.onCompleted: {
          if (LayoutMirroring.enabled)
            moveItem(1, 0)
        }

        anchors.fill: parent
        anchors.leftMargin: 1
        anchors.topMargin: 1
        anchors.rightMargin: 1
        anchors.bottomMargin: 1
        orientation: Qt.Horizontal

        // A 1 px line that can be grabbed a few pixels either side.
        handle: Rectangle {
          id: splitHandle

          implicitWidth: 1
          color: SplitHandle.pressed || SplitHandle.hovered ? MailStyle.accent
                                                            : MailStyle.border
          containmentMask: Item {
            x: -4
            width: 9
            height: splitHandle.height
          }
        }

        MessagePane {
          id: messagePane

          SplitView.preferredWidth: 380
          SplitView.minimumWidth: 300
          SplitView.maximumWidth: 560
          folderTitle: window.currentFolderTitle()
          folderRole: mailController.labelIndex >= 0
                      && mailController.labelIndex < mailController.labels.length
                      ? mailController.labels[mailController.labelIndex].role : ""
          labelTitle: label => folderPane.folderTitle(label)
          folderTotal: mailController.labelIndex >= 0
                       && mailController.labelIndex < mailController.labels.length
                       ? mailController.labels[mailController.labelIndex].count : count
          onRespondRequested: kind => window.respond(kind)
        }

        ReaderPane {
          SplitView.fillWidth: true
          SplitView.minimumWidth: 360
          onRespondRequested: kind => window.respond(kind)
        }
      }
    }
  }

  // The tray icon keeps GXDE Mail running with the window closed, and brings
  // the window back from there.
  Platform.SystemTrayIcon {
    id: tray

    visible: true
    icon.name: themeMailIcon
    icon.source: themeMailIcon ? "" : "qrc:/icons/app/icon-512x512.png"
    tooltip: qsTr("GXDE Mail")

    menu: Platform.Menu {
      Platform.MenuItem {
        text: qsTr("Open GXDE Mail")
        onTriggered: window.showWindow()
      }

      Platform.MenuItem {
        text: qsTr("Sync Now")
        enabled: !mailController.busy
        onTriggered: mailController.refresh()
      }

      Platform.MenuSeparator { }

      Platform.MenuItem {
        text: qsTr("Receive Mail in the Background")
        checkable: true
        checked: mailController.backgroundSync
        onTriggered: mailController.backgroundSync = checked
      }

      Platform.MenuSeparator { }

      Platform.MenuItem {
        text: qsTr("Quit")
        onTriggered: Qt.quit()
      }
    }

    onActivated: reason => {
      if (reason === Platform.SystemTrayIcon.Trigger
          || reason === Platform.SystemTrayIcon.DoubleClick)
        window.toggleWindow()
    }
  }

  // A short message at the bottom of the window; "Sending…" stays while
  // messages are sent.
  Rectangle {
    id: toast

    property string text

    function show(message) {
      text = message
      toastTimer.restart()
    }

    parent: window.contentItem
    z: 100
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 28
    width: toastRow.implicitWidth + 36
    height: 40
    radius: 20
    color: MailStyle.dark ? "#f2f2f3" : "#2e2e31"
    opacity: mailController.sending || toastTimer.running ? 1 : 0
    visible: opacity > 0

    Behavior on opacity {
      NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
    }

    Row {
      id: toastRow

      anchors.centerIn: parent
      spacing: 10

      BusyIndicator {
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        running: mailController.sending
        visible: running
      }

      Label {
        anchors.verticalCenter: parent.verticalCenter
        text: mailController.sending ? qsTr("Sending…") : toast.text
        font.pixelSize: 13
        color: MailStyle.dark ? "#1f1f1f" : "#ffffff"
      }
    }

    Timer {
      id: toastTimer

      interval: 4000
    }
  }

  Dialog {
    id: changeErrorDialog

    property string error

    width: 400
    anchors.centerIn: Overlay.overlay
    modal: true
    standardButtons: Dialog.Ok
    Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("OK")

    contentItem: Label {
      text: changeErrorDialog.error
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }
}
