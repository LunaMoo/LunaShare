// Data model shared by the engine and the UI, plus JSON (de)serialisation.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace ls {

using json = nlohmann::json;

enum class UiLayout : int { Auto = 0, Desktop = 1, Mobile = 2 };

// One device of an account, as listed in the account's signed device list.
struct AccountDevice {
    std::string id, pub;  // device id + its identity key (hex)
    bool operator==(const AccountDevice& o) const { return id == o.id && pub == o.pub; }
};

// A private contact link (invite code): the two devices meet on the server through a token only they know,
// without being listed in any room - people I invite this way can't find each other (see docs/INTERNET.md).
struct WanLink {
    std::string secret;  // 32 random bytes, hex (the token sent to the server is a hash of it)
    std::string label;   // who it is for / from
    int64_t created = 0;
    bool mine = true;    // I made the code (false: someone else's invite I used)
    std::string room;    // my codes: the invite room it belongs to (its id); someone else's: the room's name
    bool operator==(const WanLink& o) const {
        return secret == o.secret && label == o.label && created == o.created && mine == o.mine && room == o.room;
    }
};

// What we know about someone else's account (from their signed device list).
struct AccountInfo {
    std::string pub;
    int64_t ver = 0;
    std::vector<AccountDevice> devices;
    std::vector<std::string> removed;  // device ids taken off the account (they must not rejoin by themselves)
    std::string sig;
};

struct Settings {
    // identity (generated once; NOT part of a normal export so two devices never share an id)
    std::string deviceId;
    std::string identitySecret;  // EdDSA seed (hex) - private key of this device
    std::string displayName;
    // profile picture (avatar.jpg in the config folder); changed only through Engine::SetAvatar
    std::string avatarHash;        // SHA-256 hex of avatar.jpg, empty = no picture
    int64_t profileVer = 0;        // bumped whenever the picture changes; peers fetch when theirs is older
    // account: a key of the person, shared by all their linked devices (see docs/ACCOUNTS.md). Its secret is
    // never part of a normal settings export; it moves only through linking and the recovery phrase / backup.
    std::string accountSecret;     // EdDSA seed (hex)
    std::vector<AccountDevice> accountDevices;  // this account's devices, signed as a whole (accountSig)
    std::vector<std::string> accountRemoved;  // device ids removed from the account (part of the signed list)
    int64_t accountVer = 0;
    std::string accountSig;
    bool accountBackedUp = false;  // the user saved the recovery phrase or a backup file

    std::string downloadDir;
    uint16_t tcpPort = 47820;
    bool discovery = true;
    bool mdns = true;              // Bonjour / mDNS (_lunashare._tcp)
    bool broadcast = true;         // UDP broadcast + multicast beacons
    bool autoConnect = true;
    bool autoAcceptTrusted = true;
    bool autoAcceptAll = false;
    bool photosSmaller = false;          // photos are sent made smaller (2048 px, JPEG; without their location data)
    int autoAcceptMaxMB = 0;            // bigger files ask first (0 = any size)
    bool autoAcceptNotMetered = false;  // on mobile data everything asks first
    bool autoResume = true;
    bool sendTyping = true;   // the others see "... is writing" while I write to them
    bool chatSounds = true;
    bool historyFromMine = false;  // restored from the phrase / a backup: every chat asked of my other devices as they connect   // a sound for a message sent and one that comes (and a soft one when someone starts writing)
    bool bluetooth = false;
    int btChannel = 12;
    // optional internet rendezvous (see docs/INTERNET.md)
    bool wanEnabled = false;
    std::string wanServer;         // "host[:port]" of a lunashare-rendezvous server
    std::string wanRoom;           // devices with the same room name + password see each other
    std::string wanPassword;
    bool wanNatPmp = true;         // ask the router for a port mapping (NAT-PMP)
    int wanLocalPort = 0;          // fixed local UDP port (0 = automatic)
    bool wanHidden = false;        // private mode: not listed in the room (only my account, links and those I contact)
    std::vector<WanLink> wanLinks; // private contacts (invite codes)
    std::vector<WanLink> wanInviteRooms; // my invite rooms (secret = id, label = name): people invited into one see each other
    bool wanFromInvite = false;    // the server came with someone's invite: its address, rooms and usernames stay hidden
    int wanForwardedPort = 0;      // external port forwarded to wanLocalPort on the router            // Linux RFCOMM channel (Windows/Android use SDP with the service UUID)
    int64_t speedLimitKBs = 0;     // 0 = unlimited (total upload)
    int chunkKB = 256;
    int maxParallel = 2;           // concurrently streaming files per device
    bool notifySound = true;
    bool shareLibrary = true;      // contacts may download what is in my Shared folder
    bool shareOnMobileData = false;  // phones: also while on mobile data
    bool groupsViaServer = false;    // group chats and calls go through the server: no direct connections to group
                                     // members who aren't my contacts (they don't learn my address)
    std::string sharedDir;         // empty = "Shared" inside the folder for received files
    bool backgroundRun = true;     // phones: stay connected in the background (notifications for messages and calls)
    bool closeToTray = false;      // computers: closing the window keeps LunaShare running (tray icon on Windows)
    bool keepHistory = true;

