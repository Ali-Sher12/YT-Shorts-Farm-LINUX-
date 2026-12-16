#pragma once
// ---------------------------------------------------------------------------
// config.h -- data driven setup for BallFarm
//
// A config file is a simple, human editable list of key=value lines.
// Lines beginning with '#' or '//' are comments.  Blank lines are ignored.
//
//   [round Optional Name]     starts a new round.  A round inherits every
//                             value from the previous round, so you only have
//                             to write the keys you want to change.
//   key=value                 sets a value on the current round
//
// See config.txt for a fully commented example with every supported key.
// ---------------------------------------------------------------------------

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "globals.h"

enum class WinCondition {
    AllDie,          // round ends when no balls are alive
    AnyOneDies,      // round ends on the first death
    OneCertainDies,  // round ends when a specific hero dies (win_target)
    OnlyOneLives     // round ends when exactly one ball is alive
};

struct BallSpec {
    std::string type = "superman";  // batman | superman | hulk | spiderman | homelander
    float dim = 100.f;              // ball diameter (radius = dim/2)
    float vx = 0.f;                 // initial velocity X
    float vy = 0.f;                 // initial velocity Y
    float x = -1.f;                 // initial position X (-1 = auto: polygon centre)
    float y = -1.f;                 // initial position Y (-1 = auto: polygon centre)
    float health = -1.f;            // -1 = the hero's default health
    float restitution = -1.f;       // -1 = global e_global
    float vmax = -1.f;              // -1 = global ball_terminal_velocity
    float rotConst = -1.f;          // -1 = global rotationSpeed_ball (or hero default)
};

struct RoundConfig {
    std::string name = "Round";

    // Globals exposed from globals.h ---------------------------------------
    int fps = 60;
    int screenWidth = 1155;
    int screenHeight = 2200;
    int polygonSides = 5;
    float polygonRadius = -1.f;      // -1 = derived from screen dimensions
    float rotationSpeedPolygon = 0.085f;
    float rotationSpeedBall = 0.025f;
    float deltaT = 0.65f;
    float e = 3.f;
    float batarangRotateFactor = 0.25f;
    float ballTerminalVelocity = 30.f;
    float gravityStrength = 0.3f;
    bool gravity = true;
    bool friction = false;
    float frictionCoefficient = 0.3f;
    bool ballCollision = true;
    bool backgroundScroll = true;
    bool screenTypeHoriz = true;
    bool autoScreenType = true;
    bool drawHealth = true;
    bool spidermanSlows = true;
    float slowdownFrames = 80.f;
    float slowedTerminalVelocity = 5.f;
    float velocityRegain = 10.f;
    float supermanRotationConst = 0.008f;
    float bgScrollVelocity = 20.f;
    int dyinFrames = 60;
    float webRotateFactor = 0.06f;
    float deathShrink = 1.7f;
    int hurtFrames = 10;
    int appearanceFramesSuper = 250, gapFramesSuper = 180;
    int appearanceFramesHome = 320, gapFramesHome = 250;
    int appearanceFramesBat = 300, gapFramesBat = 150;
    int appearanceFramesSpider = 300, gapFramesSpider = 130;
    int postDeathIdleFrames = 100;

    // Sound volumes --------------------------------------------------------
    float volBallCollide = 100.f, volWallCollide = 60.f, volSwish = 100.f;
    float volHurt = 100.f, volLaser = 160.f, volLaserHome = 160.f, volThwok = 70.f;

    // Balls ----------------------------------------------------------------
    std::vector<std::string> types;  // used by `balls=N` auto generation
    std::vector<BallSpec> balls;     // explicit `ball=` entries
    float defaultDim = 100.f;        // diameter used when a ball omits `dim`

    // Music + win condition ------------------------------------------------
    std::string music = "Data/Audio/song3.ogg";
    float musicVolume = 40.f;
    std::string outputFile;             // empty = output_<round>.mp4
    WinCondition winCondition = WinCondition::OnlyOneLives;
    std::string winTarget;             // hero name for OneCertainDies
    int winnerDisplayFrames = 150;     // frames the winner banner is shown
};

namespace cfgdetail {

inline std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    std::size_t a = s.find_first_not_of(ws);
    if (a == std::string::npos) return "";
    std::size_t b = s.find_last_not_of(ws);
    return s.substr(a, b - a + 1);
}

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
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

inline float toFloat(const std::string& s, float fallback) {
    try {
        return std::stof(trim(s));
    } catch (...) {
        return fallback;
    }
}

