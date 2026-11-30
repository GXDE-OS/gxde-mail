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
 * The signatures stored for email.
 */

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

#include "src/utils/signature_store/signature_store.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

QString DataDirectory() {
  return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

QJsonValue OptionalString(const QString& value) {
  return value.isNull() ? QJsonValue() : QJsonValue(value);
}

QString ReadOptionalString(const QJsonObject& object, const QString& key) {
  const QJsonValue value = object.value(key);
  if (!value.isString()) {
    return {};
  }

  const QString text = value.toString();
  return text.isNull() ? QStringLiteral("") : text;
}

}  // namespace

QString SignatureStore::FilePath() {
  return DataDirectory() + QStringLiteral("/signatures.json");
}

QString SignatureStore::ImageDirectory() {
  return DataDirectory() + QStringLiteral("/signature_images");
}

bool SignatureStore::IsSignatureImage(const QString& path) {
  const QFileInfo info(path);
  const QString directory = QFileInfo(ImageDirectory()).canonicalFilePath();
  // Canonical, so that neither ".." nor a link leads out of the directory.
  return info.isFile() && !directory.isEmpty() &&
         info.canonicalFilePath().startsWith(directory + u'/');
}

bool SignatureStore::Load(QString* error) {
  signatures.clear();
  defaults.clear();
  QFile file(FilePath());
  if (!file.exists()) {
    return true;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    *error = tr("Could not read %1: %2").arg(file.fileName(), file.errorString());
    return false;
  }
  QJsonParseError parse_error;
  const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
  if (!document.isObject()) {
    *error = tr("Could not read %1: %2")
                 .arg(file.fileName(), parse_error.errorString());
    return false;
  }
  const QJsonObject root = document.object();
  for (const QJsonValue& value : root.value(QStringLiteral("signatures")).toArray()) {
    const QJsonObject object = value.toObject();
    Signature signature;
    signature.id = object.value(QStringLiteral("id")).toString();
    signature.name = object.value(QStringLiteral("name")).toString();
    signature.html = object.value(QStringLiteral("html")).toString();
    if (!signature.id.isEmpty()) {
      signatures.append(signature);
    }
  }
  const QJsonObject accounts = root.value(QStringLiteral("defaults")).toObject();
  for (auto it = accounts.begin(); it != accounts.end(); ++it) {
    const QJsonObject object = it.value().toObject();
    SignatureDefaults account;
    account.new_message = ReadOptionalString(object, QStringLiteral("newMessage"));
    account.reply = ReadOptionalString(object, QStringLiteral("reply"));
    defaults.insert(it.key(), account);
  }
  return true;
}

bool SignatureStore::Save(QString* error) const {
  QJsonArray list;
  for (const Signature& signature : signatures) {
    QJsonObject object;
    object.insert(QStringLiteral("id"), signature.id);
    object.insert(QStringLiteral("name"), signature.name);
    object.insert(QStringLiteral("html"), signature.html);
    list.append(object);
  }
  QJsonObject accounts;
  for (auto it = defaults.begin(); it != defaults.end(); ++it) {
    QJsonObject object;
    object.insert(QStringLiteral("newMessage"), OptionalString(it->new_message));
    object.insert(QStringLiteral("reply"), OptionalString(it->reply));
    accounts.insert(it.key(), object);
  }
  QJsonObject root;
  root.insert(QStringLiteral("signatures"), list);
  root.insert(QStringLiteral("defaults"), accounts);

  QDir().mkpath(DataDirectory());
  QSaveFile file(FilePath());
  if (!file.open(QIODevice::WriteOnly) ||
      file.write(QJsonDocument(root).toJson()) < 0 || !file.commit()) {
    *error = tr("Could not write %1: %2").arg(file.fileName(), file.errorString());
    return false;
  }

  // The images no signature refers to any more.
  QString all_html;
  for (const Signature& signature : signatures) {
    all_html += signature.html;
  }
  QDir images(ImageDirectory());
  for (const QString& name : images.entryList(QDir::Files)) {
    if (!all_html.contains(name)) {
      images.remove(name);
    }
  }
  return true;
}

QString SignatureStore::ImportImage(const QString& path, QString* error) {
  QImageReader reader(path);
  if (!reader.canRead()) {
    *error = tr("“%1” is not a valid image.")
                 .arg(QFileInfo(path).fileName());
    return {};
  }
  QString suffix = QFileInfo(path).suffix().toLower();
  if (suffix.isEmpty()) {
    suffix = QString::fromLatin1(reader.format());
  }
  const QString directory = ImageDirectory();
  const QString copy = directory + u'/' +
                       QUuid::createUuid().toString(QUuid::Id128) + u'.' +
                       suffix;
  if (!QDir().mkpath(directory) || !QFile::copy(path, copy)) {
    *error = tr("Could not copy “%1” to %2.")
                 .arg(QFileInfo(path).fileName(), directory);
    return {};
  }
  return QUrl::fromLocalFile(copy).toString();
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
