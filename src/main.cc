/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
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
 * Main entry of GXDE Mail.
 */

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDebug>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QStringList>
#include <QUrl>
#include <QtWebEngineQuick/QtWebEngineQuick>

#include "absl/log/initialize.h"
#include "mail_controller/mail_controller.h"
#include "src/mail_editor/message_editor.h"
#include "src/mail_signature/signature_manager.h"
#include "src/translation_loader/translation_loader.h"
#include "src/utils/background_sync/background_sync.h"
#include "src/utils/exposure_watcher/exposure_watcher.h"
#include "src/utils/mail_icon_provider/mail_icon_provider.h"
#include "src/utils/mailto/mailto.h"
#include "src/utils/online_sign_in/online_sign_in.h"
#include "src/utils/quit_watcher/quit_watcher.h"

namespace {

// The mailto: link GXDE Mail was opened with, as the default mail program.
QString MailtoArgument(const QStringList& arguments) {
  for (qsizetype i = 1; i < arguments.size(); ++i) {
    if (gxde::mail::utils::IsMailto(arguments.at(i))) {
      return arguments.at(i);
    }
  }
  return {};
}


qsizetype OpenMessageArgument(const QStringList& arguments) {
  const qsizetype open = arguments.indexOf(QStringLiteral("--open-message"));
  return open >= 0 && open + 2 < arguments.size() ? open + 1 : -1;
}

bool HandToRunningWindow(const QStringList& arguments, const QString& mailto) {
  QString method = QStringLiteral("Activate");
  QVariantList call_arguments;
  const qsizetype open = OpenMessageArgument(arguments);
  if (!mailto.isEmpty()) {
    method = QStringLiteral("Compose");
    call_arguments << mailto;
  } else if (open >= 0) {
    method = QStringLiteral("OpenMessage");
    call_arguments << arguments.at(open) << arguments.at(open + 1);
  }

  call_arguments << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");

  QDBusMessage call = QDBusMessage::createMethodCall(
      QString::fromLatin1(gxde::mail::utils::kAppService),
      QString::fromLatin1(gxde::mail::utils::kAppPath),
      QString::fromLatin1(gxde::mail::utils::kAppInterface), method);
  call.setArguments(call_arguments);
  const QDBusMessage reply = QDBusConnection::sessionBus().call(call);
  if (reply.type() != QDBusMessage::ReplyMessage) {
    qWarning().noquote() << "GXDE Mail is running already, but did not answer:"
                         << reply.errorMessage();
    return false;
  }
  return true;
}

// Below this size, in pixels, the icon of GXDE Mail does not read, and the
// theme's mail icon stands in for it.
constexpr int kSmallestOwnIcon = 48;

// The theme's mail icon, for where the icon of GXDE Mail is drawn small; empty
// when the theme has none, as Deepin's, and the icon of GXDE Mail is drawn.
QString ThemeMailIcon() {
  for (const QString& name :
       {QStringLiteral("internet-mail"), QStringLiteral("mail-client")}) {
    if (QIcon::hasThemeIcon(name)) {
      return name;
    }
  }
  return {};
}

// The window icon: the theme's mail icon in a title bar or a task bar, the
// icon of GXDE Mail where it is drawn large.
QIcon WindowIcon(const QString& theme_mail_icon) {
  // The installed one, which a theme may replace; the built-in PNG when GXDE
  // Mail runs uninstalled (icon.svg uses filters/masks QtSvg does not draw).
  const QIcon fallback(QStringLiteral(":/icons/app/icon-512x512.png"));
  const QIcon own = QIcon::fromTheme(QStringLiteral("gxde-mail"), fallback);
  if (theme_mail_icon.isEmpty()) {
    return own.isNull() ? fallback : own;
  }
  const QIcon small = QIcon::fromTheme(theme_mail_icon);
  QIcon icon;
  for (const int size : {16, 22, 24, 32}) {
    icon.addPixmap(small.pixmap(QSize(size, size), 1.0));
  }
  for (const int size : {kSmallestOwnIcon, 64, 96, 128, 256, 512}) {
    icon.addPixmap(own.pixmap(QSize(size, size), 1.0));
  }
  return icon;
}

}  // namespace