    UiLayout layout = UiLayout::Auto;
    float uiScale = 0.0f;          // 0 = automatic (DPI based)
    float textZoom = 1.0f;         // "Text size": on top of the automatic scale (0.85 .. 1.5)
    int theme = 4;                 // 0 dark, 1 light, 2 classic, 3 twilight, 4 moonlight (the default)
    std::string lastBrowseDir;
    // calls (used only when the optional media module is installed)
    bool callEchoCancel = true;
    bool callNoiseSuppress = true;
    bool callAutoGain = true;
    int callBitrate = 48000;
    int callMicBoost = 0;
    bool wanRelay = true;          // internet: let the server relay (still end-to-end encrypted) when direct fails
    int callVideoRes = 1;          // 0 360p 1 540p 2 720p 3 1080p 4 1440p 5 4K 6 8K
    int callVideoFps = 24;         // 15 / 24 / 30 / 60 / 120
    bool callVideoAdaptive = true; // lower the quality automatically when the connection can't keep up
    bool callVideoFpsFirst = false; // ...keeping the frame rate: a smaller picture first, fewer frames only at the smallest
    bool playerLoop = false;
    bool playerAutoplay = true;  // (kept as "autoplayMovies": 1.7.9 made it the default - the old "playerAutoplay", false for nearly everyone, is left behind)
    bool playerAutoNext = false;
    bool playerPip = true;            // Android: picture in picture when leaving the app during a movie
    float subtitleScale = 1.0f;       // subtitle text size (0.5 .. 2.5)      // at the end of a movie, the next one in its folder
    bool playerHideUi = false;        // the controls go as soon as it plays (back with a tap / click)
    bool playerOrientByAspect = false;  // Android: a tall movie plays upright, a wide one sideways
    std::map<std::string, int64_t> mutedChats;
    // app lock: a PIN (and on phones the fingerprint) before the app shows anything. Keeps out someone holding the
    // unlocked device - the files are encrypted only with histPub (below).
    std::string lockHash, lockSalt;  // the PIN, salted and hashed many times ("" = no lock)
    // the chat history encrypted with the PIN (history.enc instead of history.json; "" = not): its public key, and
    // the private key wrapped by the PIN (hex of PasswordEncrypt)
    std::string histPub, histWrap;
    int lockLen = 0;                 // (its length: the keypad checks as soon as it's typed)
    int lockAfter = 0;               // minutes away (in the background) before it asks again
    bool lockBio = true;             // phones: the fingerprint / face too
    bool updateCheck = true;      // ask GitHub once a day whether there's a newer version
    int64_t updateLast = 0;       // (when it last asked)
    std::string updateSeen;       // a new version already shown (not again)
    bool syncOwn = true;      // keep playlists and settings the same on my other devices
    struct FolderSync {
        std::string id, path, to;  // this folder -> my device "to" (into its downloads, in a folder of the same name)
        bool on = true;
    };
    std::vector<FolderSync> folderSyncs;
    bool clipShare = false;   // the clipboard: copied on one of my devices, pasted on another (off: it may hold passwords)
    int64_t prefsVer = 0;     // when the synced settings last changed here (the newer ones win)  // chat key -> silent until (ms; 0 = until turned back on)
    std::vector<std::string> galleryFolders;  // the Gallery: folders with pictures (besides the camera, Pictures and received files)
    bool galleryVideos = true;                // the Gallery shows videos too
    // torrents (desktops, with the torrent module): where they're saved ("" = "Torrents" in the folder for received
    // files), speed limits in KiB/s (0 = none), the port (0 = any), how long to seed once done (-1 on and on, 0 not at
    // all, N: until N % of the size was uploaded), and whether my other devices may add torrents here
    std::string torrentDir;
    int torrentDown = 0, torrentUp = 0, torrentPort = 0, torrentSeed = 100;
    bool torrentRemote = true;
    std::vector<std::string> archiveFolders;  // the Archives tab: folders looked through (besides Downloads, Documents, received files)
    std::vector<std::string> movieFolders;  // the Movies tab: folders with videos (besides received files and Videos)  // movies start playing on their own (no need to press play)
    bool watchAllowSave = true;
    // the movie player's picture: brightness -0.5..0.5, contrast / saturation / gamma 1 = unchanged, colour temperature and
    // tint -1..1 (warmer / cooler, green / magenta)
    float videoBrightness = 0, videoContrast = 1, videoSaturation = 1, videoGamma = 1, videoTemperature = 0, videoTint = 0;  // watching together: people watching my movie may keep a copy  // videos / audio in chats: start again at the end
    bool fullscreenBorderless = false;  // Windows: movies full screen as a borderless window (no game HDR)
    bool callFullPreview = false;  // self-view in the camera's full size and frame rate (calls, video messages)
    std::string callCamera;        // preferred camera id (empty: front camera)
    bool virtualCamera = false;
    bool callVideoH264Only = false; // troubleshooting: never use HEVC/AV1    // Windows 11: offer received video as "LunaShare Camera" to other apps      // dB added to the microphone before processing (quiet PC mics)
    std::string callInputDevice, callOutputDevice;  // empty = system default
    // calls with one person: voice and video as their own UDP datagrams (rtmedia.h) instead of the connection's
    // ordered stream - used when both sides have it on, otherwise (or when it can't get through) the usual way
    bool callRealtime = false;
    // file picker
    bool browserGrid = false;      // gallery tiles instead of a list
    std::string language;          // UI language code ("pl"), empty = the system's
    bool welcomed = false;         // the first-run welcome was seen (or this is an install from before it existed)
    std::string emojiRecent;       // emoji picker: recently used, '\n' separated
    int emojiTone = 0;             // emoji picker: skin tone 0 (none) .. 5
    bool browserPicturesOnly = false;
    int browserSort = 0;           // 0 name, 1 newest first, 2 largest first
    int browserTile = 130;         // tile size (unscaled px)
};

