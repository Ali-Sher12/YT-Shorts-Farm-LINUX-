// ---------------------------------------------------------------------------
// BallFarm -- main.cpp
//
// One window: settings on the left, live preview on the right.
//   Editing    -> change anything, the preview shows the starting layout
//   Running    -> ONE round is simulated (and recorded if you asked for it)
//   Finalizing -> the video is being glued together with its audio (worker thread)
// ---------------------------------------------------------------------------
#include <SFML/Graphics.hpp>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <memory>
#include <random>

#include "assets.h"
#include "audio.h"
#include "config.h"
#include "recorder.h"
#include "sim.h"
#include "ui.h"

namespace fs = std::filesystem;

struct FinalResult {
    bool ok = false;
    std::string error, path;
    std::uintmax_t bytes = 0;
    std::uint64_t frames = 0;
    int fps = 60;
};

class App {
public:
    App(std::string configPath, std::string dataDir) : configPath_(std::move(configPath)), dataDir_(std::move(dataDir)) {}

    void setAutoRun(bool v) { autoRun_ = v; }

    int run() {
        window_.create(sf::VideoMode({1560, 940}), "BallFarm - hero ball round maker", sf::Style::Default);
        window_.setFramerateLimit(60);
        if (!ImGui::SFML::Init(window_, false)) {
            std::cerr << "Could not start the GUI.\n";
            return 1;
        }
        assets_.load(dataDir_);
        setupFont();
        ui::ApplyTheme();
        ImGui::GetIO().IniFilename = nullptr;
        maxTex_ = (int)sf::Texture::getMaximumSize();

        ffmpeg_ = rec::findFfmpeg();
        loadPresets();
        restoreSession();
        if (!assets_.problems.empty()) setStatus(std::to_string(assets_.problems.size()) + " asset problem(s) - see the Info tab.", true);

        sf::Clock clock;
        while (window_.isOpen()) {
            while (const std::optional event = window_.pollEvent()) {
                ImGui::SFML::ProcessEvent(window_, *event);
                if (event->is<sf::Event::Closed>()) window_.close();
            }
            const sf::Time dt = clock.restart();
            ImGui::SFML::Update(window_, dt);

            if (autoRun_ && !autoStarted_) {            // --run: record one round, then quit
                autoStarted_ = true;
                startRound(true);
                if (mode_ == Mode::Editing) { exitCode_ = 1; window_.close(); }
            }
            tick(dt.asSeconds());
            if (autoStarted_ && autoRun_ && mode_ == Mode::Editing && window_.isOpen()) {
                std::cout << status_ << "\n";
                if (statusError_) exitCode_ = 1;
                window_.close();
            }
            drawUI();

            window_.clear(sf::Color(18, 19, 26));
            ImGui::SFML::Render(window_);
            window_.display();
        }
        saveSession();
        run_.reset();
        recorder_.reset();
        if (job_.valid()) job_.wait();
        ImGui::SFML::Shutdown();
        return exitCode_;
    }

private:
    enum class Mode { Editing, Running, Finalizing };

    // =====================================================================
    // setup helpers
    // =====================================================================
    void setupFont() {
        ImGuiIO& io = ImGui::GetIO();
        io.Fonts->Clear();
        if (assets_.haveFont) io.Fonts->AddFontFromFileTTF(assets_.fontPath.c_str(), 17.f);
        else io.Fonts->AddFontDefault();
        (void)ImGui::SFML::UpdateFontTexture();
    }

    void setStatus(const std::string& s, bool error = false) {
        status_ = s;
        statusError_ = error;
    }

    void loadPresets() {
        bool opened = false;
        presets_ = loadConfig(configPath_, &opened);
        presetIdx_ = 0;
        cfg_ = presets_[0];
        syncQuickFromConfig();
        if (opened) setStatus("Loaded " + std::to_string(presets_.size()) + " preset(s) from " + configPath_);
        else setStatus("No " + configPath_ + " yet - starting with defaults. Use 'Save preset' to create it.");
    }

    void syncQuickFromConfig() {
        for (size_t i = 0; i < heroDefs().size(); ++i) {
            quickSel_[i] = false;
            for (const BallSpec& b : cfg_.balls)
                if (b.type == heroDefs()[i].key) quickSel_[i] = true;
        }
        quickCount_ = std::clamp((int)cfg_.balls.size(), 1, 16);
    }

    bool writePresets() {
        if (!saveConfig(configPath_, presets_)) {
            setStatus("Could not write " + configPath_, true);
            return false;
        }
        return true;
    }

    // =====================================================================
    // output file name
    // =====================================================================
    static std::string safeName(const std::string& s) {
        std::string out;
        for (char c : s) {
            if (std::isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') out += c;
            else if (c == ' ') out += '_';
        }
        return out.empty() ? "round" : out;
    }
    // Next free number in the folder: if it holds 1.mp4 and 2.mp4 the answer is 3.
    static int nextVideoNumber(const std::string& folder) {
        int best = 0;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(folder, ec)) {
            const std::string stem = e.path().stem().string();
            if (!stem.empty() && stem.size() < 9 && std::all_of(stem.begin(), stem.end(), ::isdigit))
                best = std::max(best, std::stoi(stem));
        }
        return best + 1;
    }
    // Where this round's video goes. No file name given -> "<folder>/<next number>.mp4".
    std::string outputPath(const RoundConfig& c) const {
        const std::string folder = c.outputFolder.empty() ? "Videos" : c.outputFolder;
        if (c.outputFile.empty()) return (fs::path(folder) / (std::to_string(nextVideoNumber(folder)) + ".mp4")).string();
        std::string p = c.outputFile;
        if (fs::path(p).extension().empty()) p += ".mp4";
        if (!fs::path(p).has_parent_path()) p = (fs::path(folder) / p).string();
        return p;
    }

