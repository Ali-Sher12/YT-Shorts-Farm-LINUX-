#pragma once
// ---------------------------------------------------------------------------
// config.h -- all the settings of ONE round, plus reading/writing config files.
//
// File format (unchanged from the old version, so old config.txt files load):
//   key=value          sets a value
//   [round Some Name]  starts a new round ("preset"); inherits the previous one
//   # or //            comment
// ---------------------------------------------------------------------------
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "heroes.h"

enum class WinCondition {
    AllDie,          // round ends when no balls are alive (draw)
    AnyOneDies,      // round ends on the first death
    OneCertainDies,  // round ends when the hero named by winTarget dies
    OnlyOneLives     // round ends when exactly one ball is alive
};

// One ball in the arena. A value of -1 means "automatic / hero default".
struct BallSpec {
    std::string type = "superman";
    float dim = 100.f;        // diameter in pixels
    float vx = 0.f, vy = 0.f; // starting velocity
    float x = -1.f, y = -1.f; // starting position in pixels (-1 = auto)
    float health = -1.f;      // -1 = hero default
    float restitution = -1.f; // -1 = global bounciness (+ hero bonus)
    float vmax = -1.f;        // -1 = global speed cap (x hero scale)
    float rotConst = -1.f;    // -1 = default roll speed
    bool takesSameDamage = false; // hurt by attacks of the SAME hero type?
    std::string image;        // custom ball picture ("" = the hero's own), relative to Data/
};

struct RoundConfig {
    std::string name = "Round";

    // ---- Screen / video ----------------------------------------------------
    int fps = 60;
    int screenWidth = 1155;
    int screenHeight = 2200;
    bool autoScreenType = true;   // pick portrait/landscape from the size
    bool screenTypeHoriz = false; // used only when autoScreenType == false
    bool drawHealth = true;

    // ---- Arena -------------------------------------------------------------
    int polygonSides = 5;
    float polygonRadius = -1.f;   // -1 = fit to the screen
    float polygonThickness = 6.f;
    int polygonColor[3] = {40, 90, 255};
    float rotationSpeedPolygon = 0.085f;
    bool backgroundScroll = true;
    float bgScrollVelocity = 20.f;

    // ---- Physics -----------------------------------------------------------
    float rotationSpeedBall = 0.025f;
    float deltaT = 0.65f;
    float e = 3.f;                // bounciness (1 = elastic, >1 gains energy)
    float ballTerminalVelocity = 30.f;
    bool gravity = true;
    float gravityStrength = 0.3f;
    bool friction = false;
    float frictionCoefficient = 0.3f;
    bool ballCollision = true;
    float randomStartSpeed = 0.f; // >0: balls with zero start speed get a random push
    int seed = 0;                 // 0 = different every time

    // ---- Heroes ------------------------------------------------------------
    bool spidermanSlows = true;
    float slowdownFrames = 80.f;
    float slowedTerminalVelocity = 5.f;
    float velocityRegain = 10.f;
    float supermanRotationConst = 0.008f;
    float batarangRotateFactor = 0.25f;
    float webRotateFactor = 0.06f;
    float batarangSize = 2.0f;    // x ball radius
    float webSize = 1.25f;        // x ball radius
    float laserWidth = 8.f;
    float damageLaser = 1.f, damageBatarang = 1.f, damageWeb = 1.f, damageHulk = 1.f;
    int appearanceFramesSuper = 250, gapFramesSuper = 180;
    int appearanceFramesHome = 320, gapFramesHome = 250;
    int appearanceFramesBat = 300, gapFramesBat = 150;
    int appearanceFramesSpider = 300, gapFramesSpider = 130;

    // ---- Animation ---------------------------------------------------------
    int dyinFrames = 60;
    float deathShrink = 1.7f;
    int hurtFrames = 10;

