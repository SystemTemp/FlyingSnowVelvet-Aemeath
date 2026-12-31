#pragma once

#include "Aemeath/Application/DxUi.h"
#include "Aemeath/Core/Config/AppSettings.h"
#include "Aemeath/Core/Forum/ForumModels.h"
#include "Aemeath/Infrastructure/Forum/ForumApiClient.h"
#include "Aemeath/Infrastructure/Media/MusicService.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {
struct PanelActions {
    std::function<void(const Aemeath::Core::Config::AppSettings&)> onSaveSettings;
    std::function<void(const std::string& actionId)> onPlayAction; // idle/wave/happy/...
    std::function<void(const std::string& commandText)> onHashCommand; // world object commands
    std::function<void()> onClearMemory;
    std::function<void()> onOpenDataDir;
    std::function<void()> onCheckUpdate;
};

class ControlPanelWindow final {
public:
    void Initialize(
        std::shared_ptr<DxEngine> engine,
        std::shared_ptr<Aemeath::Infrastructure::Forum::ForumApiClient> forum,
        std::shared_ptr<Aemeath::Infrastructure::Media::MusicService> music,
        PanelActions actions);

    void Open(int tabIndex = 0, const Aemeath::Core::Config::AppSettings& settings = {});
    void Close();
    bool IsOpen() const noexcept { return open_; }
    std::shared_ptr<DxWindow> Window() const noexcept { return ui_ ? ui_->Window() : nullptr; }

    void Tick();
    bool HandleEvent(const fsdx_event& ev);

private:
    void Render();
    void WireHandlers();
    void RefreshMusicResults();
    void SearchForum(int page);
    void LoadForumPost(std::int64_t id);
    void SendForumPost();
    void SendForumReply(std::int64_t postId);

    std::shared_ptr<DxEngine> engine_;
    std::shared_ptr<PanelController> ui_;
    std::shared_ptr<Aemeath::Infrastructure::Forum::ForumApiClient> forum_;
    std::shared_ptr<Aemeath::Infrastructure::Media::MusicService> music_;
    PanelActions actions_;
    Aemeath::Core::Config::AppSettings settings_;
    bool open_ { false };
    int tab_ { 0 };

    // Music UI state
    std::vector<Aemeath::Infrastructure::Media::MusicTrack> musicResults_;
    std::atomic<bool> musicBusy_ { false };
    std::string musicStatus_;

    // Forum UI state
    std::vector<Aemeath::Core::Forum::ForumPost> forumPosts_;
    Aemeath::Core::Forum::ForumPost currentPost_;
    std::vector<Aemeath::Core::Forum::ForumReply> currentReplies_;
    bool viewingDetail_ { false };
    std::atomic<bool> forumBusy_ { false };
    std::string forumStatus_ { "点击「刷新帖子」加载社区留言墙" };
    int forumPage_ { 1 };
    std::int64_t pendingReplyPostId_ { 0 };
    std::string statusMsg_;
};

} // namespace Aemeath::Application
