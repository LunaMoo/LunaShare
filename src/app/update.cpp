// Is there a newer LunaShare? Once a day (an option) the latest release on GitHub is looked up; a newer one is shown
// once, with what's new. "Update now" downloads this platform's file, checks it against the SHA-256 GitHub gives for it
// and puts it in place: on a computer the files next to the program are swapped (the old ones renamed, deleted at the
// next start) and the app starts again; on Android the system's installer takes the .apk. Nothing happens by itself;
// where it can't be done (a folder the app may not write to) the button opens the download page instead.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <cerrno>
#include <unistd.h>
extern char** environ;
#endif

#include <SDL.h>

#include "archives.h"
#include "bluetooth.h"
#include "hash.h"
#include "i18n.h"
#include "imgui.h"
#include "platform.h"
#include "ui.h"
#include "ui_widgets.h"

using namespace ls;
using json = nlohmann::json;

static const char* kLatestUrl = "https://api.github.com/repos/LunaMoo/LunaShare/releases/latest";
static const char* kReleasesUrl = "https://github.com/LunaMoo/LunaShare/releases";

namespace {
std::mutex g_m;
bool g_busy = false, g_done = false, g_ok = false;
std::string g_tag, g_url, g_notes;
std::thread g_th;
struct Asset {
    std::string name, url, sha;  // sha: hex, from GitHub's "sha256:..." digest
    int64_t size = 0;
};
Asset g_asset;  // (this platform's file of the release found)

// installing: one at a time, on a thread of its own
enum class Inst { Idle, Downloading, Installing, Ready, Failed };
std::atomic<Inst> g_inst{Inst::Idle};
std::atomic<int64_t> g_got{0}, g_total{0};
std::string g_err;  // (g_m)
std::thread g_instTh;
std::string g_restartExe;  // (set once it's in place: main starts it as it ends)
}  // namespace
namespace fs = std::filesystem;

// the file of a release for what this runs on (none: no update in place - the download page)
static const char* AssetSuffix() {
#if defined(__ANDROID__)
    return "-android.apk";
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "-windows-x64.zip";
#elif defined(__linux__) && defined(__x86_64__)
    return "-linux-x64.zip";
#else
    return nullptr;
#endif
}

static bool HttpsGet(const std::string& url, std::string& body) {
    if (Bridge().httpsGet) return Bridge().httpsGet(url, body);
#ifdef _WIN32
    // https://host/path
    std::string rest = url.substr(8);
    size_t slash = rest.find('/');
    std::wstring host(rest.begin(), rest.begin() + (long)slash), path(rest.begin() + (long)slash, rest.end());
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"LunaShare", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) s = WinHttpOpen(L"LunaShare", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 10000, 10000, 15000, 15000);
    HINTERNET c = WinHttpConnect(s, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, len = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX);
        if (code == 200) {
            ok = true;
            for (;;) {
                DWORD avail = 0, got = 0;
                if (!WinHttpQueryDataAvailable(r, &avail) || avail == 0) break;
                std::string buf(avail, '\0');
                if (!WinHttpReadData(r, buf.data(), avail, &got) || got == 0) break;
                body.append(buf.data(), got);
                if (body.size() > (1u << 20)) break;
            }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
#elif defined(__ANDROID__)
    return false;
#else
    // Linux / macOS: curl is nearly always there
    std::string cmd = "curl -fsSL --max-time 20 -H 'User-Agent: LunaShare' -H 'Accept: application/vnd.github+json' '" + url + "' 2>/dev/null";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return false;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), p)) > 0 && body.size() < (1u << 20)) body.append(buf, n);
    return pclose(p) == 0 && !body.empty();
#endif
}

