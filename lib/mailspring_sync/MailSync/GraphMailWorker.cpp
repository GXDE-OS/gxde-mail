//
//  GraphMailWorker.cpp
//  MailSync
//
//  Use of this file is subject to the terms and conditions defined
//  in 'LICENSE.md', which is part of the Mailspring-Sync package.
//

#include "GraphMailWorker.hpp"

#include <algorithm>
#include <chrono>
#include <set>

#include "DeltaStream.hpp"
#include "GraphICS.hpp"
#include "JSONUtils.hpp"
#include "MailStoreTransaction.hpp"
#include "MailUtils.hpp"
#include "NetworkRequestUtils.hpp"
#include "SyncException.hpp"
#include "Task.hpp"
#include "TaskProcessor.hpp"
#include "XOAuth2TokenManager.hpp"
#include "constants.h"

// The properties a copy is stored from. Graph returns no References header in a listing, so
// threads come from conversationId rather than from the headers, as on Gmail.
#define GRAPH_MAIL_SELECT "id,subject,from,toRecipients,ccRecipients,bccRecipients,replyTo," \
    "internetMessageId,sentDateTime,receivedDateTime,createdDateTime,conversationId,isRead,isDraft,flag"

#define LS_GRAPH_ID         "graphId"     // the folder's Graph id
#define LS_GRAPH_DELTA      "graphDelta"  // the deltaLink that ended the last round
#define LS_GRAPH_NEXT       "graphNext"   // the nextLink of the round in progress
#define LS_GRAPH_ROUND      "graphRound"  // when the round in progress began
#define LS_GRAPH_FRESH      "graphFresh"  // the round in progress started without a deltaLink
#define LS_GRAPH_UNORDERED  "graphUnordered" // Graph refused $orderby on this folder's delta

// Days of mail a folder's first round reads. Graph lists at most 5,000 messages for a delta
// with $filter (https://learn.microsoft.com/en-us/graph/delta-query-messages).
static const int GRAPH_MAIL_SYNC_DAYS = 365;
// Pages of a folder's delta read before moving on to the next folder.
static const int GRAPH_MAIL_PAGES_PER_PASS = 10;
static const int GRAPH_MAIL_PAGE_SIZE = 100;
// Graph has no IDLE: the foreground reads the inbox's delta this often.
static const int GRAPH_MAIL_POLL_SECONDS = 60;
static const time_t GRAPH_MAIL_ORPHAN_MAX_WAIT = 24 * 60 * 60;
static const time_t GRAPH_MAIL_BODY_MAX_AGE = 24 * 60 * 60 * 30 * 3;

// Well-known folders (https://learn.microsoft.com/en-us/graph/api/resources/mailfolder) and the
// roles they hold. Those with no role hold no mail the user reads, and are not synced.
static const vector<pair<string, string>> GRAPH_WELL_KNOWN_FOLDERS = {
    {"inbox", "inbox"},
    {"sentitems", "sent"},
    {"drafts", "drafts"},
    {"deleteditems", "trash"},
    {"junkemail", "spam"},
    {"archive", "archive"},
    {"outbox", ""},
    {"conversationhistory", ""},
    {"syncissues", ""},
};

// A delta round, one at a time per process: the foreground reads the inbox's while the
// background reads every folder's, and each saves the link it ends on.
static std::mutex _graphDeltaMutex;

string GraphMailAccessToken(shared_ptr<Account> account) {
    return SharedXOAuth2TokenManager()->partsForAccount(account, OAuthTokenAudience::MicrosoftGraphMail).accessToken;
}

string GraphMailIdForPlacement(MailStore * store, const string & folderId, uint32_t uid) {
    SQLite::Statement query(store->db(), "SELECT graphId FROM GraphMessage WHERE folderId = ? AND uid = ?");
    query.bind(1, folderId);
    query.bind(2, (long long)uid);
    return query.executeStep() ? query.getColumn(0).getString() : "";
}