struct KnownDevice {
    std::string id;
    std::string name;        // name the device announces
    std::string customName;  // local nickname set by the user
    std::string user, host, platform;
    std::vector<std::string> macs;
    std::string lastIp;
    uint16_t lastPort = 0;
    std::string btAddr;
    int64_t firstSeen = 0, lastSeen = 0;
    bool trusted = false;
    bool blocked = false;
    std::string notes;
    std::string pubKey;      // pinned identity key (hex), set on first encrypted contact
    bool verified = false;   // user compared the safety number
    std::string pendingKey;  // a DIFFERENT key was presented: connection refused until the user accepts it
    std::string avatarHash;  // their profile picture (verified, cached in avatars/), empty = none
    int64_t profileVer = 0;  // version of the profile we have
    std::string accountPub;  // the account this device belongs to (verified certificate), empty = none / old version
    bool viaGroup = false;   // known only as a member of a group (not listed as a contact by itself)
    std::vector<std::string> notSame;  // conversations the user said this one is NOT a reinstalled copy of
    std::string DisplayName() const { return customName.empty() ? (name.empty() ? id.substr(0, 8) : name) : customName; }
    std::string Fingerprint() const;  // short, readable form of the identity key (or id if unknown)
};

enum class MsgKind : int { Text = 0, Files = 1, System = 2 };

struct ChatMessage {
    std::string mid;
    bool outgoing = false;
    int64_t ts = 0;
    MsgKind kind = MsgKind::Text;
    std::string text;
    std::vector<uint64_t> tids;  // for Files
    uint64_t batch = 0;
    bool delivered = false;
    std::string myReaction, theirReaction;  // emoji (UTF-8), empty = none
    bool reactionSent = true;               // false until the other device confirmed myReaction
    std::vector<std::string> pendingTo;     // devices that still have to get this message (contact's + my other ones)
    std::vector<std::string> mailedTo;      // ... of those, the ones it was left for in the server mailbox
    std::string from;                       // groups: who wrote it ("@account" key), empty = me / not a group
    bool read = false;                      // outgoing: the other person has seen it
    bool readSent = true;                   // incoming: false until we told the sender it was seen
    std::string replyTo, replyText;         // an answer to that message (its id, and the start of its text)
    int64_t edited = 0;                     // when it was last changed (0 = never)
    bool editPending = false;               // outgoing: the change hasn't reached the other side yet
    std::vector<std::string> mentions;      // groups: the people @named in it (account keys)
    bool forwarded = false;                 // passed on from another chat
    bool pinned = false;                    // pinned in its chat (for everyone in it)
    int64_t pinTs = 0;                      // when it was (un)pinned - the later change wins
    bool starred = false;                   // kept in "Starred messages" (only for me)
    std::string fromDev;                    // my own chat: which of my other devices wrote it (empty = this one)
    // a poll (the text then lists it too, for older versions): the question, the answers, one or several
    std::string pollQ;
    std::vector<std::string> pollOpts;
    bool pollMulti = false;
    struct Vote {
        std::vector<int> opts;
        int64_t ts = 0;
    };
    std::map<std::string, Vote> votes;  // who (a chat key: "@account", or me) -> their answers
    int64_t expires = 0;                // disappearing: removed after this (ms, this device's clock)
};