// the release notes are Markdown, wrapped by hand: plain text with the wrapped lines joined again
static std::string PlainNotes(const std::string& md) {
    std::string out, line;
    auto flush = [&](std::string l) {
        size_t a = l.find_first_not_of(" \t");
        bool cont = a != std::string::npos && !out.empty() && out.back() != '\n' && l.compare(a, 2, "- ") != 0 && l[a] != '#' &&
                    l.compare(a, 2, "* ") != 0;
        if (a == std::string::npos) {  // an empty line
            if (!out.empty() && out.back() != '\n') out += '\n';
            out += '\n';
            return;
        }
        if (cont) {
            out += ' ';
            out += l.substr(a);
        } else {
            if (!out.empty() && out.back() != '\n') out += '\n';
            if (l[a] == '#') l = l.substr(l.find_first_not_of("# ", a));
            out += l;
        }
    };
    for (size_t i = 0; i <= md.size(); i++) {
        char c = i < md.size() ? md[i] : '\n';
        if (c == '\r') continue;
        if (c == '\n') {
            flush(line);
            line.clear();
        } else {
            line += c;
        }
    }
    std::string r;  // (no ** or `)
    for (size_t i = 0; i < out.size(); i++) {
        if (out[i] == '`') continue;
        if (out[i] == '*' && i + 1 < out.size() && out[i + 1] == '*') {
            i++;
            continue;
        }
        r += out[i];
    }
    while (!r.empty() && (r.back() == '\n' || r.back() == ' ')) r.pop_back();
    size_t s = r.find_first_not_of("\n ");
    return s == std::string::npos ? std::string() : r.substr(s);
}

// "v1.5.10" -> {1, 5, 10}; a newer one has a bigger number at the first place they differ
static std::vector<int> VersionParts(const std::string& v) {
    std::vector<int> r;
    int cur = -1;
    for (char c : v) {
        if (c >= '0' && c <= '9') cur = (cur < 0 ? 0 : cur * 10) + (c - '0');
        else if (c == '.') {
            r.push_back(std::max(cur, 0));
            cur = -1;
        } else if (c == '-' || c == '+') {
            break;
        }
    }
    if (cur >= 0) r.push_back(cur);
    return r;
}

bool UpdateIsNewer(const std::string& tag, const std::string& mine) {
    auto a = VersionParts(tag), b = VersionParts(mine);
    for (size_t i = 0; i < std::max(a.size(), b.size()); i++) {
        int x = i < a.size() ? a[i] : 0, y = i < b.size() ? b[i] : 0;
        if (x != y) return x > y;
    }
    return false;
}

// this platform's file in a release's JSON (with the SHA-256 GitHub keeps for it)
static bool j_assets(const std::string& body, Asset& out) {
    json j = json::parse(body, nullptr, false);
    if (!j.is_object() || !j.contains("assets") || !j["assets"].is_array()) return false;
    std::string suf = AssetSuffix();
    for (auto& a : j["assets"]) {
        std::string name = a.value("name", "");
        if (name.size() < suf.size() || name.compare(name.size() - suf.size(), suf.size(), suf) != 0) continue;
        std::string d = a.value("digest", "");
        if (d.rfind("sha256:", 0) != 0) return false;  // (nothing to check it against: not installed blind)
        out.name = name;
        out.url = a.value("browser_download_url", "");
        out.sha = d.substr(7);
        out.size = a.value("size", (int64_t)0);
        return !out.url.empty();
    }
    return false;
}


// ---------------------------------------------------------------- installing