uint32_t GraphMailUIDForGraphId(MailStore * store, Folder & folder, const string & graphId) {
    // One statement, so two threads assigning in one folder cannot take the same UID.
    SQLite::Statement assign(store->db(),
        "INSERT OR IGNORE INTO GraphMessage (accountId, folderId, uid, graphId, round) "
        "SELECT ?, ?, COALESCE(MAX(uid), 0) + 1, ?, ? FROM GraphMessage WHERE folderId = ?");
    assign.bind(1, folder.accountId());
    assign.bind(2, folder.id());
    assign.bind(3, graphId);
    assign.bind(4, (long long)time(0));
    assign.bind(5, folder.id());
    assign.exec();

    SQLite::Statement query(store->db(), "SELECT uid FROM GraphMessage WHERE folderId = ? AND graphId = ?");
    query.bind(1, folder.id());
    query.bind(2, graphId);
    if (!query.executeStep()) {
        throw SyncException("graph-uid", "No UID was assigned to a Graph message in " + folder.path(), true);
    }
    return (uint32_t)query.getColumn(0).getInt64();
}

void GraphMailForgetPlacements(MailStore * store, const string & folderId, const vector<uint32_t> & uids) {
    SQLite::Statement forget(store->db(), "DELETE FROM GraphMessage WHERE folderId = ? AND uid = ?");
    for (uint32_t uid : uids) {
        forget.bind(1, folderId);
        forget.bind(2, (long long)uid);
        forget.exec();
        forget.reset();
    }
}

string GraphMailFolderId(Folder & folder) {
    return JSONString(folder.localStatus(), LS_GRAPH_ID);
}

static string _isoTime(time_t t) {
    char buffer[32];
    struct tm parts;
#ifdef _MSC_VER
    gmtime_s(&parts, &t);
#else
    gmtime_r(&t, &parts);
#endif
    strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &parts);
    return buffer;
}

static time_t _graphTime(const json & message, const string & key) {
    string value = JSONString(message, key);
    return value.empty() ? -1 : GraphICS::secondsAsUTC(value);
}

static Address * _graphAddress(const json & recipient) {
    const json & email = JSONObject(recipient, "emailAddress");
    string mailbox = JSONString(email, "address");
    if (mailbox.empty()) {
        return nullptr;
    }
    string name = JSONString(email, "name");
    // Graph repeats the address as the name when the message gave none.
    if (name == mailbox) {
        name = "";
    }
    return Address::addressWithDisplayName(name.empty() ? nullptr : AS_MCSTR(name), AS_MCSTR(mailbox));
}

static Array * _graphAddresses(const json & message, const string & key) {
    Array * result = Array::array();
    for (const auto & recipient : JSONArray(message, key)) {
        Address * address = _graphAddress(recipient);
        if (address != nullptr) {
            result->addObject(address);
        }
    }
    return result;
}

// FNV-1a: a stable 64-bit stand-in for Gmail's thread id, never 0 (0 means "none").
static uint64_t _threadIdForConversation(const string & conversationId) {
    if (conversationId.empty()) {
        return 0;
    }
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : conversationId) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash == 0 ? 1 : hash;
}

// The copy as an IMAP FETCH would have reported it, for MailProcessor.
static IMAPMessage * _imapMessageForGraphMessage(const json & message, uint32_t uid) {
    MessageHeader * header = new MessageHeader();
    header->autorelease();

    string messageId = JSONString(message, "internetMessageId");
    // Without one the header keeps its generated id, which idForMessage leaves out.
    if (messageId.size() > 2 && messageId.front() == '<' && messageId.back() == '>') {
        header->setMessageID(AS_MCSTR(messageId.substr(1, messageId.size() - 2)));
    } else if (!messageId.empty()) {
        header->setMessageID(AS_MCSTR(messageId));
    }

    header->setSubject(AS_MCSTR(JSONString(message, "subject")));
    time_t received = _graphTime(message, "receivedDateTime");
    time_t sent = _graphTime(message, "sentDateTime");
    if (received <= 0) {
        received = _graphTime(message, "createdDateTime");
    }
    header->setReceivedDate(received);
    header->setDate(sent > 0 ? sent : received);

    if (message.count("from") && message["from"].is_object()) {
        header->setFrom(_graphAddress(message["from"]));
    }
    header->setTo(_graphAddresses(message, "toRecipients"));
    header->setCc(_graphAddresses(message, "ccRecipients"));
    header->setBcc(_graphAddresses(message, "bccRecipients"));
    header->setReplyTo(_graphAddresses(message, "replyTo"));

    int flags = MessageFlagNone;
    if (JSONBool(message, "isRead")) {
        flags |= MessageFlagSeen;
    }
    if (JSONString(JSONObject(message, "flag"), "flagStatus") == "flagged") {
        flags |= MessageFlagFlagged;
    }
    if (JSONBool(message, "isDraft")) {
        flags |= MessageFlagDraft;
    }

    IMAPMessage * result = new IMAPMessage();
    result->autorelease();
    result->setHeader(header);
    result->setUid(uid);
    result->setFlags((MessageFlag)flags);
    result->setGmailThreadID(_threadIdForConversation(JSONString(message, "conversationId")));
    return result;
}

