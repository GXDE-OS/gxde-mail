/*
 * Copyright (C) 2026 CharOfString <root@charofstring.cc>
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
 * Formatting helpers shared by the QML views.
 */

.pragma library

// Colors picked for the letter avatars; all readable with white text.
const kAvatarColors = [
  "#2ca7f8", "#00b894", "#e17055", "#6c5ce7", "#fd79a8",
  "#0984e3", "#00cec9", "#e84393", "#fdcb6e", "#636e72"
]

// System folders first, in this order; the rest are user labels.
const kRoleOrder = [
  "inbox", "unread", "starred", "important", "snoozed", "sent", "drafts",
  "all", "archive", "spam", "trash"
]

/**
 * The name an account is shown by in GXDE Mail: the user's name for it, else
 * its own; empty when it has none but its address.
 */
function accountName(account) {
  if (!account)
    return ""
  if (account.displayName)
    return account.displayName
  return account.name && account.name !== account.email ? account.name : ""
}

/**
 * Splits "Name <mail@host>" into { name, email }.
 */
function parseAddress(text) {
  const value = (text || "").trim()
  const match = value.match(/^"?(.*?)"?\s*<([^>]+)>$/)
  if (match)
    return { name: match[1].trim() || match[2], email: match[2] }
  return { name: value, email: value.indexOf("@") >= 0 ? value : "" }
}

/**
 * Summarizes recipient addresses as a comma-separated list of names or emails.
 */
function recipientSummary(toText, ccText, bccText) {
  const text = (toText || "").trim() || (ccText || "").trim() || (bccText || "").trim()
  if (text.length === 0)
    return ""
  const parsed = parseRecipients(text, true).recipients
  const parts = []
  for (const r of parsed) {
    const label = r.name || r.email
    if (label.length > 0)
      parts.push(label)
  }
  return parts.length > 0 ? parts.join(", ") : text
}

function initial(text) {
  const value = (text || "").trim().replace(/^["'(]+/, "")
  if (value.length === 0)
    return "?"
  return String.fromCodePoint(value.codePointAt(0)).toUpperCase()
}

function avatarColor(key) {
  const value = key || ""
  let hash = 0
  for (let i = 0; i < value.length; ++i)
    hash = (hash * 31 + value.charCodeAt(i)) | 0
  return kAvatarColors[Math.abs(hash) % kAvatarColors.length]
}

function sameDay(a, b) {
  return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth()
         && a.getDate() === b.getDate()
}

/**
 * Short date for the message list: time today, "Yesterday", the day this
 * year, the full date before.
 */
function shortDate(secs, locale, yesterdayText) {
  if (!secs)
    return ""
  const date = new Date(secs * 1000)
  const now = new Date()
  if (sameDay(date, now))
    return date.toLocaleTimeString(locale, "hh:mm")
  const yesterday = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1)
  if (sameDay(date, yesterday))
    return yesterdayText
  if (date.getFullYear() === now.getFullYear())
    return date.toLocaleDateString(locale, "MM/dd")
  return date.toLocaleDateString(locale, "yyyy/MM/dd")
}

function longDate(secs, locale) {
  if (!secs)
    return ""
  return new Date(secs * 1000).toLocaleString(locale, "yyyy/MM/dd ddd hh:mm")
}

function roleRank(role) {
  const rank = kRoleOrder.indexOf(role)
  return rank < 0 ? kRoleOrder.length : rank
}

function labelLeaf(path) {
  const parts = (path || "").split("/")
  return parts[parts.length - 1]
}

function labelDepth(path) {
  return Math.max(0, (path || "").split("/").length - 1)
}

/**
 * Theme icon names for a folder: [name, fallback].
 */
// The line icon (MailIcon) of a folder role; empty for an ordinary folder or
// label.
function roleMailIcon(role) {
  switch (role) {
  case "inbox": return "inbox"
  case "sent": return "sent_email"
  case "drafts": return "draft"
  case "trash": return "deleted"
  case "spam": return "spam"
  case "starred": return "starred"
  case "important": return "important_email"
  case "all":
  case "archive": return "all_mail"
  case "snoozed": return "delayed"
  case "unread": return "unread"
  }
  return ""
}

function roleIcon(role) {
  switch (role) {
  case "inbox": return ["mail-folder-inbox", "mail-inbox"]
  case "sent": return ["mail-folder-sent", "mail-send"]
  case "drafts": return ["mail-drafts", "document-edit"]
  case "trash": return ["user-trash", "edit-delete"]
  case "spam": return ["mail-mark-junk", "dialog-warning"]
  case "starred": return ["starred", "mail-flagged"]
  case "important": return ["mail-mark-important", "emblem-important"]
  case "all":
  case "archive": return ["mail-archive", "folder"]
  case "snoozed": return ["clock", "alarm-symbolic"]
  case "unread": return ["mail-unread", "mail-mark-unread"]
  }
  return ["folder", "tag"]
}

// A plausible mail address: something@domain.tld, nothing that cannot be in
// one unquoted.
function isValidEmail(email) {
  return /^[^\s@<>()\[\]",;:]+@[^\s@<>()\[\]",;:]+\.[^\s@<>()\[\]",;:.][^\s@<>()\[\]",;:]*$/
      .test(email || "")
}

// Splits typed or pasted text into recipients at commas, semicolons and line
// breaks outside quotes and angle brackets.  A part after the last separator
// is still being typed: it is in rest, unless all is true.  Each recipient is
// { name, email, valid }.
function parseRecipients(text, all) {
  const parts = []
  let current = ""
  let quoted = false
  let angled = false
  for (const ch of text || "") {
    if (ch === '"')
      quoted = !quoted
    else if (ch === "<" && !quoted)
      angled = true
    else if (ch === ">" && !quoted)
      angled = false
    if (!quoted && !angled && (ch === "," || ch === ";" || ch === "\n")) {
      parts.push(current)
      current = ""
      continue
    }
    current += ch
  }
  if (all) {
    parts.push(current)
    current = ""
  }

  const recipients = []
  for (const part of parts) {
    const value = part.trim()
    if (value.length === 0)
      continue
    const match = value.match(/^"?(.*?)"?\s*<([^>]*)>$/)
    const name = match ? match[1].trim() : ""
    const email = (match ? match[2] : value).trim()
    recipients.push({ name: name, email: email, valid: isValidEmail(email) })
  }
  return { recipients: recipients, rest: current }
}

// The contacts matching typed text, best first: those starting with it, then
// those with a word starting with it, then those containing it; the most used
// first within each.  Addresses in taken (lower case keys) are left out.
function suggestContacts(contacts, text, taken, limit) {
  const query = (text || "").trim().toLowerCase()
  if (query.length === 0)
    return []
  const ranked = [[], [], []]
  for (const contact of contacts) {
    const email = (contact.email || "").toLowerCase()
    if (email.length === 0 || taken[email])
      continue
    const name = (contact.name || "").toLowerCase()
    if (email.startsWith(query) || name.startsWith(query))
      ranked[0].push(contact)
    else if (name.split(/\s+/).some(word => word.startsWith(query))
             || email.split(/[@._+-]/).some(word => word.startsWith(query)))
      ranked[1].push(contact)
    else if (name.includes(query) || email.includes(query))
      ranked[2].push(contact)
    if (ranked[0].length >= limit)
      break
  }
  return ranked[0].concat(ranked[1], ranked[2]).slice(0, limit)
}
