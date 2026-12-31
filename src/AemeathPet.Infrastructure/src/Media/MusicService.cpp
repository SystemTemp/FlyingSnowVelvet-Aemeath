#include "Aemeath/Infrastructure/Media/MusicService.h"

#include "Aemeath/Core/Platform/Utf8.h"
#include "Aemeath/Infrastructure/Json/SimpleJson.h"

#include <windows.h>
#include <objbase.h>
#include <bcrypt.h>
#include <mmsystem.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <random>
#include <sstream>
#include <future>
#include <atomic>
#include <queue>
#include <fstream>

#pragma comment(lib, "bcrypt.lib")

namespace Aemeath::Infrastructure::Media {

namespace J = Aemeath::Infrastructure::Json;
using Aemeath::Core::Network::HttpMethod;
using Aemeath::Core::Network::HttpRequest;

namespace {

std::string UrlEncode(const std::string& s) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0xF]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

std::string RandomString(std::size_t len) {
    static const char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::mt19937_64 rng(static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::string out;
    for (std::size_t i = 0; i < len; ++i) out.push_back(chars[rng() % (sizeof(chars) - 1)]);
    return out;
}

std::vector<std::uint8_t> AesEcbEncrypt(const std::uint8_t* key16, const std::uint8_t* data, std::size_t len) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    std::vector<std::uint8_t> out;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return out;
    BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)), sizeof(wchar_t) * 10, 0);
    BCRYPT_KEY_HANDLE hKey = nullptr;
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0, const_cast<PUCHAR>(key16), 16, 0) >= 0) {
        ULONG cb = 0;
        if (BCryptEncrypt(hKey, const_cast<PUCHAR>(data), static_cast<ULONG>(len), nullptr, nullptr, 0, nullptr, 0, &cb, BCRYPT_BLOCK_PADDING) >= 0 && cb > 0) {
            out.resize(cb);
            BCryptEncrypt(hKey, const_cast<PUCHAR>(data), static_cast<ULONG>(len), nullptr, nullptr, 0, out.data(), cb, &cb, BCRYPT_BLOCK_PADDING);
            out.resize(cb);
        }
        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return out;
}


std::vector<std::uint8_t> AesEcbDecrypt(const std::uint8_t* key16, const std::uint8_t* data, std::size_t len) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    std::vector<std::uint8_t> out;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return out;
    BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)), sizeof(wchar_t) * 10, 0);
    BCRYPT_KEY_HANDLE hKey = nullptr;
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0, const_cast<PUCHAR>(key16), 16, 0) >= 0) {
        ULONG cb = 0;
        if (BCryptDecrypt(hKey, const_cast<PUCHAR>(data), static_cast<ULONG>(len), nullptr, nullptr, 0, nullptr, 0, &cb, BCRYPT_BLOCK_PADDING) >= 0 && cb > 0) {
            out.resize(cb);
            BCryptDecrypt(hKey, const_cast<PUCHAR>(data), static_cast<ULONG>(len), nullptr, nullptr, 0, out.data(), cb, &cb, BCRYPT_BLOCK_PADDING);
            out.resize(cb);
        }
        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return out;
}

