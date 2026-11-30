/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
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
#include <QUrl>
#include <QtWebEngineQuick/QtWebEngineQuick>

#include "absl/log/initialize.h"

#include "src/controllers/mail_controller.h"
#include "src/controllers/message_editor.h"
#include "src/translation_loader/translation_loader.h"
#include "src/utils/exposure_watcher/exposure_watcher.h"

int main(int argc, char* argv[]) {
  absl::InitializeLog();
  QtWebEngineQuick::initialize();
  // The Wayland app ID, by which the dock finds res/gxde-mail.desktop and its
  // icon.  Before the application exists, so that Qt registers it with the
  // XDG portal before anything else talks to the portal.
  QGuiApplication::setDesktopFileName(QStringLiteral("gxde-mail"));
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
  // The theme's mail icon until GXDE Mail has its own.
  QGuiApplication::setWindowIcon(
      QIcon::fromTheme(QStringLiteral("internet-mail"),
                       QIcon::fromTheme(QStringLiteral("mail-client"))));

  QQuickStyle::setStyle(QStringLiteral("QtQuick.Controls.Gxde"));
  QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));

  qmlRegisterType<gxde::mail::controllers::MessageEditor>(
      "GxdeMail", 1, 0, "MessageEditor");
  qmlRegisterType<gxde::mail::utils::ExposureWatcher>(
      "GxdeMail", 1, 0, "ExposureWatcher");

  gxde::mail::controllers::MailController controller;

  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty(QStringLiteral("mailController"),
                                           &controller);
  engine.load(QUrl(QStringLiteral("qrc:/qml/main.qml")));
  qInfo() << "QML root objects:" << engine.rootObjects().size();
  if (engine.rootObjects().isEmpty()) {
    return 1;
  }

  // Show the cached mail first, then sync with the server; both run in the
  // background so the window is up at once.
  controller.reload();
  controller.refresh();
  return QGuiApplication::exec();
}
