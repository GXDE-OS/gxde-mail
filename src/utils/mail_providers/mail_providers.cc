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
 */

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <vector>

#include "src/utils/mail_providers/mail_providers.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

using Hint = MailProvider::Hint;

struct Entry {
  // Whole-name patterns, as in providers.json.
  QStringList domains;
  QStringList mx_hosts;
  MailProvider provider;
};

MailProvider Make(const QString& imap, int imap_port, int imap_security,
                  const QString& smtp, int smtp_port, int smtp_security,
                  Hint hint) {
  return MailProvider{{imap, imap_port, imap_security},
                      {smtp, smtp_port, smtp_security},
                      hint};
}

// Ahead of providers.json: providers it lacks, and ones it has wrong.
const std::vector<Entry>& BuiltIn() {
  static const std::vector<Entry> entries = {
      {{QStringLiteral("qq\\.com"), QStringLiteral("vip\\.qq\\.com"),
        QStringLiteral("foxmail\\.com")},
       {},
       Make(QStringLiteral("imap.qq.com"), 993, 0, QStringLiteral("smtp.qq.com"),
            465, 0, Hint::kAppPassword)},
      {{},
       {QStringLiteral("mxbiz\\d*\\.qq\\.com")},
       Make(QStringLiteral("imap.exmail.qq.com"), 993, 0,
            QStringLiteral("smtp.exmail.qq.com"), 465, 0, Hint::kNone)},
      {{QStringLiteral("163\\.com")}, {},
       Make(QStringLiteral("imap.163.com"), 993, 0, QStringLiteral("smtp.163.com"),
            465, 0, Hint::kAppPassword)},
      {{QStringLiteral("126\\.com")}, {},
       Make(QStringLiteral("imap.126.com"), 993, 0, QStringLiteral("smtp.126.com"),
            465, 0, Hint::kAppPassword)},
      {{QStringLiteral("yeah\\.net")}, {},
       Make(QStringLiteral("imap.yeah.net"), 993, 0,
            QStringLiteral("smtp.yeah.net"), 465, 0, Hint::kAppPassword)},
      {{QStringLiteral("188\\.com")}, {},
       Make(QStringLiteral("imap.188.com"), 993, 0, QStringLiteral("smtp.188.com"),
            465, 0, Hint::kAppPassword)},
      {{QStringLiteral("vip\\.163\\.com")}, {},
       Make(QStringLiteral("imap.vip.163.com"), 993, 0,
            QStringLiteral("smtp.vip.163.com"), 465, 0, Hint::kAppPassword)},
      {{},
       {QStringLiteral(".*\\.qiye\\.163\\.com"),
        QStringLiteral(".*mxmail\\.netease\\.com")},
       Make(QStringLiteral("imap.qiye.163.com"), 993, 0,
            QStringLiteral("smtp.qiye.163.com"), 465, 0, Hint::kNone)},
      {{QStringLiteral("sina\\.com"), QStringLiteral("vip\\.sina\\.com")}, {},
       Make(QStringLiteral("imap.sina.com"), 993, 0,
            QStringLiteral("smtp.sina.com"), 465, 0, Hint::kAppPassword)},
      {{QStringLiteral("sohu\\.com")}, {},
       Make(QStringLiteral("imap.sohu.com"), 993, 0,
            QStringLiteral("smtp.sohu.com"), 465, 0, Hint::kAppPassword)},
      {{QStringLiteral("139\\.com")}, {},
       Make(QStringLiteral("imap.139.com"), 993, 0, QStringLiteral("smtp.139.com"),
            465, 0, Hint::kAppPassword)},
      {{QStringLiteral("aliyun\\.com")}, {},
       Make(QStringLiteral("imap.aliyun.com"), 993, 0,
            QStringLiteral("smtp.aliyun.com"), 465, 0, Hint::kNone)},
      {{},
       {QStringLiteral("mx\\d*\\.qiye\\.aliyun\\.com"),
        QStringLiteral("mx\\d*\\.mxhichina\\.com")},
       Make(QStringLiteral("imap.qiye.aliyun.com"), 993, 0,
            QStringLiteral("smtp.qiye.aliyun.com"), 465, 0, Hint::kNone)},
      {{QStringLiteral("icloud\\.com"), QStringLiteral("me\\.com"),
        QStringLiteral("mac\\.com")},
       {},
       Make(QStringLiteral("imap.mail.me.com"), 993, 0,
            QStringLiteral("smtp.mail.me.com"), 587, 1, Hint::kAppPassword)},
      {{QStringLiteral("gmail\\.com"), QStringLiteral("googlemail\\.com")},
       {QStringLiteral(".*aspmx.*\\.google(mail)?\\.com"),
        QStringLiteral("smtp\\.google\\.com")},
       Make(QStringLiteral("imap.gmail.com"), 993, 0,
            QStringLiteral("smtp.gmail.com"), 465, 0, Hint::kOnlineAccounts)},
      {{QStringLiteral("(outlook|hotmail|live|msn)\\..*")},
       {QStringLiteral(".*\\.mail\\.protection\\.outlook\\.com")},
       Make(QStringLiteral("outlook.office365.com"), 993, 0,
            QStringLiteral("smtp.office365.com"), 587, 1, Hint::kOnlineAccounts)},
  };
  return entries;
}

