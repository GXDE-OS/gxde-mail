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
 * Runs MailSync and reads the messages it reports.
 */

#include "src/utils/mailsync_handler/mailsync_handler.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QThread>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

#include "goa_token_server/goa_token_server.h"
#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/signature_store/signature_store.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr int kStartTimeoutMs = 5000;
constexpr int kTerminateTimeoutMs = 2000;
// Signing in to both servers of a new account.
constexpr int kTestTimeoutMs = 45 * 1000;
constexpr int kTestPollMs = 200;

/**
 * @brief Maps an @c ImapSecurity value to the string MailSync expects.
 */
QString SecurityName(models::ImapSecurity security) {
  switch (security) {
    case models::ImapSecurity::kSslTls:
      return QStringLiteral("SSL / TLS");
    case models::ImapSecurity::kStarttls:
      return QStringLiteral("STARTTLS");
    default:
      // MailSync connects in the clear for any other value.
      return QStringLiteral("none");
  }
}

/**
 * @brief Maps an @c SmtpSecurity value to the string MailSync expects.
 */
QString SecurityName(models::SmtpSecurity security) {
  switch (security) {
    case models::SmtpSecurity::kSslTls:
      return QStringLiteral("SSL / TLS");
    case models::SmtpSecurity::kStarttls:
      return QStringLiteral("STARTTLS");
    default:
      return QStringLiteral("none");
  }
}

/**
 * @brief Formats a MailSync address object as "Name <email>" or the available part.
 */
QString FormatAddress(const QJsonObject& address) {
  const QString name = address.value(QStringLiteral("name")).toString();
  const QString email = address.value(QStringLiteral("email")).toString();
  if (name.isEmpty()) {
    return email;
  }
  if (email.isEmpty()) {
    return name;
  }
  return QStringLiteral("%1 <%2>").arg(name, email);
}

/**
 * @brief Formats the first address of a MailSync @c from array.
 */
QString FormatFrom(const QJsonArray& from) {
  return from.isEmpty() ? QString() : FormatAddress(from.first().toObject());
}

/**
 * @brief Formats all addresses in a MailSync recipient array, comma-separated.
 */
QString FormatAddressList(const QJsonArray& addresses) {
  QStringList parts;
  parts.reserve(addresses.size());
  for (const QJsonValue& value : addresses) {
    const QString formatted = FormatAddress(value.toObject());
    if (!formatted.isEmpty()) {
      parts.append(formatted);
    }
  }
  return parts.join(QStringLiteral(", "));
}

/**
 * @brief Reads the addresses of a MailSync participant array; those without an
 *        address are left out.
 */
std::vector<MailsyncAddress> AddressesFromModel(const QJsonValue& value) {
  std::vector<MailsyncAddress> result;
  for (const QJsonValue& entry : value.toArray()) {
    const QJsonObject contact = entry.toObject();
    MailsyncAddress address;
    address.email =
        contact.value(QStringLiteral("email")).toString().trimmed();
    address.name = contact.value(QStringLiteral("name")).toString().trimmed();
    if (address.email.contains(u'@')) {
      result.push_back(std::move(address));
    }
  }
  return result;
}

QString NormalizeContentId(QString cid) {
  cid = cid.trimmed();
  if (cid.startsWith(u'<') && cid.endsWith(u'>') && cid.size() > 2) {
    cid = cid.mid(1, cid.size() - 2);
  }
  return cid;
}

/**
 * @brief Builds a @c MailsyncMessage from the JSON stored in the Message table.
 */
MailsyncMessage MessageFromJson(const QJsonObject& model) {
  MailsyncMessage message;
  message.id = model.value(QStringLiteral("id")).toString();
  message.subject = model.value(QStringLiteral("subject")).toString();
  message.from = FormatFrom(model.value(QStringLiteral("from")).toArray());
  message.to = FormatAddressList(model.value(QStringLiteral("to")).toArray());
  message.cc = FormatAddressList(model.value(QStringLiteral("cc")).toArray());
  message.bcc = FormatAddressList(model.value(QStringLiteral("bcc")).toArray());
  const QJsonValue date = model.value(QStringLiteral("date"));
  message.date = date.isString() ? date.toString().toLongLong()
                                 : static_cast<qint64>(date.toDouble());
  for (const QJsonValue& entry : model.value(QStringLiteral("files")).toArray()) {
    const QJsonObject file = entry.toObject();
    const QString cid =
        NormalizeContentId(file.value(QStringLiteral("contentId")).toString());
    const qint64 size =
        static_cast<qint64>(file.value(QStringLiteral("size")).toDouble());
    if (cid.isEmpty() || size > 12 * 1024) {
      message.has_attachments = true;
      break;
    }
  }
  for (const QJsonValue& label : model.value(QStringLiteral("labels")).toArray()) {
    message.labels.append(label.toString());
  }
  message.folder_ids = model.value(QStringLiteral("folders")).toObject().keys();
  return message;
}

/**
 * @brief Maps a label role to the Gmail special-use flag stored on messages.
 */
QString FlagForRole(const QString& role) {
  if (role == QStringLiteral("inbox")) {
    return QStringLiteral("\\Inbox");
  }
  if (role == QStringLiteral("sent")) {
    return QStringLiteral("\\Sent");
  }
  if (role == QStringLiteral("drafts")) {
    return QStringLiteral("\\Draft");
  }
  if (role == QStringLiteral("starred")) {
    return QStringLiteral("\\Starred");
  }
  if (role == QStringLiteral("important")) {
    return QStringLiteral("\\Important");
  }
  if (role == QStringLiteral("trash")) {
    return QStringLiteral("\\Trash");
  }
  if (role == QStringLiteral("spam")) {
    return QStringLiteral("\\Spam");
  }
  if (role == QStringLiteral("all")) {
    return QStringLiteral("\\All");
  }
  return {};
}

/**
 * @brief Creates a prepared query for one page of messages in a label.
 */