    // ---- Sound -------------------------------------------------------------
    float volBallCollide = 100.f, volWallCollide = 60.f, volSwish = 100.f;
    float volHurt = 100.f, volLaser = 160.f, volLaserHome = 160.f, volThwok = 70.f;
    std::string music = "Audio/song3.ogg";   // relative to the Data folder, "" = none
    float musicVolume = 40.f;

    // ---- Balls -------------------------------------------------------------
    std::vector<std::string> types;   // helper for `balls=N`
    std::vector<BallSpec> balls;
    float defaultDim = 100.f;         // diameter given to newly generated balls

    // ---- Win condition / banner -------------------------------------------
    WinCondition winCondition = WinCondition::OnlyOneLives;
    std::string winTarget;
    std::string winnerTitle = "WINNER";
    int postDeathIdleFrames = 100;    // wait this long after the result before the banner
    int winnerDisplayFrames = 150;    // how long the banner stays
    float maxRoundSeconds = 120.f;    // safety net (0 = unlimited)

    // ---- Recording ---------------------------------------------------------
    bool record = true;
    std::string outputFolder = "Videos"; // finished videos go here
    std::string outputFile;           // "" = automatic numbering: 1.mp4, 2.mp4, ...
    int videoCrf = 18;                // 0 = lossless ... 51 = tiny file
    std::string videoPreset = "veryfast";
};

namespace cfgdetail {

inline std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    size_t a = s.find_first_not_of(ws);
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(ws);
    return s.substr(a, b - a + 1);
}
inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}
inline std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, delim)) out.push_back(item);
    return out;
}
inline bool toBool(const std::string& s) {
    std::string v = lower(trim(s));
    return v == "1" || v == "true" || v == "yes" || v == "on" || v == "y";
}
inline float toFloat(const std::string& s, float fb) {
    try { return std::stof(trim(s)); } catch (...) { return fb; }
}
inline int toInt(const std::string& s, int fb) {
    try { return std::stoi(trim(s)); } catch (...) { return fb; }
}
inline std::string num(float v) {          // 0.085 -> "0.085", 3 -> "3"
    std::ostringstream o;
    o << v;
    return o.str();
}

// "type[:dim[:vx[:vy[:x[:y[:health[:restitution[:vmax[:rot]]]]]]]]]"
inline BallSpec parseBallSpec(const std::string& value, float defaultDim) {
    BallSpec s;
    s.dim = defaultDim;
    std::vector<std::string> f = split(value, ':');
    auto has = [&](size_t i) { return f.size() > i && !trim(f[i]).empty(); };
    if (!f.empty()) s.type = lower(trim(f[0]));
    if (has(1)) s.dim = toFloat(f[1], s.dim);
    if (has(2)) s.vx = toFloat(f[2], s.vx);
    if (has(3)) s.vy = toFloat(f[3], s.vy);
    if (has(4)) s.x = toFloat(f[4], s.x);
    if (has(5)) s.y = toFloat(f[5], s.y);
    if (has(6)) s.health = toFloat(f[6], s.health);
    if (has(7)) s.restitution = toFloat(f[7], s.restitution);
    if (has(8)) s.vmax = toFloat(f[8], s.vmax);
    if (has(9)) s.rotConst = toFloat(f[9], s.rotConst);
    if (has(10)) s.takesSameDamage = toBool(f[10]);
    if (has(11)) s.image = trim(f[11]);
    return s;
}

}  // namespace cfgdetail

// Create one ball per entry in `types`-cycle (used by `balls=N` and the GUI).
inline void generateBalls(RoundConfig& c, int n, const std::vector<std::string>& types) {
    c.balls.clear();
    for (int i = 0; i < n; ++i) {
        BallSpec b;
        b.dim = c.defaultDim;
        if (!types.empty()) b.type = types[i % types.size()];
        c.balls.push_back(b);
    }
}