// A listing entry with what a copy is stored from; Graph may report a change with less.
static bool _isCompleteGraphMessage(const json & message) {
    return message.is_object() && message.count("id") && message.count("receivedDateTime") && message.count("isRead");
}

static json _graphBatchGET(const string & relativeURL) {
    return {{"method", "GET"}, {"url", relativeURL}, {"headers", {{"Prefer", "IdType=\"ImmutableId\""}}}};
}

// Graph refuses a delta or skip token it no longer has with 410, or with 400 and a sync state
// error (https://learn.microsoft.com/en-us/graph/delta-query-overview).
static bool _graphForgotDelta(const GraphResponse & resp) {
    if (resp.status == 410) {
        return true;
    }
    string code = JSONString(JSONObject(resp.body, "error"), "code");
    transform(code.begin(), code.end(), code.begin(), ::tolower);
    return resp.status == 400 && (code.find("syncstate") != string::npos || code.find("resync") != string::npos);
}

GraphMailWorker::GraphMailWorker(shared_ptr<Account> account) :
    store(new MailStore()),
    account(account),
    logger(spdlog::get("logger")),
    processor(new MailProcessor(account, store))
{
    store->setStreamDelay(500);
}

string GraphMailWorker::token() {
    return GraphMailAccessToken(account);
}

#pragma mark Foreground

void GraphMailWorker::idleInterrupt(const std::function<void()> & whileLocked) {
    std::unique_lock<std::mutex> lck(idleMtx);
    idleShouldReloop = true;
    idleCv.notify_one();
    if (whileLocked) {
        whileLocked();
    }
}

void GraphMailWorker::idleQueueBodiesToSync(vector<string> & ids) {
    std::unique_lock<std::mutex> lck(idleMtx);
    for (string & id : ids) {
        idleFetchBodyIDs.push_back(id);
    }
}

void GraphMailWorker::idleCycleIteration() {
    AutoreleasePool pool;

    auto inbox = store->find<Folder>(Query().equal("accountId", account->id()).equal("role", "inbox"));

    while (true) {
        string id;
        {
            std::unique_lock<std::mutex> lck(idleMtx);
            if (idleFetchBodyIDs.empty()) {
                break;
            }
            id = idleFetchBodyIDs.back();
            idleFetchBodyIDs.pop_back();
        }
        auto msg = store->find<Message>(Query().equal("id", id));
        if (msg != nullptr) {
            logger->info("Fetching body for message ID {}", msg->id());
            syncMessageBody(msg.get(), inbox.get());
        }
    }

    if (idleShouldReloop) {
        idleShouldReloop = false;
        return;
    }

    // As SyncWorker::idleCycleIteration: tasks a task queues run in the same pass.
    TaskProcessor taskProcessor { account, store, nullptr };
    taskProcessor.cleanupOldTasksAtRuntime();
    int rowid = -1;
    SQLite::Statement statement(store->db(), "SELECT rowid, data FROM Task WHERE accountId = ? AND status = \"remote\" AND rowid > ?");
    vector<shared_ptr<Task>> tasks;
    do {
        tasks = {};
        statement.bind(1, account->id());
        statement.bind(2, rowid);
        while (statement.executeStep()) {
            tasks.push_back(make_shared<Task>(statement));
            rowid = max(rowid, statement.getColumn("rowid").getInt());
        }
        statement.reset();
        for (auto & task : tasks) {
            taskProcessor.performRemote(task.get());
        }
    } while (tasks.size() > 0);

    if (idleShouldReloop) {
        idleShouldReloop = false;
        return;
    }

    // The background reads the inbox's first round; afterwards new mail arrives here.
    if (inbox != nullptr && !JSONString(inbox->localStatus(), LS_GRAPH_DELTA).empty()) {
        syncFolderChanges(*inbox, 2);
        syncMessageBodies(*inbox);
    }

    std::unique_lock<std::mutex> lck(idleMtx);
    if (idleShouldReloop) {
        idleShouldReloop = false;
        return;
    }
    logger->info("Waiting {}s or until there is more to do", GRAPH_MAIL_POLL_SECONDS);
    SharedDeltaStream()->emitWorkerState("foreground", {{"state", "idle"}});
    idleCv.wait_for(lck, std::chrono::seconds(GRAPH_MAIL_POLL_SECONDS), [&] { return idleShouldReloop.load(); });
    SharedDeltaStream()->emitWorkerState("foreground", {{"state", "busy"}});
    idleShouldReloop = false;
}