QSqlQuery CreateMessagePageQuery(QSqlDatabase& database,
                                 const MailsyncLabel& label, int limit,
                                 int offset) {
  QSqlQuery query(database);
  if (label.source == QStringLiteral("unread")) {
    query.prepare(
        QStringLiteral("SELECT m.data FROM Message m "
                       "WHERE json_extract(m.data, '$.unread') = 1 "
                       "ORDER BY m.date DESC, m.id DESC LIMIT ? OFFSET ?"));
    query.addBindValue(limit);
    query.addBindValue(offset);
  } else if (label.source == QStringLiteral("folder")) {
    query.prepare(
        QStringLiteral("SELECT m.data FROM Message m "
                       "JOIN MessageFolder mf ON mf.messageId = m.id "
                       "WHERE mf.folderId = ? "
                       "GROUP BY m.id "
                       "ORDER BY m.date DESC, m.id DESC LIMIT ? OFFSET ?"));
    query.addBindValue(label.id);
    query.addBindValue(limit);
    query.addBindValue(offset);
  } else {
    const QString flag = FlagForRole(label.role);
    if (!flag.isEmpty()) {
      query.prepare(
          QStringLiteral("SELECT m.data FROM Message m "
                         "WHERE EXISTS (SELECT 1 FROM "
                         "json_each(json_extract(m.data, '$.labels')) j "
                         "WHERE j.value = ?) "
                         "ORDER BY m.date DESC, m.id DESC LIMIT ? OFFSET ?"));
      query.addBindValue(flag);
    } else {
      query.prepare(
          QStringLiteral("SELECT m.data FROM Message m "
                         "JOIN MessageFolder mf ON mf.messageId = m.id "
                         "JOIN json_each(mf.remoteXGMLabels) j "
                         "WHERE j.value = ? "
                         "GROUP BY m.id "
                         "ORDER BY m.date DESC, m.id DESC LIMIT ? OFFSET ?"));
      query.addBindValue(label.path);
    }
    query.addBindValue(limit);
    query.addBindValue(offset);
  }
  return query;
}

/**
 * @brief Whether MailSync reaches the account's mail through Microsoft Graph.
 *
 * GOA's Microsoft 365 provider (ms_graph) gives a Graph token alone and no IMAP
 * or SMTP server.
 */
bool UsesGraphMail(const models::AccountInfo& account) {
  return account.account_provider ==
             models::AccountProvider::kGnomeOnlineAccountDaemon &&
         account.provider_type == QStringLiteral("ms_graph");
}

/**
 * @brief Maps a GOA provider type to the provider name MailSync expects.
 */
QString ProviderName(const QString& provider_type) {
  if (provider_type == QStringLiteral("google")) {
    return QStringLiteral("gmail");
  }
  if (provider_type == QStringLiteral("ms_graph") ||
      provider_type == QStringLiteral("microsoft") ||
      provider_type == QStringLiteral("office365") ||
      provider_type == QStringLiteral("outlook")) {
    return QStringLiteral("office365");
  }
  return QStringLiteral("imap");
}

/**
 * @brief Builds the account JSON accepted by @c mailsync.
 */
QString BuildAccountJson(const models::AccountInfo& account) {
  QJsonObject settings;
  settings.insert(QStringLiteral("imap_host"), account.imap_addr);
  settings.insert(QStringLiteral("imap_port"), account.imap_port);
  settings.insert(QStringLiteral("imap_username"), account.imap_user_name);
  // Local accounts may sign in to SMTP with other credentials.
  settings.insert(QStringLiteral("imap_password"),
                  account.imap_password.isEmpty() ? account.password
                                                  : account.imap_password);
  settings.insert(QStringLiteral("imap_security"),
                  SecurityName(account.imap_security));
  settings.insert(QStringLiteral("imap_allow_insecure_ssl"),
                  account.imap_allow_unsafe_ssl);
  settings.insert(QStringLiteral("smtp_host"), account.smtp_addr);
  settings.insert(QStringLiteral("smtp_port"), account.smtp_port);
  settings.insert(QStringLiteral("smtp_username"), account.smtp_user_name);
  settings.insert(QStringLiteral("smtp_password"),
                  account.smtp_password.isEmpty() ? account.password
                                                  : account.smtp_password);
  settings.insert(QStringLiteral("smtp_security"),
                  SecurityName(account.smtp_security));
  settings.insert(QStringLiteral("smtp_allow_insecure_ssl"),
                  account.smtp_allow_unsafe_ssl);
  // Checking the settings signs in to SMTP only; the other way sends a test
  // message.
  settings.insert(QStringLiteral("smtp_verification"), QStringLiteral("login"));
  settings.insert(QStringLiteral("container_folder"), QString());
  settings.insert(QStringLiteral("create_helper_folders"), false);
  if (account.imap_auth_type == models::AuthType::kOauth2Auth) {
    // These values are ignored by the local token endpoint. They only need to
    // be non-empty so MailSync takes its refresh-token path and asks the
    // endpoint for a fresh GOA token whenever the cached one is near expiry.
    settings.insert(QStringLiteral("refresh_token"), QStringLiteral("goa"));
    settings.insert(QStringLiteral("refresh_client_id"), QStringLiteral("goa"));
    settings.insert(QStringLiteral("external_token_endpoint"), true);
  }
  if (UsesGraphMail(account)) {
    settings.insert(QStringLiteral("graph_mail"), true);
  }

  QJsonObject json;
  json.insert(QStringLiteral("id"), account.id);
  json.insert(QStringLiteral("__cls"), QStringLiteral("Account"));
  json.insert(QStringLiteral("provider"), ProviderName(account.provider_type));
  json.insert(QStringLiteral("emailAddress"), account.email);
  json.insert(QStringLiteral("name"), account.full_name);
  json.insert(QStringLiteral("settings"), settings);
  json.insert(QStringLiteral("aliases"), QJsonArray());
  json.insert(QStringLiteral("label"), account.email);
  return QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
}

/**
 * @brief The per-account MailSync data directory.
 */
QString ConfigDirPath(const models::AccountInfo& account) {
  QString base =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (base.isEmpty()) {
    base = QDir::tempPath() + QStringLiteral("/gxde-mail");
  }

  QString component = account.id;
  if (component.isEmpty()) {
    component = account.email;
  }
  component.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")),
                    QStringLiteral("_"));

  return base + QStringLiteral("/mailsync/") + component;
}

/**
 * @brief Creates the per-account MailSync data directory.
 */
QString PrepareConfigDir(const models::AccountInfo& account) {
  const QString path = ConfigDirPath(account);
  if (!QDir().mkpath(path)) {
    return {};
  }
  return path;
}

/**
 * @brief Creates a link whose path contains "mailspring", as release builds of
 *        MailSync refuse to run otherwise.
 */
QString PrepareLaunchableBinary(const QString& binary,
                                const QString& config_dir) {
  const QString link_dir = config_dir + QStringLiteral("/mailspring-bin");
  if (!QDir().mkpath(link_dir)) {
    return binary;
  }

  const QString link_path = link_dir + QStringLiteral("/mailsync");
  QFile::remove(link_path);
  if (QFile::link(binary, link_path)) {
    return link_path;
  }
  return binary;
}

/**
 * @brief Makes a database connection name unique to the calling thread.
 *
 * The controller reads the database from a worker thread while the GUI thread
 * may read it too; a shared name would make one replace the other.
 */
QString ThreadConnectionName(const QString& base) {
  return QStringLiteral("%1@%2").arg(base).arg(
      reinterpret_cast<quintptr>(QThread::currentThreadId()));
}