// Apply a single key=value pair. Returns false for unknown keys.
inline bool applyKeyValue(RoundConfig& c, const std::string& keyRaw, const std::string& value) {
    using namespace cfgdetail;
    const std::string k = lower(trim(keyRaw));

#define F(name, member) else if (k == name) c.member = toFloat(value, c.member)
#define I(name, member) else if (k == name) c.member = toInt(value, c.member)
#define B(name, member) else if (k == name) c.member = toBool(value)

    if (k == "name" || k == "round_name") c.name = trim(value);
    I("fps", fps);
    I("screen_width", screenWidth);  I("width", screenWidth);
    I("screen_height", screenHeight); I("height", screenHeight);
    I("polygon_sides", polygonSides); I("sides", polygonSides);
    F("polygon_radius", polygonRadius);
    F("polygon_thickness", polygonThickness);
    F("rotation_speed_polygon", rotationSpeedPolygon); F("polygon_rotation", rotationSpeedPolygon);
    F("rotation_speed_ball", rotationSpeedBall); F("ball_rotation", rotationSpeedBall);
    F("delta_t", deltaT);
    F("e_global", e); F("restitution", e);
    F("batarang_rotate_factor", batarangRotateFactor);
    F("ball_terminal_velocity", ballTerminalVelocity); F("speed_cap", ballTerminalVelocity);
    F("gravity_strength", gravityStrength);
    B("gravity", gravity); B("gravity_true", gravity);
    B("friction", friction); B("friction_enabled", friction);
    F("friction_coefficient", frictionCoefficient);
    B("ball_to_ball_collision", ballCollision); B("ball_collision", ballCollision);
    B("background_scroll", backgroundScroll);
    B("screen_type_auto", autoScreenType);
    B("draw_health", drawHealth);
    B("spiderman_slows", spidermanSlows);
    F("slowdown_frames", slowdownFrames);
    F("slowed_terminal_velocity", slowedTerminalVelocity);
    F("velocity_regain", velocityRegain);
    F("superman_rotation_const", supermanRotationConst);
    F("bg_scroll_velocity", bgScrollVelocity);
    I("dyin_frames", dyinFrames);
    F("web_rotate_factor", webRotateFactor);
    F("death_shrink", deathShrink); F("dimension_reduction_death_anim", deathShrink);
    I("hurt_frames", hurtFrames);
    I("appearance_frames_super", appearanceFramesSuper); I("gap_frames_super", gapFramesSuper);
    I("appearance_frames_home", appearanceFramesHome);   I("gap_frames_home", gapFramesHome);
    I("appearance_frames_bat", appearanceFramesBat);     I("gap_frames_bat", gapFramesBat);
    I("appearance_frames_spider", appearanceFramesSpider); I("gap_frames_spider", gapFramesSpider);
    I("post_death_idle_frames", postDeathIdleFrames);
    F("volume_ball_collide", volBallCollide); F("volume_wall_collide", volWallCollide);
    F("volume_swish", volSwish); F("volume_hurt", volHurt);
    F("volume_laser", volLaser); F("volume_laser_home", volLaserHome); F("volume_thwok", volThwok);
    F("music_volume", musicVolume);
    I("winner_display_frames", winnerDisplayFrames);
    F("batarang_size", batarangSize); F("web_size", webSize);
    F("laser_width", laserWidth);
    F("damage_laser", damageLaser); F("damage_batarang", damageBatarang);
    F("damage_web", damageWeb); F("damage_hulk", damageHulk);
    F("random_start_speed", randomStartSpeed);
    I("seed", seed);
    F("max_round_seconds", maxRoundSeconds);
    B("record", record);
    I("video_crf", videoCrf);
    else if (k == "screen_type_horiz") { c.screenTypeHoriz = toBool(value); c.autoScreenType = false; }
    else if (k == "winner_frames") c.winnerDisplayFrames = toInt(value, c.winnerDisplayFrames);
    else if (k == "polygon_color") {
        std::vector<std::string> p = split(value, ',');
        for (size_t i = 0; i < 3 && i < p.size(); ++i)
            c.polygonColor[i] = std::clamp(toInt(p[i], c.polygonColor[i]), 0, 255);
    }
    else if (k == "types") {
        c.types.clear();
        for (const std::string& t : split(value, ',')) {
            std::string tt = lower(trim(t));
            if (!tt.empty()) c.types.push_back(tt);
        }
    }
    else if (k == "balls" || k == "ball_count") generateBalls(c, toInt(value, 0), c.types);
    else if (k == "ball" || k == "ball_add") c.balls.push_back(parseBallSpec(value, c.defaultDim));
    else if (k == "radius" || k == "ball_radius") c.defaultDim = toFloat(value, c.defaultDim / 2.f) * 2.f;
    else if (k == "ball_dimension") c.defaultDim = toFloat(value, c.defaultDim);
    else if (k == "clear_balls") { c.balls.clear(); c.types.clear(); }
    else if (k == "music" || k == "song") {
        c.music = trim(value);
        // Old files wrote "Data/Audio/song3.ogg"; paths are now relative to Data.
        if (c.music.rfind("Data/", 0) == 0) c.music = c.music.substr(5);
    }
    else if (k == "output" || k == "output_file") c.outputFile = trim(value);
    else if (k == "output_folder") c.outputFolder = trim(value);
    else if (k == "video_preset") c.videoPreset = trim(value);
    else if (k == "winner_title") c.winnerTitle = trim(value);
    else if (k == "win_condition" || k == "win") {
        std::string w = lower(trim(value));
        if (w == "all_die" || w == "all_dead" || w == "all") c.winCondition = WinCondition::AllDie;
        else if (w == "any_one_dies" || w == "first_death" || w == "any") c.winCondition = WinCondition::AnyOneDies;
        else if (w == "one_certain_dies" || w == "target_dies" || w == "certain") c.winCondition = WinCondition::OneCertainDies;
        else if (w == "only_one_lives" || w == "last_alive" || w == "last_one") c.winCondition = WinCondition::OnlyOneLives;
        else std::cerr << "config: unknown win_condition '" << value << "'\n";
    }
    else if (k == "win_target" || k == "target") c.winTarget = lower(trim(value));
    else {
        std::cerr << "config: unknown key '" << keyRaw << "' (ignored)\n";
        return false;
    }
#undef F
#undef I
#undef B
    return true;
}

