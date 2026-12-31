#include "Aemeath/Application/ControlPanelWindow.h"

#include "Aemeath/Application/SystemIntegration.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <thread>

namespace Aemeath::Application {
namespace {

void SeedSettingsIntoUi(PanelController* ui, const Aemeath::Core::Config::AppSettings& s) {
    ui->SetValue("petScale", std::to_string(s.pet.scale));
    ui->SetValue("topMost", s.pet.topMost ? "1" : "0");
    ui->SetValue("clickThrough", s.pet.clickThrough ? "1" : "0");
    ui->SetValue("opacity", std::to_string(s.pet.opacity));
    ui->SetValue("chatProvider", s.chat.provider);
    ui->SetValue("chatEndpoint", s.chat.endpoint);
    ui->SetValue("chatModel", s.chat.model);
    ui->SetValue("chatTemp", std::to_string(s.chat.temperature));
    ui->SetValue("chatTools", s.chat.enableToolCalls ? "1" : "0");
    ui->SetValue("voiceEnabled", s.voice.textToSpeechEnabled ? "1" : "0");
    ui->SetValue("musicProvider", s.music.onlineProvider);
    ui->SetValue("musicVolume", std::to_string(static_cast<int>(s.music.volume * 100)));
    std::string folders;
    for (const auto& f : s.music.localFolders) { if (!folders.empty()) folders += ";"; folders += f; }
    ui->SetValue("musicFolders", folders);
}

} // namespace

void ControlPanelWindow::Initialize(
    std::shared_ptr<DxEngine> engine,
    std::shared_ptr<Aemeath::Infrastructure::Forum::ForumApiClient> forum,
    std::shared_ptr<Aemeath::Infrastructure::Media::MusicService> music,
    PanelActions actions) {
    engine_ = std::move(engine);
    forum_ = std::move(forum);
    music_ = std::move(music);
    actions_ = std::move(actions);
}

void ControlPanelWindow::Open(int tabIndex, const Aemeath::Core::Config::AppSettings& settings) {
    settings_ = settings;
    tab_ = std::clamp(tabIndex, 0, 5);
    const auto screen = PrimaryScreenRect();
    if (!ui_ || !ui_->Window()) {
        DxWindowDesc desc;
        desc.name = "ControlPanel";
        desc.width = 980; desc.height = 680;
        desc.x = screen.x + (screen.w - desc.width) / 2;
        desc.y = screen.y + (screen.h - desc.height) / 2;
        desc.layer = LayerPanel;
        desc.toolWindow = false;
        desc.noActivate = false;
        auto win = engine_->CreateDxWindow(desc);
        if (!win) return;
        ui_ = std::make_shared<PanelController>(win);
        ui_->Title("飞行雪绒 · 控制中心");
        WireHandlers();
        SeedSettingsIntoUi(ui_.get(), settings_);
    }
    open_ = true;
    ui_->Show(true);
    musicStatus_ = music_ ? music_->StatusLine() : "";
    Render();
}

void ControlPanelWindow::Close() {
    open_ = false;
    if (ui_) ui_->Show(false);
}

void ControlPanelWindow::SearchForum(int page) {
    if (forumBusy_ || !forum_) return;
    forumPage_ = std::max(1, page);
    forumBusy_ = true;
    forumStatus_ = "正在加载帖子…";
    const int p = forumPage_;
    std::string kw = ui_ ? ui_->Value("searchKw") : "";
    auto forum = forum_;
    std::thread([this, forum, kw, p]() {
        try {
            Aemeath::Services::ForumPostQuery q;
            q.page = p; q.perPage = 12;
            q.keyword = kw.empty() ? std::optional<std::string>{} : std::optional<std::string>(kw);
            auto res = forum->ListPostsAsync(q).get();
            forumPosts_ = std::move(res.posts);
            viewingDetail_ = false;
            forumStatus_ = "第 " + std::to_string(p) + " 页 · 共 " + std::to_string(forumPosts_.size()) + " 条（点击条目查看详情）";
        } catch (const std::exception& ex) {
            forumStatus_ = std::string("加载失败：") + ex.what();
        }
        forumBusy_ = false;
        if (open_ && tab_ == 2) Render();
    }).detach();
}

void ControlPanelWindow::LoadForumPost(std::int64_t id) {
    if (forumBusy_ || !forum_) return;
    forumBusy_ = true;
    forumStatus_ = "正在读取帖子详情…";
    auto forum = forum_;
    std::thread([this, forum, id]() {
        try {
            currentPost_ = forum->GetPostAsync(id).get();
            Aemeath::Core::Forum::ForumReplyPage rp = forum->ListRepliesAsync(id, 1, 30).get();
            currentReplies_ = rp.replies;
            viewingDetail_ = true;
            forumStatus_ = "浏览 " + std::to_string(currentPost_.viewCount) + " · 回复 " + std::to_string(currentPost_.replyCount) + " · 赞 " + std::to_string(currentPost_.likeCount);
        } catch (const std::exception& ex) {
            forumStatus_ = std::string("读取失败：") + ex.what();
        }
        forumBusy_ = false;
        if (open_ && tab_ == 2) Render();
    }).detach();
}

void ControlPanelWindow::SendForumPost() {
    if (forumBusy_ || !forum_) return;
    const std::string title = ui_->Value("postTitle");
    const std::string body = ui_->Value("postBody");
    if (title.empty() || body.empty()) { forumStatus_ = "标题和正文不能为空"; Render(); return; }
    forumBusy_ = true;
    forumStatus_ = "正在发布帖子…";
    auto forum = forum_;
    std::vector<std::string> tags;
    const std::string tagsRaw = ui_->Value("postTags");
    std::size_t pos = 0;
    while (pos < tagsRaw.size()) {
        const auto next = tagsRaw.find(',', pos);
        std::string t = tagsRaw.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
        if (!t.empty()) tags.push_back(t);
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    std::thread([this, forum, title, body, tags]() {
        try {
            Aemeath::Services::CreateForumPostRequest r;
            r.title = title; r.content = body; r.tags = tags;
            auto created = forum->CreatePostAsync(r).get();
            forumStatus_ = "发布成功！帖子编号 #" + std::to_string(created.id);
            forumPage_ = 1;
            forumBusy_ = false;
            SearchForum(1);
            return;
        } catch (const std::exception& ex) {
            forumStatus_ = std::string("发布失败：") + ex.what();
        }
        forumBusy_ = false;
        if (open_ && tab_ == 2) Render();
    }).detach();
}

void ControlPanelWindow::SendForumReply(std::int64_t postId) {
    if (forumBusy_ || !forum_) return;
    const std::string body = ui_->Value("replyBody");
    if (body.empty()) return;
    forumBusy_ = true;
    auto forum = forum_;
    std::thread([this, forum, postId, body]() {
        try {
            Aemeath::Services::CreateForumReplyRequest r;
            r.content = body;
            forum->CreateReplyAsync(postId, r).get();
            ui_->SetValue("replyBody", "");
            forumBusy_ = false;
            LoadForumPost(postId);
        } catch (const std::exception& ex) {
            forumStatus_ = std::string("回复失败（需先登录或内容受限）：") + ex.what();
            forumBusy_ = false;
            if (open_ && tab_ == 2) Render();
        }
    }).detach();
}

void ControlPanelWindow::WireHandlers() {
    ui_->SetSubmitHandler([this](const std::string& id, const std::string& val) {
        if (id.rfind("tab_", 0) == 0) {
            tab_ = std::atoi(id.c_str() + 4);
            Render();
            return;
        }
        if (id == "savePet") {
            settings_.pet.scale = std::max(0.4, std::min(3.0, std::atof(val.c_str())));
            settings_.pet.topMost = (ui_->Value("topMost") == "1");
            settings_.pet.clickThrough = (ui_->Value("clickThrough") == "1");
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
            statusMsg_ = "桌宠设置已保存并生效";
        } else if (id == "toggleTop") {
            settings_.pet.topMost = !settings_.pet.topMost;
            ui_->SetValue("topMost", settings_.pet.topMost ? "1" : "0");
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
        } else if (id == "toggleThrough") {
            settings_.pet.clickThrough = !settings_.pet.clickThrough;
            ui_->SetValue("clickThrough", settings_.pet.clickThrough ? "1" : "0");
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
        } else if (id == "saveAi") {
            settings_.chat.provider = val.empty() ? "quick-welfare" : val;
            settings_.chat.endpoint = ui_->Value("chatEndpoint");
            settings_.chat.model = ui_->Value("chatModel");
            settings_.chat.temperature = std::clamp(std::atof(ui_->Value("chatTemp").c_str()), 0.0, 2.0);
            settings_.chat.enableToolCalls = ui_->Value("chatTools") == "1";
            settings_.voice.textToSpeechEnabled = ui_->Value("voiceEnabled") == "1";
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
            statusMsg_ = "AI 来源已切换为：" + settings_.chat.provider;
        } else if (id == "provWelfare") ui_->SetValue("chatProvider", "quick-welfare");
        else if (id == "provBackup") ui_->SetValue("chatProvider", "backup-welfare");
        else if (id == "provOpenAi") ui_->SetValue("chatProvider", "openai");
        else if (id == "provOllama") { ui_->SetValue("chatProvider", "ollama"); if (ui_->Value("chatEndpoint").empty()) ui_->SetValue("chatEndpoint", "http://localhost:11434"); }
        else if (id == "provRule") ui_->SetValue("chatProvider", "rule");
        else if (id == "provMock") ui_->SetValue("chatProvider", "mock");
        else if (id == "voiceToggleAi") {
            settings_.voice.textToSpeechEnabled = !settings_.voice.textToSpeechEnabled;
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
        }
        else if (id == "chatTools") {
            settings_.chat.enableToolCalls = !settings_.chat.enableToolCalls;
            ui_->SetValue("chatTools", settings_.chat.enableToolCalls ? "1" : "0");
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
        }
        else if (id.rfind("act_", 0) == 0) {
            if (actions_.onPlayAction) actions_.onPlayAction(id.substr(4));
        } else if (id == "clearMem") {
            if (actions_.onClearMemory) actions_.onClearMemory();
            statusMsg_ = "聊天记忆已清空";
        } else if (id.rfind("hash_", 0) == 0) {
            if (actions_.onHashCommand) actions_.onHashCommand(id.substr(5));
            Close();
            return;
        } else if (id.rfind("musicp_", 0) == 0) {
            settings_.music.onlineProvider = id.substr(8);
            ui_->SetValue("musicProvider", settings_.music.onlineProvider);
            music_->SetProvider(settings_.music.onlineProvider);
        } else if (id == "musicSearch") {
            if (musicBusy_) return;
            musicBusy_ = true;
            musicStatus_ = "正在搜索音乐…";
            Render();
            const std::string kw = ui_->Value("musicKw");
            std::thread([this, kw]() {
                std::string err;
                auto tracks = music_->Search(kw, 15, &err);
                musicResults_ = std::move(tracks);
                musicStatus_ = err.empty() ? ("找到 " + std::to_string(musicResults_.size()) + " 首歌曲（点击左侧条目立即播放）") : err;
                musicBusy_ = false;
                if (open_ && tab_ == 3) Render();
            }).detach();
            return;
        } else if (id.rfind("song_", 0) == 0) {
            const std::size_t idx = static_cast<std::size_t>(std::atoi(id.c_str() + 5));
            if (idx < musicResults_.size()) {
                auto track = musicResults_[idx];
                musicStatus_ = "正在播放：" + track.title + " - " + track.artist;
                std::thread([this, track]() {
                    std::string err;
                    if (!music_->Play(track, &err)) {
                        musicStatus_ = "播放失败：" + err;
                    } else {
                        musicStatus_ = music_->StatusLine();
                    }
                    if (open_ && tab_ == 3) Render();
                }).detach();
            }
        } else if (id == "musicPause") { music_->TogglePause(); musicStatus_ = music_->StatusLine(); }
        else if (id == "musicNext") { music_->PlayNext(); musicStatus_ = music_->StatusLine(); }
        else if (id == "musicStop") { music_->Stop(); musicStatus_ = "已停止播放"; }
        else if (id == "musicRandomLocal") {
            std::string err;
            if (!music_->PlayRandomLocal(&err)) musicStatus_ = err;
            else musicStatus_ = music_->StatusLine();
        } else if (id == "saveMusic") {
            settings_.music.localFolders.clear();
            const std::string raw = ui_->Value("musicFolders");
            std::size_t s = 0;
            while (s < raw.size()) {
                const auto e = raw.find(';', s);
                std::string folder = raw.substr(s, e == std::string::npos ? std::string::npos : e - s);
                if (!folder.empty()) settings_.music.localFolders.push_back(folder);
                if (e == std::string::npos) break;
                s = e + 1;
            }
            music_->SetLocalFolders(settings_.music.localFolders);
            settings_.music.volume = std::clamp(std::atof(ui_->Value("musicVolume").c_str()), 0.0, 100.0) / 100.0;
            music_->SetVolume(settings_.music.volume * 100.0);
            if (actions_.onSaveSettings) actions_.onSaveSettings(settings_);
            musicStatus_ = "音乐设置已保存";
        } else if (id == "openGame") {
            Close();
            if (actions_.onHashCommand) actions_.onHashCommand("游戏");
            return;
        } else if (id == "forumSearch") {
            SearchForum(1);
        } else if (id == "forumRefresh") {
            viewingDetail_ = false;
            SearchForum(forumPage_);
        } else if (id == "forumPrev") {
            viewingDetail_ = false;
            SearchForum(std::max(1, forumPage_ - 1));
        } else if (id == "forumNext") {
            viewingDetail_ = false;
            SearchForum(forumPage_ + 1);
        } else if (id == "forumBack") {
            viewingDetail_ = false;
            Render();
            return;
        } else if (id == "forumLogin") {
            if (!forum_) return;
            const std::string u = ui_->Value("forumUser"), p = ui_->Value("forumPass");
            forumStatus_ = "正在登录…";
            auto forum = forum_;
            std::thread([this, forum, u, p]() {
                try {
                    auto s = forum->LoginAsync(u, p).get();
                    forumStatus_ = "登录成功：" + s.user.displayName + "（@" + s.user.username + "）";
                } catch (const std::exception& ex) {
                    forumStatus_ = std::string("登录失败：") + ex.what();
                }
                if (open_ && tab_ == 2) Render();
            }).detach();
        } else if (id == "forumPublish") {
            SendForumPost();
        } else if (id == "forumLike") {
            if (viewingDetail_) {
                auto forum = forum_;
                const std::int64_t pid = currentPost_.id;
                std::thread([this, forum, pid]() {
                    try { forum->LikePostAsync(pid, true).get(); } catch (...) {}
                    if (open_ && tab_ == 2) LoadForumPost(pid);
                }).detach();
            }
        } else if (id == "forumReply") {
            if (viewingDetail_) SendForumReply(currentPost_.id);
        } else if (id == "checkUpdate") {
            Close();
            if (actions_.onCheckUpdate) actions_.onCheckUpdate();
            return;
        } else if (id == "openDataDir") {
            if (actions_.onOpenDataDir) actions_.onOpenDataDir();
        } else if (id.rfind("sys_", 0) == 0) {
            Close();
            if (actions_.onHashCommand) actions_.onHashCommand(id.substr(4));
            return;
        }
        if (open_) Render();
    });

    ui_->customClick = [this](float x, float y, bool right) {
        (void)right;
        if (tab_ == 2 && open_) {
            if (!viewingDetail_) {
                const int startY = 196;
                for (int i = 0; i < static_cast<int>(std::min<std::size_t>(5, forumPosts_.size())); ++i) {
                    const float top = static_cast<float>(startY + i * 48);
                    if (x >= 214 && x <= 920 && y >= top && y <= top + 44) {
                        LoadForumPost(forumPosts_[i].id);
                        return;
                    }
                }
            }
        }
    };
}

void ControlPanelWindow::Tick() {}

bool ControlPanelWindow::HandleEvent(const fsdx_event& ev) {
    if (!open_ || !ui_) return false;
    if (ev.type == FSDX_EVENT_CLOSE) { Close(); return true; }
    return ui_->HandleEvent(ev);
}

void ControlPanelWindow::Render() {
    if (!ui_ || !open_) return;
    ui_->BeginFrame();
    const char* tabs[6] = { "桌宠设置", "AI 对话", "论坛社区", "音乐播放", "世界物件", "游戏与系统" };
    for (int i = 0; i < 6; ++i) {
        ui_->Button("tab_" + std::to_string(i), tabs[i], 16, 60 + i * 44, 162, 36, false, true, i == tab_);
    }
    ui_->Card(192, 58, 770, 606);

    switch (tab_) {
    case 0: {
        ui_->Label("桌宠外观与状态", 214, 74, 500, 28, 18, {}, true);
        ui_->TextBox("petScale", 214, 118, 140, 34, "缩放倍率 如 1.0");
        ui_->Button("toggleTop", settings_.pet.topMost ? "窗口置顶：开启" : "窗口置顶：关闭", 374, 118, 180, 34, false, true, settings_.pet.topMost);
        ui_->Button("toggleThrough", settings_.pet.clickThrough ? "鼠标穿透：开启" : "鼠标穿透：关闭", 566, 118, 180, 34, false, true, settings_.pet.clickThrough);
        ui_->Button("savePet", "保存设置", 756, 118, 160, 34, true);

        ui_->Label("动作预览（点击触发）", 214, 176, 400, 26, 15, Aemeath::Dx::Color::Rgba(255, 180, 215), true);
        const char* ids[] = { "idle", "wave", "happy", "jumping", "boring", "play", "tape", "spinning", "singing1", "singing2" };
        const char* labels[] = { "待机", "挥手", "开心", "跳跃", "无聊", "玩耍", "录像带", "转圈", "唱歌1", "唱歌2" };
        for (int i = 0; i < 10; ++i) {
            ui_->Button("act_" + std::string(ids[i]), labels[i], 214 + (i % 5) * 144, 210 + (i / 5) * 44, 134, 36);
        }
        ui_->Label("左键点击桌宠触发互动动作，按住拖拽移动；右键打开菜单。", 214, 320, 720, 28, 13, Aemeath::Dx::Color::Rgba(200, 190, 215));
        ui_->Label("空格键或鼠标双击唤出输入框（支持中文输入法、#指令提示与 /命令执行）。", 214, 352, 720, 28, 13, Aemeath::Dx::Color::Rgba(200, 190, 215));
        ui_->Label(statusMsg_, 214, 612, 700, 26, 13, Aemeath::Dx::Color::Rgba(160, 240, 190), false);
        break;
    }
    case 1: {
        ui_->Label("AI 对话来源与参数", 214, 74, 500, 28, 18, {}, true);
        ui_->TextBox("chatProvider", 214, 110, 200, 34, "来源 id");
        ui_->Button("provWelfare", "快捷福利池", 424, 110, 110, 34);
        ui_->Button("provBackup", "备用福利", 542, 110, 100, 34);
        ui_->Button("provOpenAi", "OpenAI兼容", 650, 110, 110, 34);
        ui_->Button("provOllama", "Ollama", 768, 110, 80, 34);
        ui_->Button("provRule", "规则回复", 214, 154, 110, 32);
        ui_->Button("provMock", "Mock测试", 332, 154, 110, 32);

        ui_->Label("接口地址 Endpoint", 214, 204, 240, 22, 13, Aemeath::Dx::Color::Rgba(210,200,225));
        ui_->TextBox("chatEndpoint", 214, 228, 560, 34, "https://.../v1 或 http://localhost:11434");
        ui_->Label("模型 Model", 214, 274, 200, 22, 13, Aemeath::Dx::Color::Rgba(210,200,225));
        ui_->TextBox("chatModel", 214, 298, 330, 34, "模型名称");
        ui_->Label("温度", 558, 274, 80, 22, 13, Aemeath::Dx::Color::Rgba(210,200,225));
        ui_->TextBox("chatTemp", 558, 298, 80, 34, "0.7");
        ui_->Button("saveAi", "保存并应用", 660, 298, 120, 34, true);

        ui_->Button("chatTools", settings_.chat.enableToolCalls ? "工具调用：开启" : "工具调用：关闭", 214, 356, 180, 34, false, true, settings_.chat.enableToolCalls);
        ui_->Button("voiceToggleAi", settings_.voice.textToSpeechEnabled ? "SAPI 语音播报：开启" : "SAPI 语音播报：关闭", 410, 356, 200, 34, false, true, settings_.voice.textToSpeechEnabled);
        ui_->Label("API Key 放在数据目录 user/secrets/chat-api-key.txt（不写入 settings.json）。", 214, 412, 700, 24, 12.5f, Aemeath::Dx::Color::Rgba(195,185,212));
        ui_->Label("快捷福利池：无需密钥，6h 缓存模型清单，最多换 3 个模型，失败自动冷却。", 214, 444, 700, 24, 12.5f, Aemeath::Dx::Color::Rgba(195,185,212));
        ui_->Label("备用福利：GitHub/Gitee 双源取密钥，自动切换 agnes-2.0 / 2.5-flash。", 214, 472, 700, 24, 12.5f, Aemeath::Dx::Color::Rgba(195,185,212));
        ui_->Button("clearMem", "清空长期记忆", 214, 520, 160, 34);
        ui_->Label(statusMsg_, 214, 612, 700, 26, 13, Aemeath::Dx::Color::Rgba(160, 240, 190), false);
        break;
    }
    case 2: {
        ui_->Label("飞行雪绒留言墙 / 社区论坛", 214, 72, 420, 26, 17, {}, true);
        ui_->TextBox("forumUser", 560, 70, 120, 30, "用户名");
        ui_->TextBox("forumPass", 688, 70, 120, 30, "密码", false, true);
        ui_->Button("forumLogin", "登录", 816, 70, 100, 30, true);

        if (viewingDetail_) {
            ui_->Button("forumBack", "← 返回列表", 214, 112, 120, 32);
            ui_->Button("forumLike", "点赞 (" + std::to_string(currentPost_.likeCount) + ")", 344, 112, 140, 32);
            ui_->Label(currentPost_.title, 214, 154, 730, 30, 17, Aemeath::Dx::Color::Rgba(255, 190, 220), true);
            std::string bodyText = currentPost_.content;
            if (bodyText.size() > 1400) bodyText = bodyText.substr(0, 1400) + "…";
            ui_->Label(bodyText, 214, 192, 730, 236, 13, Aemeath::Dx::Color::Rgba(235, 228, 242));
            ui_->Label("回复 · " + forumStatus_, 214, 440, 720, 24, 12.5f, Aemeath::Dx::Color::Rgba(205, 195, 220));
            std::string replyPreview;
            for (std::size_t i = 0; i < std::min<std::size_t>(3, currentReplies_.size()); ++i) {
                replyPreview += "[" + currentReplies_[i].author.displayName + "] " + currentReplies_[i].content.substr(0, 90) + "\n";
            }
            ui_->Label(replyPreview, 214, 466, 730, 108, 12, Aemeath::Dx::Color::Rgba(225, 215, 235));
            ui_->TextBox("replyBody", 214, 582, 540, 36, "写下你的回复（需先登录）");
            ui_->Button("forumReply", "发送回复", 764, 582, 150, 36, true);
        } else {
            ui_->TextBox("searchKw", 214, 112, 250, 34, "搜索关键词");
            ui_->Button("forumSearch", "搜索", 472, 112, 80, 34, true);
            ui_->Button("forumRefresh", "刷新", 560, 112, 70, 34);
            ui_->Button("forumPrev", "上一页", 638, 112, 70, 34);
            ui_->Button("forumNext", "下一页", 714, 112, 70, 34);
            for (int i = 0; i < static_cast<int>(std::min<std::size_t>(5, forumPosts_.size())); ++i) {
                const auto& p = forumPosts_[i];
                ui_->Button("noop_post_" + std::to_string(i), p.title + "   ·  " + p.author.displayName + " · 💬" + std::to_string(p.replyCount),
                    214, 196 + i * 48, 706, 42);
            }
            if (forumPosts_.empty()) {
                ui_->Label(forumStatus_, 214, 204, 700, 40, 14, Aemeath::Dx::Color::Rgba(255, 200, 225));
            } else {
                ui_->Label(forumStatus_, 214, 434, 720, 24, 12, Aemeath::Dx::Color::Rgba(190, 180, 210));
            }
            ui_->TextBox("postTitle", 214, 466, 260, 32, "发帖标题");
            ui_->TextBox("postTags", 482, 466, 180, 32, "标签(逗号分隔)");
            ui_->TextBox("postBody", 214, 504, 560, 64, "正文内容", true);
            ui_->Button("forumPublish", "发布新帖", 790, 504, 140, 64, true);
        }
        break;
    }
    case 3: {
        ui_->Label("音乐点歌台（网易云 / QQ / 酷狗 / 本地）", 214, 72, 600, 28, 17, {}, true);
        ui_->TextBox("musicProvider", 214, 108, 120, 34, "netease");
        ui_->Button("musicp_netease", "网易云", 342, 108, 90, 34, false, true, settings_.music.onlineProvider == "netease");
        ui_->Button("musicp_qq", "QQ音乐", 440, 108, 90, 34, false, true, settings_.music.onlineProvider == "qq");
        ui_->Button("musicp_kugou", "酷狗", 538, 108, 90, 34, false, true, settings_.music.onlineProvider == "kugou");
        ui_->TextBox("musicKw", 640, 108, 160, 34, "歌名/歌手");
        ui_->Button("musicSearch", "搜索", 808, 108, 80, 34, true);

        ui_->Label(musicStatus_, 214, 152, 730, 26, 13, Aemeath::Dx::Color::Rgba(255, 195, 222));
        for (int i = 0; i < 8 && i < static_cast<int>(musicResults_.size()); ++i) {
            const auto& t = musicResults_[i];
            ui_->Button("song_" + std::to_string(i), std::to_string(i + 1) + ". " + t.title + " - " + t.artist,
                214, 184 + i * 34, 560, 30, i == 0, true);
            ui_->Label("[" + t.provider + "]", 786, 190 + i * 34, 110, 24, 11, Aemeath::Dx::Color::Rgba(180, 170, 200));
        }

        ui_->Button("musicPause", "播放/暂停", 214, 462, 120, 34);
        ui_->Button("musicNext", "下一曲", 344, 462, 110, 34);
        ui_->Button("musicStop", "停止", 464, 462, 90, 34);
        ui_->Button("musicRandomLocal", "随机本地歌", 564, 462, 130, 34);

        ui_->Label("本地音乐文件夹（多个用英文分号 ; 分隔）与默认音量", 214, 512, 600, 22, 12.5f, Aemeath::Dx::Color::Rgba(200, 190, 215));
        ui_->TextBox("musicFolders", 214, 538, 500, 32, "D:\\Music;D:\\我的歌单");
        ui_->TextBox("musicVolume", 722, 538, 60, 32, "70");
        ui_->Button("saveMusic", "保存", 794, 538, 100, 32);
        break;
    }
    case 4: {
        ui_->Label("世界对象生成（也可在桌宠输入框用 #命令 调用）", 214, 72, 700, 28, 17, {}, true);
        struct BtnInfo { const char* label; const char* cmd; };
        const BtnInfo cmds[] = {
            { "生成雪豹 x1", "雪豹 1" }, { "生成雪豹 x5", "雪豹 5" }, { "放置雪堆", "雪堆 1" },
            { "放置雪球 x8", "雪球 8" }, { "放置沙发", "沙发 1" }, { "放置摩托", "摩托 1" },
            { "倒计时闹钟 30秒", "闹钟 30" }, { "放置音响", "音响 1" }, { "切换沙发重力", "沙发重力" },
            { "清理桌面所有物件", "清理" },
        };
        for (int i = 0; i < 10; ++i) {
            ui_->Button("hash_" + std::string(cmds[i].cmd), cmds[i].label, 214 + (i % 3) * 244, 120 + (i / 3) * 62, 232, 48, i == 9);
        }
        ui_->Label("小贴士：雪球之间会碰撞弹跳，雪豹会跳跃追逐；宠物会主动走向雪豹、沙发或音响附近漫游。", 214, 420, 730, 40, 13, Aemeath::Dx::Color::Rgba(205, 195, 220));
        ui_->Label("摩托可用方向键 ← → 加速、↑ 跳跃。闹钟到期会响铃并在气泡中提醒。", 214, 456, 730, 28, 13, Aemeath::Dx::Color::Rgba(205, 195, 220));
        break;
    }
    case 5:
    default: {
        ui_->Label("游戏中心", 214, 72, 300, 28, 18, {}, true);
        ui_->Label("官方内置游戏包：拉海洛方块 v1.0.1", 214, 110, 500, 24, 14, Aemeath::Dx::Color::Rgba(255, 195, 222));
        ui_->Label("10×20 棋盘 · 加权随机器 · 6 个角色技能槽 · 冲击 915800 纪录", 214, 140, 730, 26, 12.5f, Aemeath::Dx::Color::Rgba(205, 195, 220));
        ui_->Button("openGame", "启动 拉海洛方块", 214, 180, 240, 44, true);

        ui_->Label("系统维护", 214, 252, 300, 26, 18, {}, true);
        ui_->Button("checkUpdate", "检查更新（GitHub Release）", 214, 290, 240, 38);
        ui_->Button("openDataDir", "打开用户数据目录", 464, 290, 200, 38);
        ui_->Button("sys_游戏模式", "切换低干扰游戏模式", 214, 340, 200, 38);
        ui_->Button("sys_穿透", "切换鼠标穿透", 424, 340, 180, 38);
        ui_->Button("sys_重载", "重载动画资源", 614, 340, 180, 38);
        ui_->Button("sys_退出", "退出桌宠", 214, 390, 220, 38);
        break;
    }
    }
    ui_->EndFrame();
}

} // namespace Aemeath::Application