inline int toInt(const std::string& s, int fallback) {
    try {
        return std::stoi(trim(s));
    } catch (...) {
        return fallback;
    }
}

// Parse "type[:dim[:vx[:vy[:x[:y[:health[:restitution[:vmax[:rot]]]]]]]]]"
inline BallSpec parseBallSpec(const std::string& value, float defaultDim) {
    BallSpec spec;
    spec.dim = defaultDim;
    std::vector<std::string> f = split(value, ':');
    if (!f.empty()) spec.type = lower(trim(f[0]));
    if (f.size() > 1 && !trim(f[1]).empty()) spec.dim = toFloat(f[1], spec.dim);
    if (f.size() > 2 && !trim(f[2]).empty()) spec.vx = toFloat(f[2], spec.vx);
    if (f.size() > 3 && !trim(f[3]).empty()) spec.vy = toFloat(f[3], spec.vy);
    if (f.size() > 4 && !trim(f[4]).empty()) spec.x = toFloat(f[4], spec.x);
    if (f.size() > 5 && !trim(f[5]).empty()) spec.y = toFloat(f[5], spec.y);
    if (f.size() > 6 && !trim(f[6]).empty()) spec.health = toFloat(f[6], spec.health);
    if (f.size() > 7 && !trim(f[7]).empty()) spec.restitution = toFloat(f[7], spec.restitution);
    if (f.size() > 8 && !trim(f[8]).empty()) spec.vmax = toFloat(f[8], spec.vmax);
    if (f.size() > 9 && !trim(f[9]).empty()) spec.rotConst = toFloat(f[9], spec.rotConst);
    return spec;
}

}  // namespace cfgdetail