std::string NeteaseEapiPost(std::shared_ptr<Aemeath::Services::IHttpClient> http, const std::string& eapiPath, const J::Value& bodyFields, std::string* error) {
    // Mirrors pyncm EapiCryptoRequest:
    // 1) body JSON gets "header" with eapi_config + requestId
    // 2) encrypted using eapi path starting with /api/...
    // 3) POST to original /eapi/... URL with cookies and UA_EAPI
    // 4) response may be raw JSON or AES-128-ECB encrypted binary.
    const std::string apiPath = "/api" + eapiPath.substr(5); // replace /eapi prefix
    J::Value obj = bodyFields;
    obj.Set("header", J::Stringify(J::Value::Object {
        { "os", "pc" }, { "appver", "" }, { "osver", "" },
        { "deviceId", "pyncm!" }, { "requestId", std::to_string(GetTickCount() + 20000000) },
    }));
    const std::string plainJson = J::Stringify(obj);
    std::string dummy;
    const std::string form = EapiEncryptParams(apiPath, plainJson, &dummy);

    Aemeath::Core::Network::HttpRequest req;
    req.method = Aemeath::Core::Network::HttpMethod::Post;
    req.url = "https://music.163.com" + eapiPath;
    req.timeoutSeconds = 12;
    req.headers["Content-Type"] = "application/x-www-form-urlencoded";
    req.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36 NeteaseMusicDesktop/3.0.0";
    req.headers["Cookie"] = "os=pc; appver=; osver=; deviceId=pyncm!";
    req.body.assign(form.begin(), form.end());
    const auto resp = http->SendAsync(req).get();
    if (!resp.IsSuccess()) {
        if (error) *error = "HTTP " + std::to_string(resp.statusCode) + " " + resp.error;
        return {};
    }
    std::string text = resp.BodyText();
    // Strip PKCS7 / padding control bytes like pyncm strip("\x10")
    while (!text.empty() && static_cast<unsigned char>(text.back()) < 0x20) text.pop_back();
    if (text.empty() || (text.front() != '{')) {
        const auto dec = AesEcbDecrypt(reinterpret_cast<const std::uint8_t*>("e82ckenh8dichen8"), resp.body.data(), resp.body.size());
        if (!dec.empty()) {
            std::string dstr(dec.begin(), dec.end());
            while (!dstr.empty() && static_cast<unsigned char>(dstr.back()) < 0x20) dstr.pop_back();
            return dstr;
        }
    }
    return text;
}

} // namespace

std::string Md5Hex(const std::string& text) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_MD5_ALGORITHM, nullptr, 0) < 0) return {};
    UCHAR hash[16]{};
    BCryptHash(hAlg, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())), static_cast<ULONG>(text.size()), hash, 16);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    static const char hex[] = "0123456789abcdef";
    std::string out;
    for (UCHAR b : hash) { out.push_back(hex[b >> 4]); out.push_back(hex[b & 0xF]); }
    return out;
}

std::vector<std::uint8_t> AesEcbEncryptPkcs7(const std::string& key16, const std::string& plain) {
    std::string padded = plain;
    const std::size_t rem = padded.size() % 16;
    const std::size_t pad = 16 - rem;
    padded.append(pad, static_cast<char>(pad));
    return AesEcbEncrypt(reinterpret_cast<const std::uint8_t*>(key16.data()), reinterpret_cast<const std::uint8_t*>(padded.data()), padded.size());
}

std::string EapiEncryptParams(const std::string& eapiPath, const std::string& jsonBody, std::string* outUrlSuffix) {
    // Mirrors pyncm/utils/crypto.py EapiEncrypt.
    const std::string digestInput = "nobody" + eapiPath + "use" + jsonBody + "md5forencrypt";
    const std::string digest = Md5Hex(digestInput);
    const std::string data = eapiPath + "-36cd479b6b5-" + jsonBody + "-36cd479b6b5-" + digest;
    const auto encrypted = AesEcbEncryptPkcs7("e82ckenh8dichen8", data);
    static const char hex[] = "0123456789abcdef";
    std::string hexOut;
    for (auto b : encrypted) { hexOut.push_back(hex[b >> 4]); hexOut.push_back(hex[b & 0xF]); }
    if (outUrlSuffix != nullptr) {
        std::string suffix = eapiPath;
        const std::string prefix = "/eapi";
        if (suffix.rfind(prefix, 0) == 0) suffix = "/api" + suffix.substr(prefix.size());
        *outUrlSuffix = suffix;
    }
    return "params=" + hexOut;
}

MusicService::MusicService(std::shared_ptr<Aemeath::Services::IHttpClient> http) : http_(std::move(http)) {}
#include <future>
#include <queue>
#include <atomic>

void MusicService::EnsurePlayThread() {
    std::lock_guard<std::mutex> lock(playMutex_);
    if (playThreadRunning_) return;
    playThreadRunning_ = true;
    playThread_ = std::thread([this]() {
        // Pure STA apartment for MCI codecs without WinHTTP interference.
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        while (true) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(playMutex_);
                playCv_.wait(lock, [this] { return !playThreadRunning_ || !playTasks_.empty(); });
                if (!playThreadRunning_ && playTasks_.empty()) break;
                task = std::move(playTasks_.front());
                playTasks_.pop();
            }
            task();
        }
        mciSendStringW(L"close aemeath_music", nullptr, 0, nullptr);
        CoUninitialize();
    });
}