#pragma mark Background

void GraphMailWorker::markAllFoldersBusy() {
    MailStoreTransaction transaction(store, "markAllFoldersBusy");
    for (auto f : store->findAll<Folder>(Query().equal("accountId", account->id()))) {
        f->localStatus()[LS_BUSY] = true;
        store->save(f.get());
    }
    transaction.commit();
}

void GraphMailWorker::releaseUnattemptedBodyFetches() {
    SQLite::Statement release(store->db(), "DELETE FROM MessageBody WHERE value IS NULL AND fetchedAt IS NULL AND id IN (SELECT id FROM Message WHERE accountId = ?)");
    release.bind(1, account->id());
    int released = release.exec();
    if (released > 0) {
        logger->info("Released {} body fetches left reserved by the previous run.", released);
    }
}

struct GraphRemoteFolder {
    string graphId;
    string path;
    string role;
};

vector<shared_ptr<Folder>> GraphMailWorker::syncFolders() {
    logger->info("Syncing folder list...");

    // Well-known names, found by id: their display names follow the mailbox's language.
    vector<json> requests;
    for (auto & known : GRAPH_WELL_KNOWN_FOLDERS) {
        requests.push_back(_graphBatchGET("/me/mailFolders/" + known.first + "?$select=id"));
    }
    auto answers = PerformGraphBatch(requests, [&] { return token(); });
    map<string, string> roleForGraphId;
    set<string> skippedGraphIds;
    for (size_t i = 0; i < answers.size(); i++) {
        if (answers[i].status == 401 || answers[i].status == 403) {
            ThrowForGraphResponse("/me/mailFolders/" + GRAPH_WELL_KNOWN_FOLDERS[i].first, answers[i]);
        }
        string graphId = answers[i].ok() ? JSONString(answers[i].body, "id") : "";
        if (graphId.empty()) {
            continue;
        }
        if (GRAPH_WELL_KNOWN_FOLDERS[i].second.empty()) {
            skippedGraphIds.insert(graphId);
        } else {
            roleForGraphId[graphId] = GRAPH_WELL_KNOWN_FOLDERS[i].second;
        }
    }

    // Each level is listed separately: a listing holds one folder's children.
    vector<GraphRemoteFolder> remote;
    vector<pair<string, string>> parents {{"", ""}}; // (Graph id, path); "" is the root
    while (!parents.empty()) {
        auto parent = parents.back();
        parents.pop_back();
        string url = MicrosoftGraphURL() + (parent.first.empty()
            ? string("/me/mailFolders")
            : "/me/mailFolders/" + URLEscape(parent.first) + "/childFolders");
        url += "?$top=100&$select=id,displayName,childFolderCount";
        PaginateGraphCollection(url, [&] { return token(); }, [&](json & page) {
            for (const auto & folder : JSONArray(page, "value")) {
                string graphId = JSONString(folder, "id");
                // Encoded as IMAP names a mailbox (RFC 3501 5.1.3), which is how the client reads paths.
                string name = AS_MCSTR(JSONString(folder, "displayName"))->mUTF7EncodedString()->UTF8Characters();
                if (graphId.empty() || name.empty() || skippedGraphIds.count(graphId)) {
                    continue;
                }
                string path = parent.second.empty() ? name : parent.second + "/" + name;
                string role = roleForGraphId.count(graphId) ? roleForGraphId[graphId] : "";
                remote.push_back({graphId, path, role});
                if (JSONInt(folder, "childFolderCount") > 0) {
                    parents.push_back({graphId, path});
                }
            }
        });
    }

    Query q = Query().equal("accountId", account->id());
    auto unused = store->findAllMap<Folder>(q, "id");
    vector<shared_ptr<Folder>> result;
    vector<shared_ptr<Folder>> changed;

    for (auto & r : remote) {
        string id = MailUtils::idForFolder(account->id(), r.path);
        shared_ptr<Folder> local;
        if (unused.count(id)) {
            local = unused[id];
            unused.erase(id);
            bool dirty = false;
            if (local->role() != r.role) {
                local->setRole(r.role);
                dirty = true;
            }
            if (GraphMailFolderId(*local) != r.graphId) {
                // Another folder under the same path: its delta starts over.
                local->localStatus() = json::object();
                local->localStatus()[LS_GRAPH_ID] = r.graphId;
                dirty = true;
            }
            if (dirty) {
                changed.push_back(local);
            }
        } else {
            local = make_shared<Folder>(id, account->id(), 0);
            local->setPath(r.path);
            local->setRole(r.role);
            local->localStatus()[LS_GRAPH_ID] = r.graphId;
            local->localStatus()[LS_BUSY] = true;
            changed.push_back(local);
        }
        result.push_back(local);
    }

    for (auto const & item : unused) {
        processor->detachMessagesFromFolder(item.first);
    }

    vector<string> placedSinceDetach;
    {
        MailStoreTransaction transaction{store, "syncFolders"};
        for (auto & folder : changed) {
            // Saved fresh over the row, as the foreground may have saved the status since.
            if (folder->version() > 0) {
                auto fresh = store->find<Folder>(Query().equal("id", folder->id()));
                if (fresh != nullptr) {
                    if (GraphMailFolderId(*fresh) != GraphMailFolderId(*folder)) {
                        fresh->localStatus() = folder->localStatus();
                    }
                    fresh->setRole(folder->role());
                    store->save(fresh.get());
                    folder = fresh;
                    continue;
                }
            }
            try {
                store->save(folder.get());
            } catch (SQLite::Exception & ex) {
                if (ex.getErrorCode() != 19) {
                    throw;
                }
                logger->error("-X could not create folder {}: {}. Continuing.", folder->path(), ex.what());
            }
        }
        SQLite::Statement forget(store->db(), "DELETE FROM GraphMessage WHERE folderId = ?");
        for (auto const & item : unused) {
            logger->info("- Removing folder {}, gone from the server", item.second->path());
            store->remove(item.second.get());
            for (auto & id : store->deletePlacementsForFolder(item.first)) {
                placedSinceDetach.push_back(id);
            }
            forget.bind(1, item.first);
            forget.exec();
            forget.reset();
        }
        transaction.commit();
    }
    processor->refreshMessages(placedSinceDetach, UnplacedMessages::Remove, "syncFolders");

    // The inbox first, the folders users read least last.
    auto rank = [](const string & role) {
        if (role == "inbox") return 0;
        if (role == "sent" || role == "drafts") return 1;
        if (role == "spam" || role == "trash") return 3;
        return 2;
    };
    stable_sort(result.begin(), result.end(), [&](const shared_ptr<Folder> & a, const shared_ptr<Folder> & b) {
        return rank(a->role()) < rank(b->role());
    });
    // The rows as saved, with the status other passes left on them.
    for (auto & folder : result) {
        auto fresh = store->find<Folder>(Query().equal("id", folder->id()));
        if (fresh != nullptr) {
            folder = fresh;
        }
    }
    logger->info("- {} folders", result.size());
    return result;
}