static std::string ExeFile() {
#ifdef _WIN32
    std::wstring buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
    if (!n || n >= buf.size()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, buf.c_str(), (int)n, nullptr, 0, nullptr, nullptr);
    std::string r((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, buf.c_str(), (int)n, r.data(), len, nullptr, nullptr);
    return r;
#elif defined(__ANDROID__)
    return {};
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : p.string();
#endif
}

// can the app change the files next to itself? (not in Program Files or /usr/bin: then the download page)
static bool CanUpdateInPlace() {
    if (!AssetSuffix()) return false;
#ifdef __ANDROID__
    return (bool)Bridge().downloadFile && (bool)Bridge().installPackage;
#else
    std::string exe = ExeFile();
    if (exe.empty()) return false;
    std::string t = JoinPath(DirName(exe), ".lunashare-write-test");
    FILE* f = OpenFile(t, "wb");
    if (!f) return false;
    fclose(f);
    RemoveFile(t);
    return true;
#endif
}

// a URL saved to a file (redirects followed); blocks - the caller watches the file grow
static bool DownloadTo(const std::string& url, const std::string& path) {
    if (Bridge().downloadFile) return Bridge().downloadFile(url, path);
#ifdef _WIN32
    std::string rest = url.substr(8);
    size_t slash = rest.find('/');
    std::wstring host(rest.begin(), rest.begin() + (long)slash), wpath(rest.begin() + (long)slash, rest.end());
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"LunaShare", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) s = WinHttpOpen(L"LunaShare", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 15000, 15000, 30000, 30000);
    HINTERNET c = WinHttpConnect(s, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", wpath.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    FILE* f = nullptr;
    if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, len = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX);
        if (code == 200 && (f = OpenFile(path, "wb"))) {
            ok = true;
            std::vector<char> buf(1 << 16);
            for (;;) {
                DWORD got = 0;
                if (!WinHttpReadData(r, buf.data(), (DWORD)buf.size(), &got)) {
                    ok = false;
                    break;
                }
                if (got == 0) break;
                if (fwrite(buf.data(), 1, got, f) != got) {
                    ok = false;
                    break;
                }
            }
            fclose(f);
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
#elif defined(__ANDROID__)
    return false;
#else
    pid_t pid;
    std::string ua = "User-Agent: LunaShare";
    const char* argv[] = {"curl", "-fsSL", "--max-time", "1800", "-H", ua.c_str(), "-o", path.c_str(), url.c_str(), nullptr};
    if (posix_spawnp(&pid, "curl", nullptr, nullptr, (char* const*)argv, environ) != 0) return false;
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
#endif
}

static void InstFail(const std::string& why) {
    {
        std::lock_guard<std::mutex> l(g_m);
        g_err = why;
    }
    g_inst = Inst::Failed;
}

#if !defined(__ANDROID__)
// the new files over the old ones next to the program: each old one renamed to "<name>.old" first (Windows lets a
// running program's files be renamed, not replaced), put back if anything goes wrong; the .old ones go at the next start
static bool SwapIn(const std::string& zip, const std::string& dir, std::string& err) {
    std::string staging = JoinPath(dir, ".update-new");
    std::error_code ec;
    fs::remove_all(fs::u8path(staging), ec);
    std::vector<std::string> written;
    if (!arc::Extract(zip, staging, {}, "", nullptr, err, &written) || written.empty()) {
        if (err.empty()) err = "the download can't be unpacked";
        return false;
    }
    std::vector<std::pair<std::string, std::string>> moved;  // (target, its .old) - to put back on a failure
    std::vector<std::string> added;
    bool ok = true;
    for (auto& w : written) {
        std::string rel = fs::u8path(w).lexically_relative(fs::u8path(staging)).u8string();
        if (rel.empty() || rel.compare(0, 2, "..") == 0) continue;
        std::string target = JoinPath(dir, rel);
        MakeDirs(DirName(target));
        if (FileExists(target)) {
            std::string old = target + ".old";
            for (int k = 2; FileExists(old) && !RemoveFile(old); k++) old = target + ".old" + std::to_string(k);  // (one still in use)
            if (!RenameFile(target, old)) {
                err = "can't move " + rel + " aside";
                ok = false;
                break;
            }
            moved.push_back({target, old});
        } else {
            added.push_back(target);
        }
        if (!RenameFile(w, target)) {
            err = "can't put " + rel + " in place";
            ok = false;
            break;
        }
#ifndef _WIN32
        std::string b = BaseName(target);
        if (b == "LunaShare" || b == "lunashare-rendezvous" || b.find(".so") != std::string::npos) chmod(target.c_str(), 0755);
#endif
    }
    if (!ok) {  // as it was
        for (auto& a : added) RemoveFile(a);
        for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
            RemoveFile(it->first);
            RenameFile(it->second, it->first);
        }
    }
    fs::remove_all(fs::u8path(staging), ec);
    return ok;
}
#endif