void MusicService::StopPlayThread() {
    {
        std::lock_guard<std::mutex> lock(playMutex_);
        if (!playThreadRunning_) return;
        playThreadRunning_ = false;
    }
    playCv_.notify_all();
    if (playThread_.joinable()) playThread_.join();
}

void MusicService::RunOnPlayThread(std::function<void()> task, bool wait) {
    EnsurePlayThread();
    if (!wait) {
        std::lock_guard<std::mutex> lock(playMutex_);
        playTasks_.push(std::move(task));
        playCv_.notify_one();
        return;
    }
    auto done = std::make_shared<std::promise<void>>();
    auto fut = done->get_future();
    {
        std::lock_guard<std::mutex> lock(playMutex_);
        playTasks_.push([task = std::move(task), done]() mutable {
            try { task(); } catch (...) {}
            done->set_value();
        });
    }
    playCv_.notify_one();
    if (std::this_thread::get_id() != playThread_.get_id()) {
        fut.wait_for(std::chrono::seconds(15));
    }
}

int MusicService::PlayFileOnPlayThread(const std::wstring& path, int volume10) {
    int errCode = 0;
    RunOnPlayThread([&]() {
        mciSendStringW(L"stop aemeath_music", nullptr, 0, nullptr);
        mciSendStringW(L"close aemeath_music", nullptr, 0, nullptr);
        std::wstring openCmd = std::wstring(L"open ") + wchar_t(34) + path + wchar_t(34) + L" type mpegvideo alias aemeath_music";
        MCIERROR e = mciSendStringW(openCmd.c_str(), nullptr, 0, nullptr);
        if (e != 0) {
            mciSendStringW(L"close aemeath_music", nullptr, 0, nullptr);
            std::wstring openCmd2 = std::wstring(L"open ") + wchar_t(34) + path + wchar_t(34) + L" alias aemeath_music";
            e = mciSendStringW(openCmd2.c_str(), nullptr, 0, nullptr);
        }
        if (e == 0) {
            mciSendStringW(L"set aemeath_music time format ms", nullptr, 0, nullptr);
            mciSendStringW((L"setaudio aemeath_music volume to " + std::to_wstring(volume10)).c_str(), nullptr, 0, nullptr);
            e = mciSendStringW(L"play aemeath_music", nullptr, 0, nullptr);
        }
        errCode = static_cast<int>(e);
    });
    return errCode;
}

MusicService::~MusicService() { Stop(); StopPlayThread(); }

void MusicService::SetProvider(const std::string& provider) {
    std::lock_guard<std::mutex> lock(mutex_);
    provider_ = provider;
}

std::string MusicService::Provider() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return provider_;
}

std::vector<MusicTrack> MusicService::Search(const std::string& keyword, int limit, std::string* error) {
    const std::string q = keyword.empty() ? "飞行雪绒" : keyword;
    const std::string primary = Provider();
    std::string lastErr;
    std::vector<MusicTrack> out;
    auto run = [&](const std::string& p) {
        std::string err;
        std::vector<MusicTrack> res;
        if (p == "netease" || p == "cloudmusic") res = SearchNetease(q, limit, &err);
        else if (p == "qq" || p == "qqmusic") res = SearchQq(q, limit, &err);
        else if (p == "kugou") res = SearchKugou(q, limit, &err);
        if (out.empty() && !res.empty()) out = std::move(res);
        if (!err.empty()) lastErr = err;
    };
    run(primary);
    if (out.empty()) {
        for (const char* fallback : { "netease", "qq", "kugou" }) {
            if (fallback == primary) continue;
            run(fallback);
            if (!out.empty()) break;
        }
    }
    if (out.empty() && error) *error = lastErr.empty() ? "没有找到相关歌曲" : lastErr;
    return out;
}