bool GraphMailWorker::syncNow() {
    AutoreleasePool pool;
    time_t passStart = time(0);
    bool more = false;
    passCoveredAllFolders = true;

    auto folders = syncFolders();
    for (auto & folder : folders) {
        if (syncFolderChanges(*folder, GRAPH_MAIL_PAGES_PER_PASS)) {
            more = true;
            passCoveredAllFolders = false;
        }
        syncMessageBodies(*folder);
    }

    // A copy that left one folder for another was recorded in the other before the pass
    // ended, unless a folder's round is still under way.
    time_t sweepBefore = passCoveredAllFolders ? passStart : passStart - GRAPH_MAIL_ORPHAN_MAX_WAIT;
    processor->sweepExpiredOrphans(sweepBefore, passStart);
    logger->info("Sync loop complete.");
    return more;
}

bool GraphMailWorker::syncFolderChanges(Folder & staleFolder, int maxPages) {
    std::unique_lock<std::mutex> lock(_graphDeltaMutex);
    auto folder = store->find<Folder>(Query().equal("accountId", account->id()).equal("id", staleFolder.id()));
    if (folder == nullptr) {
        return false;
    }
    string graphId = GraphMailFolderId(*folder);
    if (graphId.empty()) {
        return false;
    }

    json initialStatus = folder->localStatus();
    json & ls = folder->localStatus();
    string url = JSONString(ls, LS_GRAPH_NEXT);
    if (url.empty()) {
        string delta = JSONString(ls, LS_GRAPH_DELTA);
        bool fresh = delta.empty();
        if (fresh) {
            url = MicrosoftGraphURL() + "/me/mailFolders/" + URLEscape(graphId) + "/messages/delta?$select=" GRAPH_MAIL_SELECT
                + "&$filter=receivedDateTime%20ge%20" + _isoTime(time(0) - (time_t)GRAPH_MAIL_SYNC_DAYS * 24 * 60 * 60);
            if (!JSONBool(ls, LS_GRAPH_UNORDERED)) {
                url += "&$orderby=receivedDateTime%20desc";
            }
            logger->info("- {}: reading the last {} days", folder->path(), GRAPH_MAIL_SYNC_DAYS);
        } else {
            url = delta;
        }
        ls[LS_GRAPH_ROUND] = (long long)time(0);
        ls[LS_GRAPH_FRESH] = fresh;
    }
    long long round = ls[LS_GRAPH_ROUND].is_number() ? ls[LS_GRAPH_ROUND].get<long long>() : (long long)time(0);
    bool fresh = JSONBool(ls, LS_GRAPH_FRESH);

    vector<string> headers { "Prefer: odata.maxpagesize=" + to_string(GRAPH_MAIL_PAGE_SIZE) };
    for (int page = 0; page < maxPages; page++) {
        AutoreleasePool pool;
        GraphResponse resp = PerformGraphRequest("GET", url, token(), "", "application/json", headers);
        if (!resp.ok()) {
            if (_graphForgotDelta(resp)) {
                logger->warn("-X {}: Graph no longer has the delta state ({}), starting over", folder->path(), GraphErrorDescription(resp));
                ls[LS_GRAPH_NEXT] = "";
                ls[LS_GRAPH_DELTA] = "";
                store->saveFolderStatus(folder.get(), initialStatus);
                return true;
            }
            if (resp.status == 400 && fresh && page == 0 && url.find("$orderby") != string::npos) {
                logger->warn("-X {}: Graph refused the ordered delta ({}), reading it unordered", folder->path(), GraphErrorDescription(resp));
                ls[LS_GRAPH_UNORDERED] = true;
                ls[LS_GRAPH_NEXT] = "";
                store->saveFolderStatus(folder.get(), initialStatus);
                return true;
            }
            if (resp.status == 404) {
                // Deleted since the folder list was read; the next one drops it.
                logger->warn("-X {} is gone from the server", folder->path());
                return false;
            }
            ThrowForGraphResponse(url, resp);
        }

        ingestPage(*folder, JSONArray(resp.body, "value"), round);

        string next = JSONString(resp.body, "@odata.nextLink");
        string delta = JSONString(resp.body, "@odata.deltaLink");
        if (!next.empty()) {
            ls[LS_GRAPH_NEXT] = next;
            url = next;
            store->saveFolderStatus(folder.get(), initialStatus);
            initialStatus = ls;
            continue;
        }
        if (fresh) {
            removeUnseenCopies(*folder, round);
        }
        ls[LS_GRAPH_NEXT] = "";
        ls[LS_GRAPH_DELTA] = delta;
        ls[LS_BUSY] = false;
        ls[LS_LAST_SHALLOW] = time(0);
        store->saveFolderStatus(folder.get(), initialStatus);
        return false;
    }
    return true;
}