    // ---- remember the settings between sessions ----
    void saveSession() { (void)saveConfig("last_session.txt", {cfg_}); }
    void restoreSession() {
        bool ok = false;
        const std::vector<RoundConfig> s = loadConfig("last_session.txt", &ok);
        if (!ok || s.empty()) return;
        cfg_ = s[0];
        syncQuickFromConfig();
        setStatus("Restored your settings from last time.");
    }

    // =====================================================================
    // the offscreen canvas (the video frame). It does NOT depend on monitor size.
    // =====================================================================
    bool ensureCanvas(int w, int h) {
        if (rt_.getSize() == sf::Vector2u((unsigned)w, (unsigned)h)) return true;
        sf::ContextSettings cs;
        cs.antiAliasingLevel = 4;
        if (!rt_.resize({(unsigned)w, (unsigned)h}, cs)) {
            cs.antiAliasingLevel = 0;
            if (!rt_.resize({(unsigned)w, (unsigned)h}, cs)) return false;
        }
        rt_.setSmooth(true);
        return true;
    }

    // =====================================================================
    // per-frame work
    // =====================================================================
    void tick(float dt) {
        switch (mode_) {
            case Mode::Running: stepRun(dt); break;
            case Mode::Finalizing: pollJob(); break;
            case Mode::Editing: refreshPreview(); break;
        }
    }

    void refreshPreview() {
        std::string sig = roundToText(cfg_);
        if (bannerPreview_) sig += "|banner";
        const bool changed = sig != lastSig_;
        if (changed) {
            lastSig_ = sig;
            holdPreview_ = false;
            if (!bannerPreview_) bannerFrame_ = 0;
        }
        if (holdPreview_) return;               // keep showing the finished round
        if (!changed && !bannerPreview_) return;

        RoundConfig c = cfg_;
        sanitize(c);
        if (c.screenWidth > maxTex_ || c.screenHeight > maxTex_ || !ensureCanvas(c.screenWidth, c.screenHeight)) {
            canvasOk_ = false;
            return;
        }
        canvasOk_ = true;
        if (c.balls.empty()) {
            rt_.clear(sf::Color(10, 10, 14));
            rt_.display();
            return;
        }
        preview_ = std::make_unique<sim::Simulation>(c, assets_);
        if (bannerPreview_) {
            preview_->previewBanner(bannerFrame_);
            bannerFrame_ = (bannerFrame_ + 1) % std::max(60, c.winnerDisplayFrames + 30);
        }
        preview_->render(rt_);
        rt_.display();
    }

    void startRound(bool wantRecord) {
        const std::vector<std::string> errs = validateRound(cfg_);
        if (!errs.empty()) {
            setStatus(errs[0], true);
            return;
        }
        RoundConfig c = cfg_;
        sanitize(c);
        if (c.screenWidth > maxTex_ || c.screenHeight > maxTex_) {
            setStatus("Screen size is bigger than your graphics card allows (" + std::to_string(maxTex_) + ").", true);
            return;
        }
        if (!ensureCanvas(c.screenWidth, c.screenHeight)) {
            setStatus("Could not create the video canvas - try a smaller screen size.", true);
            return;
        }

        recording_ = false;
        if (wantRecord && c.record) {
            ffmpeg_ = rec::findFfmpeg();
            if (ffmpeg_.empty()) {
                setStatus("ffmpeg not found. Put it in ./bin/ffmpeg, install it, or untick 'Record video'.", true);
                return;
            }
            outPath_ = outputPath(c);
            std::error_code ec;
            if (fs::path(outPath_).has_parent_path()) fs::create_directories(fs::path(outPath_).parent_path(), ec);
            recorder_ = std::make_unique<VideoRecorder>();
            std::string err;
            if (!recorder_->begin(ffmpeg_, outPath_, (unsigned)c.screenWidth, (unsigned)c.screenHeight, c.fps,
                                  c.videoCrf, c.videoPreset, err)) {
                recorder_.reset();
                setStatus(err, true);
                return;
            }
            recording_ = true;
        }
        saveSession();
        run_ = std::make_unique<sim::Simulation>(c, assets_);
        preview_.reset();
        bannerPreview_ = false;
        holdPreview_ = true;
        acc_ = 0.0;
        lastOutcome_.clear();
        mode_ = Mode::Running;
        setStatus(recording_ ? "Recording to " + outPath_ + " ..." : "Running preview (nothing is saved) ...");
    }

    void stepRun(float dt) {
        if (!run_) { mode_ = Mode::Editing; return; }
        const double frameDt = 1.0 / std::max(1, run_->config().fps);
        bool stepped = false, failed = false;

        auto one = [&]() {
            run_->step();
            stepped = true;
            if (recording_) {
                run_->render(rt_);
                rt_.display();
                if (!recorder_->addFrame(rt_.getTexture())) {
                    failed = true;
                    return false;
                }
            }
            return true;
        };

        if (realtime_) {
            acc_ += dt;
            int n = 0;
            while (acc_ >= frameDt && n < 4 && !run_->finished()) {
                acc_ -= frameDt;
                ++n;
                if (!one()) break;
            }
            if (acc_ > 0.25) acc_ = 0.0;
        } else {
            sf::Clock budget;     // work for ~14 ms, then let the GUI breathe
            do {
                if (!one()) break;
            } while (budget.getElapsedTime().asMilliseconds() < 14 && !run_->finished());
        }

        if (failed) {
            recorder_.reset();
            run_.reset();
            mode_ = Mode::Editing;
            setStatus("ffmpeg stopped unexpectedly - round aborted. Is the disk full?", true);
            return;
        }
        if (stepped && !recording_) {          // preview-only: draw just the newest frame
            run_->render(rt_);
            rt_.display();
        }
        if (run_->finished()) finishRun(true);
    }

