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
 * How an account is shown in GXDE Mail.
 */

#include "src/utils/account_profile_store/account_profile_store.h"

#include "src/utils/user_info/user_info.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

#include <algorithm>

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr int kAvatarSize = 256;

QString DataDirectory() {
  return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

// Saves the middle square of the image at @p path to @p out, round.
bool RenderAvatar(const QString& path, const QString& out, QString* error) {
  QImageReader reader(path);
  reader.setAutoTransform(true);
  QImage image = reader.read();
  if (image.isNull()) {
    *error = AccountProfileStore::tr("“%1” is not a valid image.")
                 .arg(QFileInfo(path).fileName());
    return false;
  }
  const int side = std::min(image.width(), image.height());
  image = image
              .copy((image.width() - side) / 2, (image.height() - side) / 2,
                    side, side)
              .scaled(kAvatarSize, kAvatarSize, Qt::IgnoreAspectRatio,
                      Qt::SmoothTransformation);

  // Round, as the letters are drawn.
  QImage round(kAvatarSize, kAvatarSize, QImage::Format_ARGB32_Premultiplied);
  round.fill(Qt::transparent);
  {
    QPainter painter(&round);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath circle;
    circle.addEllipse(0, 0, kAvatarSize, kAvatarSize);
    painter.setClipPath(circle);
    painter.drawImage(0, 0, image);
  }

  const QString directory = QFileInfo(out).absolutePath();
  if (!QDir().mkpath(directory) || !round.save(out, "PNG")) {
    *error = AccountProfileStore::tr("Could not save the picture to %1.")
                 .arg(directory);
    return false;
  }
  return true;
}

}  // namespace

QString AccountProfileStore::FilePath() {
  return DataDirectory() + QStringLiteral("/profiles.json");
}

QString AccountProfileStore::AvatarDirectory() {
  return DataDirectory() + QStringLiteral("/avatars");
}

QString AccountProfileStore::AvatarPath(const AccountProfile& profile) {
  // A name the store made; nothing that leads out of the directory.
  if (profile.avatar.isEmpty() || profile.avatar.contains(u'/') ||
      profile.avatar.startsWith(u'.')) {
    return {};
  }
  const QString path = AvatarDirectory() + u'/' + profile.avatar;
  return QFileInfo::exists(path) ? path : QString();
}

bool AccountProfileStore::Load(QString* error) {
  profiles.clear();
  QFile file(FilePath());
  if (!file.exists()) {
    return true;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    *error = tr("Could not read %1: %2").arg(file.fileName(), file.errorString());
    return false;
  }
  QJsonParseError parse_error;
  const QJsonDocument document =
      QJsonDocument::fromJson(file.readAll(), &parse_error);
  if (!document.isObject()) {
    *error = tr("Could not read %1: %2")
                 .arg(file.fileName(), parse_error.errorString());
    return false;
  }
  const QJsonObject root = document.object();
  for (auto it = root.begin(); it != root.end(); ++it) {
    const QJsonObject object = it.value().toObject();
    AccountProfile profile;
    profile.display_name = object.value(QStringLiteral("displayName")).toString();
    profile.avatar = object.value(QStringLiteral("avatar")).toString();
    profiles.insert(it.key(), profile);
  }
  return true;
}

bool AccountProfileStore::Save(QString* error) const {
  QJsonObject root;
  QSet<QString> avatars;
  for (auto it = profiles.begin(); it != profiles.end(); ++it) {
    if (it->display_name.isEmpty() && it->avatar.isEmpty()) {
      continue;
    }
    QJsonObject object;
    if (!it->display_name.isEmpty()) {
      object.insert(QStringLiteral("displayName"), it->display_name);
    }
    if (!it->avatar.isEmpty()) {
      object.insert(QStringLiteral("avatar"), it->avatar);
      avatars.insert(it->avatar);
    }
    root.insert(it.key(), object);
  }

  QDir().mkpath(DataDirectory());
  QSaveFile file(FilePath());
  if (!file.open(QIODevice::WriteOnly) ||
      file.write(QJsonDocument(root).toJson()) < 0 || !file.commit()) {
    *error = tr("Could not write %1: %2").arg(file.fileName(), file.errorString());
    return false;
  }

  // The pictures no account has any more.
  QDir directory(AvatarDirectory());
  for (const QString& name : directory.entryList(QDir::Files)) {
    if (!avatars.contains(name)) {
      directory.remove(name);
    }
  }
  return true;
}

bool AccountProfileStore::SetAvatar(const QString& id, const QString& path,
                                    QString* error) {
  // A new name each time, so that the picture shown is not the old one kept
  // by the image cache.
  const QString name =
      QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".png");
  if (!RenderAvatar(path, AvatarDirectory() + u'/' + name, error)) {
    return false;
  }
  profiles[id].avatar = name;
  return true;
}

QString AccountProfileStore::SystemAvatar() {
  const QString cache =
      QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
      QStringLiteral("/system_avatar");
  const QString source = UserInfo::GetUserAvatarPath();
  if (source.isEmpty()) {
    QDir(cache).removeRecursively();
    return {};
  }
  // In the cache, named by when the picture was changed: a changed one is
  // made anew, under a name the image cache has not seen.
  const QFileInfo info(source);
  const QString out =
      cache + QStringLiteral("/%1-%2.png")
                  .arg(qHash(info.canonicalFilePath()), 0, 16)
                  .arg(info.lastModified().toMSecsSinceEpoch());
  if (!QFileInfo::exists(out)) {
    QDir(cache).removeRecursively();
    QString error;
    if (!RenderAvatar(source, out, &error)) {
      qWarning().noquote() << error;
      return {};
    }
  }
  return QUrl::fromLocalFile(out).toString();
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
