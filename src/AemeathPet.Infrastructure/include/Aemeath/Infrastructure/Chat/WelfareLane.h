#pragma once

#include "Aemeath/Services/IHttpClient.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Aemeath::Infrastructure::Chat {

struct WelfareModelPlan {
    std::string model;
    std::string endpoint { "https://ai-gateway.kilo.ai/api/v1" };
    std::string apiKey; // Quick welfare must stay empty.
};

// Kilo free-model router (port of quick_welfare_api.py).
class QuickWelfareRouter final {
public:
    static constexpr const char* kBaseUrl = "https://ai-gateway.kilo.ai/api/v1";
    static constexpr std::uint64_t kListingTtlMs = 6ULL * 3600 * 1000;
    static constexpr std::uint64_t kListingRetryMs = 15ULL * 60 * 1000;

    explicit QuickWelfareRouter(std::shared_ptr<Aemeath::Services::IHttpClient> http);

    // Refreshes listing if TTL expired (synchronous, intended for background chat thread).
    void RefreshListingIfDue();
    std::vector<WelfareModelPlan> TurnModels(std::size_t maxCount, bool needsVision);
    bool SupportsVision(const std::string& model);
    void ReportFailure(const std::string& model);
    void ReportSuccess(const std::string& model);

    static std::vector<std::string> SortByIntelligence(const std::vector<std::string>& models);
    static std::vector<std::string> ParseFreeModels(const std::string& jsonBody, std::vector<std::string>* visionOut = nullptr);

private:
    struct Health {
        std::uint64_t cooldownUntil { 0 };
        int failures { 0 };
    };
    std::uint64_t NowMs() const;

    std::shared_ptr<Aemeath::Services::IHttpClient> http_;
    std::mutex mutex_;
    std::vector<std::string> models_;
    std::vector<std::string> visionModels_;
    std::uint64_t listingFetchedAt_ { 0 };
    std::uint64_t listingFailedAt_ { 0 };
    std::map<std::string, Health> health_;
    std::size_t cursor_ { 0 };
};

// Backup welfare (agnes-2.0 / agnes-2.5) resolved from GitHub/Gitee free-token.ini.
class BackupWelfareProvider final {
public:
    explicit BackupWelfareProvider(std::shared_ptr<Aemeath::Services::IHttpClient> http);

    struct Credentials {
        std::string apiKey;
        std::string baseUrl;
        std::string model;
        std::string sourceUrl;
        bool ok { false };
        std::string error;
    };

    Credentials Resolve(bool intelligenceBoost = false, bool needsVision = false, bool forceRefresh = false);
    static bool ParseConfigIni(const std::string& text, std::string* apiKey, std::string* baseUrl);
    static std::string SelectModel(bool intelligenceBoost, bool needsVision);

private:
    std::shared_ptr<Aemeath::Services::IHttpClient> http_;
    std::mutex mutex_;
    Credentials cached_;
};

} // namespace Aemeath::Infrastructure::Chat
