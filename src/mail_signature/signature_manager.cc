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
 * Email signature management module.
 */

#include <QDebug>
#include <QSet>
#include <QUuid>
#include <QVariantMap>

#include <algorithm>

#include "src/mail_signature/signature_manager.h"

namespace gxde {
namespace mail {
namespace controllers {
namespace {

constexpr int kSaveDelayMs = 600;

}  // namespace

SignatureManager::SignatureManager(QObject* parent) : QObject(parent) {
  QString error;
  if (!store_.Load(&error)) {
    qWarning().noquote() << error;
    SetError(error);
  }
  save_timer_.setSingleShot(true);
  save_timer_.setInterval(kSaveDelayMs);
  connect(&save_timer_, &QTimer::timeout, this, &SignatureManager::Save);
}

SignatureManager::~SignatureManager() {
  if (save_timer_.isActive()) {
    Save();
  }
}

QVariantList SignatureManager::signatures() const {
  QVariantList list;
  for (const utils::Signature& signature : store_.signatures) {
    QVariantMap item;
    item.insert(QStringLiteral("id"), signature.id);
    item.insert(QStringLiteral("name"), signature.name);
    item.insert(QStringLiteral("html"), signature.html);
    list.append(item);
  }
  return list;
}

QString SignatureManager::error() const { return error_; }

QString SignatureManager::addSignature() {
  QSet<QString> names;
  for (const utils::Signature& signature : store_.signatures) {
    names.insert(signature.name);
  }
  utils::Signature signature;
  signature.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  for (int number = store_.signatures.size() + 1;; ++number) {
    signature.name = tr("Signature %1").arg(number);
    if (!names.contains(signature.name)) {
      break;
    }
  }
  store_.signatures.append(signature);
  emit signaturesChanged();
  if (store_.signatures.size() == 1) {
    emit defaultsChanged();
  }
  ScheduleSave();
  return signature.id;
}

void SignatureManager::updateSignature(const QString& id, const QString& name,
                                       const QString& html) {
  for (utils::Signature& signature : store_.signatures) {
    if (signature.id != id) {
      continue;
    }

    if (signature.name == name && signature.html == html) {
      return;
    }

    signature.name = name;
    signature.html = html;
    emit signaturesChanged();
    ScheduleSave();
    return;
  }
}

void SignatureManager::removeSignature(const QString& id) {
  const qsizetype removed = store_.signatures.removeIf(
      [&id](const utils::Signature& signature) { return signature.id == id; });
  if (removed == 0) {
    return;
  }

  for (utils::SignatureDefaults& defaults : store_.defaults) {
    if (defaults.new_message == id) {
      defaults.new_message = QString();
    }
    if (defaults.reply == id) {
      defaults.reply = QString();
    }
  }
  emit signaturesChanged();
  emit defaultsChanged();
  ScheduleSave();
}

QString SignatureManager::signatureHtml(const QString& id) const {
  for (const utils::Signature& signature : store_.signatures) {
    if (signature.id == id) {
      return signature.html;
    }
  }
  return {};
}

QString SignatureManager::defaultSignature(const QString& account_id,
                                           bool reply) const {
  const auto it = store_.defaults.constFind(account_id);
  if (it != store_.defaults.cend()) {
    const QString& id = reply ? it->reply : it->new_message;
    if (!id.isNull() && (id.isEmpty() || Exists(id))) {
      return id;
    }
  }
  return store_.signatures.isEmpty() ? QString() : store_.signatures.first().id;
}

void SignatureManager::setDefaultSignature(const QString& account_id,
                                           bool reply, const QString& id) {
  if (account_id.isEmpty() || defaultSignature(account_id, reply) == id) {
    return;
  }
  utils::SignatureDefaults& defaults = store_.defaults[account_id];
  (reply ? defaults.reply : defaults.new_message) =
      id.isEmpty() ? QStringLiteral("") : id;
  emit defaultsChanged();
  ScheduleSave();
}

QUrl SignatureManager::importImage(const QUrl& url) {
  QString error;
  const QString copy =
      utils::SignatureStore::ImportImage(url.toLocalFile(), &error);
  if (copy.isEmpty()) {
    SetError(error);
    return {};
  }
  SetError(QString());
  return QUrl(copy);
}

void SignatureManager::SetError(const QString& error) {
  if (error_ == error) {
    return;
  }
  error_ = error;
  emit errorChanged();
}

void SignatureManager::ScheduleSave() { save_timer_.start(); }

void SignatureManager::Save() {
  save_timer_.stop();
  QString error;
  if (!store_.Save(&error)) {
    qWarning().noquote() << error;
    SetError(error);
    return;
  }
  SetError(QString());
}

bool SignatureManager::Exists(const QString& id) const {
  return std::any_of(
      store_.signatures.cbegin(), store_.signatures.cend(),
      [&id](const utils::Signature& signature) { return signature.id == id; });
}

}  // namespace controllers
}  // namespace mail
}  // namespace gxde
