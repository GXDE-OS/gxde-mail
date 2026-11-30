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
 * Main entry of the GXDE Mail sync daemon, gxde-mail-daemon.  It starts at
 * login, or with the mail window, and runs MailSync for every account.
 */

#include <QCoreApplication>
#include <QDebug>
#include <QSocketNotifier>

#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include "absl/log/initialize.h"
#include "src/mail_daemon/sync_daemon/sync_daemon.h"
#include "src/translation_loader/translation_loader.h"
#include "src/utils/background_sync/background_sync.h"

namespace {

// Turns SIGTERM and the like into a quit in the event loop, so that MailSync
// is stopped properly.
int signal_fds[2] = {-1, -1};

void OnSignal(int /*signal*/) {
  const char byte = 1;
  [[maybe_unused]] const ssize_t written = write(signal_fds[1], &byte, 1);
}

void QuitOnSignals(QCoreApplication* app) {
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, signal_fds) != 0) {
    return;
  }
  auto* notifier =
      new QSocketNotifier(signal_fds[0], QSocketNotifier::Read, app);
  QObject::connect(notifier, &QSocketNotifier::activated, app, [app]() {
    char byte = 0;
    [[maybe_unused]] const ssize_t got = read(signal_fds[0], &byte, 1);
    app->quit();
  });
  struct sigaction action = {};
  action.sa_handler = OnSignal;
  sigemptyset(&action.sa_mask);
  action.sa_flags = SA_RESTART;
  for (const int signal : {SIGTERM, SIGINT, SIGHUP}) {
    sigaction(signal, &action, nullptr);
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  absl::InitializeLog();
  QCoreApplication app(argc, argv);
  // The mail window's name: the same accounts, mail and settings.
  QCoreApplication::setApplicationName(
      QString::fromLatin1(gxde::mail::utils::kApplicationName));

  gxde::mail::TranslationLoader translator(
      QStringLiteral(":/translations/translation.conf"),
      gxde::mail::LanguageType::kEnUs);
  QCoreApplication::installTranslator(&translator);

  QuitOnSignals(&app);

  gxde::mail::daemon::SyncDaemon daemon;
  QString error;
  if (!daemon.Start(&error)) {
    qInfo().noquote() << error;
    return 0;
  }
  return QCoreApplication::exec();
}