int main(int argc, char* argv[]) {
  absl::InitializeLog();
  gxde::mail::controllers::MailController::RegisterReaderScheme();
  QtWebEngineQuick::initialize();
  // The Wayland app ID, by which the dock finds res/gxde-mail.desktop and its
  // icon.  Before the application exists, so that Qt registers it with the
  // XDG portal before anything else talks to the portal.
  QGuiApplication::setDesktopFileName(QStringLiteral("gxde-mail"));
  // Closing the mail window leaves it in the system tray, where it keeps
  // running; the tray's Quit item ends the application.
  QGuiApplication::setQuitOnLastWindowClosed(false);
  QGuiApplication app(argc, argv);
  // Not the program's name, gxde-mail: the name the accounts, mail and
  // settings have been kept under, shared with the daemon.  Without an
  // organization name, which would move them to ~/.local/share/GXDE/gxde_mail.
  QCoreApplication::setApplicationName(
      QString::fromLatin1(gxde::mail::utils::kApplicationName));

  // Before anything asks for a translation, including the QML.
  gxde::mail::TranslationLoader translator(
      QStringLiteral(":/translations/translation.conf"),
      gxde::mail::LanguageType::kEnUs);
  QCoreApplication::installTranslator(&translator);

  QGuiApplication::setApplicationDisplayName(
      QCoreApplication::translate("main", "GXDE Mail"));
  const QString theme_mail_icon = ThemeMailIcon();
  QGuiApplication::setWindowIcon(WindowIcon(theme_mail_icon));

  QQuickStyle::setStyle(QStringLiteral("QtQuick.Controls.Gxde"));
  QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));

  qmlRegisterType<gxde::mail::controllers::MessageEditor>(
      "GxdeMail", 1, 0, "MessageEditor");
  qmlRegisterType<gxde::mail::utils::ExposureWatcher>(
      "GxdeMail", 1, 0, "ExposureWatcher");

  gxde::mail::controllers::MailController controller;

  const QStringList arguments = QCoreApplication::arguments();
  const QString mailto = MailtoArgument(arguments);
  if (!controller.Claim()) {
    return HandToRunningWindow(arguments, mailto) ? 0 : 1;
  }
  gxde::mail::controllers::SignatureManager signatures;
  gxde::mail::utils::QuitWatcher quit_watcher;
  gxde::mail::utils::OnlineSignIn online_sign_in;

  QQmlApplicationEngine engine;
#ifdef GXDE_MAIL_QML_DIR
  engine.addImportPath(QStringLiteral(GXDE_MAIL_QML_DIR));
#endif
  engine.addImageProvider(QStringLiteral("mailicon"),
                          new gxde::mail::utils::MailIconProvider());
  engine.rootContext()->setContextProperty(QStringLiteral("mailController"),
                                           &controller);
  engine.rootContext()->setContextProperty(QStringLiteral("signatureManager"),
                                           &signatures);
  engine.rootContext()->setContextProperty(QStringLiteral("quitWatcher"),
                                           &quit_watcher);
  engine.rootContext()->setContextProperty(QStringLiteral("onlineSignIn"),
                                           &online_sign_in);
  engine.rootContext()->setContextProperty(QStringLiteral("themeMailIcon"),
                                           theme_mail_icon);
  engine.load(QUrl(QStringLiteral("qrc:/qml/main.qml")));
  qInfo() << "QML root objects:" << engine.rootObjects().size();
  if (engine.rootObjects().isEmpty()) {
    return 1;
  }

  // The sync daemon keeps the cache in step with the servers; show what it
  // has, and the mail it brings as it comes.
  controller.Connect();
  controller.reload();

  const qsizetype open = OpenMessageArgument(arguments);
  if (open >= 0) {
    controller.openMessage(arguments.at(open), arguments.at(open + 1));
  }
  if (!mailto.isEmpty()) {
    controller.compose(mailto);
  }
  return QGuiApplication::exec();
}