inline void sanitize(RoundConfig& c) {
    c.fps = std::clamp(c.fps, 1, 240);
    c.screenWidth = std::clamp(c.screenWidth, 200, 8192);
    c.screenHeight = std::clamp(c.screenHeight, 200, 8192);
    c.polygonSides = std::clamp(c.polygonSides, 3, 32);
    if (c.deltaT <= 0.f) c.deltaT = 0.65f;
    for (BallSpec& b : c.balls)
        if (b.dim < 4.f) b.dim = 4.f;
}

// Read every round of a file. Missing file => a single default round.
inline std::vector<RoundConfig> loadConfig(const std::string& path, bool* opened = nullptr) {
    std::vector<RoundConfig> rounds;
    RoundConfig base, current;
    bool inRound = false;

    std::ifstream in(path);
    if (opened) *opened = (bool)in;
    if (!in) {
        rounds.push_back(base);
        return rounds;
    }

    std::string line;
    while (std::getline(in, line)) {
        std::string t = cfgdetail::trim(line);
        if (t.empty() || t[0] == '#' || (t.size() > 1 && t[0] == '/' && t[1] == '/')) continue;

        if (t[0] == '[' && t.back() == ']') {
            if (inRound) {
                rounds.push_back(current);
                current = rounds.back();   // next round inherits this one
            } else {
                current = base;
            }
            inRound = true;
            std::string label = cfgdetail::trim(t.substr(1, t.size() - 2));
            if (label.rfind("round", 0) == 0) label = cfgdetail::trim(label.substr(5));
            if (!label.empty()) current.name = label;
            continue;
        }
        size_t eq = t.find('=');
        std::string key = (eq == std::string::npos) ? t : cfgdetail::trim(t.substr(0, eq));
        std::string val = (eq == std::string::npos) ? "" : cfgdetail::trim(t.substr(eq + 1));
        if (key.empty()) continue;
        applyKeyValue(current, key, val);
        if (!inRound) applyKeyValue(base, key, val);
    }
    if (inRound) rounds.push_back(current);
    else rounds.push_back(base);

    for (RoundConfig& r : rounds) {
        if (r.balls.empty()) {      // an empty arena would end instantly
            std::vector<std::string> t = r.types.empty() ? std::vector<std::string>{"superman", "homelander"} : r.types;
            generateBalls(r, 2, t);
        }
        sanitize(r);
    }
    return rounds;
}