std::vector<MusicTrack> MusicService::SearchNetease(const std::string& keyword, int limit, std::string* error) {
    std::vector<MusicTrack> out;
    if (!http_) return out;
    J::Value bodyObj = J::Value::Object {
        { "s", keyword }, { "type", "1" }, { "limit", std::to_string(limit) }, { "offset", "0" },
    };
    std::string postErr;
    const std::string rawResp = NeteaseEapiPost(http_, "/eapi/cloudsearch/pc", bodyObj, &postErr);
    if (rawResp.empty()) {
        if (error) *error = "网易云搜索请求失败: " + postErr;
        return out;
    }
    try {
        const auto root = J::Parse(rawResp);
        const auto code = J::Int(root, "code", 0);
        if (code != 200) {
            if (error) *error = "网易云接口返回 code=" + std::to_string(code) + " " + J::String(root, "msg", J::String(root, "message"));
            return out;
        }
        const auto* result = root.Find("result");
        if (!result) return out;
        const auto* songs = result->Find("songs");
        if (!songs || !songs->IsArray()) return out;
        for (const auto& s : songs->AsArray()) {
            MusicTrack t;
            t.provider = "netease";
            const auto idv = s.Find("id");
            t.id = (idv && idv->IsNumber()) ? std::to_string(static_cast<std::int64_t>(idv->AsNumber())) : J::String(s, "id");
            t.title = J::String(s, "name");
            if (const auto* ar = s.Find("ar"); ar && ar->IsArray()) {
                for (const auto& a : ar->AsArray()) {
                    if (!t.artist.empty()) t.artist += "/";
                    t.artist += J::String(a, "name");
                }
            } else if (const auto* artists = s.Find("artists"); artists && artists->IsArray()) {
                for (const auto& a : artists->AsArray()) {
                    if (!t.artist.empty()) t.artist += "/";
                    t.artist += J::String(a, "name");
                }
            }
            t.durationSec = static_cast<int>(J::Int(s, "dt", J::Int(s, "duration", 0)) / 1000);
            if (!t.title.empty() && !t.id.empty() && t.id != "0") out.push_back(std::move(t));
        }
    } catch (const std::exception& ex) {
        if (error) *error = std::string("网易云解析异常: ") + ex.what();
    }
    return out;
}

std::vector<MusicTrack> MusicService::SearchQq(const std::string& keyword, int limit, std::string* error) {
    std::vector<MusicTrack> out;
    if (!http_) return out;
    J::Value payload = J::Value::Object {
        { "comm", J::Value::Object { { "ct", 19 }, { "cv", 1859 }, { "uin", 0 } } },
        { "req", J::Value::Object {
            { "module", "music.search.SearchCgiService" },
            { "method", "DoSearchForQQMusicDesktop" },
            { "param", J::Value::Object {
                { "grp", 1 }, { "num_per_page", std::clamp(limit, 1, 50) },
                { "page_num", 1 }, { "query", keyword }, { "search_type", 0 },
            } },
        } },
    };
    const std::string bodyStr = J::Stringify(payload);
    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = "https://u.y.qq.com/cgi-bin/musicu.fcg";
    req.timeoutSeconds = 12;
    req.headers["Content-Type"] = "application/json";
    req.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)";
    req.headers["Referer"] = "https://y.qq.com/";
    req.body.assign(bodyStr.begin(), bodyStr.end());
    const auto resp = http_->SendAsync(req).get();
    if (!resp.IsSuccess()) {
        if (error) *error = "QQ音乐搜索失败 HTTP " + std::to_string(resp.statusCode);
        return out;
    }
    try {
        const auto root = J::Parse(resp.BodyText());
        const auto* reqNode = root.Find("req");
        const auto* dataNode = reqNode ? reqNode->Find("data") : nullptr;
        const auto* bodyNode = dataNode ? dataNode->Find("body") : nullptr;
        const J::Value* list = nullptr;
        if (bodyNode) {
            if (const auto* songNode = bodyNode->Find("song"); songNode && songNode->IsObject()) list = songNode->Find("list");
            if (!list) list = bodyNode->Find("item_song");
        }
        if (!list || !list->IsArray()) {
            if (error) *error = "QQ音乐未返回歌曲列表";
            return out;
        }
        for (const auto& s : list->AsArray()) {
            MusicTrack t;
            t.provider = "qq";
            const auto* midField = s.Find("mid");
            t.mid = (midField && midField->IsString()) ? midField->AsString() : J::String(s, "songmid");
            const auto* idField = s.Find("id");
            t.id = (idField && idField->IsNumber()) ? std::to_string(static_cast<std::int64_t>(idField->AsNumber())) : J::String(s, "songid");
            t.title = J::String(s, "name", J::String(s, "title", J::String(s, "songname")));
            if (const auto* singer = s.Find("singer"); singer && singer->IsArray()) {
                for (const auto& a : singer->AsArray()) {
                    if (!t.artist.empty()) t.artist += "/";
                    t.artist += J::String(a, "name");
                }
            }
            t.durationSec = static_cast<int>(J::Int(s, "interval", 0));
            if (!t.mid.empty()) out.push_back(std::move(t));
        }
    } catch (const std::exception& ex) {
        if (error) *error = std::string("QQ音乐解析异常: ") + ex.what();
    }
    return out;
}

