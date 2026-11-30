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

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <utility>

#include "src/utils/keyring_unlocker/keyring_unlocker.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

const QString kService = QStringLiteral("org.freedesktop.secrets");
const QString kServicePath = QStringLiteral("/org/freedesktop/secrets");
const QString kServiceInterface = QStringLiteral("org.freedesktop.Secret.Service");
const QString kPromptInterface = QStringLiteral("org.freedesktop.Secret.Prompt");
constexpr int kPromptTimeoutMs = 10 * 60 * 1000;

/**
 * @brief Returns the path of the default collection, or an empty string.
 */
QString DefaultCollection() {
  QDBusMessage call = QDBusMessage::createMethodCall(
      kService, kServicePath, kServiceInterface, QStringLiteral("ReadAlias"));
  call << QStringLiteral("default");
  const QDBusMessage reply = QDBusConnection::sessionBus().call(call);
  if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
    return {};
  }
  const QString path = reply.arguments().first().value<QDBusObjectPath>().path();
  // "/" means no such collection.
  return path == QStringLiteral("/") ? QString() : path;
}

}  // namespace

KeyringUnlocker::KeyringUnlocker(QObject* parent) : QObject(parent) {
  timeout_.setSingleShot(true);
  timeout_.setInterval(kPromptTimeoutMs);
  connect(&timeout_, &QTimer::timeout, this, [this]() {
    qWarning() << "Keyring prompt not answered; giving up";
    if (!prompt_path_.isEmpty()) {
      QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
          kService, prompt_path_, kPromptInterface, QStringLiteral("Dismiss")));
    }
    Finish(false);
  });
}

KeyringUnlocker::~KeyringUnlocker() { Disconnect(); }

bool KeyringUnlocker::IsLocked() {
  const QString collection = DefaultCollection();
  if (collection.isEmpty()) {
    return false;
  }
  QDBusMessage call = QDBusMessage::createMethodCall(
      kService, collection, QStringLiteral("org.freedesktop.DBus.Properties"),
      QStringLiteral("Get"));
  call << QStringLiteral("org.freedesktop.Secret.Collection")
       << QStringLiteral("Locked");
  const QDBusMessage reply = QDBusConnection::sessionBus().call(call);
  if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
    return false;
  }
  return reply.arguments().first().value<QDBusVariant>().variant().toBool();
}

void KeyringUnlocker::EnsureUnlocked(std::function<void(bool unlocked)> done) {
  waiters_.push_back(std::move(done));
  if (waiters_.size() > 1) {
    // A prompt is open already.
    return;
  }
  if (!IsLocked()) {
    Finish(true);
    return;
  }
  StartPrompt();
}

void KeyringUnlocker::StartPrompt() {
  const QString collection = DefaultCollection();
  QDBusMessage call = QDBusMessage::createMethodCall(
      kService, kServicePath, kServiceInterface, QStringLiteral("Unlock"));
  call << QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath(collection)});
  const QDBusMessage reply = QDBusConnection::sessionBus().call(call);
  if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2) {
    qWarning().noquote() << "Keyring unlock failed:" << reply.errorMessage();
    Finish(false);
    return;
  }
  const QString prompt = reply.arguments().at(1).value<QDBusObjectPath>().path();
  if (prompt.isEmpty() || prompt == QStringLiteral("/")) {
    // Unlocked without asking.
    Finish(!IsLocked());
    return;
  }

  // The prompt belongs to this connection, so it is shown and answered here.
  prompt_path_ = prompt;
  QDBusConnection::sessionBus().connect(
      kService, prompt_path_, kPromptInterface, QStringLiteral("Completed"), this,
      SLOT(OnCompleted(bool, QDBusVariant)));
  timeout_.start();

  QDBusMessage show = QDBusMessage::createMethodCall(
      kService, prompt_path_, kPromptInterface, QStringLiteral("Prompt"));
  // No window to attach the prompt to; the prompter centres it.
  show << QString();
  auto* watcher = new QDBusPendingCallWatcher(
      QDBusConnection::sessionBus().asyncCall(show), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher]() {
            watcher->deleteLater();
            if (watcher->isError()) {
              qWarning().noquote() << "Keyring prompt failed:"
                                   << watcher->error().message();
              Finish(false);
            }
          });
}

void KeyringUnlocker::OnCompleted(bool dismissed, const QDBusVariant& result) {
  Q_UNUSED(result);
  Finish(!dismissed && !IsLocked());
}

void KeyringUnlocker::Finish(bool unlocked) {
  timeout_.stop();
  Disconnect();
  std::vector<std::function<void(bool)>> waiters;
  waiters.swap(waiters_);
  for (const auto& done : waiters) {
    done(unlocked);
  }
}

void KeyringUnlocker::Disconnect() {
  if (prompt_path_.isEmpty()) {
    return;
  }
  QDBusConnection::sessionBus().disconnect(
      kService, prompt_path_, kPromptInterface, QStringLiteral("Completed"), this,
      SLOT(OnCompleted(bool, QDBusVariant)));
  prompt_path_.clear();
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