void GraphMailWorker::ingestPage(Folder & folder, const json & items, long long round) {
    vector<uint32_t> removed;
    vector<json> complete;
    vector<string> partial;

    SQLite::Statement known(store->db(), "SELECT uid FROM GraphMessage WHERE folderId = ? AND graphId = ?");
    for (const auto & item : items) {
        string graphId = JSONString(item, "id");
        if (graphId.empty()) {
            continue;
        }
        if (item.count("@removed")) {
            known.bind(1, folder.id());
            known.bind(2, graphId);
            if (known.executeStep()) {
                removed.push_back((uint32_t)known.getColumn(0).getInt64());
            }
            known.reset();
        } else if (_isCompleteGraphMessage(item)) {
            complete.push_back(item);
        } else {
            partial.push_back(graphId);
        }
    }

    if (!removed.empty()) {
        processor->deleteVanishedPlacements(folder, removed);
        GraphMailForgetPlacements(store, folder.id(), removed);
    }

    if (!partial.empty()) {
        vector<json> requests;
        for (auto & graphId : partial) {
            requests.push_back(_graphBatchGET("/me/messages/" + URLEscape(graphId) + "?$select=" GRAPH_MAIL_SELECT));
        }
        auto answers = PerformGraphBatch(requests, [&] { return token(); });
        for (size_t i = 0; i < answers.size(); i++) {
            if (answers[i].ok() && _isCompleteGraphMessage(answers[i].body)) {
                complete.push_back(answers[i].body);
            } else if (answers[i].status != 404) {
                logger->warn("-X Could not read message {} in {}: {}", partial[i], folder.path(), GraphErrorDescription(answers[i]));
            }
        }
    }

    ingestMessages(folder, complete, round);
}