std::vector<MusicTrack> MusicService::SearchKugou(const std::string& keyword, int limit, std::string* error) {
    std::vector<MusicTrack> out;
    if (!http_) return out;
    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = "https://songsearch.kugou.com/song_search_v2?keyword=" + UrlEncode(keyword) + "&page=1&pagesize=" + std::to_string(limit) + "&userid=-1&clientver=&platform=WebFilter&tag=音樂&filter=2&iscorrection=1&privilege_filter=0";
    req.timeoutSeconds = 12;
    req.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)";
    req.headers["Referer"] = "https://www.kugou.com/";
    const auto resp = http_->SendAsync(req).get();
    if (!resp.IsSuccess()) {
        if (error) *error = "酷狗搜索失败 HTTP " + std::to_string(resp.statusCode);
        return out;
    }
    try {
        const auto root = J::Parse(resp.BodyText());
        const auto* data = root.Find("data");
        const auto* lists = data ? data->Find("lists") : nullptr;
        if (!lists || !lists->IsArray()) return out;
        for (const auto& s : lists->AsArray()) {
            MusicTrack t;
            t.provider = "kugou";
            t.id = J::String(s, "FileHash");
            t.title = J::String(s, "SongName");
            if (t.title.find('< ') == std::string::npos) { t.title.erase(0, t.title.find_first_not_of('<')); }
            t.title.erase(0, t.title.find_first_not_of(" "));
            if (t.title.rfind("<", 0) == 0) { auto gt = t.title.find(">"); if (gt != std::string::npos) t.title = t.title.substr(gt + 1); }
            if (t.title.size() >= 7 && t.title.compare(t.title.size() - 7, 7, "</音樂>") == 0) t.title.erase(t.title.size() - 7);
            else if (!t.title.empty() && t.title.back() == '>') { auto lt = t.title.rfind("<"); if (lt != std::string::npos) t.title.erase(lt); }
            t.artist = J::String(s, "SingerName");
            t.durationSec = static_cast<int>(J::Int(s, "Duration", 0));
            if (!t.id.empty()) out.push_back(std::move(t));
        }
    } catch (const std::exception& ex) {
        if (error) *error = std::string("酷狗解析异常: ") + ex.what();
    }
    return out;
}