// Apply a single key=value pair to a round configuration.
inline bool applyKeyValue(RoundConfig& c, const std::string& keyRaw, const std::string& value) {
    using namespace cfgdetail;
    std::string k = lower(trim(keyRaw));

    if (k == "name" || k == "round_name") c.name = trim(value);
    else if (k == "fps") c.fps = toInt(value, c.fps);
    else if (k == "screen_width" || k == "width") c.screenWidth = toInt(value, c.screenWidth);
    else if (k == "screen_height" || k == "height") c.screenHeight = toInt(value, c.screenHeight);
    else if (k == "polygon_sides" || k == "sides") c.polygonSides = toInt(value, c.polygonSides);
    else if (k == "rotation_speed_polygon" || k == "polygon_rotation") c.rotationSpeedPolygon = toFloat(value, c.rotationSpeedPolygon);
    else if (k == "rotation_speed_ball" || k == "ball_rotation") c.rotationSpeedBall = toFloat(value, c.rotationSpeedBall);
    else if (k == "delta_t") c.deltaT = toFloat(value, c.deltaT);
    else if (k == "e_global" || k == "restitution") c.e = toFloat(value, c.e);
    else if (k == "batarang_rotate_factor") c.batarangRotateFactor = toFloat(value, c.batarangRotateFactor);
    else if (k == "ball_terminal_velocity" || k == "speed_cap") c.ballTerminalVelocity = toFloat(value, c.ballTerminalVelocity);
    else if (k == "gravity_strength") c.gravityStrength = toFloat(value, c.gravityStrength);
    else if (k == "gravity" || k == "gravity_true") c.gravity = toBool(value);
    else if (k == "friction" || k == "friction_enabled") c.friction = toBool(value);
    else if (k == "friction_coefficient") c.frictionCoefficient = toFloat(value, c.frictionCoefficient);
    else if (k == "ball_to_ball_collision" || k == "ball_collision") c.ballCollision = toBool(value);
    else if (k == "background_scroll" || k == "backgroundScroll") c.backgroundScroll = toBool(value);
    else if (k == "screen_type_horiz") { c.screenTypeHoriz = toBool(value); c.autoScreenType = false; }
    else if (k == "screen_type_auto") c.autoScreenType = toBool(value);
    else if (k == "draw_health") c.drawHealth = toBool(value);
    else if (k == "spiderman_slows") c.spidermanSlows = toBool(value);
    else if (k == "slowdown_frames") c.slowdownFrames = toFloat(value, c.slowdownFrames);
    else if (k == "slowed_terminal_velocity") c.slowedTerminalVelocity = toFloat(value, c.slowedTerminalVelocity);
    else if (k == "velocity_regain") c.velocityRegain = toFloat(value, c.velocityRegain);
    else if (k == "superman_rotation_const") c.supermanRotationConst = toFloat(value, c.supermanRotationConst);
    else if (k == "bg_scroll_velocity") c.bgScrollVelocity = toFloat(value, c.bgScrollVelocity);
    else if (k == "dyin_frames") c.dyinFrames = toInt(value, c.dyinFrames);
    else if (k == "web_rotate_factor") c.webRotateFactor = toFloat(value, c.webRotateFactor);
    else if (k == "death_shrink" || k == "dimension_reduction_death_anim") c.deathShrink = toFloat(value, c.deathShrink);
    else if (k == "hurt_frames") c.hurtFrames = toInt(value, c.hurtFrames);
    else if (k == "appearance_frames_super") c.appearanceFramesSuper = toInt(value, c.appearanceFramesSuper);
    else if (k == "gap_frames_super") c.gapFramesSuper = toInt(value, c.gapFramesSuper);
    else if (k == "appearance_frames_home") c.appearanceFramesHome = toInt(value, c.appearanceFramesHome);
    else if (k == "gap_frames_home") c.gapFramesHome = toInt(value, c.gapFramesHome);
    else if (k == "appearance_frames_bat") c.appearanceFramesBat = toInt(value, c.appearanceFramesBat);
    else if (k == "gap_frames_bat") c.gapFramesBat = toInt(value, c.gapFramesBat);
    else if (k == "appearance_frames_spider") c.appearanceFramesSpider = toInt(value, c.appearanceFramesSpider);
    else if (k == "gap_frames_spider") c.gapFramesSpider = toInt(value, c.gapFramesSpider);
    else if (k == "post_death_idle_frames") c.postDeathIdleFrames = toInt(value, c.postDeathIdleFrames);
    else if (k == "volume_ball_collide") c.volBallCollide = toFloat(value, c.volBallCollide);
    else if (k == "volume_wall_collide") c.volWallCollide = toFloat(value, c.volWallCollide);
    else if (k == "volume_swish") c.volSwish = toFloat(value, c.volSwish);
    else if (k == "volume_hurt") c.volHurt = toFloat(value, c.volHurt);
    else if (k == "volume_laser") c.volLaser = toFloat(value, c.volLaser);
    else if (k == "volume_laser_home") c.volLaserHome = toFloat(value, c.volLaserHome);
    else if (k == "volume_thwok") c.volThwok = toFloat(value, c.volThwok);
    else if (k == "types") {
        c.types.clear();
        for (const std::string& t : split(value, ',')) {
            std::string tt = lower(trim(t));
            if (!tt.empty()) c.types.push_back(tt);
        }
    }
    else if (k == "balls" || k == "ball_count") {
        // Auto-generate `N` balls, cycling through `types`.
        int n = toInt(value, 0);
        c.balls.clear();
        for (int i = 0; i < n; ++i) {
            BallSpec b;
            b.dim = c.defaultDim;
            if (!c.types.empty()) b.type = c.types[i % c.types.size()];
            c.balls.push_back(b);
        }
    }
    else if (k == "ball" || k == "ball_add") c.balls.push_back(parseBallSpec(value, c.defaultDim));
    else if (k == "radius" || k == "ball_radius") c.defaultDim = toFloat(value, c.defaultDim / 2.f) * 2.f;
    else if (k == "ball_dimension") c.defaultDim = toFloat(value, c.defaultDim);
    else if (k == "polygon_radius") c.polygonRadius = toFloat(value, c.polygonRadius);
    else if (k == "clear_balls") { c.balls.clear(); c.types.clear(); }
    else if (k == "music" || k == "song") c.music = trim(value);
    else if (k == "music_volume") c.musicVolume = toFloat(value, c.musicVolume);
    else if (k == "output" || k == "output_file") c.outputFile = trim(value);
    else if (k == "win_condition" || k == "win") {
        std::string w = lower(trim(value));
        if (w == "all_die" || w == "all_dead" || w == "all") c.winCondition = WinCondition::AllDie;
        else if (w == "any_one_dies" || w == "first_death" || w == "any") c.winCondition = WinCondition::AnyOneDies;
        else if (w == "one_certain_dies" || w == "target_dies" || w == "certain") c.winCondition = WinCondition::OneCertainDies;
        else if (w == "only_one_lives" || w == "last_alive" || w == "last_one") c.winCondition = WinCondition::OnlyOneLives;
        else std::cerr << "config: unknown win_condition '" << value << "'\n";
    }
    else if (k == "win_target" || k == "target") c.winTarget = lower(trim(value));
    else if (k == "winner_display_frames" || k == "winner_frames") c.winnerDisplayFrames = toInt(value, c.winnerDisplayFrames);
    else {
        std::cerr << "config: unknown key '" << keyRaw << "' (ignored)\n";
        return false;
    }
    return true;
}