void GraphMailWorker::ingestMessages(Folder & folder, const vector<json> & messages, long long round) {
    time_t syncDataTimestamp = time(0);
    SQLite::Statement markSeen(store->db(), "UPDATE GraphMessage SET round = MAX(round, ?) WHERE folderId = ? AND uid = ?");
    for (const auto & message : messages) {
        AutoreleasePool pool;
        uint32_t uid = GraphMailUIDForGraphId(store, folder, JSONString(message, "id"));
        markSeen.bind(1, round);
        markSeen.bind(2, folder.id());
        markSeen.bind(3, (long long)uid);
        markSeen.exec();
        markSeen.reset();
        processor->insertFallbackToUpdateMessage(_imapMessageForGraphMessage(message, uid), folder, syncDataTimestamp);
    }
    if (!messages.empty()) {
        logger->info("- {}: {} messages", folder.path(), messages.size());
    }
}

// A round that started without a delta link lists every copy in the window; the copies it
// did not list left while Graph's delta state was lost.
void GraphMailWorker::removeUnseenCopies(Folder & folder, long long round) {
    SQLite::Statement query(store->db(), "SELECT uid FROM GraphMessage WHERE folderId = ? AND round < ?");
    query.bind(1, folder.id());
    query.bind(2, round);
    vector<uint32_t> uids;
    while (query.executeStep()) {
        uids.push_back((uint32_t)query.getColumn(0).getInt64());
    }
    if (uids.empty()) {
        return;
    }
    processor->deleteVanishedPlacements(folder, uids);
    GraphMailForgetPlacements(store, folder.id(), uids);
}

