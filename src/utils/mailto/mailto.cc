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
 * Reads mailto: links, which GXDE Mail opens as the default mail program.
 */

#include "src/utils/mailto/mailto.h"

#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr QStringView kScheme = u"mailto:";

QString Decode(QStringView part) {
  return QUrl::fromPercentEncoding(part.toUtf8());
}

QStringList SplitAddresses(const QString& text) {
  QStringList parts;
  QString current;
  bool quoted = false;
  int angle = 0;
  for (const QChar c : text) {
    if (c == u'"') {
      quoted = !quoted;
    } else if (!quoted && c == u'<') {
      ++angle;
    } else if (!quoted && c == u'>' && angle > 0) {
      --angle;
    } else if (!quoted && angle == 0 && c == u',') {
      parts.append(current);
      current.clear();
      continue;
    }
    current += c;
  }
  parts.append(current);
  return parts;
}

// "Name <email>" or "email".
void AddAddresses(const QString& text, QVariantList* list) {
  static const QRegularExpression kNamed(
      QStringLiteral(R"re(^\s*"?([^"<]*?)"?\s*<([^<>]+)>\s*$)re"));
  for (const QString& part : SplitAddresses(text)) {
    QString name;
    QString email = part.trimmed();
    const QRegularExpressionMatch match = kNamed.match(part);
    if (match.hasMatch()) {
      name = match.captured(1).trimmed();
      email = match.captured(2).trimmed();
    }
    if (!email.isEmpty()) {
      list->append(QVariantMap{{QStringLiteral("name"), name},
                               {QStringLiteral("email"), email}});
    }
  }
}

}  // namespace

bool IsMailto(const QString& argument) {
  return argument.startsWith(kScheme, Qt::CaseInsensitive);
}

QVariantMap ParseMailto(const QString& link) {
  QVariantList to;
  QVariantList cc;
  QVariantList bcc;
  QString subject;
  QString body;
  if (IsMailto(link)) {
    const QStringView rest = QStringView(link).mid(kScheme.size());
    const qsizetype query = rest.indexOf(u'?');
    AddAddresses(Decode(rest.left(query)), &to);
    if (query >= 0) {
      for (const QStringView field :
           rest.mid(query + 1).split(u'&', Qt::SkipEmptyParts)) {
        const qsizetype equals = field.indexOf(u'=');
        const QString name = Decode(field.left(equals)).toLower();
        const QString value =
            equals >= 0 ? Decode(field.mid(equals + 1)) : QString();
        if (name == u"to") {
          AddAddresses(value, &to);
        } else if (name == u"cc") {
          AddAddresses(value, &cc);
        } else if (name == u"bcc") {
          AddAddresses(value, &bcc);
        } else if (name == u"subject") {
          subject = value;
        } else if (name == u"body") {
          // Line breaks are CRLF in mailto: links.
          body = value;
          body.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        }
      }
    }
  }
  return {{QStringLiteral("to"), to},
          {QStringLiteral("cc"), cc},
          {QStringLiteral("bcc"), bcc},
          {QStringLiteral("subject"), subject},
          {QStringLiteral("body"), body}};
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