// Turn one round into text (every value written out, so no inheritance needed).
inline std::string roundToText(const RoundConfig& c) {
    using cfgdetail::num;
    std::ostringstream o;
    auto b = [](bool v) { return v ? "true" : "false"; };
    const char* wc[] = {"all_die", "any_one_dies", "one_certain_dies", "only_one_lives"};

    o << "[round " << c.name << "]\n";
    o << "# --- screen / video\n";
    o << "fps=" << c.fps << "\nscreen_width=" << c.screenWidth << "\nscreen_height=" << c.screenHeight << "\n";
    if (c.autoScreenType) o << "screen_type_auto=true\n";
    else o << "screen_type_horiz=" << b(c.screenTypeHoriz) << "\n";
    o << "draw_health=" << b(c.drawHealth) << "\n";
    o << "record=" << b(c.record) << "\noutput_folder=" << c.outputFolder << "\noutput=" << c.outputFile << "\n";
    o << "video_crf=" << c.videoCrf << "\nvideo_preset=" << c.videoPreset << "\n";
    o << "# --- arena\n";
    o << "polygon_sides=" << c.polygonSides << "\npolygon_radius=" << num(c.polygonRadius)
      << "\npolygon_thickness=" << num(c.polygonThickness)
      << "\npolygon_color=" << c.polygonColor[0] << "," << c.polygonColor[1] << "," << c.polygonColor[2]
      << "\nrotation_speed_polygon=" << num(c.rotationSpeedPolygon)
      << "\nbackground_scroll=" << b(c.backgroundScroll) << "\nbg_scroll_velocity=" << num(c.bgScrollVelocity) << "\n";
    o << "# --- physics\n";
    o << "rotation_speed_ball=" << num(c.rotationSpeedBall) << "\ndelta_t=" << num(c.deltaT)
      << "\ne_global=" << num(c.e) << "\nspeed_cap=" << num(c.ballTerminalVelocity)
      << "\ngravity=" << b(c.gravity) << "\ngravity_strength=" << num(c.gravityStrength)
      << "\nfriction=" << b(c.friction) << "\nfriction_coefficient=" << num(c.frictionCoefficient)
      << "\nball_collision=" << b(c.ballCollision)
      << "\nrandom_start_speed=" << num(c.randomStartSpeed) << "\nseed=" << c.seed << "\n";
    o << "# --- heroes\n";
    o << "spiderman_slows=" << b(c.spidermanSlows) << "\nslowdown_frames=" << num(c.slowdownFrames)
      << "\nslowed_terminal_velocity=" << num(c.slowedTerminalVelocity)
      << "\nvelocity_regain=" << num(c.velocityRegain)
      << "\nsuperman_rotation_const=" << num(c.supermanRotationConst)
      << "\nbatarang_rotate_factor=" << num(c.batarangRotateFactor)
      << "\nweb_rotate_factor=" << num(c.webRotateFactor)
      << "\nbatarang_size=" << num(c.batarangSize) << "\nweb_size=" << num(c.webSize)
      << "\nlaser_width=" << num(c.laserWidth)
      << "\ndamage_laser=" << num(c.damageLaser) << "\ndamage_batarang=" << num(c.damageBatarang)
      << "\ndamage_web=" << num(c.damageWeb) << "\ndamage_hulk=" << num(c.damageHulk) << "\n";
    o << "appearance_frames_super=" << c.appearanceFramesSuper << "\ngap_frames_super=" << c.gapFramesSuper
      << "\nappearance_frames_home=" << c.appearanceFramesHome << "\ngap_frames_home=" << c.gapFramesHome
      << "\nappearance_frames_bat=" << c.appearanceFramesBat << "\ngap_frames_bat=" << c.gapFramesBat
      << "\nappearance_frames_spider=" << c.appearanceFramesSpider << "\ngap_frames_spider=" << c.gapFramesSpider << "\n";
    o << "# --- animation\n";
    o << "dyin_frames=" << c.dyinFrames << "\ndeath_shrink=" << num(c.deathShrink)
      << "\nhurt_frames=" << c.hurtFrames << "\n";
    o << "# --- sound\n";
    o << "music=" << c.music << "\nmusic_volume=" << num(c.musicVolume)
      << "\nvolume_ball_collide=" << num(c.volBallCollide) << "\nvolume_wall_collide=" << num(c.volWallCollide)
      << "\nvolume_swish=" << num(c.volSwish) << "\nvolume_hurt=" << num(c.volHurt)
      << "\nvolume_laser=" << num(c.volLaser) << "\nvolume_laser_home=" << num(c.volLaserHome)
      << "\nvolume_thwok=" << num(c.volThwok) << "\n";
    o << "# --- win condition\n";
    o << "win_condition=" << wc[(int)c.winCondition] << "\nwin_target=" << c.winTarget
      << "\nwinner_title=" << c.winnerTitle
      << "\npost_death_idle_frames=" << c.postDeathIdleFrames
      << "\nwinner_display_frames=" << c.winnerDisplayFrames
      << "\nmax_round_seconds=" << num(c.maxRoundSeconds) << "\n";
    o << "# --- balls: type:diameter:vx:vy:x:y:health:restitution:vmax:rot:takesSameDamage:image  (-1 = automatic)\n";
    o << "radius=" << num(c.defaultDim / 2.f) << "\nclear_balls\n";
    for (const BallSpec& s : c.balls)
        o << "ball=" << s.type << ":" << num(s.dim) << ":" << num(s.vx) << ":" << num(s.vy) << ":"
          << num(s.x) << ":" << num(s.y) << ":" << num(s.health) << ":" << num(s.restitution) << ":"
          << num(s.vmax) << ":" << num(s.rotConst) << ":" << (s.takesSameDamage ? 1 : 0) << ":" << s.image << "\n";
    return o.str();
}

inline bool saveConfig(const std::string& path, const std::vector<RoundConfig>& rounds) {
    std::ofstream out(path);
    if (!out) return false;
    out << "# BallFarm presets. Written by the GUI; you may also edit by hand.\n"
        << "# Every [round ...] block is a preset you can pick in the program.\n\n";
    for (const RoundConfig& r : rounds) out << roundToText(r) << "\n";
    return (bool)out;
}

// Human-readable problems that would break or ruin a round. Empty = fine.
inline std::vector<std::string> validateRound(const RoundConfig& c) {
    std::vector<std::string> errs;
    if (c.balls.empty()) errs.push_back("Add at least one hero.");
    if (c.winCondition == WinCondition::OnlyOneLives && c.balls.size() < 2)
        errs.push_back("'Last one standing' needs at least 2 heroes.");
    if (c.winCondition == WinCondition::OneCertainDies) {
        bool present = false;
        for (const BallSpec& b : c.balls)
            if (b.type == c.winTarget) present = true;
        if (!present) errs.push_back("The target hero is not in the lineup.");
    }
    for (const BallSpec& b : c.balls)
        if (!findHero(b.type)) { errs.push_back("Unknown hero type '" + b.type + "'."); break; }
    return errs;
}