/**
 * @brief Tells why a password account has no password.
 */
QString MissingPasswordError(const models::AccountInfo& account) {
  return account.account_provider == models::AccountProvider::kLocal
             ? MailsyncHandler::tr("the password of this account is not in the keyring")
             : MailsyncHandler::tr("GOA did not return a password");
}

/**
 * @brief Writes addresses the way MailSync reads contacts.
 */
QJsonArray AddressesToJson(const std::vector<MailsyncAddress>& addresses) {
  QJsonArray result;
  for (const MailsyncAddress& address : addresses) {
    QJsonObject contact;
    contact.insert(QStringLiteral("email"), address.email);
    // MailSync gives the address a display name whenever one is present.
    if (!address.name.isEmpty()) {
      contact.insert(QStringLiteral("name"), address.name);
    }
    result.append(contact);
  }
  return result;
}

// The files/<id[0:2]>/<id[2:4]>/<id> layout used by MailUtils::pathForFile.
QString AttachmentDirectory(const QString& files_root, const QString& id) {
  const QString lower = id.toLower();
  return QStringLiteral("%1/%2/%3/%4")
      .arg(files_root, lower.left(2), lower.mid(2, 2), lower);
}

QString AttachmentDiskName(QString name) {
  static const QRegularExpression unsafe(QStringLiteral("[\\/:|?*><\"#]"));
  return name.replace(unsafe, QStringLiteral("-"));
}

QJsonObject StageFile(const QString& config_dir, const QString& account_id,
                      const QString& filename, const QString& mime_type,
                      qint64 size,
                      const std::function<bool(const QString&)>& write,
                      QString* staged_dir, QString* error) {
  const QString id = QUuid::createUuid().toString(QUuid::Id128);
  const QString dir =
      AttachmentDirectory(config_dir + QStringLiteral("/files"), id);
  const QString on_disk = AttachmentDiskName(filename);
  if (!QDir().mkpath(dir) || !write(dir + u'/' + on_disk)) {
    QDir(dir).removeRecursively();
    *error = MailsyncHandler::tr("could not prepare the attachment “%1”")
                 .arg(filename);
    return {};
  }
  *staged_dir = dir;

  QJsonObject file;
  file.insert(QStringLiteral("id"), id);
  file.insert(QStringLiteral("aid"), account_id);
  file.insert(QStringLiteral("__cls"), QStringLiteral("File"));
  file.insert(QStringLiteral("v"), 0);
  file.insert(QStringLiteral("filename"), filename);
  file.insert(QStringLiteral("localFilename"), on_disk);
  file.insert(QStringLiteral("size"), size);
  file.insert(QStringLiteral("contentType"), mime_type);
  return file;
}

QJsonObject StageAttachment(const QString& config_dir,
                            const QString& account_id, const QString& path,
                            QString* staged_dir, QString* error) {
  const QFileInfo info(path);
  if (!info.isFile() || !info.isReadable()) {
    *error = MailsyncHandler::tr("cannot read the attachment “%1”")
                 .arg(info.fileName());
    return {};
  }
  return StageFile(
      config_dir, account_id, info.fileName(),
      QMimeDatabase().mimeTypeForFile(info).name(), info.size(),
      [&path](const QString& destination) {
        return QFile::copy(path, destination);
      },
      staged_dir, error);
}

// A null replacement keeps the source. An empty one removes the image.
QString RewriteImageSources(
    const QString& html,
    const std::function<QString(const QString&)>& replacement) {
  static const QRegularExpression image(
      QStringLiteral(R"re(<img(?=[\s/>])(?:[^"'<>]++|"[^"]*"|'[^']*')*+>)re"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression attribute(QStringLiteral(
      R"re(\s+([^\s=/>]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?)re"));
  QString result;
  qsizetype copied_up_to = 0;
  for (auto it = image.globalMatch(html); it.hasNext();) {
    const QRegularExpressionMatch tag = it.next();
    const QString markup = tag.captured();
    for (auto attrs = attribute.globalMatch(markup, 4); attrs.hasNext();) {
      const QRegularExpressionMatch attr = attrs.next();
      if (attr.capturedView(1).compare(u"src", Qt::CaseInsensitive) != 0) {
        continue;
      }
      QString url = attr.captured(2) + attr.captured(3) + attr.captured(4);
      url.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
      const QString updated = replacement(url);
      if (!updated.isNull()) {
        result += QStringView(html).mid(copied_up_to,
                                        tag.capturedStart() - copied_up_to);
        if (!updated.isEmpty()) {
          QString rewritten = markup;
          rewritten.replace(attr.capturedStart(), attr.capturedLength(),
                            QStringLiteral(" src=\"%1\"").arg(updated));
          result += rewritten;
        }
        copied_up_to = tag.capturedEnd();
      }
      break;
    }
  }
  if (copied_up_to == 0) {
    return html;
  }
  result += QStringView(html).mid(copied_up_to);
  return result;
}

// Attach embedded image data, managed signature files and the images of a
// quoted message as MIME related parts.
// A pasted page may refer to arbitrary local files. Drop those references.
bool StageInlineImages(const QString& config_dir, const QString& account_id,
                       const QList<MailsyncInlineImage>& quoted_images,
                       QString* html, QJsonArray* files,
                       QStringList* staged_dirs, QString* error) {
  static const QRegularExpression data_image(
      QStringLiteral(R"(\Adata:image/[\w.+-]+;base64,)"),
      QRegularExpression::CaseInsensitiveOption);
  QHash<QString, QString> content_ids;
  bool staged = true;
  *html = RewriteImageSources(*html, [&](const QString& url) -> QString {
    if (!staged) {
      return {};
    }
    const auto existing = content_ids.constFind(url);
    if (existing != content_ids.cend()) {
      return QStringLiteral("cid:") + *existing;
    }

    const auto data = data_image.match(url);
    QString staged_dir;
    QJsonObject file;
    if (data.hasMatch()) {
      const auto bytes = QByteArray::fromBase64Encoding(
          QByteArray::fromPercentEncoding(
              url.mid(data.capturedEnd()).toLatin1()),
          QByteArray::AbortOnBase64DecodingErrors);
      const QMimeType mime = QMimeDatabase().mimeTypeForData(bytes.decoded);
      if (!bytes || !mime.name().startsWith(QStringLiteral("image/"))) {
        *error = MailsyncHandler::tr("cannot read the attachment “%1”")
                     .arg(QStringLiteral("image"));
        staged = false;
        return {};
      }
      const QString filename =
          QStringLiteral("image.") + mime.preferredSuffix();
      file = StageFile(
          config_dir, account_id, filename, mime.name(), bytes.decoded.size(),
          [&bytes](const QString& destination) {
            QFile output(destination);
            return output.open(QIODevice::WriteOnly) &&
                   output.write(bytes.decoded) == bytes.decoded.size() &&
                   output.flush();
          },
          &staged_dir, error);
    } else if (url.startsWith(QStringLiteral("cid:"), Qt::CaseInsensitive)) {
      const QString cid = NormalizeContentId(
          QUrl::fromPercentEncoding(url.mid(4).toUtf8()));
      const auto image = std::find_if(
          quoted_images.cbegin(), quoted_images.cend(),
          [&cid](const MailsyncInlineImage& candidate) {
            return candidate.content_id.compare(cid, Qt::CaseInsensitive) == 0;
          });
      // An image that is gone is no reason not to send the message.
      if (image == quoted_images.cend() ||
          !QFileInfo(image->path).isReadable()) {
        return {};
      }
      file = StageAttachment(config_dir, account_id, image->path, &staged_dir,
                             error);
    } else {
      const QUrl parsed(url);
      if (!parsed.isLocalFile()) {
        return {};
      }
      const QString path = parsed.toLocalFile();
      if (!SignatureStore::IsSignatureImage(path)) {
        return QStringLiteral("");
      }
      file = StageAttachment(config_dir, account_id, path, &staged_dir, error);
    }
    if (file.isEmpty()) {
      staged = false;
      return {};
    }

    staged_dirs->append(staged_dir);
    const QString content_id = QUuid::createUuid().toString(QUuid::Id128) +
                               QStringLiteral("@gxde-mail");
    file.insert(QStringLiteral("contentId"), content_id);
    files->append(file);
    content_ids.insert(url, content_id);
    return QStringLiteral("cid:") + content_id;
  });
  return staged;
}

