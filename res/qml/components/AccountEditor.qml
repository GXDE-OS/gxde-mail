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
 * The account manager.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Gxde
import QtQuick.Layouts
import QtQuick.Templates as T

import "."
import "MailUtils.js" as MailUtils

Item {
  id: editor

  property string accountId: ""
  readonly property bool isNew: accountId.length === 0
  property string syncError: ""
  // The entry of mailController.accounts edited, once it is saved.
  property var account: null

  property bool serversEdited: false
  property bool serversShown: !isNew
  property real serversOpacity: 1
  property string hint: "none"
  property string failedService: ""
  property string requestId: ""
  readonly property bool saving: requestId.length > 0

  signal added(string email)
  signal removed()
  // To sign in to a Google ("google") or Outlook ("outlook") account instead.
  signal signInOnline(string kind)

  function cancelSave() {
    if (requestId.length === 0)
      return
    const id = requestId
    requestId = ""
    mailController.cancelSaveAccount(id)
    showNotice(qsTr("Sign-in cancelled."), false)
  }

  onVisibleChanged: if (!visible) cancelSave()
  Component.onDestruction: cancelSave()

  function load(settings) {
    if (requestId.length > 0)
      mailController.cancelSaveAccount(requestId)
    requestId = ""
    notice.text = ""
    failedService = ""
    hint = "none"
    accountId = settings ? settings.id : ""
    nameField.text = settings ? settings.name : ""
    emailField.text = settings ? settings.email : ""
    passwordField.text = ""
    imapHost.text = settings ? settings.imapHost : ""
    imapPort.text = settings ? settings.imapPort : "993"
    imapSecurity.currentIndex = settings ? settings.imapSecurity : 0
    imapUser.text = settings && settings.imapUser !== settings.email ? settings.imapUser : ""
    smtpHost.text = settings ? settings.smtpHost : ""
    smtpPort.text = settings ? settings.smtpPort : "465"
    smtpSecurity.currentIndex = settings ? settings.smtpSecurity : 0
    smtpUser.text = settings && settings.smtpUser !== settings.email ? settings.smtpUser : ""
    smtpSamePassword.checked = settings ? settings.smtpSamePassword : true
    smtpPassword.text = ""
    allowInsecure.checked = settings ? settings.allowInsecure : false
    serversEdited = settings !== null
    serversShown = settings !== null
    formFlickable.contentY = 0
  }

  function focusFirst() {
    emailField.forceActiveFocus()
  }

  function showNotice(text, warning) {
    notice.text = text
    notice.warning = warning === true
  }

  function portFor(field, security, ports) {
    if (ports.indexOf(parseInt(field.text)) >= 0 || field.text.length === 0)
      field.text = ports[security]
  }

  function save() {
    const email = emailField.text.trim()
    const problem =
        !MailUtils.isValidEmail(email) ? qsTr("Enter a valid mail address.")
      : isNew && passwordField.text.length === 0 ? qsTr("Enter the password.")
      : imapHost.text.trim().length === 0 || smtpHost.text.trim().length === 0
        ? qsTr("Enter the addresses of the IMAP and SMTP servers.")
      : !(imapPort.acceptableInput && smtpPort.acceptableInput)
        ? qsTr("A port is a number from 1 to 65535.")
      : isNew && !smtpSamePassword.checked && smtpPassword.text.length === 0
        ? qsTr("Enter the SMTP password.")
      : ""
    if (problem.length > 0) {
      showNotice(problem, true)
      if (!MailUtils.isValidEmail(email) || passwordField.text.length === 0)
        return
      serversShown = true
      return
    }
    failedService = ""
    showNotice(qsTr("Signing in to the servers…"), false)
    requestId = mailController.saveAccount({
      id: accountId,
      name: nameField.text.trim(),
      email: email,
      imapHost: imapHost.text.trim(),
      imapPort: parseInt(imapPort.text),
      imapSecurity: imapSecurity.currentIndex,
      imapUser: imapUser.text.trim() || email,
      imapPassword: passwordField.text,
      smtpHost: smtpHost.text.trim(),
      smtpPort: parseInt(smtpPort.text),
      smtpSecurity: smtpSecurity.currentIndex,
      smtpUser: smtpUser.text.trim() || email,
      smtpPassword: smtpPassword.text,
      smtpSamePassword: smtpSamePassword.checked,
      allowInsecure: allowInsecure.checked
    })
  }

  onServersShownChanged: if (serversShown) serversIn.restart()

  NumberAnimation {
    id: serversIn

    target: editor
    property: "serversOpacity"
    from: 0
    to: 1
    duration: 200
    easing.type: Easing.OutQuad
  }

  Timer {
    id: guessTimer

    interval: 400
    onTriggered: {
      if (!editor.serversEdited)
        mailController.guessServers(emailField.text.trim())
    }
  }

  Connections {
    target: mailController

    function onServersGuessed(email, servers) {
      if (email !== emailField.text.trim() || editor.serversEdited)
        return
      imapHost.text = servers.imapHost
      imapPort.text = servers.imapPort
      imapSecurity.currentIndex = servers.imapSecurity
      smtpHost.text = servers.smtpHost
      smtpPort.text = servers.smtpPort
      smtpSecurity.currentIndex = servers.smtpSecurity
      editor.hint = servers.hint
    }

    function onAccountSaveStatus(id, status) {
      if (id === editor.requestId)
        editor.showNotice(status, false)
    }

    function onAccountSaveFinished(id, saved, error, service, accountId) {
      if (id !== editor.requestId)
        return
      editor.requestId = ""
      if (!saved) {
        editor.failedService = service
        if (service.length > 0)
          editor.serversShown = true
        editor.showNotice(error, true)
        return
      }
      passwordField.text = ""
      smtpPassword.text = ""
      if (editor.isNew) {
        // Saving again changes this account rather than adding another.
        editor.accountId = accountId
        editor.showNotice(mailController.busy
                          ? qsTr("Signed in.  The account shows once the current sync is done.")
                          : qsTr("Signed in.  Adding the account…"), false)
        editor.added(emailField.text.trim())
      } else {
        editor.showNotice(qsTr("Saved."), false)
      }
    }
  }

  component SectionTitle: Label {
    property bool failed: false

    Layout.fillWidth: true
    Layout.columnSpan: 2
    Layout.topMargin: 18
    font.pixelSize: 14
    font.weight: Font.DemiBold
    color: failed ? MailStyle.danger : MailStyle.text
    horizontalAlignment: Text.AlignLeft
  }

  component FieldLabel: Label {
    Layout.alignment: Qt.AlignVCenter
    font.pixelSize: 13
    color: MailStyle.secondaryText
    horizontalAlignment: Text.AlignLeft
  }

  component SecurityBox: ComboBox {
    Layout.preferredWidth: 150
    model: [qsTr("SSL/TLS"), qsTr("STARTTLS"), qsTr("None")]
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    Item {
      Layout.fillWidth: true
      Layout.fillHeight: true

      Flickable {
        id: formFlickable

        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: form.implicitHeight + 48
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar { }

        GridLayout {
          id: form

          x: 32
          y: 24
          width: Math.min(formFlickable.width - 64, 600)
          columns: 2
          columnSpacing: 16
          rowSpacing: 10
          enabled: !editor.saving

          Label {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            text: editor.isNew ? qsTr("Add an IMAP and SMTP Account")
                               : emailField.text
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: MailStyle.text
            elide: Text.ElideMiddle
            horizontalAlignment: Text.AlignLeft
          }

          Label {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            visible: editor.isNew
            text: qsTr("For mail at a provider that GNOME Online Accounts does not offer.  The password is kept in the keyring.")
            font.pixelSize: 13
            color: MailStyle.secondaryText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }

          // The last sync failed.
          Rectangle {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            Layout.topMargin: 6
            Layout.preferredHeight: syncErrorLabel.implicitHeight + 16
            visible: editor.syncError.length > 0
            radius: 8
            color: MailStyle.dangerSoft

            Label {
              id: syncErrorLabel

              anchors.fill: parent
              anchors.margins: 8
              anchors.leftMargin: 12
              text: qsTr("The last sync failed: %1").arg(editor.syncError)
              font.pixelSize: 13
              color: MailStyle.text
              wrapMode: Text.Wrap
              verticalAlignment: Text.AlignVCenter
              horizontalAlignment: Text.AlignLeft
            }
          }

          SectionTitle {
            visible: !editor.isNew && editor.account !== null
            text: qsTr("In GXDE Mail")
          }

          AccountProfile {
            Layout.columnSpan: 2
            Layout.fillWidth: true
            visible: !editor.isNew && editor.account !== null
            account: editor.account && editor.account.local ? editor.account : null
          }

          SectionTitle {
            text: qsTr("Account")
          }

          FieldLabel {
            text: qsTr("Name")
          }

          TextField {
            id: nameField

            Layout.fillWidth: true
            placeholderText: qsTr("As recipients see it")
          }

          FieldLabel {
            text: qsTr("Mail address")
          }

          TextField {
            id: emailField

            Layout.fillWidth: true
            placeholderText: "name@example.com"
            inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
            onTextEdited: guessTimer.restart()
          }

          FieldLabel {
            text: qsTr("Password")
          }

          TextField {
            id: passwordField

            Layout.fillWidth: true
            echoMode: TextInput.Password
            placeholderText: editor.isNew ? "" : qsTr("Unchanged")
            onAccepted: editor.save()
          }

          // How the provider wants to be signed in to.
          Item {
            visible: providerHint.visible
          }

          Label {
            id: providerHint

            Layout.fillWidth: true
            visible: editor.hint !== "none"
            text: editor.hint === "onlineAccounts"
                  ? qsTr("This provider prefers to be signed in to through GNOME Online Accounts; a password may not work here.")
                  : qsTr("This provider wants an app password or authorization code, made in its web mail settings, rather than the password of the web mail.")
            font.pixelSize: 12
            color: MailStyle.secondaryText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
          }

          Item {
            visible: onlineAccountsButton.visible
          }

          Button {
            id: onlineAccountsButton

            visible: editor.hint === "onlineAccounts" && editor.isNew
                     && onlineSignIn.available
            text: qsTr("Add It in Online Accounts")
            onClicked: editor.signInOnline(imapHost.text.trim() === "imap.gmail.com"
                                           ? "google" : "outlook")
          }

          // Folded server settings of a new account.
          T.AbstractButton {
            id: serversToggle

            Layout.columnSpan: 2
            Layout.fillWidth: true
            Layout.topMargin: 14
            implicitHeight: 40
            visible: editor.isNew
            hoverEnabled: true
            onClicked: editor.serversShown = !editor.serversShown

            background: Rectangle {
              radius: 8
              color: serversToggle.hovered ? MailStyle.hover : MailStyle.field
            }

            contentItem: RowLayout {
              spacing: 8

              Label {
                Layout.leftMargin: 12
                text: qsTr("Server Settings")
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: MailStyle.text
              }

              Label {
                Layout.fillWidth: true
                text: imapHost.text.length > 0
                      ? "%1 · %2".arg(imapHost.text).arg(smtpHost.text)
                      : qsTr("Filled in from the address")
                font.pixelSize: 12
                color: MailStyle.tertiaryText
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
              }

              // Up when the servers are shown, turning down as they fold.
              MailIcon {
                Layout.rightMargin: 12
                Layout.preferredWidth: 12
                Layout.preferredHeight: 12
                name: "chevron_up"
                color: MailStyle.secondaryText
                rotation: editor.serversShown ? 0 : 180

                Behavior on rotation {
                  RotationAnimation { duration: 180; easing.type: Easing.OutCubic }
                }
              }
            }
          }

          SectionTitle {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            failed: editor.failedService === "imap"
            text: qsTr("Incoming Mail (IMAP)")
          }

          FieldLabel {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("Server")
          }

          RowLayout {
            Layout.fillWidth: true
            visible: editor.serversShown
            opacity: editor.serversOpacity
            spacing: 8

            TextField {
              id: imapHost

              Layout.fillWidth: true
              placeholderText: "imap.example.com"
              onTextEdited: editor.serversEdited = true
            }

            TextField {
              id: imapPort

              Layout.preferredWidth: 80
              validator: IntValidator { bottom: 1; top: 65535 }
              onTextEdited: editor.serversEdited = true
            }
          }

          FieldLabel {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("Security")
          }

          SecurityBox {
            id: imapSecurity

            visible: editor.serversShown
            opacity: editor.serversOpacity
            onActivated: index => {
              editor.serversEdited = true
              editor.portFor(imapPort, index, [993, 143, 143])
            }
          }

          FieldLabel {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("User name")
          }

          TextField {
            id: imapUser

            Layout.fillWidth: true
            visible: editor.serversShown
            opacity: editor.serversOpacity
            placeholderText: emailField.text.trim() || qsTr("The mail address")
          }

          SectionTitle {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            failed: editor.failedService === "smtp"
            text: qsTr("Outgoing Mail (SMTP)")
          }

          FieldLabel {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("Server")
          }

          RowLayout {
            Layout.fillWidth: true
            visible: editor.serversShown
            opacity: editor.serversOpacity
            spacing: 8

            TextField {
              id: smtpHost

              Layout.fillWidth: true
              placeholderText: "smtp.example.com"
              onTextEdited: editor.serversEdited = true
            }

            TextField {
              id: smtpPort

              Layout.preferredWidth: 80
              validator: IntValidator { bottom: 1; top: 65535 }
              onTextEdited: editor.serversEdited = true
            }
          }

          FieldLabel {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("Security")
          }

          SecurityBox {
            id: smtpSecurity

            visible: editor.serversShown
            opacity: editor.serversOpacity
            onActivated: index => {
              editor.serversEdited = true
              editor.portFor(smtpPort, index, [465, 587, 25])
            }
          }

          FieldLabel {
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("User name")
          }

          TextField {
            id: smtpUser

            Layout.fillWidth: true
            visible: editor.serversShown
            opacity: editor.serversOpacity
            placeholderText: imapUser.text.trim() || emailField.text.trim()
                             || qsTr("The mail address")
          }

          Item {
            visible: smtpSamePassword.visible
          }

          CheckBox {
            id: smtpSamePassword

            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("Sign in with the IMAP password")
            checked: true
          }

          FieldLabel {
            visible: editor.serversShown && !smtpSamePassword.checked
            opacity: editor.serversOpacity
            text: qsTr("Password")
          }

          TextField {
            id: smtpPassword

            Layout.fillWidth: true
            visible: editor.serversShown && !smtpSamePassword.checked
            opacity: editor.serversOpacity
            echoMode: TextInput.Password
            placeholderText: editor.isNew ? "" : qsTr("Unchanged")
          }

          CheckBox {
            id: allowInsecure

            Layout.columnSpan: 2
            Layout.topMargin: 10
            visible: editor.serversShown
            opacity: editor.serversOpacity
            text: qsTr("Allow untrusted certificates (only for a server you know)")
          }
        }
      }

      SmoothScroller {
        flickable: formFlickable
      }
    }

    // Results, and the actions.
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
        running: editor.saving && editor.visible
        visible: running
      }

      Label {
        id: notice

        property bool warning: false

        Layout.fillWidth: true
        font.pixelSize: 13
        color: warning ? MailStyle.danger : MailStyle.secondaryText
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignLeft
      }

      Button {
        visible: editor.saving
        text: qsTr("Cancel")
        onClicked: editor.cancelSave()
      }

      Button {
        visible: !editor.isNew && !editor.saving
        text: qsTr("Remove Account")
        onClicked: removeDialog.open()
      }

      Button {
        enabled: !editor.saving
        highlighted: true
        text: editor.isNew ? qsTr("Add Account") : qsTr("Save")
        onClicked: editor.save()
      }
    }
  }

  Dialog {
    id: removeDialog

    width: 400
    anchors.centerIn: Overlay.overlay
    modal: true
    title: qsTr("Remove %1?").arg(emailField.text)
    standardButtons: Dialog.Cancel | Dialog.Ok
    Component.onCompleted: {
      standardButton(Dialog.Cancel).text = qsTr("Cancel")
      standardButton(Dialog.Ok).text = qsTr("Remove")
    }
    onAccepted: {
      const error = mailController.removeAccount(editor.accountId)
      if (error.length > 0) {
        editor.showNotice(error, true)
        return
      }
      editor.removed()
    }

    contentItem: Label {
      text: qsTr("Its password and the mail kept for it on this computer are deleted.  Nothing changes on the server.")
      wrapMode: Text.Wrap
      horizontalAlignment: Text.AlignLeft
    }
  }
}