std::optional<MailServer> ServerFromJson(const QJsonValue& value) {
  const QJsonArray servers = value.toArray();
  for (const QJsonValue& item : servers) {
    const QJsonObject server = item.toObject();
    const QString host = server.value(QStringLiteral("hostname")).toString();
    const int port = server.value(QStringLiteral("port")).toInt();
    if (host.isEmpty() || port <= 0) {
      continue;
    }
    const int security = server.value(QStringLiteral("ssl")).toBool()        ? 0
                         : server.value(QStringLiteral("starttls")).toBool() ? 1
                                                                             : 2;
    return MailServer{host, port, security};
  }
  return std::nullopt;
}

// MailCore's providers.json, as entries.
const std::vector<Entry>& FromMailCore() {
  static const std::vector<Entry> entries = [] {
    std::vector<Entry> result;
    QFile file(QStringLiteral(":/data/providers.json"));
    if (!file.open(QIODevice::ReadOnly)) {
      return result;
    }
    const QJsonObject providers = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue& value : providers) {
      const QJsonObject provider = value.toObject();
      const QJsonObject servers = provider.value(QStringLiteral("servers")).toObject();
      const auto imap = ServerFromJson(servers.value(QStringLiteral("imap")));
      const auto smtp = ServerFromJson(servers.value(QStringLiteral("smtp")));
      if (!imap || !smtp) {
        continue;
      }
      Entry entry;
      for (const QJsonValue& pattern :
           provider.value(QStringLiteral("domain-match")).toArray()) {
        entry.domains.append(pattern.toString());
      }
      for (const QJsonValue& pattern :
           provider.value(QStringLiteral("mx-match")).toArray()) {
        entry.mx_hosts.append(pattern.toString());
      }
      entry.provider = MailProvider{*imap, *smtp, Hint::kNone};
      result.push_back(std::move(entry));
    }
    return result;
  }();
  return entries;
}

bool Matches(const QStringList& patterns, const QString& name) {
  for (const QString& pattern : patterns) {
    const QRegularExpression expression(
        QRegularExpression::anchoredPattern(pattern),
        QRegularExpression::CaseInsensitiveOption);
    if (expression.match(name).hasMatch()) {
      return true;
    }
  }
  return false;
}

template <typename Field>
std::optional<MailProvider> Find(const QString& name, Field field) {
  for (const auto* entries : {&BuiltIn(), &FromMailCore()}) {
    for (const Entry& entry : *entries) {
      if (Matches(entry.*field, name)) {
        return entry.provider;
      }
    }
  }
  return std::nullopt;
}

}  // namespace

std::optional<MailProvider> MailProviders::ForDomain(const QString& domain) {
  const QString name = domain.trimmed().toLower();
  return name.isEmpty() ? std::nullopt : Find(name, &Entry::domains);
}

std::optional<MailProvider> MailProviders::ForMxHosts(const QStringList& hosts) {
  for (QString host : hosts) {
    // Lookups give names ending in the root's dot.
    while (host.endsWith(u'.')) {
      host.chop(1);
    }
    if (auto provider = Find(host.toLower(), &Entry::mx_hosts)) {
      return provider;
    }
  }
  return std::nullopt;
}

MailProvider MailProviders::Guess(const QString& domain) {
  const QString name = domain.trimmed().toLower();
  return Make(QStringLiteral("imap.") + name, 993, 0,
              QStringLiteral("smtp.") + name, 465, 0, Hint::kNone);
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