QString CachedFilePath(const QString& root, const QJsonObject& file) {
  static const QRegularExpression id_pattern(
      QStringLiteral(R"(\A[a-zA-Z0-9]{4,}\z)"));
  const QString id = file.value(QStringLiteral("id")).toString();
  if (root.isEmpty() || !id_pattern.match(id).hasMatch()) {
    return {};
  }
  QString name = file.value(QStringLiteral("localFilename")).toString();
  if (name.isEmpty()) {
    name = AttachmentDiskName(file.value(QStringLiteral("filename")).toString());
  }
  if (name.isEmpty() || name == u'.' || name == QStringLiteral("..") ||
      name.contains(u'/') || name.contains(u'\\') ||
      name.contains(QChar::Null)) {
    return {};
  }
  const QString dir = AttachmentDirectory(root, id);
  const QFileInfo info(dir + u'/' + name);
  if (info.isFile() && info.canonicalFilePath().startsWith(dir + u'/')) {
    return info.filePath();
  }
  return {};
}

QList<MailsyncInlineImage> CachedInlineImages(const QString& config_dir,
                                              const QJsonArray& files) {
  static const QRegularExpression mime_pattern(
      QStringLiteral(R"(\Aimage/[a-z0-9.+-]+\z)"));
  QList<MailsyncInlineImage> images;
  const QString root =
      QFileInfo(config_dir + QStringLiteral("/files")).canonicalFilePath();
  if (root.isEmpty()) {
    return images;
  }
  for (const QJsonValue& entry : files) {
    const QJsonObject file = entry.toObject();
    const QString cid =
        NormalizeContentId(file.value(QStringLiteral("contentId")).toString());
    const QString mime_type =
        file.value(QStringLiteral("contentType"))
            .toString()
            .section(u';', 0, 0)
            .trimmed()
            .toLower();
    if (cid.isEmpty() || !mime_pattern.match(mime_type).hasMatch()) {
      continue;
    }
    const QString path = CachedFilePath(root, file);
    if (!path.isEmpty()) {
      images.append({cid, path, mime_type.toLatin1()});
    }
  }
  return images;
}

QList<MailsyncAttachment> CachedAttachments(const QString& config_dir,
                                            const QJsonArray& files,
                                            const QString& body_html,
                                            bool is_plaintext) {
  QList<MailsyncAttachment> attachments;
  const QString root =
      QFileInfo(config_dir + QStringLiteral("/files")).canonicalFilePath();
  for (const QJsonValue& entry : files) {
    const QJsonObject file = entry.toObject();
    const QString cid =
        NormalizeContentId(file.value(QStringLiteral("contentId")).toString());
    if (!cid.isEmpty() && !is_plaintext &&
        body_html.contains(QStringLiteral("cid:") + cid, Qt::CaseInsensitive)) {
      continue;
    }
    MailsyncAttachment attachment;
    attachment.id = file.value(QStringLiteral("id")).toString();
    attachment.filename = file.value(QStringLiteral("filename")).toString();
    if (attachment.filename.isEmpty()) {
      attachment.filename = QStringLiteral("Unnamed Attachment");
    }
    attachment.content_type =
        file.value(QStringLiteral("contentType"))
            .toString()
            .section(u';', 0, 0)
            .trimmed()
            .toLower();
    attachment.size = static_cast<qint64>(
        file.value(QStringLiteral("size")).toDouble());
    attachment.path = CachedFilePath(root, file);
    if (attachment.size <= 0 && !attachment.path.isEmpty()) {
      attachment.size = QFileInfo(attachment.path).size();
    }
    attachments.append(std::move(attachment));
  }
  return attachments;
}

/**
 * @brief Describes the error MailSync recorded on a failed send task.
 */
QString TaskErrorText(const QJsonObject& error) {
  const QString info = error.value(QStringLiteral("debuginfo")).toString();
  const QString key = error.value(QStringLiteral("key")).toString();
  // The keys and mailcore error names performRemoteSendDraft reports.
  if (key == QStringLiteral("send-failed")) {
    if (info == QStringLiteral("ErrorAuthentication")) {
      return MailsyncHandler::tr("the mail server did not accept the sign-in");
    }
    if (info == QStringLiteral("ErrorConnection") ||
        info == QStringLiteral("ErrorTLSNotAvailable") ||
        info == QStringLiteral("ErrorCertificate")) {
      return MailsyncHandler::tr("could not connect to the mail server");
    }
    if (info.startsWith(QStringLiteral("Error"))) {
      return MailsyncHandler::tr("the mail server refused the message (%1)")
          .arg(info);
    }
  } else if (key == QStringLiteral("send-partially-failed")) {
    return MailsyncHandler::tr(
        "the message reached only some of the recipients (%1)")
        .arg(info);
  } else if (key == QStringLiteral("smtp-auth-disabled")) {
    return MailsyncHandler::tr(
        "the mail server does not let this account send mail through SMTP");
  } else if (key == QStringLiteral("no-sent-folder")) {
    return MailsyncHandler::tr(
        "the account has no Sent folder; sync it, then try again");
  }
  QString text = info;
  if (text.isEmpty()) {
    text = key;
  } else if (!key.isEmpty() && !info.contains(key)) {
    text = QStringLiteral("%1 (%2)").arg(info, key);
  }
  return QStringLiteral("mailsync: %1").arg(text);
}