// Everything in a message, hashed (FNV-1a) - Save keeps a message's JSON while this stays the same. A field added to
// ChatMessage must be added here too (a test checks each one changes it; the size check below is a reminder).
uint64_t MessageFingerprint(const ChatMessage& m);

struct Conversation {
    std::string peer;
    std::vector<ChatMessage> messages;
    int unread = 0;
    std::vector<std::string> pendingDeletes;  // "delete for everyone" not yet confirmed by the other device
    bool readPending = false;                 // incoming messages whose read receipt wasn't sent yet
    bool mentioned = false;                   // an unread message @names me (until read)
    int ttl = 0;                              // disappearing messages: seconds (0 = off), the same for everyone in it
    int64_t ttlTs = 0;                        // (when it was set - the later change wins)
};

enum class TState : int {
    Hashing = 0,     // sender: computing SHA-256 before offering
    Offered,         // sender: offer sent / waiting for the device to come online
    Pending,         // receiver: waiting for the user to accept
    Queued,          // accepted, waiting for a free slot
    Active,
    Paused,
    Interrupted,     // connection lost; resumes automatically
    Verifying,       // hashing the received file / waiting for the receiver's verdict
    Completed,
    Failed,
    Rejected,
    Cancelled,
};
const char* TStateName(TState s);
bool TStateFinal(TState s);

struct Transfer {
    bool sync = false;  // folder sync between my own devices (taken without asking)
    bool ask = false;   // put in my own chat on another of my devices: offered here, saved only if I want it
    uint64_t tid = 0;
    uint64_t batch = 0;
    std::string batchName;
    int batchCount = 1;
    std::string peer;
    bool outgoing = false;
    std::string name;       // base name
    std::string rel;        // relative path ("Folder/sub/file.bin" or just name)
    std::string localPath;  // outgoing: source; incoming: final destination once complete
    std::string partPath;   // incoming: partial file
    int64_t size = 0;
    int64_t mtime = 0;
    std::string sha256;     // sender's hash (before)
    std::string recvSha;    // receiver's hash (after)
    TState state = TState::Hashing;
    bool pausedByPeer = false;
    bool waitWifi = false;  // sender: held until the phone is off mobile data (then it starts by itself)
    std::string error;
    int64_t created = 0, finished = 0;

    // runtime (not persisted)
    std::atomic<int64_t> done{0};
    std::atomic<int64_t> hashDone{0};
    std::atomic<bool> hashCancel{false};
    std::mutex io;           // guards fp / sendOffset / resync
    FILE* fp = nullptr;
    int64_t sendOffset = 0;
    bool resyncRequested = false;
    double speed = 0;        // bytes/s, smoothed
    int64_t lastDone = 0;
    int64_t lastTick = 0;
    int64_t lastMoved = 0;  // (an incoming one: when bytes last came - see the maintenance loop)
    bool wantResume = false;
};

struct HistoryEntry {
    uint64_t tid = 0;
    std::string peer;
    std::string peerName;
    bool outgoing = false;
    std::string name;
    std::string path;
    int64_t size = 0;
    std::string sha256;
    bool verified = false;
    int64_t ts = 0;
};

json ToJson(const Settings& s, bool withIdentity);
void FromJson(const json& j, Settings& s, bool withIdentity);
json ToJson(const KnownDevice& d);
KnownDevice DeviceFromJson(const json& j);
json ToJson(const ChatMessage& m);
ChatMessage MessageFromJson(const json& j);
void PollFromJson(const json& p, ChatMessage& m);  // {q, o: [...], m} (checked: sizes, at least 2 answers)
json ToJson(const Transfer& t);
void TransferFromJson(const json& j, Transfer& t);
json ToJson(const HistoryEntry& h);
HistoryEntry HistoryFromJson(const json& j);

bool SaveJsonFile(const std::string& path, const json& j);
bool LoadJsonFile(const std::string& path, json& j);
bool SaveFileAtomic(const std::string& path, const std::string& bytes);  // (a temporary file, then renamed)
bool LoadFileBytes(const std::string& path, std::string& bytes);

}  // namespace ls
