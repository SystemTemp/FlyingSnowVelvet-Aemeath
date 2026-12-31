#include "Aemeath/Infrastructure/Chat/WelfareLane.h"

#include "Aemeath/Core/Logging/Logger.h"
#include "Aemeath/Infrastructure/Json/SimpleJson.h"

#include <algorithm>
#include <chrono>
#include <set>
#include <sstream>

namespace Aemeath::Infrastructure::Chat {

namespace J = Aemeath::Infrastructure::Json;
using Aemeath::Core::Network::HttpMethod;
using Aemeath::Core::Network::HttpRequest;

namespace {

const std::vector<std::string>& IntelligenceOrder() {
    static const std::vector<std::string> order = {
        "nvidia/nemotron-3-ultra-550b-a55b:free",
        "nvidia/nemotron-3.5-super-vl:free",
        "dots-studio/dots-3-note-preview:free",
        "baidu/ernie-5.5-flash-preview:free",
        "stealth/glyph-cluster",
        "nvidia/nemotron-3-nano-omni-30b-a3b-reasoning:free",
        "cohere/north-mini-code:free",
        "nvidia/nemotron-3.5-lightning:free",
        "liquid/lfm-3-1.7b:free",
        "kilo-auto/free",
        "openrouter/free",
    };
    return order;
}

const std::vector<std::string>& VerifiedVisionModels() {
    static const std::vector<std::string> vision = {
        "nvidia/nemotron-3-nano-omni-30b-a3b-reasoning:free",
        "openrouter/free",
        "dots-studio/dots-3-note-preview:free",
        "nvidia/nemotron-3.5-super-vl:free",
    };
    return vision;
}

bool Contains(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

} // namespace

QuickWelfareRouter::QuickWelfareRouter(std::shared_ptr<Aemeath::Services::IHttpClient> http)
    : http_(std::move(http)), models_(IntelligenceOrder()), visionModels_(VerifiedVisionModels()) {}

std::uint64_t QuickWelfareRouter::NowMs() const {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::vector<std::string> QuickWelfareRouter::SortByIntelligence(const std::vector<std::string>& models) {
    std::vector<std::pair<int, std::string>> ranked;
    const auto& order = IntelligenceOrder();
    int fallbackRank = static_cast<int>(order.size());
    for (const auto& m : models) {
        int rank = -1;
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (order[i] == m) { rank = static_cast<int>(i); break; }
        }
        if (rank < 0) rank = fallbackRank++;
        ranked.emplace_back(rank, m);
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::string> out;
    out.reserve(ranked.size());
    for (auto& r : ranked) out.push_back(std::move(r.second));
    return out;
}

std::vector<std::string> QuickWelfareRouter::ParseFreeModels(const std::string& jsonBody, std::vector<std::string>* visionOut) {
    std::vector<std::string> models;
    std::vector<std::string> vision;
    const auto root = J::Parse(jsonBody);
    const auto* data = root.Find("data");
    if (data == nullptr || !data->IsArray()) return {};
    for (const auto& item : data->AsArray()) {
        bool isFree = J::Bool(item, "isFree", false) || J::Bool(item, "free", false);
        if (const auto* pricing = item.Find("pricing"); pricing && pricing->IsObject()) {
            const auto* prompt = pricing->Find("prompt");
            if (prompt && prompt->IsNumber() && prompt->AsNumber() == 0.0) isFree = true;
        }
        if (!isFree) continue;
        const std::string id = J::String(item, "id");
        if (id.empty()) continue;
        models.push_back(id);
        if (visionOut != nullptr) {
            bool supportsImage = false;
            if (const auto* arch = item.Find("architecture"); arch && arch->IsObject()) {
                if (const auto* mods = arch->Find("input_modalities"); mods && mods->IsArray()) {
                    for (const auto& m : mods->AsArray()) {
                        if (m.IsString() && m.AsString() == "image") supportsImage = true;
                    }
                }
            }
            if (supportsImage) vision.push_back(id);
        }
    }
    if (visionOut != nullptr) *visionOut = SortByIntelligence(vision);
    return SortByIntelligence(models);
}

void QuickWelfareRouter::RefreshListingIfDue() {
    const auto now = NowMs();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (listingFetchedAt_ != 0 && now - listingFetchedAt_ < kListingTtlMs) return;
        if (listingFailedAt_ != 0 && now - listingFailedAt_ < kListingRetryMs) return;
    }
    if (!http_) return;
    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = std::string(kBaseUrl) + "/models";
    req.timeoutSeconds = 10;
    req.headers["User-Agent"] = "FlyingSnowVelvet/1.0";
    const auto resp = http_->SendAsync(req).get();
    if (resp.IsSuccess()) {
        try {
            std::vector<std::string> vision;
            auto models = ParseFreeModels(resp.BodyText(), &vision);
            if (!models.empty()) {
                std::lock_guard<std::mutex> lock(mutex_);
                models_ = models;
                // Keep verified vision models first plus upstream image-capable declarations.
                std::vector<std::string> mergedVision = vision;
                for (const auto& v : VerifiedVisionModels()) {
                    if (!Contains(mergedVision, v) && Contains(models_, v)) mergedVision.push_back(v);
                }
                visionModels_ = mergedVision;
                listingFetchedAt_ = NowMs();
                listingFailedAt_ = 0;
                if (cursor_ >= models_.size()) cursor_ = 0;
                return;
            }
        } catch (const std::exception& ex) {
            Aemeath::Core::Logging::Logger::Instance().Warn("chat", std::string("免费池清单解析失败: ") + ex.what());
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    listingFailedAt_ = NowMs();
}

std::vector<WelfareModelPlan> QuickWelfareRouter::TurnModels(std::size_t maxCount, bool needsVision) {
    RefreshListingIfDue();
    std::lock_guard<std::mutex> lock(mutex_);
    const auto now = NowMs();
    std::vector<WelfareModelPlan> result;
    const std::size_t n = models_.size();
    if (n == 0) return result;

    // Rotate cursor across top preferred tier (first 3 non-cooldown models).
    std::vector<std::string> ordered;
    for (std::size_t i = 0; i < n; ++i) {
        ordered.push_back(models_[(cursor_ + i) % n]);
    }

    auto tryAdd = [&](const std::string& model, bool requireVision) {
        if (result.size() >= maxCount) return;
        for (const auto& r : result) if (r.model == model) return;
        auto it = health_.find(model);
        if (it != health_.end() && it->second.cooldownUntil > now) return;
        if (requireVision && !Contains(visionModels_, model)) return;
        WelfareModelPlan p;
        p.model = model;
        p.endpoint = kBaseUrl;
        p.apiKey.clear(); // Never send Bearer to Kilo free gateway.
        result.push_back(std::move(p));
    };

    if (needsVision) {
        for (const auto& v : VerifiedVisionModels()) {
            if (Contains(models_, v)) tryAdd(v, true);
        }
        for (const auto& m : ordered) tryAdd(m, true);
    }
    for (const auto& m : ordered) tryAdd(m, false);

    // If all are cooling down, allow fallback beyond cooldown for the highest priority models.
    for (const auto& m : models_) {
        if (result.size() >= maxCount) break;
        bool seen = false;
        for (const auto& r : result) if (r.model == m) seen = true;
        if (seen) continue;
        WelfareModelPlan p;
        p.model = m;
        p.endpoint = kBaseUrl;
        result.push_back(std::move(p));
    }
    return result;
}

bool QuickWelfareRouter::SupportsVision(const std::string& model) {
    std::lock_guard<std::mutex> lock(mutex_);
    return Contains(visionModels_, model);
}

void QuickWelfareRouter::ReportFailure(const std::string& model) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto& h = health_[model];
    ++h.failures;
    const std::uint64_t cooldownSecs = h.failures >= 2 ? 30ULL * 60ULL : 10ULL * 60ULL;
    h.cooldownUntil = NowMs() + cooldownSecs * 1000ULL;
    if (!models_.empty()) cursor_ = (cursor_ + 1) % std::min<std::size_t>(3, models_.size());
}

void QuickWelfareRouter::ReportSuccess(const std::string& model) {
    std::lock_guard<std::mutex> lock(mutex_);
    health_.erase(model);
    for (std::size_t i = 0; i < models_.size(); ++i) {
        if (models_[i] == model) {
            cursor_ = i % std::min<std::size_t>(3, models_.size());
            break;
        }
    }
}

BackupWelfareProvider::BackupWelfareProvider(std::shared_ptr<Aemeath::Services::IHttpClient> http) : http_(std::move(http)) {}

bool BackupWelfareProvider::ParseConfigIni(const std::string& text, std::string* apiKey, std::string* baseUrl) {
    std::istringstream in(text);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line = line.substr(3);
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string::npos) continue;
        const auto last = line.find_last_not_of(" \t");
        lines.push_back(line.substr(first, last - first + 1));
    }
    if (lines.size() < 2) return false;
    if (lines[1].rfind("https://", 0) != 0 && lines[1].rfind("http://", 0) != 0) return false;
    *apiKey = lines[0];
    *baseUrl = lines[1];
    while (!baseUrl->empty() && baseUrl->back() == '/') baseUrl->pop_back();
    return true;
}

std::string BackupWelfareProvider::SelectModel(bool intelligenceBoost, bool needsVision) {
    if (needsVision) return "agnes-2.5-flash";
    return intelligenceBoost ? "agnes-2.5-flash" : "agnes-2.0-flash";
}

BackupWelfareProvider::Credentials BackupWelfareProvider::Resolve(bool intelligenceBoost, bool needsVision, bool forceRefresh) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (cached_.ok && !forceRefresh) {
        cached_.model = SelectModel(intelligenceBoost, needsVision);
        return cached_;
    }
    static const std::vector<std::string> urls = {
        "https://github.com/MARK42IRPC/FlyingSnowVelvet-Aemeath/releases/download/RESC/free-token.ini",
        "https://gitee.com/Mark42IRPC/Aemeath-AIdeskpet/releases/download/RESC/free-token.ini",
    };
    Credentials best;
    std::string lastError;
    for (int attempt = 0; attempt < 3 && !best.ok; ++attempt) {
        for (const auto& url : urls) {
            HttpRequest req;
            req.method = HttpMethod::Get;
            req.url = url;
            req.timeoutSeconds = 10;
            const auto resp = http_->SendAsync(req).get();
            if (!resp.IsSuccess()) {
                lastError = "HTTP " + std::to_string(resp.statusCode);
                continue;
            }
            std::string key, base;
            if (ParseConfigIni(resp.BodyText(), &key, &base)) {
                best.ok = true;
                best.apiKey = key;
                best.baseUrl = base;
                best.sourceUrl = url;
                best.model = SelectModel(intelligenceBoost, needsVision);
                break;
            }
            lastError = "配置格式无效";
        }
    }
    if (best.ok) cached_ = best;
    else best.error = "备用福利 API 配置获取失败: " + lastError;
    return best;
}

} // namespace Aemeath::Infrastructure::Chat