void UpdateCleanup() {  // (at the start: the files an update replaced last time)
#if !defined(__ANDROID__)
    std::string exe = ExeFile();
    if (exe.empty()) return;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(fs::u8path(DirName(exe)), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() > 1) it.disable_recursion_pending();
        std::string n = it->path().filename().u8string();
        size_t o = n.rfind(".old");
        if (it->is_regular_file(ec) && o != std::string::npos && (o + 4 == n.size() || isdigit((unsigned char)n[o + 4]))) fs::remove(it->path(), ec);
    }
    std::string d = JoinPath(ls::ConfigDir(), "update");
    fs::remove_all(fs::u8path(d), ec);
#endif
}

void App::UpdateInstall() {
    if (g_inst == Inst::Downloading || g_inst == Inst::Installing) return;
    Asset as;
    {
        std::lock_guard<std::mutex> l(g_m);
        as = g_asset;
        g_err.clear();
    }
    if (as.url.empty()) return;
    if (g_instTh.joinable()) g_instTh.join();
    g_got = 0;
    g_total = as.size;
    g_inst = Inst::Downloading;
    std::string dir = JoinPath(ls::ConfigDir(), "update");
    g_instTh = std::thread([as, dir] {
        MakeDirs(dir);
        std::string file = JoinPath(dir, as.name);
        RemoveFile(file);
        std::atomic<bool> fin{false};
        bool got = false;
        std::thread dl([&] {
            got = DownloadTo(as.url, file);
            fin = true;
        });
        while (!fin) {  // (how far: the file as it grows)
            int64_t n = FileSize(file);
            if (n > 0) g_got = n;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        dl.join();
        g_got = FileSize(file);
        if (!got || FileSize(file) <= 0) return InstFail(T("The download didn't work (no internet?)."));
        g_inst = Inst::Installing;
        // the file is the one GitHub has (its SHA-256): a broken or changed download is never installed
        if (Sha256File(file) != as.sha) {
            RemoveFile(file);
            return InstFail(T("The download is damaged - nothing was changed. Try again later."));
        }
#ifdef __ANDROID__
        Bridge().installPackage(file);  // (the system asks; the app is replaced and opened again by the user)
        g_inst = Inst::Ready;
#else
        std::string exe = ExeFile(), err;
        if (!SwapIn(file, DirName(exe), err)) return InstFail(TF("Couldn't install the update (%s) - nothing was changed.", err.c_str()));
        RemoveFile(file);
        {
            std::lock_guard<std::mutex> l(g_m);
            g_restartExe = exe;
        }
        g_inst = Inst::Ready;
#endif
    });
}

// main, at the very end: the new version starts (and waits until this one is gone before it takes over)
void UpdateRestartIfReady() {
    std::string exe;
    {
        std::lock_guard<std::mutex> l(g_m);
        exe = g_restartExe;
    }
    if (exe.empty()) return;
#ifdef _WIN32
    int wl = MultiByteToWideChar(CP_UTF8, 0, exe.c_str(), -1, nullptr, 0);
    std::wstring w((size_t)wl, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, exe.c_str(), -1, w.data(), wl);
    w.resize(wcslen(w.c_str()));
    std::wstring cmd = L"\"" + w + L"\" --after-update " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(w.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
#elif !defined(__ANDROID__)
    std::string pid = std::to_string(getpid());
    const char* argv[] = {exe.c_str(), "--after-update", pid.c_str(), nullptr};
    pid_t child;
    posix_spawn(&child, exe.c_str(), nullptr, nullptr, (char* const*)argv, environ);
#endif
}

// the new one, started by the old: wait (up to 20 s) until the old one has closed, then go on as usual
void UpdateWaitForOld(const std::string& pidText) {
    long pid = atol(pidText.c_str());
    if (pid <= 0) return;
#ifdef _WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (h) {
        WaitForSingleObject(h, 20000);
        CloseHandle(h);
    }
#elif !defined(__ANDROID__)
    for (int i = 0; i < 200 && kill((pid_t)pid, 0) == 0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
#endif
}

void App::UpdateCheckNow() {
    std::lock_guard<std::mutex> l(g_m);
    if (g_busy) return;
    if (g_th.joinable()) g_th.join();
    g_busy = true;
    g_done = false;
    eng.SetUpdateState(NowMs(), eng.settings.updateSeen);
    g_th = std::thread([] {
        std::string body, tag, url, notes;
        bool ok = HttpsGet(kLatestUrl, body);
        if (ok) {
            json j = json::parse(body, nullptr, false);
            ok = j.is_object() && j.contains("tag_name");
            if (ok) {
                tag = j.value("tag_name", "");
                url = j.value("html_url", std::string(kReleasesUrl));
                notes = PlainNotes(j.value("body", ""));
                if (notes.size() > 3000) notes = notes.substr(0, 3000) + "...";
            }
        }
        Asset as;
        if (ok && AssetSuffix() && j_assets(body, as)) {}
        else as = Asset();
        std::lock_guard<std::mutex> l(g_m);
        g_busy = false;
        g_done = true;
        g_ok = ok;
        if (ok) {
            g_tag = tag;
            g_url = url;
            g_notes = notes;
            g_asset = as;
        }
    });
}

static const char* MyVersion() {
    static const char* fake = getenv("LUNASHARE_FAKEVER");  // dev: pretend to be an older version (screenshots)
    return fake ? fake : LUNASHARE_VERSION;
}

void App::UpdateTick() {
    static Inst lastInst = Inst::Idle;  // (done or failed while hidden: show it again)
    Inst now = g_inst;
    if (now != lastInst && (now == Inst::Ready || now == Inst::Failed)) updateOpen = true;
    lastInst = now;
    static bool devAsk = getenv("LUNASHARE_FAKEVER") != nullptr;
    if (devAsk && ImGui::GetFrameCount() > 5) {
        devAsk = false;
        updateAsked = true;
        UpdateCheckNow();
    }
    // a day after the last time (and not in the first seconds: the connections come first)
    if (eng.settings.updateCheck && NowMs() - eng.settings.updateLast > 24 * 3600000LL && ImGui::GetTime() > 20) UpdateCheckNow();
    std::lock_guard<std::mutex> l(g_m);
    if (!g_done) return;
    g_done = false;
    if (!g_ok) {
        if (updateAsked) {  // (asked by hand: say it didn't work)
            infoMessage = T("Couldn't check for a new version (no internet?).");
            openInfo = true;
        }
        updateAsked = false;
        return;
    }
    updateTag = g_tag;
    updateUrl = g_url;
    updateNotes = g_notes;
    bool newer = UpdateIsNewer(g_tag, MyVersion());
    if (newer && (g_tag != eng.settings.updateSeen || updateAsked)) {
        updateOpen = true;
        eng.SetUpdateState(eng.settings.updateLast, g_tag);
    } else if (!newer && updateAsked) {
        infoMessage = TF("You have the newest version (%s).", MyVersion());
        openInfo = true;
    }
    updateAsked = false;
}

void App::DrawUpdatePopup() {
    if (updateOpen) {
        ImGui::OpenPopup("##update");
        updateOpen = false;
    }
    bool mobile = ui::M().mobile;
    float h = mobile ? ui::M().rowH * 0.8f : 0;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(mobile ? vp->WorkSize.x * 0.92f : ImGui::GetFontSize() * 26, 0),
                                        ImVec2(mobile ? vp->WorkSize.x * 0.92f : ImGui::GetFontSize() * 34, vp->WorkSize.y * 0.85f));
    if (!ImGui::BeginPopupModal("##update", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    std::string v = updateTag;
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v = v.substr(1);
    ImGui::TextUnformatted(TF("LunaShare %s is available", v.c_str()).c_str());
    ImGui::TextDisabled(T("You have %s."), MyVersion());
    if (!updateNotes.empty()) {
        ImGui::Separator();
        ImGui::BeginChild("##notes", ImVec2(0, std::min(ImGui::GetTextLineHeightWithSpacing() * 12, vp->WorkSize.y * 0.45f)), ImGuiChildFlags_None);
        if (mobile) ui::TouchScroll();
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(updateNotes.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    }
    ImGui::Separator();
    float bw = mobile ? -1 : 0;
    Inst st = g_inst;
    bool inPlace;
    {
        std::lock_guard<std::mutex> l(g_m);
        inPlace = !g_asset.url.empty() && g_asset.name.find(v) != std::string::npos;
    }
    static int canPlace = -1;  // (asked once: can the files next to the program be changed?)
    if (canPlace < 0) canPlace = CanUpdateInPlace() ? 1 : 0;
    inPlace = inPlace && canPlace == 1;
    if (st == Inst::Downloading || st == Inst::Installing) {
        int64_t got = g_got, total = g_total;
        float f = total > 0 ? (float)((double)got / (double)total) : 0.0f;
        std::string label = st == Inst::Installing ? std::string(T("Checking and installing...")) :
                            TF("Downloading... %s of %s", FormatBytes((double)got).c_str(), FormatBytes((double)total).c_str());
        ImGui::ProgressBar(st == Inst::Installing ? 1.0f : f, ImVec2(mobile ? -1 : ImGui::GetFontSize() * 24, 0), label.c_str());
        if (ImGui::Button(T("Hide"), ImVec2(bw, h))) ImGui::CloseCurrentPopup();  // (it goes on; this opens again when it's done)
    } else if (st == Inst::Ready) {
#ifdef __ANDROID__
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(T("Confirm the installation in the window Android shows. Your chats and settings stay."));
        ImGui::PopTextWrapPos();
        if (ImGui::Button(T("OK"), ImVec2(bw, h))) ImGui::CloseCurrentPopup();
#else
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(T("The new version is in place. LunaShare starts again to use it (calls and transfers in progress are interrupted)."));
        ImGui::PopTextWrapPos();
        if (ui::IconTextButton(T("Restart now"), ui::Icon::Check, ImVec2(bw, h))) {
            quitConfirmed = true;
            ImGui::CloseCurrentPopup();
        }
        if (!mobile) ImGui::SameLine();
        if (ImGui::Button(T("When I close it"), ImVec2(bw, h))) ImGui::CloseCurrentPopup();
#endif
    } else {
        if (st == Inst::Failed) {
            std::lock_guard<std::mutex> l(g_m);
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::ColWarn()), "%s", g_err.c_str());
            ImGui::PopTextWrapPos();
        }
        if (inPlace) {
            if (ui::IconTextButton(st == Inst::Failed ? T("Try again") : T("Update now"), ui::Icon::Down, ImVec2(bw, h))) UpdateInstall();
            if (!mobile) ImGui::SameLine();
            if (ImGui::Button(T("Download page"), ImVec2(bw, h))) SDL_OpenURL(updateUrl.c_str());
        } else if (ui::IconTextButton(T("Open the download page"), ui::Icon::Down, ImVec2(bw, h))) {
            SDL_OpenURL(updateUrl.c_str());
            ImGui::CloseCurrentPopup();
        }
        if (!mobile) ImGui::SameLine();
        if (ImGui::Button(T("Later"), ImVec2(bw, h))) ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void UpdateShutdown() {
    std::thread t;
    {
        std::lock_guard<std::mutex> l(g_m);
        t = std::move(g_th);
    }
    if (t.joinable()) t.detach();  // (a slow network mustn't hold up closing)
    if (g_inst == Inst::Installing && g_instTh.joinable()) g_instTh.join();  // (files being swapped: let it finish)
    if (g_instTh.joinable()) g_instTh.detach();
}
