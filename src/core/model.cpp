#include "model.h"
#include <algorithm>

#include "crypto.h"
#include "platform.h"
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace ls {

std::string KnownDevice::Fingerprint() const {
    if (!pubKey.empty()) return KeyFingerprint(pubKey);
    std::string f;
    for (char c : id) {
        if (c == '-') continue;
        f += (char)toupper((unsigned char)c);
        if (f.size() == 4 || f.size() == 9) f += '-';
        if (f.size() >= 14) break;
    }
    return f;
}

const char* TStateName(TState s) {
    switch (s) {
        case TState::Hashing: return "Hashing";
        case TState::Offered: return "Waiting for accept";
        case TState::Pending: return "Incoming";
        case TState::Queued: return "Queued";
        case TState::Active: return "Transferring";
        case TState::Paused: return "Paused";
        case TState::Interrupted: return "Waiting for device";
        case TState::Verifying: return "Verifying";
        case TState::Completed: return "Done";
        case TState::Failed: return "Failed";
        case TState::Rejected: return "Declined";
        case TState::Cancelled: return "Cancelled";
    }
    return "?";
}

bool TStateFinal(TState s) {
    return s == TState::Completed || s == TState::Failed || s == TState::Rejected || s == TState::Cancelled;
}

template <class T>
static void Get(const json& j, const char* k, T& v) {
    auto it = j.find(k);
    if (it != j.end() && !it->is_null()) {
        try { v = it->get<T>(); } catch (...) {}
    }
}

json ToJson(const Settings& s, bool withIdentity) {
    json j = {
        {"displayName", s.displayName}, {"downloadDir", s.downloadDir}, {"tcpPort", s.tcpPort},
        {"discovery", s.discovery}, {"mdns", s.mdns}, {"broadcast", s.broadcast}, {"autoConnect", s.autoConnect}, {"autoAcceptTrusted", s.autoAcceptTrusted},
        {"autoAcceptAll", s.autoAcceptAll}, {"autoAcceptMaxMB", s.autoAcceptMaxMB}, {"photosSmaller", s.photosSmaller}, {"autoAcceptNotMetered", s.autoAcceptNotMetered}, {"autoResume", s.autoResume}, {"sendTyping", s.sendTyping}, {"chatSounds", s.chatSounds}, {"historyFromMine", s.historyFromMine}, {"bluetooth", s.bluetooth},
        {"btChannel", s.btChannel}, {"wanEnabled", s.wanEnabled}, {"wanServer", s.wanServer}, {"wanRoom", s.wanRoom},
        {"wanPassword", s.wanPassword}, {"wanNatPmp", s.wanNatPmp}, {"wanLocalPort", s.wanLocalPort},
        {"wanForwardedPort", s.wanForwardedPort}, {"speedLimitKBs", s.speedLimitKBs}, {"chunkKB", s.chunkKB},
        {"maxParallel", s.maxParallel}, {"notifySound", s.notifySound}, {"backgroundRun", s.backgroundRun}, {"shareLibrary", s.shareLibrary}, {"shareOnMobileData", s.shareOnMobileData}, {"groupsViaServer", s.groupsViaServer}, {"sharedDir", s.sharedDir}, {"closeToTray", s.closeToTray}, {"keepHistory", s.keepHistory},
        {"layout", (int)s.layout}, {"uiScale", s.uiScale}, {"textZoom", s.textZoom}, {"theme", s.theme}, {"themeV", 1}, {"lastBrowseDir", s.lastBrowseDir},
        {"browserGrid", s.browserGrid}, {"emojiRecent", s.emojiRecent}, {"language", s.language}, {"emojiTone", s.emojiTone}, {"browserPicturesOnly", s.browserPicturesOnly}, {"browserSort", s.browserSort},
        {"browserTile", s.browserTile}, {"callEchoCancel", s.callEchoCancel}, {"callNoiseSuppress", s.callNoiseSuppress},
        {"callAutoGain", s.callAutoGain}, {"callBitrate", s.callBitrate}, {"callMicBoost", s.callMicBoost}, {"wanRelay", s.wanRelay}, {"callVideoRes", s.callVideoRes}, {"callVideoFps", s.callVideoFps}, {"callVideoAdaptive", s.callVideoAdaptive}, {"callVideoFpsFirst", s.callVideoFpsFirst}, {"callFullPreview", s.callFullPreview}, {"fullscreenBorderless", s.fullscreenBorderless}, {"playerLoop", s.playerLoop}, {"autoplayMovies", s.playerAutoplay}, {"playerAutoNext", s.playerAutoNext}, {"playerPip", s.playerPip}, {"welcomed", s.welcomed}, {"subtitleScale", s.subtitleScale}, {"playerHideUi", s.playerHideUi}, {"playerOrientByAspect", s.playerOrientByAspect}, {"movieFolders", s.movieFolders}, {"galleryFolders", s.galleryFolders}, {"archiveFolders", s.archiveFolders},
        {"torrentDir", s.torrentDir}, {"torrentDown", s.torrentDown}, {"torrentUp", s.torrentUp}, {"torrentPort", s.torrentPort},
        {"torrentSeed", s.torrentSeed}, {"torrentRemote", s.torrentRemote}, {"galleryVideos", s.galleryVideos}, {"mutedChats", s.mutedChats}, {"syncOwn", s.syncOwn}, {"folderSyncs", [&] {
                      json a = json::array();
                      for (auto& f : s.folderSyncs) a.push_back({{"id", f.id}, {"path", f.path}, {"to", f.to}, {"on", f.on}});
                      return a;
                  }()}, {"clipShare", s.clipShare}, {"lockHash", s.lockHash}, {"lockSalt", s.lockSalt}, {"histPub", s.histPub}, {"histWrap", s.histWrap}, {"lockLen", s.lockLen}, {"lockAfter", s.lockAfter}, {"lockBio", s.lockBio}, {"updateCheck", s.updateCheck}, {"updateLast", s.updateLast}, {"updateSeen", s.updateSeen}, {"prefsVer", s.prefsVer}, {"watchAllowSave", s.watchAllowSave},
        {"videoBrightness", s.videoBrightness}, {"videoContrast", s.videoContrast}, {"videoSaturation", s.videoSaturation}, {"videoGamma", s.videoGamma},
        {"videoTemperature", s.videoTemperature}, {"videoTint", s.videoTint}, {"callCamera", s.callCamera}, {"virtualCamera", s.virtualCamera}, {"callVideoH264Only", s.callVideoH264Only}, {"callRealtime", s.callRealtime}, {"callInputDevice", s.callInputDevice},
        {"callOutputDevice", s.callOutputDevice}, {"avatarHash", s.avatarHash}, {"profileVer", s.profileVer},
        {"accountVer", s.accountVer}, {"accountSig", s.accountSig},
    };
    json ad = json::array();
    for (auto& d : s.accountDevices) ad.push_back({{"id", d.id}, {"pub", d.pub}});
    j["accountDevices"] = ad;
    j["accountRemoved"] = s.accountRemoved;
    j["accountBackedUp"] = s.accountBackedUp;
    j["wanHidden"] = s.wanHidden;
    j["wanFromInvite"] = s.wanFromInvite;
    json wl = json::array();
    for (auto& l : s.wanLinks) wl.push_back({{"k", l.secret}, {"n", l.label}, {"ts", l.created}, {"m", l.mine}, {"r", l.room}});
    j["wanLinks"] = wl;
    json wr = json::array();
    for (auto& r : s.wanInviteRooms) wr.push_back({{"k", r.secret}, {"n", r.label}, {"ts", r.created}});
    j["wanInviteRooms"] = wr;
    if (withIdentity) {
        j["deviceId"] = s.deviceId;
        j["identitySecret"] = s.identitySecret;
        j["accountSecret"] = s.accountSecret;
    }
    return j;
}

void FromJson(const json& j, Settings& s, bool withIdentity) {
    if (!j.is_object()) return;
    if (withIdentity) {
        Get(j, "deviceId", s.deviceId);
        Get(j, "identitySecret", s.identitySecret);
        Get(j, "accountSecret", s.accountSecret);
    }
    Get(j, "displayName", s.displayName);
    Get(j, "downloadDir", s.downloadDir);
    Get(j, "tcpPort", s.tcpPort);
    Get(j, "discovery", s.discovery);
    Get(j, "mdns", s.mdns);
    Get(j, "broadcast", s.broadcast);
    Get(j, "autoConnect", s.autoConnect);
    Get(j, "autoAcceptTrusted", s.autoAcceptTrusted);
    Get(j, "autoAcceptAll", s.autoAcceptAll);
    Get(j, "autoAcceptMaxMB", s.autoAcceptMaxMB);
    Get(j, "photosSmaller", s.photosSmaller);
    Get(j, "autoAcceptNotMetered", s.autoAcceptNotMetered);
    Get(j, "autoResume", s.autoResume);
    Get(j, "sendTyping", s.sendTyping);
    Get(j, "chatSounds", s.chatSounds);
    Get(j, "historyFromMine", s.historyFromMine);
    Get(j, "bluetooth", s.bluetooth);
    Get(j, "btChannel", s.btChannel);
    Get(j, "wanEnabled", s.wanEnabled);
    Get(j, "wanServer", s.wanServer);
    Get(j, "wanRoom", s.wanRoom);
    Get(j, "wanPassword", s.wanPassword);
    Get(j, "wanNatPmp", s.wanNatPmp);
    Get(j, "wanLocalPort", s.wanLocalPort);
    Get(j, "wanForwardedPort", s.wanForwardedPort);
    Get(j, "wanHidden", s.wanHidden);
    Get(j, "wanFromInvite", s.wanFromInvite);
    if (j.contains("wanLinks") && j["wanLinks"].is_array()) {
        s.wanLinks.clear();
        for (auto& l : j["wanLinks"]) {
            WanLink w;
            Get(l, "k", w.secret);
            Get(l, "n", w.label);
            Get(l, "ts", w.created);
            w.mine = !s.wanFromInvite;  // (1.2.5/1.2.6 didn't say)
            Get(l, "m", w.mine);
            Get(l, "r", w.room);
            if (w.secret.size() == 64) s.wanLinks.push_back(w);
        }
    }
    if (j.contains("wanInviteRooms") && j["wanInviteRooms"].is_array()) {
        s.wanInviteRooms.clear();
        for (auto& l : j["wanInviteRooms"]) {
            WanLink w;
            Get(l, "k", w.secret);
            Get(l, "n", w.label);
            Get(l, "ts", w.created);
            if (w.secret.size() == 64) s.wanInviteRooms.push_back(w);
        }
    }
    Get(j, "speedLimitKBs", s.speedLimitKBs);
    Get(j, "chunkKB", s.chunkKB);
    Get(j, "maxParallel", s.maxParallel);
    Get(j, "shareLibrary", s.shareLibrary);
    Get(j, "shareOnMobileData", s.shareOnMobileData);
    Get(j, "groupsViaServer", s.groupsViaServer);
    Get(j, "sharedDir", s.sharedDir);
    Get(j, "backgroundRun", s.backgroundRun);
    Get(j, "closeToTray", s.closeToTray);
    Get(j, "notifySound", s.notifySound);
    Get(j, "keepHistory", s.keepHistory);
    int layout = (int)s.layout;
    Get(j, "layout", layout);
    s.layout = (UiLayout)(layout < 0 || layout > 2 ? 0 : layout);
    Get(j, "uiScale", s.uiScale);
    Get(j, "textZoom", s.textZoom);
    if (!(s.textZoom >= 0.5f && s.textZoom <= 3.0f)) s.textZoom = 1.0f;
    Get(j, "theme", s.theme);
    int themeV = 0;  // (before 1.6.9 dark was the default and saved like a choice: once, it becomes Moonlight)
    Get(j, "themeV", themeV);
    if (themeV < 1 && s.theme == 0 && j.contains("theme")) s.theme = 4;
    Get(j, "lastBrowseDir", s.lastBrowseDir);
    Get(j, "browserGrid", s.browserGrid);
    Get(j, "emojiRecent", s.emojiRecent);
    Get(j, "language", s.language);
    Get(j, "avatarHash", s.avatarHash);
    Get(j, "accountVer", s.accountVer);
    Get(j, "accountSig", s.accountSig);
    Get(j, "accountRemoved", s.accountRemoved);
    Get(j, "accountBackedUp", s.accountBackedUp);
    if (j.contains("accountDevices") && j["accountDevices"].is_array()) {
        s.accountDevices.clear();
        for (auto& d : j["accountDevices"]) {
            AccountDevice ad;
            Get(d, "id", ad.id);
            Get(d, "pub", ad.pub);
            if (!ad.id.empty() && !ad.pub.empty()) s.accountDevices.push_back(ad);
        }
    }
    Get(j, "profileVer", s.profileVer);
    Get(j, "emojiTone", s.emojiTone);
    if (s.emojiTone < 0 || s.emojiTone > 5) s.emojiTone = 0;
    Get(j, "browserPicturesOnly", s.browserPicturesOnly);
    Get(j, "browserSort", s.browserSort);
    Get(j, "browserTile", s.browserTile);
    Get(j, "callEchoCancel", s.callEchoCancel);
    Get(j, "callNoiseSuppress", s.callNoiseSuppress);
    Get(j, "callAutoGain", s.callAutoGain);
    Get(j, "callBitrate", s.callBitrate);
    Get(j, "callMicBoost", s.callMicBoost);
    Get(j, "wanRelay", s.wanRelay);
    Get(j, "callVideoRes", s.callVideoRes);
    Get(j, "callVideoFps", s.callVideoFps);
    Get(j, "callFullPreview", s.callFullPreview);
    Get(j, "fullscreenBorderless", s.fullscreenBorderless);
    Get(j, "playerLoop", s.playerLoop);
    Get(j, "autoplayMovies", s.playerAutoplay);
    Get(j, "playerAutoNext", s.playerAutoNext);
    Get(j, "playerPip", s.playerPip);
    Get(j, "welcomed", s.welcomed);
    Get(j, "subtitleScale", s.subtitleScale);
    s.subtitleScale = std::clamp(s.subtitleScale, 0.5f, 2.5f);
    Get(j, "playerHideUi", s.playerHideUi);
    Get(j, "playerOrientByAspect", s.playerOrientByAspect);
    Get(j, "galleryVideos", s.galleryVideos);
    Get(j, "torrentDir", s.torrentDir);
    Get(j, "torrentDown", s.torrentDown);
    Get(j, "torrentUp", s.torrentUp);
    Get(j, "torrentPort", s.torrentPort);
    Get(j, "torrentSeed", s.torrentSeed);
    Get(j, "torrentRemote", s.torrentRemote);
    if (j.contains("archiveFolders") && j["archiveFolders"].is_array()) {
        s.archiveFolders.clear();
        for (auto& f : j["archiveFolders"])
            if (f.is_string() && s.archiveFolders.size() < 100) s.archiveFolders.push_back(f.get<std::string>());
    }
    if (j.contains("galleryFolders") && j["galleryFolders"].is_array()) {
        s.galleryFolders.clear();
        for (auto& f : j["galleryFolders"])
            if (f.is_string() && s.galleryFolders.size() < 100) s.galleryFolders.push_back(f.get<std::string>());
    }
    if (j.contains("movieFolders") && j["movieFolders"].is_array()) {
        s.movieFolders.clear();
        for (auto& f : j["movieFolders"])
            if (f.is_string() && s.movieFolders.size() < 100) s.movieFolders.push_back(f.get<std::string>());
    }
    if (j.contains("mutedChats") && j["mutedChats"].is_object()) {
        s.mutedChats.clear();
        for (auto& [k, v] : j["mutedChats"].items())
            if (v.is_number_integer() && s.mutedChats.size() < 1000) s.mutedChats[k] = v.get<int64_t>();
    }
    Get(j, "syncOwn", s.syncOwn);
    Get(j, "clipShare", s.clipShare);
    if (j.contains("folderSyncs") && j["folderSyncs"].is_array()) {
        s.folderSyncs.clear();
        for (auto& f : j["folderSyncs"])
            if (f.is_object() && s.folderSyncs.size() < 32)
                s.folderSyncs.push_back({f.value("id", ""), f.value("path", ""), f.value("to", ""), f.value("on", true)});
    }
    Get(j, "lockHash", s.lockHash);
    Get(j, "lockSalt", s.lockSalt);
    Get(j, "histPub", s.histPub);
    Get(j, "histWrap", s.histWrap);
    Get(j, "lockLen", s.lockLen);
    Get(j, "lockAfter", s.lockAfter);
    Get(j, "lockBio", s.lockBio);
    Get(j, "updateCheck", s.updateCheck);
    Get(j, "updateLast", s.updateLast);
    Get(j, "updateSeen", s.updateSeen);
    Get(j, "prefsVer", s.prefsVer);
    Get(j, "watchAllowSave", s.watchAllowSave);
    Get(j, "videoBrightness", s.videoBrightness);
    Get(j, "videoContrast", s.videoContrast);
    Get(j, "videoSaturation", s.videoSaturation);
    Get(j, "videoGamma", s.videoGamma);
    Get(j, "videoTemperature", s.videoTemperature);
    Get(j, "videoTint", s.videoTint);
    Get(j, "callVideoAdaptive", s.callVideoAdaptive);
    Get(j, "callVideoFpsFirst", s.callVideoFpsFirst);
    Get(j, "callCamera", s.callCamera);
    Get(j, "virtualCamera", s.virtualCamera);
    Get(j, "callVideoH264Only", s.callVideoH264Only);
    Get(j, "callRealtime", s.callRealtime);
    s.callVideoRes = std::clamp(s.callVideoRes, 0, 6);
    s.callVideoFps = std::clamp(s.callVideoFps, 10, 120);
    if (s.callMicBoost < 0 || s.callMicBoost > 30) s.callMicBoost = 0;
    Get(j, "callInputDevice", s.callInputDevice);
    Get(j, "callOutputDevice", s.callOutputDevice);
    if (s.callBitrate == 24000) s.callBitrate = 48000;  // old default (16 kHz era) -> new fullband default
    if (s.callBitrate < 8000 || s.callBitrate > 128000) s.callBitrate = 48000;
    if (s.browserSort < 0 || s.browserSort > 2) s.browserSort = 0;
    if (s.browserTile < 64 || s.browserTile > 400) s.browserTile = 130;
    if (s.chunkKB < 16) s.chunkKB = 16;
    if (s.chunkKB > 4096) s.chunkKB = 4096;
    if (s.maxParallel < 1) s.maxParallel = 1;
    if (s.maxParallel > 8) s.maxParallel = 8;
}

json ToJson(const KnownDevice& d) {
    return {{"id", d.id}, {"name", d.name}, {"customName", d.customName}, {"user", d.user}, {"host", d.host},
            {"platform", d.platform}, {"macs", d.macs}, {"lastIp", d.lastIp}, {"lastPort", d.lastPort},
            {"btAddr", d.btAddr}, {"firstSeen", d.firstSeen}, {"lastSeen", d.lastSeen}, {"trusted", d.trusted},
            {"blocked", d.blocked}, {"notes", d.notes}, {"pubKey", d.pubKey}, {"verified", d.verified},
            {"pendingKey", d.pendingKey}, {"avatarHash", d.avatarHash}, {"profileVer", d.profileVer}, {"accountPub", d.accountPub}, {"viaGroup", d.viaGroup},
            {"notSame", d.notSame}};
}

KnownDevice DeviceFromJson(const json& j) {
    KnownDevice d;
    Get(j, "id", d.id);
    Get(j, "name", d.name);
    Get(j, "customName", d.customName);
    Get(j, "user", d.user);
    Get(j, "host", d.host);
    Get(j, "platform", d.platform);
    Get(j, "macs", d.macs);
    Get(j, "lastIp", d.lastIp);
    Get(j, "lastPort", d.lastPort);
    Get(j, "btAddr", d.btAddr);
    Get(j, "firstSeen", d.firstSeen);
    Get(j, "lastSeen", d.lastSeen);
    Get(j, "trusted", d.trusted);
    Get(j, "blocked", d.blocked);
    Get(j, "notes", d.notes);
    Get(j, "pubKey", d.pubKey);
    Get(j, "verified", d.verified);
    Get(j, "pendingKey", d.pendingKey);
    Get(j, "avatarHash", d.avatarHash);
    Get(j, "profileVer", d.profileVer);
    Get(j, "accountPub", d.accountPub);
    Get(j, "viaGroup", d.viaGroup);
    Get(j, "notSame", d.notSame);
    return d;
}

json ToJson(const ChatMessage& m) {
    json j = {{"mid", m.mid}, {"out", m.outgoing}, {"ts", m.ts}, {"kind", (int)m.kind}, {"text", m.text},
              {"tids", m.tids}, {"batch", m.batch}, {"delivered", m.delivered}};
    if (!m.myReaction.empty() || !m.reactionSent) j["myReact"] = m.myReaction;
    if (!m.reactionSent) j["reactPending"] = true;
    if (!m.theirReaction.empty()) j["theirReact"] = m.theirReaction;
    if (!m.pendingTo.empty()) j["pend"] = m.pendingTo;
    if (!m.mailedTo.empty()) j["mailed"] = m.mailedTo;
    if (!m.from.empty()) j["from"] = m.from;
    if (m.read) j["read"] = true;
    if (!m.readSent) j["readPending"] = true;
    if (!m.mentions.empty()) j["men"] = m.mentions;
    if (m.forwarded) j["fwd"] = true;
    if (!m.fromDev.empty()) j["fdev"] = m.fromDev;
    if (m.pinTs) {
        j["pin"] = m.pinned;
        j["pinTs"] = m.pinTs;
    }
    if (m.starred) j["star"] = true;
    if (m.expires) j["exp"] = m.expires;
    if (!m.pollQ.empty()) {
        j["poll"] = {{"q", m.pollQ}, {"o", m.pollOpts}, {"m", m.pollMulti}};
        json v = json::object();
        for (auto& [who, x] : m.votes) v[who] = {{"o", x.opts}, {"ts", x.ts}};
        j["votes"] = v;
    }
    if (!m.replyTo.empty()) {
        j["re"] = m.replyTo;
        j["ret"] = m.replyText;
    }
    if (m.edited) j["edited"] = m.edited;
    if (m.editPending) j["editPending"] = true;
    return j;
}

void PollFromJson(const json& p, ChatMessage& m) {
    if (!p.is_object()) return;
    std::string q = p.value("q", "");
    std::vector<std::string> o;
    for (auto& x : p.value("o", json::array()))
        if (x.is_string() && o.size() < 12) o.push_back(x.get<std::string>().substr(0, 200));
    if (q.empty() || o.size() < 2) return;
    m.pollQ = q.substr(0, 500);
    m.pollOpts = o;
    m.pollMulti = p.value("m", false);
}

ChatMessage MessageFromJson(const json& j) {
    ChatMessage m;
    Get(j, "mid", m.mid);
    Get(j, "out", m.outgoing);
    Get(j, "ts", m.ts);
    int k = 0;
    Get(j, "kind", k);
    m.kind = (MsgKind)k;
    Get(j, "text", m.text);
    Get(j, "tids", m.tids);
    Get(j, "batch", m.batch);
    Get(j, "delivered", m.delivered);
    Get(j, "myReact", m.myReaction);
    Get(j, "theirReact", m.theirReaction);
    bool pending = false;
    Get(j, "reactPending", pending);
    m.reactionSent = !pending;
    Get(j, "pend", m.pendingTo);
    Get(j, "mailed", m.mailedTo);
    Get(j, "from", m.from);
    Get(j, "read", m.read);
    bool rp = false;
    Get(j, "readPending", rp);
    m.readSent = !rp;
    Get(j, "re", m.replyTo);
    Get(j, "fwd", m.forwarded);
    Get(j, "fdev", m.fromDev);
    Get(j, "pin", m.pinned);
    Get(j, "pinTs", m.pinTs);
    Get(j, "star", m.starred);
    Get(j, "exp", m.expires);
    if (j.contains("poll")) PollFromJson(j["poll"], m);
    if (j.contains("votes") && j["votes"].is_object())
        for (auto& [who, x] : j["votes"].items()) {
            if (!x.is_object() || m.votes.size() > 2000) continue;
            ChatMessage::Vote v;
            v.ts = x.value("ts", (int64_t)0);
            for (auto& o : x.value("o", json::array()))
                if (o.is_number_integer()) v.opts.push_back(o.get<int>());
            m.votes[who] = v;
        }
    for (auto& x : j.value("men", json::array()))
        if (x.is_string() && m.mentions.size() < 64) m.mentions.push_back(x.get<std::string>());
    Get(j, "ret", m.replyText);
    Get(j, "edited", m.edited);
    Get(j, "editPending", m.editPending);
    return m;
}

json ToJson(const Transfer& t) {
    return {{"tid", t.tid}, {"sync", t.sync}, {"ask", t.ask}, {"batch", t.batch}, {"batchName", t.batchName}, {"batchCount", t.batchCount},
            {"peer", t.peer}, {"out", t.outgoing}, {"name", t.name}, {"rel", t.rel}, {"localPath", t.localPath},
            {"partPath", t.partPath}, {"size", t.size}, {"mtime", t.mtime}, {"sha256", t.sha256},
            {"recvSha", t.recvSha}, {"state", (int)t.state}, {"pausedByPeer", t.pausedByPeer}, {"waitWifi", t.waitWifi},
            {"error", t.error}, {"created", t.created}, {"finished", t.finished}, {"done", t.done.load()}};
}

void TransferFromJson(const json& j, Transfer& t) {
    Get(j, "tid", t.tid);
    Get(j, "batch", t.batch);
    Get(j, "batchName", t.batchName);
    Get(j, "sync", t.sync);
    Get(j, "ask", t.ask);
    Get(j, "batchCount", t.batchCount);
    Get(j, "peer", t.peer);
    Get(j, "out", t.outgoing);
    Get(j, "name", t.name);
    Get(j, "rel", t.rel);
    Get(j, "localPath", t.localPath);
    Get(j, "partPath", t.partPath);
    Get(j, "size", t.size);
    Get(j, "mtime", t.mtime);
    Get(j, "sha256", t.sha256);
    Get(j, "recvSha", t.recvSha);
    int st = 0;
    Get(j, "state", st);
    t.state = (TState)st;
    Get(j, "pausedByPeer", t.pausedByPeer);
    Get(j, "waitWifi", t.waitWifi);
    Get(j, "error", t.error);
    Get(j, "created", t.created);
    Get(j, "finished", t.finished);
    int64_t done = 0;
    Get(j, "done", done);
    t.done = done;
}

json ToJson(const HistoryEntry& h) {
    return {{"tid", h.tid}, {"peer", h.peer}, {"peerName", h.peerName}, {"out", h.outgoing}, {"name", h.name},
            {"path", h.path}, {"size", h.size}, {"sha256", h.sha256}, {"verified", h.verified}, {"ts", h.ts}};
}

HistoryEntry HistoryFromJson(const json& j) {
    HistoryEntry h;
    Get(j, "tid", h.tid);
    Get(j, "peer", h.peer);
    Get(j, "peerName", h.peerName);
    Get(j, "out", h.outgoing);
    Get(j, "name", h.name);
    Get(j, "path", h.path);
    Get(j, "size", h.size);
    Get(j, "sha256", h.sha256);
    Get(j, "verified", h.verified);
    Get(j, "ts", h.ts);
    return h;
}

bool SaveJsonFile(const std::string& path, const json& j) {
    return SaveFileAtomic(path, j.dump(1, '\t', false, json::error_handler_t::replace));
}

bool SaveFileAtomic(const std::string& path, const std::string& s) {
    std::string tmp = path + ".tmp";
    FILE* f = OpenFile(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
    // on the disk before the rename: otherwise a phone killed (or switched off) right after can be left with an empty
    // file under the real name - for settings.json that was a new identity, and every other device saw a new one
    ok = fflush(f) == 0 && ok;
#ifdef _WIN32
    ok = _commit(_fileno(f)) == 0 && ok;
#else
    ok = fsync(fileno(f)) == 0 && ok;
#endif
    ok = (fclose(f) == 0) && ok;
    if (!ok) { RemoveFile(tmp); return false; }
    if (RenameFile(tmp, path)) return true;
    RemoveFile(path);  // some runtimes refuse to overwrite on Windows
    return RenameFile(tmp, path);
}

bool LoadFileBytes(const std::string& path, std::string& s) {
    FILE* f = OpenFile(path, "rb");
    if (!f) return false;
    s.clear();
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    fclose(f);
    return true;
}

bool LoadJsonFile(const std::string& path, json& j) {
    std::string s;
    if (!LoadFileBytes(path, s)) return false;
    j = json::parse(s, nullptr, false);
    return !j.is_discarded();
}

}  // namespace ls

namespace ls {
namespace {
struct Fnv {
    uint64_t h = 1469598103934665603ULL;
    void Bytes(const void* p, size_t n) {
        auto* b = (const unsigned char*)p;
        for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ULL;
    }
    template <class T>
    void Pod(T v) {
        Bytes(&v, sizeof(v));
    }
    void Str(const std::string& s) {
        Pod((uint64_t)s.size());  // (the length first: "ab"+"c" isn't "a"+"bc")
        Bytes(s.data(), s.size());
    }
    void Strs(const std::vector<std::string>& v) {
        Pod((uint64_t)v.size());
        for (auto& s : v) Str(s);
    }
};
}  // namespace

uint64_t MessageFingerprint(const ChatMessage& m) {
    Fnv f;
    f.Str(m.mid);
    f.Pod(m.outgoing);
    f.Pod(m.ts);
    f.Pod((int)m.kind);
    f.Str(m.text);
    f.Pod((uint64_t)m.tids.size());
    for (auto t : m.tids) f.Pod(t);
    f.Pod(m.batch);
    f.Pod(m.delivered);
    f.Str(m.myReaction);
    f.Str(m.theirReaction);
    f.Pod(m.reactionSent);
    f.Strs(m.pendingTo);
    f.Strs(m.mailedTo);
    f.Str(m.from);
    f.Pod(m.read);
    f.Pod(m.readSent);
    f.Str(m.replyTo);
    f.Str(m.replyText);
    f.Pod(m.edited);
    f.Pod(m.editPending);
    f.Strs(m.mentions);
    f.Pod(m.forwarded);
    f.Pod(m.pinned);
    f.Pod(m.pinTs);
    f.Pod(m.starred);
    f.Str(m.fromDev);
    f.Str(m.pollQ);
    f.Strs(m.pollOpts);
    f.Pod(m.pollMulti);
    f.Pod((uint64_t)m.votes.size());
    for (auto& [who, v] : m.votes) {
        f.Str(who);
        f.Pod((uint64_t)v.opts.size());
        for (int o : v.opts) f.Pod(o);
        f.Pod(v.ts);
    }
    f.Pod(m.expires);
    return f.h;
}
#if defined(__GLIBCXX__) && UINTPTR_MAX == 0xffffffffffffffffULL
// a reminder: ChatMessage changed - its new field goes into MessageFingerprint (and the test), then this size
static_assert(sizeof(ChatMessage) == 568, "ChatMessage changed: add the new field to MessageFingerprint, then update this size");
#endif
}  // namespace ls