std::string MusicService::ResolvePlayableUrl(const MusicTrack& track, std::string* error) {
    if (!track.url.empty()) return track.url;
    if (track.provider == "local") return track.id;
    if (!http_) return {};
    HttpRequest req;
    req.method = HttpMethod::Get;
    req.timeoutSeconds = 12;
    req.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)";
    if (track.provider == "netease") {
        // Try direct outer url first (works for public tracks), fallback to EAPI.
        const std::string outer = "https://music.163.com/song/media/outer/url?id=" + track.id + ".mp3";
        // EAPI resolve for reliable playable link
        // Original pyncm GetTrackAudio uses "ids": "123" (comma string) for /eapi/song/enhance/player/url
        J::Value idsArr = J::Value::Array { J::Value(std::strtoll(track.id.c_str(), nullptr, 10)) };
        J::Value urlBody = J::Value::Object {
            { "ids", idsArr }, { "encodeType", "aac" }, { "br", "320000" },
        };
        const std::string rraw = NeteaseEapiPost(http_, "/eapi/song/enhance/player/url", urlBody, nullptr);
        if (!rraw.empty()) {
            try {
                const auto root = J::Parse(rraw);
                const auto* data = root.Find("data");
                if (data && data->IsArray() && !data->AsArray().empty()) {
                    std::string u = J::String(data->AsArray()[0], "url");
                    if (!u.empty()) {
                        if (u.rfind("http://", 0) == 0) u = "https://" + u.substr(7);
                        return u;
                    }
                }
            } catch (...) {}
        }
        (void)outer;
        if (error) *error = "网易云该曲目需会员或版权受限";
        return {};
    }
    if (track.provider == "qq") {
        std::vector<std::string> filenames = {
            "M500" + track.mid + track.mid + ".mp3",
            "C400" + track.mid + track.mid + ".m4a",
            "M800" + track.mid + track.mid + ".mp3",
        };
        for (const auto& fname : filenames) {
            J::Value payload = J::Value::Object {
                { "comm", J::Value::Object { { "uin", "0" }, { "format", "json" }, { "ct", 24 }, { "cv", 0 } } },
                { "req_0", J::Value::Object {
                    { "module", "vkey.GetVkeyServer" },
                    { "method", "CgiGetVkey" },
                    { "param", J::Value::Object {
                        { "guid", "10000" },
                        { "songmid", J::Value::Array { track.mid } },
                        { "songtype", J::Value::Array { 0 } },
                        { "uin", "0" }, { "loginflag", 1 }, { "platform", "20" },
                        { "filename", J::Value::Array { fname } },
                    } },
                } },
            };
            HttpRequest q;
            q.method = HttpMethod::Post;
            q.url = "https://u.y.qq.com/cgi-bin/musicu.fcg";
            q.timeoutSeconds = 12;
            q.headers["Content-Type"] = "application/json";
            q.headers["Referer"] = "https://y.qq.com/";
            q.headers["Origin"] = "https://y.qq.com";
            q.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)";
            const std::string bodyStr = J::Stringify(payload);
            q.body.assign(bodyStr.begin(), bodyStr.end());
            const auto r = http_->SendAsync(q).get();
            if (!r.IsSuccess()) continue;
            try {
                const auto root = J::Parse(r.BodyText());
                const auto* req0 = root.Find("req_0");
                const auto* data = req0 ? req0->Find("data") : nullptr;
                if (!data) continue;
                const auto* midinfo = data->Find("midurlinfo");
                if (midinfo && midinfo->IsArray() && !midinfo->AsArray().empty()) {
                    const std::string purl = J::String(midinfo->AsArray()[0], "purl");
                    if (!purl.empty()) {
                        std::string base = "https://isure.stream.qqmusic.qq.com/";
                        if (const auto* sip = data->Find("sip"); sip && sip->IsArray() && !sip->AsArray().empty()) {
                            const std::string firstSip = sip->AsArray()[0].AsString();
                            if (!firstSip.empty()) base = firstSip.back() == '/' ? firstSip : firstSip + "/";
                        }
                        std::string cleanP = purl;
                        while (!cleanP.empty() && cleanP.front() == '/') cleanP.erase(cleanP.begin());
                        return base + cleanP;
                    }
                }
            } catch (...) {}
        }
        if (error) *error = "QQ音乐暂未解析到可播放地址（可能需要VIP或登录Cookie）";
        return {};
    }
    if (track.provider == "kugou") {
        HttpRequest k;
        k.method = HttpMethod::Get;
        k.url = "https://m.kugou.com/app/i/getSongInfo.php?cmd=playInfo&hash=" + track.id;
        k.timeoutSeconds = 12;
        k.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)";
        k.headers["Referer"] = "https://www.kugou.com/";
        const auto r = http_->SendAsync(k).get();
        if (r.IsSuccess()) {
            try {
                const auto root = J::Parse(r.BodyText());
                std::string play = J::String(root, "url");
                if (play.empty()) play = J::String(root, "backupUrl");
                if (play.empty() && root.Find("data")) play = J::String(*root.Find("data"), "play_url");
                if (!play.empty()) {
                    if (play.rfind("http://", 0) == 0) play = "https://" + play.substr(7);
                    return play;
                }
            } catch (...) {}
        }
        if (error) *error = "酷狗未返回可播放地址（版权受限）";
        return {};
    }
    return {};
}

