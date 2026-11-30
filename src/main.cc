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
#include "src/utils/exposure_watcher/exposure_watcher.h"
#include "src/utils/mail_icon_provider/mail_icon_provider.h"

namespace {

// Below this size, in pixels, the icon of GXDE Mail does not read, and the
// theme's mail icon stands in for it.
constexpr int kSmallestOwnIcon = 48;

// The window icon: the theme's mail icon in a title bar or a task bar, the
// icon of GXDE Mail where it is drawn large.
QIcon WindowIcon() {
  // The installed one, which a theme may replace; the built-in one when GXDE
  // Mail runs uninstalled.
  const QIcon own = QIcon::fromTheme(
      QStringLiteral("gxde-mail"), QIcon(QStringLiteral(":/icons/app/icon.svg")));
  const QIcon small =
      QIcon::fromTheme(QStringLiteral("internet-mail"),
                       QIcon::fromTheme(QStringLiteral("mail-client")));
  if (small.isNull()) {
    return own;
  }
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
  QtWebEngineQuick::initialize();
  // The Wayland app ID, by which the dock finds res/gxde-mail.desktop and its
  // icon.  Before the application exists, so that Qt registers it with the
  // XDG portal before anything else talks to the portal.
  QGuiApplication::setDesktopFileName(QStringLiteral("gxde-mail"));
  // Closing the mail window leaves it in the system tray, where it keeps
  // running; the tray's Quit item ends the application.
  QGuiApplication::setQuitOnLastWindowClosed(false);
  QGuiApplication app(argc, argv);

  // Before anything asks for a translation, including the QML.
  gxde::mail::TranslationLoader translator(
      QStringLiteral(":/translations/translation.conf"),
      gxde::mail::LanguageType::kEnUs);
  QCoreApplication::installTranslator(&translator);

  // Keep the executable-derived application name and do not set an
  // organization name: QStandardPaths would then use
  // ~/.local/share/GXDE/gxde_mail instead of the existing
  // ~/.local/share/gxde_mail MailSync cache.
  QGuiApplication::setApplicationDisplayName(
      QCoreApplication::translate("main", "GXDE Mail"));
  QGuiApplication::setWindowIcon(WindowIcon());

  QQuickStyle::setStyle(QStringLiteral("QtQuick.Controls.Gxde"));
  QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));

  qmlRegisterType<gxde::mail::controllers::MessageEditor>(
      "GxdeMail", 1, 0, "MessageEditor");
  qmlRegisterType<gxde::mail::utils::ExposureWatcher>(
      "GxdeMail", 1, 0, "ExposureWatcher");

  gxde::mail::controllers::MailController controller;
  gxde::mail::controllers::SignatureManager signatures;

  QQmlApplicationEngine engine;
#ifdef GXDE_MAIL_QML_DIR
  // GXTK7, built with GXDE Mail where the system has none.
  engine.addImportPath(QStringLiteral(GXDE_MAIL_QML_DIR));
#endif
  // The engine owns it.
  engine.addImageProvider(QStringLiteral("mailicon"),
                          new gxde::mail::utils::MailIconProvider());
  engine.rootContext()->setContextProperty(QStringLiteral("mailController"),
                                           &controller);
  engine.rootContext()->setContextProperty(QStringLiteral("signatureManager"),
                                           &signatures);
  engine.load(QUrl(QStringLiteral("qrc:/qml/main.qml")));
  qInfo() << "QML root objects:" << engine.rootObjects().size();
  if (engine.rootObjects().isEmpty()) {
    return 1;
  }

  // The sync daemon keeps the cache in step with the servers; show what it
  // has, and the mail it brings as it comes.
  controller.Connect();
  controller.reload();

  // Started from a notification of the daemon: --open-message ACCOUNT MESSAGE.
  const QStringList arguments = QCoreApplication::arguments();
  const qsizetype open = arguments.indexOf(QStringLiteral("--open-message"));
  if (open >= 0 && open + 2 < arguments.size()) {
    controller.openMessage(arguments.at(open + 1), arguments.at(open + 2));
  }
  return QGuiApplication::exec();
}
