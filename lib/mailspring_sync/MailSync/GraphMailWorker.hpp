//
//  GraphMailWorker.hpp
//  MailSync
//
//  Use of this file is subject to the terms and conditions defined
//  in 'LICENSE.md', which is part of the Mailspring-Sync package.
//

#ifndef GraphMailWorker_hpp
#define GraphMailWorker_hpp

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <MailCore/MailCore.h>

#include "Account.hpp"
#include "Folder.hpp"
#include "MailProcessor.hpp"
#include "MailStore.hpp"
#include "Message.hpp"
#include "json.hpp"
#include "spdlog/spdlog.h"

using namespace nlohmann;
using namespace std;

/*
 Mail over Microsoft Graph, for accounts that have no IMAP: GNOME Online Accounts' Microsoft 365
 provider grants a Graph token alone (Mail.ReadWrite, Mail.Send). Settings carry `graph_mail`.

 Messages are stored exactly as the IMAP path stores them, through MailProcessor, so that the
 client cannot tell the two apart. Graph has no UIDs: each copy's (folder, UID) is assigned here
 and kept with the copy's Graph id in GraphMessage. Ids are immutable ones
 (https://learn.microsoft.com/en-us/graph/outlook-immutable-id), which survive a move within
 the mailbox, so a moved copy keeps its Graph id and gets a new UID in the folder it went to.

 Each folder is read through its own message delta link
 (https://learn.microsoft.com/en-us/graph/delta-query-messages), kept in the folder's
 localStatus. The first round is limited to the sync window, newest first, and may span passes;
 a round that starts over (no link, or Graph forgot it) removes at its end the copies it did not
 list. A thread is Outlook's conversation: its conversationId, hashed, stands in for Gmail's
 thread id. Bodies are the message's MIME ($value), parsed as an IMAP body is.
 */

// The Graph mail token, taken again for every request since a long pass can outlast one.
string GraphMailAccessToken(shared_ptr<Account> account);

// The copy's Graph id, or "" when the copy has none (a local draft, a copy not synced).
string GraphMailIdForPlacement(MailStore * store, const string & folderId, uint32_t uid);

// The UID of the copy with this Graph id in the folder, assigned now when it has none.
uint32_t GraphMailUIDForGraphId(MailStore * store, Folder & folder, const string & graphId);

// Forgets the copies' Graph ids once they have left the folder.
void GraphMailForgetPlacements(MailStore * store, const string & folderId, const vector<uint32_t> & uids);

// The folder's Graph id, read at the last folder sync.
string GraphMailFolderId(Folder & folder);

class GraphMailWorker {
    MailStore * store;
    MailProcessor * processor;
    shared_ptr<spdlog::logger> logger;

    std::atomic<bool> idleShouldReloop{false};
    std::mutex idleMtx;
    std::condition_variable idleCv;
    vector<string> idleFetchBodyIDs;

    // Whether every folder finished a delta round in the pass, which lets the end-of-pass
    // orphan sweep remove what the pass did not find anywhere.
    bool passCoveredAllFolders = true;

public:
    shared_ptr<Account> account;

    GraphMailWorker(shared_ptr<Account> account);

    // Foreground: body requests, tasks, the inbox, then a wait for the next interrupt or poll.
    void idleInterrupt(const std::function<void()> & whileLocked = nullptr);
    void idleQueueBodiesToSync(vector<string> & ids);
    void idleCycleIteration();

    // Background: folders, then each folder's changes. True when a folder has more to read.
    vector<shared_ptr<Folder>> syncFolders();
    bool syncNow();
    void markAllFoldersBusy();
    void releaseUnattemptedBodyFetches();

private:
    string token();
    // Reads one folder's delta, at most `maxPages` pages. True when the round is not finished.
    bool syncFolderChanges(Folder & folder, int maxPages);
    void ingestPage(Folder & folder, const json & items, long long round);
    void ingestMessages(Folder & folder, const vector<json> & messages, long long round);
    void removeUnseenCopies(Folder & folder, long long round);
    bool syncMessageBodies(Folder & folder);
    void syncMessageBody(Message * message, Folder * preferredFolder);
};

#endif /* GraphMailWorker_hpp */