bool MusicService::Play(const MusicTrack& track, std::string* error) {
    const std::string titleText = track.title + (track.artist.empty() ? "" : " - " + track.artist);
    std::string err;
    const std::string url = ResolvePlayableUrl(track, &err);
    if (!url.empty() && PlayUrl(url, titleText, &err)) return true;

    // Cross-source fallback: search the same song title on other providers for an open playable version.
    const std::vector<std::string> order = { "netease", "qq", "kugou" };
    std::string lastErr = err;
    for (const auto& p : order) {
        if (p == track.provider) continue;
        std::string sErr;
        auto candidates = p == "netease" ? SearchNetease(track.title, 3, &sErr)
                        : (p == "qq" ? SearchQq(track.title, 3, &sErr) : SearchKugou(track.title, 3, &sErr));
        for (const auto& cand : candidates) {
            std::string pErr;
            const std::string u = ResolvePlayableUrl(cand, &pErr);
            if (!u.empty() && PlayUrl(u, titleText, &pErr)) return true;
            if (!pErr.empty()) lastErr = pErr;
        }
    }
    if (error) *error = lastErr.empty() ? "版权受限或需要登录，三个音源均未提供公开播放地址" : lastErr;
    return false;
}

bool MusicService::PlayUrl(const std::string& urlOrLocalPath, const std::string& title, std::string* error) {
    std::wstring target = Aemeath::Core::Platform::Utf8ToWide(urlOrLocalPath);
    if (target.rfind(L"http://", 0) == 0 || target.rfind(L"https://", 0) == 0) {
        // MCI cannot handle HTTPS / 302 redirects reliably. Download to local cache first.
        const std::string cacheDir = [] {
            wchar_t tmp[MAX_PATH]{};
            GetTempPathW(MAX_PATH, tmp);
            return Aemeath::Core::Platform::PathToUtf8(std::filesystem::path(tmp) / L"AemeathMusicCache");
        }();
        std::error_code ec;
        std::filesystem::create_directories(Aemeath::Core::Platform::Utf8Path(cacheDir), ec);
        const std::string cacheBase = cacheDir + "/track_" + Md5Hex(urlOrLocalPath).substr(0, 16);
        std::string cacheFile;
        std::error_code fec;
        for (const auto& ext : { ".mp3", ".m4a", ".flac", ".wav" }) {
            const std::string candidate = cacheBase + ext;
            if (std::filesystem::exists(Aemeath::Core::Platform::Utf8Path(candidate), fec) &&
                std::filesystem::file_size(Aemeath::Core::Platform::Utf8Path(candidate), fec) > 1024) {
                cacheFile = candidate;
                break;
            }
        }
        if (cacheFile.empty()) {
            if (!http_) {
                if (error) *error = "HTTP 客户端不可用";
                return false;
            }
            Aemeath::Core::Network::HttpRequest req;
            req.method = Aemeath::Core::Network::HttpMethod::Get;
            req.url = urlOrLocalPath;
            req.timeoutSeconds = 60;
            req.headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)";
            req.headers["Referer"] = "https://music.163.com/";
            const auto resp = http_->SendAsync(req).get();
            if (!resp.IsSuccess() || resp.body.size() < 1024) {
                if (error) *error = "音频下载失败（HTTP " + std::to_string(resp.statusCode) + "）";
                return false;
            }
            const auto& b = resp.body;
            std::string ext = ".mp3";
            if (b.size() >= 12 && b[4] == 'f' && b[5] == 't' && b[6] == 'y' && b[7] == 'p') ext = ".m4a";
            else if (b.size() >= 4 && b[0] == 'R' && b[1] == 'I' && b[2] == 'F' && b[3] == 'F') ext = ".wav";
            else if (b.size() >= 4 && b[0] == 'f' && b[1] == 'L' && b[2] == 'a' && b[3] == 'C') ext = ".flac";
            else if (b.size() >= 4 && b[0] == 'O' && b[1] == 'g' && b[2] == 'g' && b[3] == 'S') ext = ".ogg";
            if (b[0] == '<') {
                if (error) *error = "版权受限或需要登录，无法获取公开音频流";
                return false;
            }
            cacheFile = cacheBase + ext;
            std::ofstream out(Aemeath::Core::Platform::Utf8Path(cacheFile), std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
        }
        target = std::filesystem::path(Aemeath::Core::Platform::Utf8ToWide(cacheFile)).lexically_normal().wstring();
    } else {
        target = Aemeath::Core::Platform::Utf8Path(urlOrLocalPath).wstring();
    }

    const int vol10 = static_cast<int>(volume_ * 10);
    const int errCode = PlayFileOnPlayThread(target, vol10);
    if (errCode != 0) {
        if (error) *error = "播放失败（MCI 错误码 " + std::to_string(errCode) + "）";
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        active_ = true;
        paused_ = false;
        currentTitle_ = title;
    }
    if (onTrackChanged) onTrackChanged(title);
    return true;
}