// Load all rounds from a file. If the file does not exist, or contains no
// [round] sections, a single round built from the global defaults is returned.
inline std::vector<RoundConfig> loadConfig(const std::string& path) {
    std::vector<RoundConfig> rounds;
    RoundConfig base;
    RoundConfig current;
    bool inRound = false;
    bool haveRound = false;

    std::ifstream in(path);
    if (!in) {
        std::cerr << "config: could not open '" << path
                  << "', using built-in defaults.\n";
        rounds.push_back(base);
        return rounds;
    }

    std::string line;
    while (std::getline(in, line)) {
        std::string t = cfgdetail::trim(line);
        if (t.empty()) continue;
        if (t[0] == '#' || (t.size() > 1 && t[0] == '/' && t[1] == '/')) continue;

        if (t[0] == '[' && t.back() == ']') {
            if (inRound) {
                rounds.push_back(current);
                current = rounds.back();  // next round inherits this one
            } else {
                current = base;           // first round inherits the defaults
            }
            inRound = true;
            haveRound = true;
            std::string label = cfgdetail::trim(t.substr(1, t.size() - 2));
            if (!label.empty()) current.name = label;
            continue;
        }

        // A bare key (no '=') is treated as a flag, e.g. `clear_balls`.
        std::size_t eq = t.find('=');
        std::string key = (eq == std::string::npos) ? t : cfgdetail::trim(t.substr(0, eq));
        std::string val = (eq == std::string::npos) ? "" : cfgdetail::trim(t.substr(eq + 1));
        if (key.empty()) continue;

        applyKeyValue(current, key, val);
        if (!inRound) applyKeyValue(base, key, val);  // top-of-file defaults
    }

    if (inRound) rounds.push_back(current);
    if (!haveRound) rounds.push_back(base);

    // Guard: a round with zero balls would close immediately. Give it one.
    for (RoundConfig& r : rounds) {
        if (r.balls.empty()) {
            BallSpec b;
            b.dim = r.defaultDim;
            if (!r.types.empty()) b.type = r.types[0];
            r.balls.push_back(b);
        }
    }
    return rounds;
}

// Push a RoundConfig's values into the globals in globals.h. This must run
// before any BallClass / N_Sided_Polygon_Boundary object is constructed because
// several of those values are read in constructors.
inline void applyConfig(const RoundConfig& c) {
    FPS = c.fps;
    screenWidth = c.screenWidth;
    screenHeight = c.screenHeight;
    PolygonSides = c.polygonSides;
    polygon_radius_override = c.polygonRadius;
    total_balls = (int)c.balls.size();
    rotationSpeed_Polygon = c.rotationSpeedPolygon;
    rotationSpeed_ball = c.rotationSpeedBall;
    global_delta_t = c.deltaT;
    e_global = c.e;
    batarang_rotate_factor = c.batarangRotateFactor;
    ball_terminal_velocity = c.ballTerminalVelocity;
    gravity_strength = c.gravityStrength;
    gravity_true = c.gravity;
    friction_enabled = c.friction;
    ball_friction_coefficient = c.frictionCoefficient;
    ball_to_ball_collision = c.ballCollision;
    backgroundScroll = c.backgroundScroll;
    screenTypeHoriz = c.screenTypeHoriz;
    auto_screen_type = c.autoScreenType;
    drawHealth = c.drawHealth;
    spiderman_slows = c.spidermanSlows;
    slowdownFrames = c.slowdownFrames;
    slowed_terminal_velocity = c.slowedTerminalVelocity;
    velocity_regain = c.velocityRegain;
    superman_rotation_const = c.supermanRotationConst;
    BGscrollVelocity = c.bgScrollVelocity;
    dyin_frames = c.dyinFrames;
    web_rotate_factor = c.webRotateFactor;
    dimention_reduction_death_anim = c.deathShrink;
    hurt_frames = c.hurtFrames;
    appearanceFrames_super = c.appearanceFramesSuper;
    gapFrames_super = c.gapFramesSuper;
    appearanceFrames_home = c.appearanceFramesHome;
    gapFrames_home = c.gapFramesHome;
    appearanceFrames_bat = c.appearanceFramesBat;
    gapFrames_bat = c.gapFramesBat;
    appearanceFrames_spider = c.appearanceFramesSpider;
    gapFrames_spider = c.gapFramesSpider;
    postDeathIdleFrames = c.postDeathIdleFrames;
    total_balls_remaining = total_balls;
}