/**
 * @brief Reads labels and their newest messages from the MailSync database.
 */
std::vector<MailsyncLabel> LoadLabelsFromDatabase(
    const QString& config_dir, const QString& account_id,
    int max_messages_per_label, const QString& active_label_id,
    int active_label_limit, QString* error) {
  const auto limit_for = [&](const QString& id) {
    const int base = max_messages_per_label > 0 ? max_messages_per_label : -1;
    if (base > 0 && !active_label_id.isEmpty() && id == active_label_id &&
        active_label_limit > base) {
      return active_label_limit;
    }
    return base;
  };
  std::vector<MailsyncLabel> result;
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = MailsyncHandler::tr("MailSync database not found; sync first");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("labels_%1").arg(account_id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = MailsyncHandler::tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery label_query(database);
      if (!label_query.exec(QStringLiteral(
              "SELECT id, path, role FROM Label ORDER BY path COLLATE "
              "NOCASE"))) {
        if (error != nullptr) {
          *error = MailsyncHandler::tr("could not read labels: %1")
                       .arg(label_query.lastError().text());
        }
      } else {
        while (label_query.next()) {
          MailsyncLabel label;
          label.id = label_query.value(0).toString();
          label.path = label_query.value(1).toString();
          label.role = label_query.value(2).toString();
          label.source = QStringLiteral("label");
          if (label.path.isEmpty()) {
            continue;
          }

          const QString flag = FlagForRole(label.role);
          QSqlQuery message_query = CreateMessagePageQuery(
              database, label, limit_for(label.id), 0);
          if (!message_query.exec()) {
            continue;
          }
          while (message_query.next()) {
            const QJsonObject model =
                QJsonDocument::fromJson(message_query.value(0).toByteArray())
                    .object();
            if (!model.isEmpty()) {
              label.messages.push_back(MessageFromJson(model));
            }
          }

          QSqlQuery count_query(database);
          if (!flag.isEmpty()) {
            count_query.prepare(
                QStringLiteral("SELECT COUNT(*) FROM Message m "
                               "WHERE EXISTS (SELECT 1 FROM "
                               "json_each(json_extract(m.data, '$.labels')) j "
                               "WHERE j.value = ?)"));
            count_query.addBindValue(flag);
          } else {
            count_query.prepare(
                QStringLiteral("SELECT COUNT(DISTINCT m.id) FROM Message m "
                               "JOIN MessageFolder mf ON mf.messageId = m.id "
                               "JOIN json_each(mf.remoteXGMLabels) j "
                               "WHERE j.value = ?"));
            count_query.addBindValue(label.path);
          }
          if (count_query.exec() && count_query.next()) {
            label.total_messages = count_query.value(0).toInt();
          }

          result.push_back(std::move(label));
        }
      }

      QSqlQuery folder_query(database);
      if (folder_query.exec(QStringLiteral(
              "SELECT id, path, role FROM Folder ORDER BY path COLLATE "
              "NOCASE"))) {
        while (folder_query.next()) {
          MailsyncLabel label;
          label.id = folder_query.value(0).toString();
          label.path = folder_query.value(1).toString();
          label.role = folder_query.value(2).toString();
          label.source = QStringLiteral("folder");
          if (label.path.isEmpty()) {
            continue;
          }

          QSqlQuery message_query = CreateMessagePageQuery(
              database, label, limit_for(label.id), 0);
          if (message_query.exec()) {
            while (message_query.next()) {
              const QJsonObject model =
                  QJsonDocument::fromJson(message_query.value(0).toByteArray())
                      .object();
              if (!model.isEmpty()) {
                label.messages.push_back(MessageFromJson(model));
              }
            }
          }

          QSqlQuery count_query(database);
          count_query.prepare(QStringLiteral(
              "SELECT COUNT(DISTINCT mf.messageId) FROM MessageFolder mf "
              "WHERE mf.folderId = ?"));
          count_query.addBindValue(label.id);
          if (count_query.exec() && count_query.next()) {
            label.total_messages = count_query.value(0).toInt();
          }

          result.push_back(std::move(label));
        }
      }

      MailsyncLabel unread;
      unread.id = QStringLiteral("unread");
      unread.path = QStringLiteral("Unread");
      unread.role = QStringLiteral("unread");
      unread.source = QStringLiteral("unread");
      QSqlQuery unread_messages = CreateMessagePageQuery(
          database, unread, limit_for(unread.id), 0);
      if (unread_messages.exec()) {
        while (unread_messages.next()) {
          const QJsonObject model =
              QJsonDocument::fromJson(unread_messages.value(0).toByteArray())
                  .object();
          if (!model.isEmpty()) {
            unread.messages.push_back(MessageFromJson(model));
          }
        }
      }
      QSqlQuery unread_count(database);
      unread_count.prepare(
          QStringLiteral("SELECT COUNT(*) FROM Message m "
                         "WHERE json_extract(m.data, '$.unread') = 1"));
      if (unread_count.exec() && unread_count.next()) {
        unread.total_messages = unread_count.value(0).toInt();
      }
      result.push_back(std::move(unread));

      const auto priority = [](const QString& role) {
        if (role == QStringLiteral("inbox")) return 0;
        if (role == QStringLiteral("unread")) return 1;
        if (role == QStringLiteral("all")) return 2;
        if (role == QStringLiteral("sent")) return 3;
        if (role == QStringLiteral("drafts")) return 4;
        if (role == QStringLiteral("starred")) return 5;
        if (role == QStringLiteral("important")) return 6;
        if (role == QStringLiteral("spam")) return 7;
        if (role == QStringLiteral("trash")) return 8;
        if (role == QStringLiteral("snoozed")) return 9;
        return 100;
      };
      std::sort(
          result.begin(), result.end(),
          [&priority](const MailsyncLabel& left, const MailsyncLabel& right) {
            const int left_priority = priority(left.role);
            const int right_priority = priority(right.role);
            if (left_priority != right_priority) {
              return left_priority < right_priority;
            }
            return left.path.compare(right.path, Qt::CaseInsensitive) < 0;
          });

      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

/**
 * @brief Reads a cached message body from the MailSync database.
 */
MailsyncBody LoadMessageBodyFromDatabase(const QString& config_dir,
                                         const QString& message_id,
                                         QString* error) {
  MailsyncBody result;
  result.message_id = message_id;
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = MailsyncHandler::tr("MailSync database not found; sync first");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("body_%1").arg(message_id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = MailsyncHandler::tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery query(database);
      query.prepare(QStringLiteral(
          "SELECT m.data, b.value FROM Message m "
          "LEFT JOIN MessageBody b ON b.id = m.id WHERE m.id = ?"));
      query.addBindValue(message_id);
      if (!query.exec()) {
        if (error != nullptr) {
          *error = MailsyncHandler::tr("could not read the message: %1")
                       .arg(query.lastError().text());
        }
      } else if (!query.next()) {
        if (error != nullptr) {
          *error = MailsyncHandler::tr("message not found");
        }
      } else {
        const QJsonObject model =
            QJsonDocument::fromJson(query.value(0).toByteArray()).object();
        result.subject = model.value(QStringLiteral("subject")).toString();
        result.from = FormatFrom(model.value(QStringLiteral("from")).toArray());
        result.to = FormatAddressList(model.value(QStringLiteral("to")).toArray());
        result.cc = FormatAddressList(model.value(QStringLiteral("cc")).toArray());
        result.bcc =
            FormatAddressList(model.value(QStringLiteral("bcc")).toArray());
        result.from_addresses =
            AddressesFromModel(model.value(QStringLiteral("from")));
        result.to_addresses =
            AddressesFromModel(model.value(QStringLiteral("to")));
        result.cc_addresses =
            AddressesFromModel(model.value(QStringLiteral("cc")));
        result.reply_to_addresses =
            AddressesFromModel(model.value(QStringLiteral("replyTo")));
        result.header_message_id =
            model.value(QStringLiteral("hMsgId")).toString();
        // What MailSync puts for a message without one.
        if (result.header_message_id ==
            QStringLiteral("no-header-message-id")) {
          result.header_message_id.clear();
        }
        const QJsonValue date = model.value(QStringLiteral("date"));
        result.date = date.isString() ? date.toString().toLongLong()
                                      : static_cast<qint64>(date.toDouble());
        result.is_plaintext = model.value(QStringLiteral("plaintext")).toBool();
        result.body = query.value(1).toString();
        const QJsonArray files = model.value(QStringLiteral("files")).toArray();
        if (!result.is_plaintext && !result.body.isEmpty()) {
          result.inline_images = CachedInlineImages(config_dir, files);
        }
        if (!result.body.isEmpty()) {
          result.attachments = CachedAttachments(config_dir, files, result.body,
                                                 result.is_plaintext);
        }
        if (result.body.isEmpty()) {
          if (error != nullptr) {
            *error = MailsyncHandler::tr("message body is not cached yet");
          }
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

}  // namespace

std::vector<MailsyncLabel> MailsyncHandler::FetchLabelsWithMessages(
    const models::AccountInfo& account, int max_messages_per_label,
    QString* error, const QString& active_label_id, int active_label_limit) {
  if (error != nullptr) {
    error->clear();
  }
  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }
  return LoadLabelsFromDatabase(config_dir, account.id, max_messages_per_label,
                                active_label_id, active_label_limit, error);
}

std::vector<MailsyncContact> MailsyncHandler::FetchContacts(
    const models::AccountInfo& account, int limit, QString* error) {
  if (error != nullptr) {
    error->clear();
  }
  std::vector<MailsyncContact> result;
  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return result;
  }
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = tr("MailSync database not found; sync first");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("contacts_%1").arg(account.id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!database.open()) {
      if (error != nullptr) {
        *error = tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery query(database);
      query.prepare(QStringLiteral(
          "SELECT email, json_extract(data, '$.name'), refs FROM Contact "
          "WHERE hidden = 0 AND email != '' "
          "ORDER BY refs DESC LIMIT ?"));
      query.addBindValue(limit);
      if (!query.exec()) {
        if (error != nullptr) {
          *error = tr("could not read contacts: %1")
                       .arg(query.lastError().text());
        }
      } else {
        while (query.next()) {
          MailsyncContact contact;
          contact.email = query.value(0).toString();
          contact.name = query.value(1).toString();
          contact.refs = query.value(2).toInt();
          result.push_back(std::move(contact));
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

std::vector<MailsyncMessage> MailsyncHandler::FetchMessagesForLabel(
    const models::AccountInfo& account, const MailsyncLabel& label, int offset,
    int limit, QString* error) {
  if (error != nullptr) {
    error->clear();
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }

  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = tr("MailSync database not found; sync first");
    }
    return {};
  }

  std::vector<MailsyncMessage> result;
  const QString connection_name =
      ThreadConnectionName(QStringLiteral("page_%1_%2").arg(account.id, label.id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery query = CreateMessagePageQuery(database, label, limit, offset);
      if (!query.exec()) {
        if (error != nullptr) {
          *error = tr("could not read messages: %1")
                       .arg(query.lastError().text());
        }
      } else {
        while (query.next()) {
          const QJsonObject model =
              QJsonDocument::fromJson(query.value(0).toByteArray()).object();
          if (!model.isEmpty()) {
            result.push_back(MessageFromJson(model));
          }
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

MailsyncBody MailsyncHandler::FetchMessageBody(
    const models::AccountInfo& account, const QString& message_id,
    QString* error) {
  if (error != nullptr) {
    error->clear();
  }
  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }
  return LoadMessageBodyFromDatabase(config_dir, message_id, error);
}

namespace {

/**
 * @brief Says what went wrong signing in to a server, from MailCore's error
 *        name.
 */
QString DescribeTestFailure(const QString& service, const QString& error) {
  const bool smtp = service == QStringLiteral("smtp");
  if (error == QStringLiteral("ErrorAuthentication") ||
      error == QStringLiteral("ErrorAuthenticationRequired")) {
    return smtp ? MailsyncHandler::tr(
                      "The SMTP server did not accept the user name or "
                      "password.")
                : MailsyncHandler::tr(
                      "The IMAP server did not accept the user name or "
                      "password.");
  }
  if (error == QStringLiteral("ErrorConnection") ||
      error == QStringLiteral("ErrorNoValidServerFound") ||
      error == QStringLiteral("ErrorInvalidAccount")) {
    return smtp ? MailsyncHandler::tr(
                      "Could not connect to the SMTP server; check its "
                      "address, port and security.")
                : MailsyncHandler::tr(
                      "Could not connect to the IMAP server; check its "
                      "address, port and security.");
  }
  if (error == QStringLiteral("ErrorTLSNotAvailable") ||
      error == QStringLiteral("ErrorStartTLSNotAvailable")) {
    return smtp ? MailsyncHandler::tr(
                      "The SMTP server does not offer this security; try "
                      "another.")
                : MailsyncHandler::tr(
                      "The IMAP server does not offer this security; try "
                      "another.");
  }
  if (error == QStringLiteral("ErrorCertificate")) {
    return MailsyncHandler::tr(
        "The server's certificate is not trusted.  Allow untrusted "
        "certificates only for a server you know.");
  }
  if (error == QStringLiteral("ErrorGmailIMAPNotEnabled")) {
    return MailsyncHandler::tr("IMAP is turned off in the Gmail settings.");
  }
  if (error == QStringLiteral("ErrorGmailApplicationSpecificPasswordRequired") ||
      error == QStringLiteral("ErrorOutlookLoginViaWebBrowser") ||
      error == QStringLiteral("ErrorNeedsConnectToWebmail")) {
    return MailsyncHandler::tr(
        "The provider wants an app password, or a sign-in through its web "
        "site first.");
  }
  if (error == QStringLiteral("ErrorNoImplementedAuthMethods")) {
    return MailsyncHandler::tr(
        "The server offers no sign-in method GXDE Mail knows.");
  }
  return smtp ? MailsyncHandler::tr("The SMTP server reported %1.").arg(error)
              : MailsyncHandler::tr("The IMAP server reported %1.").arg(error);
}

}  // namespace

void MailsyncHandler::RemoveAccountData(const models::AccountInfo& account) {
  // An empty ID and address would make the path the parent of all accounts.
  if (account.id.isEmpty() && account.email.isEmpty()) {
    return;
  }
  QDir(ConfigDirPath(account)).removeRecursively();
}

MailsyncTestResult MailsyncHandler::TestAccountBlocking(
    const models::AccountInfo& account,
    std::shared_ptr<std::atomic_bool> cancel) {
  MailsyncTestResult result;
  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    result.message =
        tr("mailsync binary not found; build lib/mailspring_sync or set "
           "MAILSYNC_BIN");
    return result;
  }
  // MailSync keeps a log and its identity there; none of it is wanted.
  QTemporaryDir config_dir;
  if (!config_dir.isValid()) {
    result.message = tr("could not create the MailSync data directory");
    return result;
  }

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir.path());
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));

  QProcess test;
  test.setProcessEnvironment(environment);
  test.setProcessChannelMode(QProcess::SeparateChannels);
  test.start(PrepareLaunchableBinary(binary, config_dir.path()),
             QStringList{QStringLiteral("--mode"), QStringLiteral("test")});
  if (!test.waitForStarted(kStartTimeoutMs)) {
    result.message = tr("could not start mailsync: %1").arg(test.errorString());
    return result;
  }
  test.write(BuildAccountJson(account).toUtf8());
  test.write("\nnull\n");
  test.closeWriteChannel();
  // Each server may take its time to answer, or to time out.
  QElapsedTimer elapsed;
  elapsed.start();
  while (!test.waitForFinished(kTestPollMs)) {
    if (cancel && cancel->load()) {
      test.kill();
      test.waitForFinished(kTerminateTimeoutMs);
      result.message = tr("Sign-in cancelled.");
      return result;
    }
    if (elapsed.elapsed() >= kTestTimeoutMs) {
      test.kill();
      test.waitForFinished(kTerminateTimeoutMs);
      result.message = tr("The servers did not answer in time.");
      return result;
    }
  }

  // One JSON object, the last line of the output.
  QJsonObject response;
  const QList<QByteArray> lines = test.readAllStandardOutput().split('\n');
  for (auto line = lines.rbegin(); line != lines.rend(); ++line) {
    const QJsonDocument document = QJsonDocument::fromJson(line->trimmed());
    if (document.isObject()) {
      response = document.object();
      break;
    }
  }
  if (response.isEmpty()) {
    result.message = tr("mailsync stopped before checking the account");
    result.log = QString::fromUtf8(test.readAllStandardError());
    return result;
  }

  result.log = response.value(QStringLiteral("log")).toString();
  const QJsonValue error = response.value(QStringLiteral("error"));
  if (error.isNull() && test.exitCode() == 0) {
    result.ok = true;
    return result;
  }
  result.service = response.value(QStringLiteral("error_service")).toString();
  result.error = error.toString();
  // Errors that are not MailCore's, such as a missing field, say themselves.
  result.message = result.error.startsWith(QStringLiteral("Error"))
                       ? DescribeTestFailure(result.service, result.error)
                       : result.error;
  return result;
}

QString MailsyncHandler::ResolveInlineImages(const MailsyncBody& body,
                                             const QUrl& reader_url) {
  if (body.inline_images.isEmpty()) {
    return body.body;
  }
  QHash<QString, QString> urls;
  QHash<QString, QString> urls_lower;
  for (qsizetype i = 0; i < body.inline_images.size(); ++i) {
    QUrl url = reader_url;
    url.setPath(QStringLiteral("/image/%1").arg(i));
    const QString cid = body.inline_images.at(i).content_id;
    urls.insert(cid, url.toString());
    urls_lower.insert(cid.toLower(), url.toString());
  }
  return RewriteImageSources(body.body, [&urls, &urls_lower](const QString& source) {
    if (!source.startsWith(QStringLiteral("cid:"), Qt::CaseInsensitive)) {
      return QString();
    }
    const QString cid = NormalizeContentId(
        QUrl::fromPercentEncoding(source.mid(4).toUtf8()));
    const QString exact = urls.value(cid);
    return exact.isEmpty() ? urls_lower.value(cid.toLower()) : exact;
  });
}

QString MailsyncHandler::BodyAsPlainText(const MailsyncBody& body) {
  if (body.is_plaintext) {
    return body.body;
  }
  QTextDocument document;
  document.setHtml(body.body);
  return document.toPlainText();
}

QString MailsyncHandler::AccountJson(const models::AccountInfo& account) {
  return BuildAccountJson(account);
}

QString MailsyncHandler::DataDirectory(const models::AccountInfo& account) {
  return PrepareConfigDir(account);
}

QString MailsyncHandler::LaunchableBinary(const QString& binary,
                                          const QString& config_dir) {
  return PrepareLaunchableBinary(binary, config_dir);
}

QString MailsyncHandler::CredentialsError(const models::AccountInfo& account) {
  if (!UsesGraphMail(account) &&
      (account.imap_addr.isEmpty() || account.smtp_addr.isEmpty())) {
    return tr("GOA account has no IMAP or SMTP host");
  }
  if (account.imap_auth_type == models::AuthType::kOauth2Auth) {
    return account.account_path.isEmpty()
               ? QStringLiteral("GOA account has no D-Bus path for token refresh")
               : QString();
  }
  return account.password.isEmpty() ? MissingPasswordError(account) : QString();
}

QString MailsyncHandler::DescribeSyncError(const QString& service,
                                           const QString& error) {
  return error.startsWith(QStringLiteral("Error"))
             ? DescribeTestFailure(service, error)
             : QStringLiteral("mailsync: %1").arg(error);
}

QString MailsyncHandler::DescribeTaskError(const QJsonObject& error) {
  return TaskErrorText(error);
}

QJsonObject MailsyncHandler::BuildSendTask(const models::AccountInfo& account,
                                           const MailsyncOutgoing& message,
                                           const QString& config_dir,
                                           QStringList* staged_dirs,
                                           QString* error) {
  const auto unstage = [staged_dirs]() {
    for (const QString& dir : *staged_dirs) {
      QDir(dir).removeRecursively();
    }
    staged_dirs->clear();
  };
  QJsonArray files;
  for (const QString& path : message.attachments) {
    QString staged_dir;
    const QJsonObject file =
        StageAttachment(config_dir, account.id, path, &staged_dir, error);
    if (file.isEmpty()) {
      unstage();
      return {};
    }
    staged_dirs->append(staged_dir);
    files.append(file);
  }
  QString body = message.html;
  if (!StageInlineImages(config_dir, account.id, message.inline_images, &body,
                         &files, staged_dirs, error)) {
    unstage();
    return {};
  }

  // The Message-ID, by which MailSync also finds the copy in Sent.
  QString domain = account.email.section(u'@', 1);
  if (domain.isEmpty()) {
    domain = QStringLiteral("gxde-mail.localhost");
  }
  const QString header_message_id =
      QUuid::createUuid().toString(QUuid::WithoutBraces).toUpper() + u'@' +
      domain;

  QJsonObject from;
  from.insert(QStringLiteral("email"), account.email);
  // GOA may give the address as the name; "a@b" <a@b> helps no one.
  if (!account.full_name.isEmpty() &&
      account.full_name.compare(account.email, Qt::CaseInsensitive) != 0) {
    from.insert(QStringLiteral("name"), account.full_name);
  }

  QJsonObject draft;
  // A new model: MailSync reads the version of every model it builds.
  draft.insert(QStringLiteral("v"), 0);
  draft.insert(QStringLiteral("aid"), account.id);
  draft.insert(QStringLiteral("hMsgId"), header_message_id);
  draft.insert(QStringLiteral("subject"), message.subject);
  draft.insert(QStringLiteral("body"), body);
  draft.insert(QStringLiteral("plaintext"), false);
  draft.insert(QStringLiteral("from"), QJsonArray{from});
  draft.insert(QStringLiteral("to"), AddressesToJson(message.to));
  draft.insert(QStringLiteral("cc"), AddressesToJson(message.cc));
  draft.insert(QStringLiteral("bcc"), AddressesToJson(message.bcc));
  draft.insert(QStringLiteral("replyTo"), QJsonArray());
  // MailSync makes the In-Reply-To and References headers of them.
  if (!message.reply_to_message_id.isEmpty()) {
    draft.insert(QStringLiteral("rthMsgId"), message.reply_to_message_id);
  }
  if (!message.forwarded_message_id.isEmpty()) {
    draft.insert(QStringLiteral("fwdMsgId"), message.forwarded_message_id);
  }
  draft.insert(QStringLiteral("files"), files);
  draft.insert(QStringLiteral("metadata"), QJsonArray());

  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("SendDraftTask"));
  task.insert(QStringLiteral("id"),
              QStringLiteral("gxde-send-") +
                  QUuid::createUuid().toString(QUuid::Id128));
  task.insert(QStringLiteral("aid"), account.id);
  task.insert(QStringLiteral("status"), QStringLiteral("local"));
  task.insert(QStringLiteral("draft"), draft);
  return task;
}

QString MailsyncHandler::DecodeFolderPath(const QString& path) {
  QString result;
  qsizetype i = 0;
  while (i < path.size()) {
    const QChar c = path.at(i);
    if (c != u'&') {
      // Modified UTF-7 is printable ASCII; anything else is not encoded.
      result.append(c);
      ++i;
      continue;
    }
    const qsizetype end = path.indexOf(u'-', i + 1);
    if (end < 0) {
      return path;
    }
    if (end == i + 1) {
      // "&-" is "&".
      result.append(u'&');
    } else {
      QString base64 = path.mid(i + 1, end - i - 1);
      base64.replace(u',', u'/');
      const auto decoded = QByteArray::fromBase64Encoding(
          base64.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
      if (!decoded || decoded.decoded.size() % 2 != 0) {
        return path;
      }
      const QByteArray& utf16 = decoded.decoded;
      for (qsizetype j = 0; j < utf16.size(); j += 2) {
        result.append(QChar((static_cast<uchar>(utf16.at(j)) << 8) |
                            static_cast<uchar>(utf16.at(j + 1))));
      }
    }
    i = end + 1;
  }
  return result;
}

QString MailsyncHandler::EncodeFolderPath(const QString& name) {
  QString result;
  qsizetype i = 0;
  while (i < name.size()) {
    const char16_t c = name.at(i).unicode();
    if (c == u'&') {
      result.append(QStringLiteral("&-"));
      ++i;
    } else if (c >= 0x20 && c <= 0x7e) {
      result.append(QChar(c));
      ++i;
    } else {
      // A run of the others, as UTF-16 in base64 with "," for "/".
      QByteArray utf16;
      while (i < name.size() &&
             (name.at(i).unicode() < 0x20 || name.at(i).unicode() > 0x7e)) {
        const char16_t u = name.at(i).unicode();
        utf16.append(static_cast<char>(u >> 8));
        utf16.append(static_cast<char>(u & 0xff));
        ++i;
      }
      QString base64 = QString::fromLatin1(
          utf16.toBase64(QByteArray::OmitTrailingEquals));
      base64.replace(u'/', u',');
      result.append(u'&' + base64 + u'-');
    }
  }
  return result;
}

QString MailsyncHandler::FindMailsyncBinary() {
  QStringList candidates;
  const QString from_env = qEnvironmentVariable("MAILSYNC_BIN");
  if (!from_env.isEmpty()) {
    candidates.append(from_env);
  }
#ifdef GXDE_MAIL_MAILSYNC_DIR
  // Where GXDE Mail installs it.
  candidates.append(QStringLiteral(GXDE_MAIL_MAILSYNC_DIR "/mailsync"));
#endif

  const QString from_path =
      QStandardPaths::findExecutable(QStringLiteral("mailsync"));
  if (!from_path.isEmpty()) {
    candidates.append(from_path);
  }

  const QString app_dir = QCoreApplication::applicationDirPath();
  candidates.append(app_dir + QStringLiteral("/mailsync"));
  candidates.append(app_dir +
                    QStringLiteral("/../lib/mailspring_sync/mailsync"));
  candidates.append(QDir::currentPath() +
                    QStringLiteral("/lib/mailspring_sync/mailsync"));

  for (const QString& candidate : candidates) {
    const QFileInfo info(candidate);
    if (info.isFile() && info.isExecutable()) {
      return info.absoluteFilePath();
    }
  }
  return {};
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
