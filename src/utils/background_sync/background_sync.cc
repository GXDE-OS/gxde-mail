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
 * What GXDE Mail and its sync daemon share.
 */

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include "src/utils/background_sync/background_sync.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr char kEnabledKey[] = "BackgroundSync/Enabled";
constexpr char kDaemonName[] = "gxde_mail_daemon";
constexpr char kAppName[] = "gxde_mail";

QString ConfigDir() {
  return QStandardPaths::writableLocation(
      QStandardPaths::GenericConfigLocation);
}

QString SettingsPath() {
  return ConfigDir() + u'/' + QString::fromLatin1(kApplicationName) +
         QStringLiteral("/settings.conf");
}

// The user's entry; it also overrides one installed in /etc/xdg/autostart.
QString AutostartPath() {
  return ConfigDir() + QStringLiteral("/autostart/gxde-mail-daemon.desktop");
}

/**
 * @brief Quotes a program path for the Exec key of a desktop entry.
 */
QString QuoteExec(const QString& path) {
  QString quoted;
  for (const QChar c : path) {
    if (c == u'"' || c == u'`' || c == u'$' || c == u'\\') {
      quoted += u'\\';
    }
    quoted += c;
  }
  // The desktop entry's own escapes come on top of the Exec quoting.
  quoted.replace(u'\\', QStringLiteral("\\\\"));
  quoted.replace(u'%', QStringLiteral("%%"));
  return u'"' + quoted + u'"';
}

QString AutostartEntry(bool enabled) {
  QString entry = QStringLiteral(
                      "[Desktop Entry]\n"
                      "Type=Application\n"
                      "Name=%1\n"
                      "Comment=%2\n"
                      "Exec=%3\n"
                      "Icon=internet-mail\n"
                      "Terminal=false\n"
                      "NoDisplay=true\n"
                      "X-GNOME-Autostart-enabled=%4\n")
                      .arg(QCoreApplication::translate("main", "GXDE Mail"),
                           BackgroundSync::tr(
                               "Receives mail in the background and tells of "
                               "new messages."),
                           QuoteExec(BackgroundSync::DaemonProgram()),
                           enabled ? QStringLiteral("true")
                                   : QStringLiteral("false"));
  if (!enabled) {
    entry += QStringLiteral("Hidden=true\n");
  }
  return entry;
}

bool WriteAutostart(bool enabled, QString* error) {
  const QString path = AutostartPath();
  const QByteArray entry = AutostartEntry(enabled).toUtf8();
  QFile current(path);
  if (current.open(QIODevice::ReadOnly) && current.readAll() == entry) {
    return true;
  }
  current.close();

  QSaveFile file(path);
  if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
      !file.open(QIODevice::WriteOnly) || file.write(entry) != entry.size() ||
      !file.commit()) {
    if (error != nullptr) {
      *error = BackgroundSync::tr("Could not write %1: %2")
                   .arg(path, file.errorString());
    }
    return false;
  }
  return true;
}

QString FindProgram(const char* name) {
  const QString sibling =
      QCoreApplication::applicationDirPath() + u'/' + QString::fromLatin1(name);
  const QFileInfo info(sibling);
  if (info.isFile() && info.isExecutable()) {
    return info.absoluteFilePath();
  }
  const QString on_path =
      QStandardPaths::findExecutable(QString::fromLatin1(name));
  return on_path.isEmpty() ? QString::fromLatin1(name) : on_path;
}

}  // namespace

bool BackgroundSync::IsEnabled() {
  return QSettings(SettingsPath(), QSettings::IniFormat)
      .value(QString::fromLatin1(kEnabledKey), true)
      .toBool();
}

bool BackgroundSync::SetEnabled(bool enabled, QString* error) {
  QSettings settings(SettingsPath(), QSettings::IniFormat);
  settings.setValue(QString::fromLatin1(kEnabledKey), enabled);
  settings.sync();
  if (settings.status() != QSettings::NoError) {
    if (error != nullptr) {
      *error = tr("Could not save the setting to %1.").arg(SettingsPath());
    }
    return false;
  }
  return WriteAutostart(enabled, error);
}

void BackgroundSync::UpdateAutostart() {
  QString error;
  if (!WriteAutostart(IsEnabled(), &error)) {
    qWarning().noquote() << error;
  }
}

QString BackgroundSync::DaemonProgram() { return FindProgram(kDaemonName); }

QString BackgroundSync::AppProgram() { return FindProgram(kAppName); }

}  // namespace utils
}  // namespace mail
}  // namespace gxde