    void finishRun(bool save) {
        if (!run_) return;
        const sim::Outcome o = run_->outcome();
        const int fps = run_->config().fps;
        lastOutcome_ = o.winners.empty() ? "Draw" : o.names;
        const double secs = (double)run_->frames() / fps;

        if (recording_ && save) {
            AudioLog audio = run_->audio();       // copy: the worker thread keeps its own
            job_ = std::async(std::launch::async,
                              [rec = std::move(recorder_), audio = std::move(audio), out = outPath_, fps]() mutable {
                                  FinalResult r;
                                  r.path = out;
                                  r.fps = fps;
                                  r.ok = rec->finish(audio, r.error);
                                  r.frames = rec->frames();
                                  std::error_code ec;
                                  if (r.ok) r.bytes = fs::file_size(out, ec);
                                  return r;
                              });
            recorder_.reset();
            mode_ = Mode::Finalizing;
            setStatus("Finishing the video (mixing audio) ...");
        } else {
            if (recorder_) recorder_->abort();
            recorder_.reset();
            mode_ = Mode::Editing;
            char buf[200];
            std::snprintf(buf, sizeof buf, "Round finished after %.1f s. Result: %s", secs, lastOutcome_.c_str());
            setStatus(recording_ ? "Discarded. (" + std::string(buf) + ")" : buf);
        }
        run_.reset();
        recording_ = false;
        holdPreview_ = true;   // keep the last picture on screen until you change something
    }