// As SyncWorker::syncMessageBodies: the newest 30 recent messages here without a body.
bool GraphMailWorker::syncMessageBodies(Folder & folder) {
    if (folder.role() == "spam" || folder.role() == "trash") {
        return false;
    }
    vector<string> ids;
    SQLite::Statement missing(store->db(),
        "SELECT Message.id FROM Message WHERE Message.accountId = ? AND Message.date > ?"
        " AND EXISTS (SELECT 1 FROM MessageFolder WHERE MessageFolder.messageId = Message.id AND MessageFolder.folderId = ? AND MessageFolder.remoteUID > 0)"
        " AND NOT EXISTS (SELECT 1 FROM MessageBody WHERE MessageBody.id = Message.id)"
        " ORDER BY Message.date DESC LIMIT 30");
    missing.bind(1, folder.accountId());
    missing.bind(2, (double)(time(0) - GRAPH_MAIL_BODY_MAX_AGE));
    missing.bind(3, folder.id());
    while (missing.executeStep()) {
        ids.push_back(missing.getColumn(0).getString());
    }
    if (ids.empty()) {
        return false;
    }

    vector<shared_ptr<Message>> results;
    {
        // Reserved with an empty body, so the other worker does not fetch the same ones.
        MailStoreTransaction transaction { store, "syncMessageBodies" };
        SQLite::Statement stillMissing(store->db(), "SELECT Message.* FROM Message LEFT JOIN MessageBody ON MessageBody.id = Message.id WHERE Message.id IN (" + MailUtils::qmarks(ids.size()) + ") AND MessageBody.id IS NULL");
        int ii = 1;
        for (auto & id : ids) {
            stillMissing.bind(ii++, id);
        }
        while (stillMissing.executeStep()) {
            results.push_back(make_shared<Message>(stillMissing));
        }
        SQLite::Statement reserve(store->db(), "INSERT OR IGNORE INTO MessageBody (id, value) VALUES (?, ?)");
        for (auto & result : results) {
            reserve.bind(1, result->id());
            reserve.bind(2);
            reserve.exec();
            reserve.reset();
        }
        transaction.commit();
    }

    SQLite::Statement markAttempted(store->db(), "UPDATE MessageBody SET fetchedAt = datetime('now') WHERE id = ? AND value IS NULL");
    for (size_t ii = 0; ii < results.size(); ii++) {
        markAttempted.bind(1, results[ii]->id());
        markAttempted.exec();
        markAttempted.reset();
        try {
            syncMessageBody(results[ii].get(), &folder);
        } catch (...) {
            size_t remaining = results.size() - ii - 1;
            if (remaining > 0) {
                SQLite::Statement release(store->db(), "DELETE FROM MessageBody WHERE value IS NULL AND id IN (" + MailUtils::qmarks(remaining) + ")");
                int jj = 1;
                for (size_t kk = ii + 1; kk < results.size(); kk++) {
                    release.bind(jj++, results[kk]->id());
                }
                release.exec();
                logger->info("- Released {} body fetches after an error.", remaining);
            }
            throw;
        }
    }
    return true;
}

// The body is the message's MIME, read from the first copy Graph still has.
void GraphMailWorker::syncMessageBody(Message * message, Folder * preferredFolder) {
    AutoreleasePool pool;
    auto candidates = store->fetchableCopiesOfMessage(*message, preferredFolder);
    for (auto & candidate : candidates) {
        string graphId = GraphMailIdForPlacement(store, candidate.folder->id(), candidate.uid);
        if (graphId.empty()) {
            continue;
        }
        string url = MicrosoftGraphURL() + "/me/messages/" + URLEscape(graphId) + "/$value";
        GraphResponse resp = PerformGraphRequest("GET", url, token(), "", "application/json", {"Accept: message/rfc822, */*"});
        if (resp.status == 404) {
            continue;
        }
        if (!resp.ok()) {
            ThrowForGraphResponse(url, resp);
        }
        string mime = JSONString(resp.body, "text");
        if (mime.empty()) {
            logger->error("-X Graph returned no MIME for message \"{}\" ({})", message->subject(), message->id());
            return;
        }
        Data * data = Data::dataWithBytes(mime.data(), (unsigned int)mime.size());
        MessageParser * parser = MessageParser::messageParserWithData(data);
        if (parser == nullptr) {
            logger->error("-X Could not parse the MIME of message \"{}\" ({})", message->subject(), message->id());
            return;
        }
        processor->retrievedMessageBody(message, parser);
        return;
    }
    logger->info("No copy of message \"{}\" ({}) is on the server to fetch a body from.", message->subject(), message->id());
}