std::vector<std::filesystem::path> MusicService::CollectLocalFiles() const {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& folder : localFolders_) {
        if (!std::filesystem::exists(folder, ec)) continue;
        for (const auto& e : std::filesystem::recursive_directory_iterator(folder, ec)) {
            const auto ext = e.path().extension().string();
            if (ext == ".mp3" || ext == ".wav" || ext == ".flac" || ext == ".m4a" || ext == ".ogg" || ext == ".wma") {
                files.push_back(e.path());
            }
        }
    }
    return files;
}

void MusicService::SetLocalFolders(const std::vector<std::string>& folders) {
    std::lock_guard<std::mutex> lock(mutex_);
    localFolders_ = folders;
}

bool MusicService::PlayRandomLocal(std::string* error) {
    auto files = CollectLocalFiles();
    if (files.empty()) {
        if (error) *error = "本地音乐文件夹里没有找到音频文件";
        return false;
    }
    static std::mt19937_64 rng(static_cast<std::uint64_t>(GetTickCount64()));
    const auto& pick = files[rng() % files.size()];
    return PlayUrl(pick.u8string().empty() ? pick.string() : Aemeath::Core::Platform::PathToUtf8(pick), pick.stem().string(), error);
}

void MusicService::Enqueue(const MusicTrack& track) {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.push_back(track);
}

bool MusicService::PlayNext() {
    MusicTrack next;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) return false;
        queueIndex_ = (queueIndex_ + 1) % queue_.size();
        next = queue_[queueIndex_];
    }
    return Play(next, nullptr);
}

void MusicService::TogglePause() {
    bool shouldResume = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_) return;
        shouldResume = paused_;
        paused_ = !paused_;
    }
    RunOnPlayThread([shouldResume]() {
        mciSendStringW(shouldResume ? L"resume aemeath_music" : L"pause aemeath_music", nullptr, 0, nullptr);
    }, true);
}

void MusicService::Stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        active_ = false;
        paused_ = false;
        currentTitle_.clear();
    }
    RunOnPlayThread([]() {
        mciSendStringW(L"stop aemeath_music", nullptr, 0, nullptr);
        mciSendStringW(L"close aemeath_music", nullptr, 0, nullptr);
    }, true);
}

void MusicService::NextTrack() { (void)PlayNext(); }

void MusicService::SetVolume(double percent) {
    int vol10 = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        volume_ = std::clamp(percent, 0.0, 100.0);
        vol10 = static_cast<int>(volume_ * 10);
    }
    RunOnPlayThread([vol10]() {
        mciSendStringW((L"setaudio aemeath_music volume to " + std::to_wstring(vol10)).c_str(), nullptr, 0, nullptr);
    }, false);
}

double MusicService::Volume() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return volume_;
}

bool MusicService::IsPlaying() const {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_ || paused_) return false;
    }
    // Status check delegated to play thread without deadlock (use non-waiting flag snapshot in Tick)
    return true;
}

std::string MusicService::CurrentTitle() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return currentTitle_;
}

std::string MusicService::StatusLine() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::string(active_ ? (paused_ ? "已暂停：" : "正在播放：") : "未播放") + currentTitle_;
}

std::vector<MusicTrack> MusicService::Queue() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_;
}

void MusicService::Tick() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_ || paused_ || queue_.empty()) return;
    }
    // Poll stopped state asynchronously on the play thread.
    static std::atomic<bool> pollInFlight { false };
    if (pollInFlight.exchange(true)) return;
    RunOnPlayThread([this]() {
        wchar_t buf[32]{};
        mciSendStringW(L"status aemeath_music mode", buf, 32, nullptr);
        const bool stopped = std::wstring(buf).find(L"stopped") != std::wstring::npos;
        pollInFlight = false;
        if (stopped) {
            std::lock_guard<std::mutex> lock(mutex_);
            // Mark not active; next Tick advances queue
            if (active_) { active_ = false; queueIndex_ = queueIndex_; }
        }
    }, false);
}

} // namespace Aemeath::Infrastructure::Media