    void pollJob() {
        if (!job_.valid()) { mode_ = Mode::Editing; return; }
        if (job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const FinalResult r = job_.get();
        mode_ = Mode::Editing;
        if (!r.ok) {
            setStatus("Saving failed: " + r.error, true);
            return;
        }
        char buf[400];
        std::snprintf(buf, sizeof buf, "Saved %s  (%.1f s, %.1f MB). Winner: %s", r.path.c_str(),
                      (double)r.frames / r.fps, (double)r.bytes / (1024.0 * 1024.0), lastOutcome_.c_str());
        setStatus(buf);
        lastSaved_ = r.path;
    }

    // =====================================================================
    // GUI
    // =====================================================================
    void drawUI() {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::Begin("root", nullptr, flags);

        drawTopBar();
        ImGui::Separator();

        const float footer = ImGui::GetFrameHeightWithSpacing() + 8.f;
        const float leftW = std::clamp(ImGui::GetContentRegionAvail().x * 0.41f, 440.f, 640.f);

        ImGui::BeginChild("settings", ImVec2(leftW, -footer), ImGuiChildFlags_Borders);
        ImGui::BeginDisabled(mode_ != Mode::Editing);
        drawTabs();
        ImGui::EndDisabled();
        ImGui::EndChild();

        ImGui::SameLine();
        ImGui::BeginChild("preview", ImVec2(0, -footer), ImGuiChildFlags_Borders);
        drawPreviewPanel();
        ImGui::EndChild();

        // footer
        if (statusError_) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.5f, 0.4f, 1.f));
        ImGui::TextUnformatted(status_.c_str());
        if (statusError_) ImGui::PopStyleColor();
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 260.f);
        if (ffmpeg_.empty()) ImGui::TextColored(ImVec4(1.f, 0.6f, 0.3f, 1.f), "ffmpeg: not found");
        else ImGui::TextDisabled("ffmpeg: %s", ffmpeg_.c_str());

        ImGui::End();
    }

    // ---------------------------------------------------------------- top bar
    void drawTopBar() {
        const bool editing = mode_ == Mode::Editing;

        // Presets row
        ImGui::BeginDisabled(!editing);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Preset");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(230.f);
        std::vector<std::string> names;
        for (const RoundConfig& p : presets_) names.push_back(p.name);
        ui::Combo("##preset", &presetIdx_, names);
        ImGui::SameLine();
        if (ImGui::Button("Load") && presetIdx_ >= 0 && presetIdx_ < (int)presets_.size()) {
            cfg_ = presets_[presetIdx_];
            syncQuickFromConfig();
            setStatus("Loaded preset '" + cfg_.name + "'.");
        }
        ImGui::SameLine();
        if (ImGui::Button("Save preset")) {
            bool found = false;
            for (size_t i = 0; i < presets_.size(); ++i)
                if (presets_[i].name == cfg_.name) { presets_[i] = cfg_; presetIdx_ = (int)i; found = true; }
            if (!found) { presets_.push_back(cfg_); presetIdx_ = (int)presets_.size() - 1; }
            if (writePresets()) setStatus("Saved preset '" + cfg_.name + "' to " + configPath_);
        }
        ui::Help("Stores the current settings under the round's name (in the Round tab) and writes the config file.");
        ImGui::SameLine();
        if (ImGui::Button("New")) {
            cfg_ = RoundConfig();
            cfg_.name = "New round";
            generateBalls(cfg_, 2, {"superman", "homelander"});
            syncQuickFromConfig();
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete") && presets_.size() > 1 && presetIdx_ < (int)presets_.size()) {
            presets_.erase(presets_.begin() + presetIdx_);
            presetIdx_ = std::clamp(presetIdx_, 0, (int)presets_.size() - 1);
            if (writePresets()) setStatus("Deleted preset.");
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170.f);
        ImGui::InputText("##cfgpath", &configPath_);
        ImGui::SameLine();
        if (ImGui::Button("Reload file")) loadPresets();
        ImGui::EndDisabled();

        // Run row
        const bool rec = cfg_.record;
        if (editing) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.18f, 0.18f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.25f, 0.25f, 1.f));
            if (ImGui::Button(rec ? "  Record round  " : "  Run round  ")) startRound(true);
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            if (ImGui::Button("Preview only")) startRound(false);
            ui::Help("Runs the round on screen without saving a video.");
            ImGui::SameLine();
            if (ImGui::Button(bannerPreview_ ? "Stop winner preview" : "Preview winner screen")) {
                bannerPreview_ = !bannerPreview_;
                holdPreview_ = false;
                lastSig_.clear();
            }
        } else if (mode_ == Mode::Running) {
            if (ImGui::Button("  Stop & save  ")) {
                if (run_) { run_->finishNow(); finishRun(true); }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard")) {
                if (recorder_) recorder_->abort();
                recorder_.reset();
                run_.reset();
                recording_ = false;
                mode_ = Mode::Editing;
                holdPreview_ = false;
                lastSig_.clear();
                setStatus("Round discarded.");
            }
            ImGui::SameLine();
            ImGui::Checkbox("Real-time speed", &realtime_);
            ui::Help("Off = as fast as the computer can go. On = one frame per 1/fps second so you can watch it live.");
        } else {
            ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.f, 1.f), "Finishing the video ... please wait");
        }
        if (!lastSaved_.empty() && editing) {
            ImGui::SameLine();
            if (ImGui::Button("Open output folder")) {
                fs::path dir = fs::path(lastSaved_).has_parent_path() ? fs::path(lastSaved_).parent_path() : fs::path(".");
                std::string cmd = "xdg-open " + rec::shellQuote(dir.string()) + " >/dev/null 2>&1 &";
                (void)std::system(cmd.c_str());
            }
        }
    }

    // ---------------------------------------------------------------- tabs
    void drawTabs() {
        if (!ImGui::BeginTabBar("tabs")) return;
        if (ImGui::BeginTabItem("Round"))   { tabRound();   ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Heroes"))  { tabHeroes();  ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Arena"))   { tabArena();   ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Powers"))  { tabPowers();  ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Audio"))   { tabAudio();   ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Video"))   { tabVideo();   ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Info"))    { tabInfo();    ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }

    // ------------------------------------------------------------- Round tab
    void tabRound() {
        ImGui::SeparatorText("Round");
        ImGui::InputText("Name", &cfg_.name);
        ui::Help("Used for the preset and for the default video file name.");

        ImGui::SeparatorText("How does it end?");
        static const char* labels[] = {"Last one standing", "First death ends the round", "A chosen hero dies",
                                       "Everybody dies (draw)"};
        static const WinCondition conds[] = {WinCondition::OnlyOneLives, WinCondition::AnyOneDies,
                                             WinCondition::OneCertainDies, WinCondition::AllDie};
        int ci = 0;
        for (int i = 0; i < 4; ++i)
            if (conds[i] == cfg_.winCondition) ci = i;
        if (ImGui::BeginCombo("Win condition", labels[ci])) {
            for (int i = 0; i < 4; ++i)
                if (ImGui::Selectable(labels[i], i == ci)) cfg_.winCondition = conds[i];
            ImGui::EndCombo();
        }
        if (cfg_.winCondition == WinCondition::OneCertainDies) {
            std::vector<std::string> keys;
            for (const BallSpec& b : cfg_.balls)
                if (std::find(keys.begin(), keys.end(), b.type) == keys.end()) keys.push_back(b.type);
            if (!keys.empty()) {
                int ti = 0;
                for (size_t i = 0; i < keys.size(); ++i)
                    if (keys[i] == cfg_.winTarget) ti = (int)i;
                std::vector<std::string> pretty;
                for (const auto& k : keys) pretty.push_back(prettyHero(k));
                if (ui::Combo("Target hero", &ti, pretty) || cfg_.winTarget.empty()) cfg_.winTarget = keys[ti];
                ui::Help("The round ends when every ball of this hero is dead. Everybody still alive wins.");
            }
        }
        for (const std::string& e : validateRound(cfg_)) ui::Warn(e);

        ImGui::SeparatorText("Winner screen");
        ImGui::InputText("Title", &cfg_.winnerTitle);
        ui::Help("Big text above the winner's picture. With several winners 'WINNER' becomes 'WINNERS'.");
        ui::Frames("Wait before banner", &cfg_.postDeathIdleFrames, 0, 600, cfg_.fps,
                   "After the result is decided the balls keep bouncing for a moment (so the death animation can finish).");
        ui::Frames("Banner duration", &cfg_.winnerDisplayFrames, 30, 900, cfg_.fps);
        ImGui::TextDisabled("Use 'Preview winner screen' at the top to see it.");

        ImGui::SeparatorText("Safety & randomness");
        ui::Float("Max round length (s)", &cfg_.maxRoundSeconds, 0.f, 600.f,
                  "If nobody has won by then, the healthiest hero wins. 0 = no limit.", "%.0f");
        ImGui::InputInt("Random seed", &cfg_.seed);
        ui::Help("0 = different every time. Any other number makes the round repeat exactly.");
        ui::Float("Random start speed", &cfg_.randomStartSpeed, 0.f, 60.f,
                  "Balls that start with speed 0 get a push in a random direction. Useful when gravity is off.", "%.1f");
    }

    // ------------------------------------------------------------ Heroes tab
    void tabHeroes() {
        const auto& defs = heroDefs();
        for (const std::string& e : validateRound(cfg_)) ui::Warn(e);

        ImGui::SeparatorText("Quick lineup");
        ImGui::TextWrapped("Tick heroes, choose how many balls, press Generate. The heroes are used in turn.");
        for (size_t i = 0; i < defs.size(); ++i) {
            ImGui::Image(assets_.face.at(defs[i].key), sf::Vector2f(22.f, 22.f));
            ImGui::SameLine();
            ImGui::Checkbox(defs[i].name, &quickSel_[i]);
        }
        ImGui::SliderInt("How many heroes", &quickCount_, 1, 16);
        if (ImGui::Button("Generate lineup")) {
            std::vector<std::string> types;
            for (size_t i = 0; i < defs.size(); ++i)
                if (quickSel_[i]) types.push_back(defs[i].key);
            if (types.empty()) setStatus("Tick at least one hero first.", true);
            else {
                generateBalls(cfg_, quickCount_, types);
                setStatus("Lineup of " + std::to_string(quickCount_) + " generated.");
            }
        }
        ui::Float("Size for new heroes", &cfg_.defaultDim, 20.f, 400.f, "Diameter in pixels.", "%.0f");

        ImGui::SeparatorText("Add one hero");
        for (size_t i = 0; i < defs.size(); ++i) {
            ImGui::PushID((int)i);
            if (ImGui::ImageButton("add", assets_.face.at(defs[i].key), sf::Vector2f(46.f, 46.f))) {
                BallSpec b;
                b.type = defs[i].key;
                b.dim = cfg_.defaultDim;
                cfg_.balls.push_back(b);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add %s", defs[i].name);
            ImGui::PopID();
            ImGui::SameLine();
        }
        ImGui::NewLine();

        ImGui::SeparatorText(("Lineup (" + std::to_string(cfg_.balls.size()) + ")").c_str());
        if (ImGui::Button("Clear all")) cfg_.balls.clear();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.f);
        ImGui::SliderFloat("##rndspeed", &randSpeed_, 5.f, 60.f, "speed %.0f");
        ImGui::SameLine();
        if (ImGui::Button("Randomize velocities")) {
            std::uniform_real_distribution<float> ang(0.f, 6.2831853f);
            for (BallSpec& b : cfg_.balls) {
                const float a = ang(uiRng_);
                b.vx = std::cos(a) * randSpeed_;
                b.vy = std::sin(a) * randSpeed_;
            }
        }

        int removeIdx = -1, dupIdx = -1, upIdx = -1, downIdx = -1;
        const sim::Layout lay = sim::computeLayout(cfg_);
        for (size_t i = 0; i < cfg_.balls.size(); ++i) {
            BallSpec& b = cfg_.balls[i];
            const HeroDef* h = findHero(b.type) ? findHero(b.type) : &defs[0];
            ImGui::PushID((int)i);
            ImGui::Image(assets_.face.at(h->key), sf::Vector2f(24.f, 24.f));
            ImGui::SameLine();
            const std::string title = std::to_string(i + 1) + ".  " + h->name + "###ball";
            if (ImGui::CollapsingHeader(title.c_str())) {
                int hi = heroIndex(b.type);
                std::vector<std::string> hn;
                for (const HeroDef& d : defs) hn.push_back(d.name);
                if (ui::Combo("Hero", &hi, hn)) b.type = defs[hi].key;
                ui::Float("Size", &b.dim, 20.f, 400.f, "Diameter in pixels.", "%.0f");
                ImGui::Checkbox("Take damage from same", &b.takesSameDamage);
                ui::Help("Off (default): attacks from the same kind of hero pass through this ball. "
                         "E.g. Batman's batarangs and Hulk's smashes do not hurt another Batman / Hulk.");

                // Custom picture for this ball
                {
                    std::vector<std::string> imgs = {"(hero's own picture)"};
                    for (const std::string& f : assets_.imageFiles) imgs.push_back(f);
                    int ii = 0;
                    for (size_t k = 1; k < imgs.size(); ++k)
                        if (imgs[k] == b.image) ii = (int)k;
                    if (!b.image.empty() && ii == 0) { imgs.push_back(b.image); ii = (int)imgs.size() - 1; }
                    if (ui::Combo("Picture", &ii, imgs)) b.image = ii == 0 ? "" : imgs[ii];
                    ui::Help("Any picture in Data/Images. To use your own, copy it into that folder and restart the program.");
                }

                bool autoPos = b.x < 0.f || b.y < 0.f;
                if (ImGui::Checkbox("Auto start position", &autoPos)) {
                    if (autoPos) b.x = b.y = -1.f;
                    else { b.x = lay.center.x; b.y = lay.center.y; }
                }
                ui::Help("Automatic = spread evenly on a ring in the middle of the arena.");
                if (!autoPos) {
                    ui::Float("Start X", &b.x, 0.f, (float)cfg_.screenWidth, nullptr, "%.0f");
                    ui::Float("Start Y", &b.y, 0.f, (float)cfg_.screenHeight, nullptr, "%.0f");
                }
                ui::Float("Start speed X", &b.vx, -80.f, 80.f, nullptr, "%.1f");
                ui::Float("Start speed Y", &b.vy, -80.f, 80.f, nullptr, "%.1f");
                ui::Optional("Health", &b.health, h->health, 1.f, 100.f, "%.0f", "Auto = the hero's own health.");
                ui::Optional("Bounciness", &b.restitution, cfg_.e + h->bounceBonus, 0.f, 10.f, "%.2f");
                ui::Optional("Speed limit", &b.vmax, cfg_.ballTerminalVelocity * h->speedScale, 1.f, 100.f, "%.1f");
                ui::Optional("Roll speed", &b.rotConst,
                             h->ability == Ability::Laser ? cfg_.supermanRotationConst : cfg_.rotationSpeedBall, 0.f, 0.2f,
                             "%.3f", "How fast the ball spins as it moves sideways. For Superman/Homelander this also sweeps the laser.");

                if (ImGui::Button("Duplicate")) dupIdx = (int)i;
                ImGui::SameLine();
                if (ImGui::Button("Remove")) removeIdx = (int)i;
                ImGui::SameLine();
                if (ImGui::Button("Move up")) upIdx = (int)i;
                ImGui::SameLine();
                if (ImGui::Button("Move down")) downIdx = (int)i;
            }
            ImGui::PopID();
        }
        if (dupIdx >= 0) cfg_.balls.insert(cfg_.balls.begin() + dupIdx, cfg_.balls[dupIdx]);
        else if (removeIdx >= 0) cfg_.balls.erase(cfg_.balls.begin() + removeIdx);
        else if (upIdx > 0) std::swap(cfg_.balls[upIdx], cfg_.balls[upIdx - 1]);
        else if (downIdx >= 0 && downIdx + 1 < (int)cfg_.balls.size()) std::swap(cfg_.balls[downIdx], cfg_.balls[downIdx + 1]);
    }

    // ------------------------------------------------------------- Arena tab
    void tabArena() {
        struct Preset { const char* label; int w, h; };
        static const Preset presets[] = {{"Vertical 1155 x 2200 (original)", 1155, 2200}, {"Vertical 1080 x 1920 (9:16)", 1080, 1920},
                                         {"Vertical 1080 x 1350 (4:5)", 1080, 1350},      {"Square 1080 x 1080", 1080, 1080},
                                         {"Wide 1920 x 1080 (16:9)", 1920, 1080},         {"Wide 2560 x 1440", 2560, 1440}};
        ImGui::SeparatorText("Video size");
        if (ImGui::BeginCombo("Quick size", "choose ...")) {
            for (const Preset& p : presets)
                if (ImGui::Selectable(p.label)) { cfg_.screenWidth = p.w; cfg_.screenHeight = p.h; }
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(120.f);
        ImGui::InputInt("Width", &cfg_.screenWidth, 0);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.f);
        ImGui::InputInt("Height", &cfg_.screenHeight, 0);
        cfg_.screenWidth = std::clamp(cfg_.screenWidth, 200, std::max(200, maxTex_));
        cfg_.screenHeight = std::clamp(cfg_.screenHeight, 200, std::max(200, maxTex_));
        ui::Int("Frames per second", &cfg_.fps, 15, 120);
        int lay = cfg_.autoScreenType ? 0 : (cfg_.screenTypeHoriz ? 2 : 1);
        std::vector<std::string> layNames = {"Automatic", "Vertical (bars below)", "Horizontal (bars at the side)"};
        if (ui::Combo("Health-bar layout", &lay, layNames)) {
            cfg_.autoScreenType = lay == 0;
            cfg_.screenTypeHoriz = lay == 2;
        }
        ui::Check("Show health bars", &cfg_.drawHealth);
        if (cfg_.drawHealth && cfg_.screenWidth == cfg_.screenHeight)
            ui::Warn("A square screen leaves no room for health bars. Make it taller or wider.");

        ImGui::SeparatorText("Arena");
        ui::Int("Number of sides", &cfg_.polygonSides, 3, 16);
        bool autoR = cfg_.polygonRadius < 0.f;
        if (ImGui::Checkbox("auto##radius", &autoR)) cfg_.polygonRadius = autoR ? -1.f : std::min(cfg_.screenWidth, cfg_.screenHeight) * 0.4f;
        ImGui::SameLine();
        if (autoR) { ImGui::BeginDisabled(); float t = std::min(cfg_.screenWidth, cfg_.screenHeight) / 2.f - 20.f; ImGui::SliderFloat("Radius", &t, 100.f, 2000.f, "%.0f"); ImGui::EndDisabled(); }
        else ui::Float("Radius", &cfg_.polygonRadius, 100.f, (float)std::min(cfg_.screenWidth, cfg_.screenHeight) / 2.f, nullptr, "%.0f");
        ui::Float("Wall thickness", &cfg_.polygonThickness, 1.f, 30.f, nullptr, "%.0f");
        float col[3] = {cfg_.polygonColor[0] / 255.f, cfg_.polygonColor[1] / 255.f, cfg_.polygonColor[2] / 255.f};
        if (ImGui::ColorEdit3("Wall color", col, ImGuiColorEditFlags_NoInputs))
            for (int i = 0; i < 3; ++i) cfg_.polygonColor[i] = (int)std::lround(col[i] * 255.f);
        ui::Float("Arena spin", &cfg_.rotationSpeedPolygon, -0.4f, 0.4f, "Negative = the other way. 0 = still.");
        ui::Check("Scrolling background", &cfg_.backgroundScroll);
        if (cfg_.backgroundScroll) ui::Float("Scroll speed", &cfg_.bgScrollVelocity, -80.f, 80.f, nullptr, "%.1f");

        ImGui::SeparatorText("Physics");
        ui::Float("Time step (delta t)", &cfg_.deltaT, 0.1f, 2.f, "Bigger = faster-moving world. Too big and balls may skip through walls.");
        ui::Float("Bounciness", &cfg_.e, 0.f, 8.f, "1 = a perfectly elastic bounce. Above 1 every bounce adds energy (the speed limit stops it exploding).");
        ui::Float("Speed limit", &cfg_.ballTerminalVelocity, 2.f, 100.f, "Fastest any ball may move.", "%.1f");
        ui::Check("Gravity", &cfg_.gravity);
        if (cfg_.gravity) ui::Float("Gravity strength", &cfg_.gravityStrength, 0.f, 2.f);
        ui::Check("Wall friction", &cfg_.friction);
        if (cfg_.friction) ui::Float("Friction", &cfg_.frictionCoefficient, 0.f, 1.f);
        ui::Check("Balls collide with each other", &cfg_.ballCollision);
        ui::Float("Ball roll speed", &cfg_.rotationSpeedBall, 0.f, 0.2f, "How fast balls spin as they move sideways.");
    }

    // ------------------------------------------------------------ Powers tab
    void tabPowers() {
        const int fps = cfg_.fps;
        ImGui::SeparatorText("Superman - laser eyes");
        ui::Frames("Gap##s", &cfg_.gapFramesSuper, 0, 1200, fps, "Pause between lasers.");
        ui::Frames("Laser lasts##s", &cfg_.appearanceFramesSuper, 10, 1200, fps);
        ui::Float("Roll speed (laser sweep)", &cfg_.supermanRotationConst, 0.f, 0.1f);
        ImGui::SeparatorText("Homelander - laser eyes");
        ui::Frames("Gap##h", &cfg_.gapFramesHome, 0, 1200, fps);
        ui::Frames("Laser lasts##h", &cfg_.appearanceFramesHome, 10, 1200, fps);
        ui::Float("Laser width", &cfg_.laserWidth, 2.f, 40.f, "Thickness of both lasers.", "%.0f");
        ui::Float("Laser damage", &cfg_.damageLaser, 0.f, 20.f, "Damage each time the beam starts touching someone.", "%.1f");
        ImGui::SeparatorText("Batman - batarang");
        ui::Frames("Gap##b", &cfg_.gapFramesBat, 0, 1200, fps);
        ui::Frames("Lasts##b", &cfg_.appearanceFramesBat, 10, 1200, fps, "If nobody touches it, it vanishes after this long.");
        ui::Float("Size", &cfg_.batarangSize, 0.5f, 6.f, "Radius as a multiple of Batman's radius.", "%.2f x");
        ui::Float("Spin", &cfg_.batarangRotateFactor, 0.f, 1.5f);
        ui::Float("Damage##b", &cfg_.damageBatarang, 0.f, 20.f, nullptr, "%.1f");
        ImGui::SeparatorText("Spiderman - web");
        ui::Frames("Gap##sp", &cfg_.gapFramesSpider, 0, 1200, fps);
        ui::Frames("Lasts##sp", &cfg_.appearanceFramesSpider, 10, 1200, fps);
        ui::Float("Size##sp", &cfg_.webSize, 0.5f, 6.f, "Radius as a multiple of Spiderman's radius.", "%.2f x");
        ui::Float("Spin##sp", &cfg_.webRotateFactor, 0.f, 1.5f);
        ui::Float("Damage##sp", &cfg_.damageWeb, 0.f, 20.f, nullptr, "%.1f");
        ui::Check("Web slows victims", &cfg_.spidermanSlows);
        if (cfg_.spidermanSlows) {
            ui::Float("Slow lasts (frames)", &cfg_.slowdownFrames, 5.f, 600.f, nullptr, "%.0f");
            ui::Float("Speed limit while webbed", &cfg_.slowedTerminalVelocity, 0.5f, 30.f, nullptr, "%.1f");
            ui::Float("Burst when freed", &cfg_.velocityRegain, 0.f, 40.f, "Extra speed the victim gets when the web wears off.", "%.1f");
        }
        ImGui::SeparatorText("Hulk");
        ui::Float("Smash damage", &cfg_.damageHulk, 0.f, 20.f, "Damage when Hulk touches someone (at most once per half second per victim).", "%.1f");
        ImGui::TextDisabled("Hulk is +1 bouncier and slower than the rest by default.");
        ImGui::SeparatorText("Hurt & death animation");
        ui::Frames("Red flash", &cfg_.hurtFrames, 0, 60, fps);
        ui::Frames("Death animation", &cfg_.dyinFrames, 0, 240, fps);
        ui::Float("Shrink per frame", &cfg_.deathShrink, 0.f, 10.f, "Pixels the diameter shrinks each frame while dying.", "%.2f");
    }

    // ------------------------------------------------------------- Audio tab
    void tabAudio() {
        ImGui::SeparatorText("Music");
        std::vector<std::string> items = {"(no music)"};
        for (const std::string& m : assets_.musicFiles) items.push_back(m);
        int mi = 0;
        for (size_t i = 1; i < items.size(); ++i)
            if (items[i] == cfg_.music) mi = (int)i;
        if (!cfg_.music.empty() && mi == 0) { items.push_back(cfg_.music); mi = (int)items.size() - 1; }
        if (ui::Combo("Song", &mi, items)) cfg_.music = mi == 0 ? "" : items[mi];
        ui::Float("Music volume", &cfg_.musicVolume, 0.f, 100.f, nullptr, "%.0f");
        ImGui::TextDisabled("Sound is mixed into the video file; nothing plays on your speakers.");
        ImGui::SeparatorText("Sound effects");
        ui::Float("Ball hits ball", &cfg_.volBallCollide, 0.f, 200.f, nullptr, "%.0f");
        ui::Float("Ball hits wall", &cfg_.volWallCollide, 0.f, 200.f, nullptr, "%.0f");
        ui::Float("Hurt", &cfg_.volHurt, 0.f, 200.f, nullptr, "%.0f");
        ui::Float("Superman laser", &cfg_.volLaser, 0.f, 200.f, nullptr, "%.0f");
        ui::Float("Homelander laser", &cfg_.volLaserHome, 0.f, 200.f, nullptr, "%.0f");
        ui::Float("Batarang swish", &cfg_.volSwish, 0.f, 200.f, nullptr, "%.0f");
        ui::Float("Spider web", &cfg_.volThwok, 0.f, 200.f, nullptr, "%.0f");
    }

    // ------------------------------------------------------------- Video tab
    void tabVideo() {
        ImGui::SeparatorText("Recording");
        ui::Check("Record video", &cfg_.record, "Off = the round runs but nothing is saved.");
        ImGui::InputText("Output folder", &cfg_.outputFolder);
        ui::Help("Videos are saved here. The folder is created if it does not exist.");
        ImGui::InputTextWithHint("File name", "empty = 1.mp4, 2.mp4, 3.mp4 ...", &cfg_.outputFile);
        ui::Help("Leave empty to number the videos automatically.");
        const std::string path = outputPath(cfg_);
        ImGui::TextDisabled("Next video: %s", path.c_str());
        std::error_code ec;
        if (fs::exists(path, ec)) ui::Warn("That file already exists and will be overwritten.");
        ui::Int("Quality (CRF)", &cfg_.videoCrf, 0, 40, "Lower = better picture and bigger file. 18 is visually lossless, 23 is normal.");
        static const std::vector<std::string> presets = {"ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow"};
        int pi = 2;
        for (size_t i = 0; i < presets.size(); ++i)
            if (presets[i] == cfg_.videoPreset) pi = (int)i;
        if (ui::Combo("Encoder speed", &pi, presets)) cfg_.videoPreset = presets[pi];
        ui::Help("Slower = smaller file for the same quality. 'veryfast' keeps up with the simulation.");
        ImGui::Spacing();
        ImGui::TextDisabled("Video: %d x %d at %d fps", cfg_.screenWidth, cfg_.screenHeight, cfg_.fps);
        if (ffmpeg_.empty()) ui::Warn("ffmpeg was not found (looked in ./bin/ffmpeg and your PATH).");
    }

    // -------------------------------------------------------------- Info tab
    void tabInfo() {
        ImGui::SeparatorText("Files");
        ImGui::Text("Data folder: %s", dataDir_.c_str());
        ImGui::Text("Config file: %s", configPath_.c_str());
        ImGui::Text("Largest canvas your GPU allows: %d px", maxTex_);
        ImGui::SeparatorText("Asset problems");
        if (assets_.problems.empty()) ImGui::TextDisabled("None - everything loaded.");
        for (const std::string& p : assets_.problems) ui::Warn(p);
        ImGui::SeparatorText("Tips");
        ImGui::TextWrapped("Everything on the left is a setting for ONE round. Press 'Record round' and a single clip is made. "
                           "'Save preset' keeps the settings under the round name so you can load them again later.");
    }

    // ------------------------------------------------------------ Preview panel
    void drawPreviewPanel() {
        if (mode_ == Mode::Running && run_) {
            const double t = (double)run_->frames() / std::max(1, run_->config().fps);
            const char* ph[] = {"Fighting", "Deciding...", "Winner screen", "Done"};
            ImGui::Text("%s   -   frame %llu  (%.1f s)   -   %d alive", ph[(int)run_->phase()],
                        (unsigned long long)run_->frames(), t, run_->aliveCount());
        } else if (mode_ == Mode::Finalizing) {
            ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.f, 1.f), "Mixing audio and writing the file ...");
        } else {
            ImGui::TextDisabled("%d x %d  -  %s", cfg_.screenWidth, cfg_.screenHeight,
                                holdPreview_ ? "last round" : "starting layout");
        }
        if (!lastOutcome_.empty() && mode_ != Mode::Running) ImGui::Text("Last winner: %s", lastOutcome_.c_str());

        if (!canvasOk_ && mode_ == Mode::Editing) {
            ui::Warn("This size cannot be previewed (larger than your graphics card supports).");
            return;
        }
        const sf::Vector2u sz = rt_.getSize();
        if (sz.x == 0 || sz.y == 0) return;
        ImVec2 avail = ImGui::GetContentRegionAvail();
        const float s = std::min(avail.x / sz.x, avail.y / sz.y);
        const sf::Vector2f shown(sz.x * s, sz.y * s);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (avail.x - shown.x) / 2.f));
        ImGui::Image(rt_, shown);
    }

    // =====================================================================
    // data
    // =====================================================================
    sf::RenderWindow window_;
    sf::RenderTexture rt_;
    Assets assets_;
    std::string configPath_, dataDir_;

    RoundConfig cfg_;
    std::vector<RoundConfig> presets_;
    int presetIdx_ = 0;

    bool quickSel_[16] = {};
    int quickCount_ = 2;
    float randSpeed_ = 20.f;
    std::mt19937 uiRng_{std::random_device{}()};

    Mode mode_ = Mode::Editing;
    std::unique_ptr<sim::Simulation> run_, preview_;
    std::unique_ptr<VideoRecorder> recorder_;
    std::future<FinalResult> job_;
    bool recording_ = false, realtime_ = false, holdPreview_ = false, bannerPreview_ = false, canvasOk_ = true;
    int bannerFrame_ = 0;
    double acc_ = 0.0;
    std::string lastSig_, outPath_, ffmpeg_, lastOutcome_, lastSaved_;
    int maxTex_ = 4096;
    bool autoRun_ = false, autoStarted_ = false;
    int exitCode_ = 0;

    std::string status_;
    bool statusError_ = false;
};

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);   // a dead ffmpeg must not kill the whole program

    std::string configPath = "config.txt", dataDir = "Data";
    bool autoRun = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) dataDir = argv[++i];
        else if (a == "--run") autoRun = true;
        else configPath = a;
    }
    App app(configPath, dataDir);
    app.setAutoRun(autoRun);
    return app.run();
}
