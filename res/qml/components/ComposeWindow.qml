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
 * A window for writing a new message: the addresses and the subject on a
 * white card, the formatted body under its tools, and the attachments, with
 * Attach on the left of the action bar and Send on the right.  Several can be
 * open at once; each destroys itself when closed.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import QtWebEngine

import GxdeMail

import "."

GXMainWindow {
  id: compose

  // Servers commonly refuse messages larger than this.
  readonly property real attachmentLimit: 25 * 1024 * 1024

  property int accountIndex: mailController.accountIndex
  readonly property var account: accountIndex >= 0 && accountIndex < mailController.accounts.length
                                 ? mailController.accounts[accountIndex] : null
  property var contacts: []
  property bool ccShown: false
  property bool bccShown: false
  property real attachmentSize: 0
  // The person chose to discard the message, or it was sent.
  property bool finished: false
  // Of the message being sent; the window hides meanwhile, and comes back
  // should it fail.
  property string sendId: ""

  property string signatureId: ""
  property bool signatureChosen: false
  readonly property bool sending: sendId.length > 0

  // What the message answers, as MailController.respond() gives it; null for
  // a message of its own.
  property var response: null
  readonly property bool hasQuote: response !== null && (response.quoteHtml || "").length > 0
  property bool quoteIncluded: true
  property bool quoteShown: false
  // The answer as it was opened; one left like that is closed without asking.
  property string untouched: ""

  readonly property bool hasContent: toField.count + ccField.count + bccField.count > 0
                                     || toField.editing || ccField.editing || bccField.editing
                                     || subjectField.text.trim().length > 0
                                     || editor.hasText || attachments.count > 0
  // Addresses already in a row, so suggestions do not offer them again.
  readonly property var takenEmails: {
    const taken = {}
    toField.count
    ccField.count
    bccField.count
    for (const email of toField.emails().concat(ccField.emails(), bccField.emails()))
      taken[email] = true
    return taken
  }

  // Room for the widest row label in this language.
  readonly property int labelWidth: {
    const labels = [qsTr("From"), qsTr("To"), qsTr("Cc"), qsTr("Bcc"), qsTr("Subject")]
    return Math.max(64, 16 + 14 + Math.ceil(Math.max(...labels.map(
        label => labelMetrics.advanceWidth(label)))))
  }

  // The message went to MailSync to be sent, and the window hid.
  signal sendStarted()

  signal signaturesRequested()

  function showNotice(text, warning) {
    notice.text = text
    notice.warning = warning === true
  }

  // The message, as MailController.send() takes it.
  function draft() {
    const paths = []
    for (let i = 0; i < attachments.count; ++i)
      paths.push(attachments.get(i).path)
    const quoting = hasQuote && quoteIncluded
    return {
      to: toField.recipients(),
      cc: ccField.recipients(),
      bcc: bccField.recipients(),
      subject: subjectField.text.trim(),
      html: editor.html(),
      attachments: paths,
      quoteHtml: quoting ? response.quoteHtml : "",
      inlineImages: quoting ? response.inlineImages : [],
      replyToMessageId: response ? response.replyToMessageId || "" : "",
      forwardedMessageId: response ? response.forwardedMessageId || "" : ""
    }
  }

  // Everything but the text.
  function envelope() {
    const paths = []
    for (let i = 0; i < attachments.count; ++i)
      paths.push(attachments.get(i).path)
    return JSON.stringify([toField.recipients(), ccField.recipients(), bccField.recipients(),
                           subjectField.text, paths])
  }

  // Whether closing loses something the person wrote.
  function hasChanges() {
    if (!hasContent)
      return false
    return untouched.length === 0 || editor.hasText || envelope() !== untouched
  }

  // Checks the message, then sends it; forced skips the subject check.
  function send(forced) {
    if (sending)
      return
    const recipients = toField.recipients().length + ccField.recipients().length
                       + bccField.recipients().length
    if (toField.hasInvalid || ccField.hasInvalid || bccField.hasInvalid) {
      showNotice(qsTr("Some addresses are not valid; fix the ones marked in red."), true)
      return
    }
    if (recipients === 0) {
      showNotice(qsTr("Add at least one recipient."), true)
      toField.focusInput()
      return
    }
    if (!forced && subjectField.text.trim().length === 0) {
      noSubjectDialog.open()
      return
    }
    const id = mailController.send(accountIndex, draft())
    if (id.length === 0)
      return
    sendId = id
    notice.text = ""
    hide()
    sendStarted()
  }

  function discard() {
    if (hasChanges())
      discardDialog.open()
    else
      close()
  }

  function addFiles(urls) {
    let added = 0
    for (const url of urls) {
      const info = mailController.attachmentInfo(url)
      if (!info.path)
        continue
      let duplicate = false
      for (let i = 0; i < attachments.count; ++i)
        duplicate = duplicate || attachments.get(i).path === info.path
      if (duplicate)
        continue
      attachments.append(info)
      attachmentSize += info.size
      ++added
    }
    if (attachmentSize > attachmentLimit)
      showNotice(qsTr("The attachments are larger than 25 MB; the server may refuse the message."),
                 true)
    return added
  }

  function removeAttachment(index) {
    attachmentSize -= attachments.get(index).size
    attachments.remove(index)
    if (attachmentSize <= attachmentLimit && notice.warning)
      notice.text = ""
  }

  // Puts the signature @p id under the message, in place of the one there;
  // empty is none.
  function useSignature(id) {
    signatureId = id
    editor.setSignature(id.length > 0 ? signatureManager.signatureHtml(id) : "")
  }

  function fill(draft) {
    for (const recipient of draft.to)
      toField.add(recipient.name, recipient.email)
    for (const recipient of draft.cc)
      ccField.add(recipient.name, recipient.email)
    for (const recipient of draft.bcc)
      bccField.add(recipient.name, recipient.email)
    if (draft.cc.length > 0)
      ccShown = true
    if (draft.bcc.length > 0)
      bccShown = true
    subjectField.text = draft.subject
    editor.insertPlainText(draft.body || "")

    // Where the writing goes on.
    if (draft.to.length === 0)
      toField.focusInput()
    else if (draft.subject.length === 0)
      subjectField.forceActiveFocus()
    else
      body.forceActiveFocus()
  }

  // Fills the window with an answer MailController.respond() started.
  function respond(draft) {
    response = draft
    quoteShown = draft.forwardedMessageId !== undefined
    if (accountIndex === draft.accountIndex)
      useDefaultSignature()
    // Also keeps the account when another one is selected in the main window.
    accountIndex = draft.accountIndex
    fill(draft)
    addFiles(draft.attachments)
    if (draft.missingAttachments > 0)
      showNotice(qsTr("%n attachment(s) are not downloaded, and not included.", "",
                      draft.missingAttachments), true)
    // Writing goes on above the signature.
    body.cursorPosition = 0
    untouched = envelope()
  }

  function useDefaultSignature() {
    if (!signatureChosen)
      useSignature(account ? signatureManager.defaultSignature(account.id, response !== null)
                           : "")
  }

  width: 760
  height: 680
  minimumWidth: 560
  minimumHeight: 460
  title: subjectField.text.trim().length > 0 ? subjectField.text.trim() : qsTr("New Message")
  windowColor: MailStyle.chrome
  transientParent: null
  aboutActionVisible: false
  quitActionVisible: false
  backgroundActionVisible: false

  titlebar.iconName: "mail-message-new"
  titlebar.barHeight: MailStyle.titleBarHeight
  titlebar.backgroundTransparent: true
  titlebar.menuVisible: false

  onAccountIndexChanged: {
    contacts = mailController.contacts(accountIndex)
    useDefaultSignature()
  }
  Component.onCompleted: {
    contacts = mailController.contacts(accountIndex)
    useDefaultSignature()
    toField.focusInput()
  }
  Component.onDestruction: {
    if (hasQuote)
      mailController.releaseQuote(response.quoteUrl)
  }

  onClosing: close => {
    if (sending) {
      close.accepted = false
      return
    }
    if (!finished && hasChanges()) {
      close.accepted = false
      discardDialog.open()
      return
    }
    Qt.callLater(compose.destroy)
  }

  Connections {
    target: mailController

    function onSendFinished(id, sent, error) {
      if (id !== compose.sendId)
        return
      compose.sendId = ""
      if (sent) {
        compose.finished = true
        Qt.callLater(compose.destroy)
        return
      }
      // Back, as it was, to try again.
      compose.showNotice(qsTr("The message was not sent: %1").arg(error), true)
      compose.show()
      compose.raise()
      compose.requestActivate()
    }
  }

  FontMetrics {
    id: labelMetrics

    font.pixelSize: 13
  }

  MessageEditor {
    id: editor

    textDocument: body.textDocument
    cursorPosition: body.cursorPosition
    selectionStart: body.selectionStart
    selectionEnd: body.selectionEnd
  }

  ListModel {
    id: attachments
  }

  Shortcut {
    sequences: ["Ctrl+Return", "Ctrl+Enter"]
    onActivated: compose.send(false)
  }

  Shortcut {
    sequences: [StandardKey.Bold]
    enabled: body.activeFocus
    onActivated: editor.setBold(!editor.bold)
  }

  Shortcut {
    sequences: [StandardKey.Italic]
    enabled: body.activeFocus
    onActivated: editor.setItalic(!editor.italic)
  }

  Shortcut {
    sequences: [StandardKey.Underline]
    enabled: body.activeFocus
    onActivated: editor.setUnderline(!editor.underline)
  }

  Shortcut {
    sequence: "Ctrl+K"
    enabled: body.activeFocus
    onActivated: linkPopup.edit()
  }

  FileDialog {
    id: fileDialog

    title: qsTr("Attach Files")
    fileMode: FileDialog.OpenFiles
    onAccepted: compose.addFiles(selectedFiles)
  }

  Item {
    anchors.fill: parent

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    ColumnLayout {
      anchors.fill: parent
      anchors.leftMargin: 10
      anchors.rightMargin: 10
      anchors.bottomMargin: 10
      spacing: 0

      Rectangle {
        id: card

        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: MailStyle.cardRadius
        color: MailStyle.content
        border.width: 1
        border.color: MailStyle.border
        clip: true

        component Line: Rectangle {
          Layout.fillWidth: true
          Layout.leftMargin: 16
          Layout.rightMargin: 16
          Layout.preferredHeight: 1
          color: MailStyle.border
        }

        ColumnLayout {
          anchors.fill: parent
          anchors.margins: 1
          spacing: 0

          // From.
          Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 46

            Label {
              anchors.left: parent.left
              anchors.leftMargin: 16
              anchors.verticalCenter: parent.verticalCenter
              text: qsTr("From")
              font.pixelSize: 13
              color: MailStyle.secondaryText
            }

            RowLayout {
              anchors.left: parent.left
              anchors.leftMargin: toField.labelWidth
              anchors.right: parent.right
              anchors.rightMargin: 16
              anchors.verticalCenter: parent.verticalCenter
              spacing: 8
              visible: mailController.accounts.length <= 1

              LetterAvatar {
                Layout.preferredWidth: 22
                Layout.preferredHeight: 22
                visible: compose.account !== null
                name: compose.account ? (compose.account.name || compose.account.email) : ""
                colorKey: compose.account ? compose.account.email : ""
                source: compose.account ? compose.account.avatar : ""
              }

              Label {
                Layout.fillWidth: true
                text: !compose.account ? qsTr("No account")
                    : compose.account.name && compose.account.name !== compose.account.email
                      ? compose.account.name + " <" + compose.account.email + ">"
                      : compose.account.email
                font.pixelSize: 13
                color: MailStyle.text
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
              }
            }

            ComboBox {
              anchors.left: parent.left
              anchors.leftMargin: toField.labelWidth - 8
              anchors.verticalCenter: parent.verticalCenter
              width: Math.min(360, parent.width - compose.labelWidth - 8)
              visible: mailController.accounts.length > 1
              model: mailController.accounts.map(account => account.email)
              currentIndex: compose.accountIndex
              onActivated: index => compose.accountIndex = index
            }
          }

          Line { }

          RecipientField {
            id: toField

            Layout.fillWidth: true
            label: qsTr("To")
            labelWidth: compose.labelWidth
            contacts: compose.contacts
            taken: compose.takenEmails

            IconButton {
              text: qsTr("Cc")
              textColor: MailStyle.secondaryText
              visible: !compose.ccShown
              toolTip: qsTr("Add Cc recipients")
              onClicked: {
                compose.ccShown = true
                ccField.focusInput()
              }
            }

            IconButton {
              text: qsTr("Bcc")
              textColor: MailStyle.secondaryText
              visible: !compose.bccShown
              toolTip: qsTr("Add Bcc recipients")
              onClicked: {
                compose.bccShown = true
                bccField.focusInput()
              }
            }
          }

          Line {
            visible: compose.ccShown
          }

          RecipientField {
            id: ccField

            Layout.fillWidth: true
            visible: compose.ccShown
            label: qsTr("Cc")
            labelWidth: compose.labelWidth
            contacts: compose.contacts
            taken: compose.takenEmails
          }

          Line {
            visible: compose.bccShown
          }

          RecipientField {
            id: bccField

            Layout.fillWidth: true
            visible: compose.bccShown
            label: qsTr("Bcc")
            labelWidth: compose.labelWidth
            contacts: compose.contacts
            taken: compose.takenEmails
          }

          Line { }

          // Subject.
          Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 46

            Label {
              anchors.left: parent.left
              anchors.leftMargin: 16
              anchors.verticalCenter: parent.verticalCenter
              text: qsTr("Subject")
              font.pixelSize: 13
              color: MailStyle.secondaryText
            }

            TextField {
              id: subjectField

              anchors.left: parent.left
              anchors.leftMargin: toField.labelWidth - 2
              anchors.right: parent.right
              anchors.rightMargin: 16
              anchors.verticalCenter: parent.verticalCenter
              leftPadding: 2
              font.pixelSize: 14
              font.weight: Font.Medium
              color: MailStyle.text
              selectByMouse: true
              background: null
              horizontalAlignment: TextInput.AlignLeft
              Keys.onReturnPressed: body.forceActiveFocus()
              Keys.onEnterPressed: body.forceActiveFocus()
            }
          }

          Line { }

          FormatBar {
            Layout.leftMargin: 10
            Layout.topMargin: 6
            Layout.bottomMargin: 2
            editor: editor
            onLinkRequested: linkPopup.edit()
          }

          // The body.
          Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Flickable {
              id: bodyFlick

              anchors.fill: parent
              clip: true
              boundsBehavior: Flickable.StopAtBounds

              TextArea.flickable: TextArea {
                id: body

                textFormat: TextEdit.RichText
                Keys.onPressed: function(event) {
                  if (event.matches(StandardKey.Paste) && editor.pasteImage())
                    event.accepted = true
                }
                wrapMode: TextEdit.Wrap
                leftPadding: 16
                rightPadding: 16
                topPadding: 8
                bottomPadding: 16
                font.pixelSize: 14
                color: MailStyle.text
                placeholderText: qsTr("Write your message…")
                placeholderTextColor: MailStyle.tertiaryText
                selectByMouse: true
                persistentSelection: true
                background: null
              }

              ScrollBar.vertical: ScrollBar { }
            }

            SmoothScroller {
              flickable: bodyFlick
            }
          }

          // The message answered, which goes under the text as it is.
          RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 8
            visible: compose.hasQuote
            spacing: 6

            CheckBox {
              text: qsTr("Include the original message")
              checked: compose.quoteIncluded
              onToggled: compose.quoteIncluded = checked
            }

            Item {
              Layout.fillWidth: true
            }

            IconButton {
              enabled: compose.quoteIncluded
              text: compose.quoteShown ? qsTr("Hide Original") : qsTr("Show Original")
              textColor: MailStyle.secondaryText
              onClicked: compose.quoteShown = !compose.quoteShown
            }
          }

          Loader {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.round(compose.height * 0.22)
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 12
            active: compose.hasQuote && compose.quoteIncluded && compose.quoteShown
            visible: active

            // Mail is written for a white page; see ReaderPane.
            sourceComponent: Rectangle {
              radius: 8
              color: "#ffffff"
              border.width: 1
              border.color: MailStyle.border

              WebEngineView {
                anchors.fill: parent
                anchors.margins: 4
                backgroundColor: "#ffffff"
                url: compose.response.quoteUrl
                settings.javascriptEnabled: false
                settings.pluginsEnabled: false
                settings.localContentCanAccessRemoteUrls: false
                settings.localContentCanAccessFileUrls: false

                // It is there to be looked at.
                onNavigationRequested: request => {
                  if (String(request.url) === String(compose.response.quoteUrl))
                    request.accept()
                  else
                    request.reject()
                }
                onContextMenuRequested: request => request.accepted = true
              }
            }
          }

          // Attachments.
          Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 12
            Layout.topMargin: 4
            visible: attachments.count > 0
            spacing: 8

            Repeater {
              model: attachments

              delegate: Rectangle {
                id: attachment

                required property int index
                required property string name
                required property string sizeText
                required property string iconName
                required property string fallbackIconName

                width: Math.min(attachmentRow.implicitWidth + 16, 300)
                height: 44
                radius: 8
                color: attachmentMouse.containsMouse ? MailStyle.hover : MailStyle.field
                border.width: 1
                border.color: MailStyle.border

                MouseArea {
                  id: attachmentMouse

                  anchors.fill: parent
                  hoverEnabled: true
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
                    name: attachment.iconName
                    fallbackName: attachment.fallbackIconName || "text-x-generic"
                  }

                  ColumnLayout {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 200
                    spacing: 0

                    Label {
                      Layout.fillWidth: true
                      text: attachment.name
                      font.pixelSize: 13
                      color: MailStyle.text
                      elide: Text.ElideMiddle
                      horizontalAlignment: Text.AlignLeft
                    }

                    Label {
                      Layout.fillWidth: true
                      text: attachment.sizeText
                      font.pixelSize: 11
                      color: MailStyle.tertiaryText
                      horizontalAlignment: Text.AlignLeft
                    }
                  }

                  IconButton {
                    implicitWidth: 24
                    implicitHeight: 24
                    iconName: "window-close"
                    fallbackIconName: "edit-delete"
                    iconSize: 12
                    toolTip: qsTr("Remove")
                    onClicked: compose.removeAttachment(attachment.index)
                  }
                }

                ToolTip.visible: attachmentMouse.containsMouse
                ToolTip.delay: 600
                ToolTip.text: attachment.name
              }
            }
          }
        }

        LinkPopup {
          id: linkPopup

          editor: editor
          textArea: body
        }
      }

      // A problem with the message.
      Rectangle {
        id: notice

        property bool warning: false
        property string text

        Layout.fillWidth: true
        Layout.topMargin: 8
        Layout.preferredHeight: Math.max(38, noticeLabel.implicitHeight + 16)
        visible: text.length > 0
        radius: 8
        color: warning ? MailStyle.warningSoft : MailStyle.selected

        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 6
          spacing: 8

          GXThemeIcon {
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            name: notice.warning ? "dialog-warning" : "dialog-information"
          }

          Label {
            id: noticeLabel

            Layout.fillWidth: true
            text: notice.text
            font.pixelSize: 13
            color: MailStyle.text
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignLeft
          }

          IconButton {
            implicitWidth: 26
            implicitHeight: 26
            iconName: "window-close"
            iconSize: 12
            onClicked: notice.text = ""
          }
        }
      }

      // The actions.
      RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 10
        spacing: 6

        IconButton {
          implicitHeight: 36
          mailIcon: "attachment"
          text: qsTr("Attach")
          toolTip: qsTr("Attach files; you can also drop them on this window")
          onClicked: fileDialog.open()
        }

        IconButton {
          id: signatureButton

          implicitHeight: 36
          mailIcon: "signature"
          text: qsTr("Signature")
          toolTip: qsTr("Choose a signature")
          checked: signatureMenu.opened
          onClicked: signatureMenu.popup(signatureButton, 0, -signatureMenu.implicitHeight - 4)

          Menu {
            id: signatureMenu

            MenuItem {
              text: qsTr("No Signature")
              checkable: true
              checked: compose.signatureId.length === 0
              onTriggered: {
                compose.signatureChosen = true
                compose.useSignature("")
              }
            }

            Instantiator {
              model: signatureManager.signatures

              delegate: MenuItem {
                required property var modelData

                text: modelData.name
                checkable: true
                checked: compose.signatureId === modelData.id
                onTriggered: {
                  compose.signatureChosen = true
                  compose.useSignature(modelData.id)
                }
              }

              onObjectAdded: (index, object) => signatureMenu.insertItem(index + 1, object)
              onObjectRemoved: (index, object) => signatureMenu.removeItem(object)
            }

            MenuSeparator { }

            MenuItem {
              text: qsTr("Edit Signatures…")
              onTriggered: compose.signaturesRequested()
            }
          }
        }

        Label {
          Layout.leftMargin: 4
          visible: attachments.count > 0
          text: qsTr("%n file(s), %1", "", attachments.count)
                .arg(Qt.locale().formattedDataSize(compose.attachmentSize))
          font.pixelSize: 12
          color: compose.attachmentSize > compose.attachmentLimit ? MailStyle.danger
                                                                  : MailStyle.tertiaryText
        }

        Item {
          Layout.fillWidth: true
        }

        IconButton {
          implicitWidth: 36
          implicitHeight: 36
          mailIcon: "deleted"
          iconColor: hovered ? MailStyle.danger : MailStyle.text
          toolTip: qsTr("Discard")
          onClicked: compose.discard()
        }

        T.AbstractButton {
          id: sendButton

          implicitWidth: sendRow.implicitWidth + 36
          implicitHeight: 36
          hoverEnabled: true
          focusPolicy: Qt.NoFocus
          enabled: compose.account !== null
          onClicked: compose.send(false)

          background: Rectangle {
            radius: 8
            color: sendButton.pressed ? MailStyle.accentPress
                 : sendButton.hovered ? MailStyle.accentHover
                 : MailStyle.accent
            opacity: sendButton.enabled ? 1 : 0.5

            Behavior on color {
              ColorAnimation { duration: 120 }
            }
          }

          contentItem: Item {
            Row {
              id: sendRow

              anchors.centerIn: parent
              spacing: 8

              // White on the accent color.
              MailIcon {
                anchors.verticalCenter: parent.verticalCenter
                name: "sent_email"
                color: "#ffffff"
              }

              Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Send")
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: "#ffffff"
              }
            }
          }

          ToolTip.visible: hovered
          ToolTip.delay: 600
          ToolTip.text: qsTr("Send (Ctrl+Enter)")
        }
      }
    }

    // Files dropped anywhere on the window are attached.
    DropArea {
      id: dropArea

      anchors.fill: parent
      onEntered: drag => drag.accepted = drag.hasUrls
      onDropped: drop => {
        if (compose.addFiles(drop.urls) > 0)
          drop.accept()
      }

      Rectangle {
        anchors.fill: parent
        anchors.margins: 10
        visible: dropArea.containsDrag
        radius: MailStyle.cardRadius
        color: MailStyle.dark ? "#cc1c1c1e" : "#e6ffffff"
        border.width: 2
        border.color: MailStyle.accent

        Column {
          anchors.centerIn: parent
          spacing: 10

          MailIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 48
            height: 48
            name: "attachment"
            color: MailStyle.accent
          }

          Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Drop files to attach them")
            font.pixelSize: 15
            color: MailStyle.text
          }
        }
      }
    }
  }

  Dialog {
    id: discardDialog

    width: 380
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Discard this message?")
    standardButtons: Dialog.Cancel | Dialog.Discard
    Component.onCompleted: {
      standardButton(Dialog.Cancel).text = qsTr("Keep Editing")
      standardButton(Dialog.Discard).text = qsTr("Discard")
    }
    onDiscarded: {
      compose.finished = true
      close()
      compose.close()
    }

    contentItem: Label {
      text: qsTr("It has not been sent, and will be lost.")
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }

  Dialog {
    id: noSubjectDialog

    width: 380
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Send without a subject?")
    standardButtons: Dialog.Cancel | Dialog.Ok
    Component.onCompleted: {
      standardButton(Dialog.Cancel).text = qsTr("Cancel")
      standardButton(Dialog.Ok).text = qsTr("Send Anyway")
    }
    onAccepted: compose.send(true)
    onRejected: subjectField.forceActiveFocus()

    contentItem: Label {
      text: qsTr("A subject tells the recipients what the message is about.")
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }
}
