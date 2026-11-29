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

#include <QApplication>
#include <QDateTime>
#include <QPlainTextEdit>
#include <iostream>

#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/mailsync_handler/mailsync_handler.h"

namespace {

constexpr int kMaxListedMessages = 50;

QString AuthTypeName(gxde::mail::models::AuthType auth_type) {
  return auth_type == gxde::mail::models::AuthType::kOauth2Auth
             ? QStringLiteral("OAuth2")
             : QStringLiteral("password");
}

}  // namespace

int main(int argc, char* argv[]) {
  QApplication a(argc, argv);

  QString log;
  auto append = [&log](const QString& line) {
    log += line;
    log += '\n';
    std::cout << line.toStdString() << std::endl;
  };

  gxde::mail::utils::GoaAccountHandler goa_handler;
  const std::vector<gxde::mail::models::AccountInfo> accounts =
      goa_handler.FetchGOAAccounts();

  append(QStringLiteral("GOA accounts: %1").arg(accounts.size()));
  if (accounts.empty()) {
    append(QStringLiteral("No GOA accounts found."));
  }

  const QString mailsync_binary =
      gxde::mail::utils::MailsyncHandler::FindMailsyncBinary();
  if (mailsync_binary.isEmpty()) {
    append(QStringLiteral(
        "MailSync binary not found. Build lib/mailspring_sync or set "
        "MAILSYNC_BIN."));
  }

  for (const auto& account : accounts) {
    append(QStringLiteral("Account %1 <%2> (%3)")
               .arg(account.id)
               .arg(account.email)
               .arg(AuthTypeName(account.imap_auth_type)));

    const bool oauth2 =
        account.imap_auth_type == gxde::mail::models::AuthType::kOauth2Auth;
    if (oauth2 && account.account_path.isEmpty()) {
      append(QStringLiteral(
          "  Skipping MailSync: GOA account has no D-Bus path for token "
          "refresh."));
      continue;
    }
    if (!oauth2 && account.password.isEmpty()) {
      append(QStringLiteral(
          "  Skipping MailSync: GOA did not return a password."));
      continue;
    }
    if (mailsync_binary.isEmpty()) {
      continue;
    }

    QString error;
    gxde::mail::utils::MailsyncHandler mailsync_handler;
    const std::vector<gxde::mail::utils::MailsyncMessage> messages =
        mailsync_handler.FetchReceivedMessages(account, &error);
    if (!error.isEmpty()) {
      append(QStringLiteral("  MailSync error: %1").arg(error));
      continue;
    }

    append(QStringLiteral("  Received messages: %1").arg(messages.size()));
    const int listed =
        qMin(static_cast<int>(messages.size()), kMaxListedMessages);
    for (int i = 0; i < listed; ++i) {
      const auto& message = messages[i];
      const QString date =
          QDateTime::fromSecsSinceEpoch(message.date).toString(Qt::ISODate);
      append(QStringLiteral("    %1  %2  %3")
                 .arg(date, message.from, message.subject));
    }
    if (static_cast<int>(messages.size()) > listed) {
      append(QStringLiteral("    ... %1 more")
                 .arg(static_cast<int>(messages.size()) - listed));
    }
  }

  QPlainTextEdit view(log);
  view.setReadOnly(true);
  view.setWindowTitle(QStringLiteral("GXDE Mail - GOA / MailSync"));
  view.resize(900, 600);
  view.show();
  return QApplication::exec();
}
