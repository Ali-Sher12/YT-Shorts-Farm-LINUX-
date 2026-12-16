#include <SFML/System.hpp>
#include <SFML/Graphics.hpp>
#include <SFML/Audio.hpp>
#include <iostream>
#include <cmath>
#include <vector>
#include <map>
#include <string>
#include "globals.h"
#include "config.h"
#include "backGround.h"
#include "healthBar.h"
#include "boundaries.h"
#include "ballClass.h"

using namespace std;
using namespace sf;

namespace {

const char* FONT_PATH = "Data/Fonts/LiberationSans-Regular.ttf";

string prettyHero(const string& key) {
    if (key == "batman") return "Batman";
    if (key == "superman") return "Superman";
    if (key == "hulk") return "Hulk";
    if (key == "spiderman") return "Spiderman";
    if (key == "homelander") return "Homelander";
    if (key.empty()) return "Unknown";
    string s = key;
    s[0] = (char)toupper((unsigned char)s[0]);
    return s;
}

string joinAlive(const vector<BallClass*>& balls) {
    string out;
    for (BallClass* b : balls) {
        if (!b->getActivationStat()) continue;
        if (!out.empty()) out += " & ";
        out += prettyHero(b->ballname);
    }
    if (out.empty()) out = "Nobody";
    return out;
}

// Returns an empty string while the round is still running, otherwise the
// winner label for the configured win condition.
string evaluateWin(const RoundConfig& cfg, const vector<BallClass*>& balls) {
    const int n = (int)balls.size();
    int aliveCount = 0;
    for (BallClass* b : balls)
        if (b->getActivationStat()) aliveCount++;

    switch (cfg.winCondition) {
        case WinCondition::AllDie:
            if (aliveCount == 0) return "Nobody - it's a draw";
            break;
        case WinCondition::AnyOneDies:
            if (aliveCount < n) return joinAlive(balls);
            break;
        case WinCondition::OneCertainDies: {
            bool present = false, alive = false;
            for (BallClass* b : balls) {
                if (b->ballname == cfg.winTarget) {
                    present = true;
                    if (b->getActivationStat()) alive = true;
                }
            }
            if (present && !alive) return joinAlive(balls);
            break;
        }
        case WinCondition::OnlyOneLives:
            if (aliveCount == 1) return joinAlive(balls);
            break;
    }
    return "";
}

BallClass* createBall(const BallSpec& spec, map<string, Texture*>& textures) {
    auto it = textures.find(spec.type);
    if (it == textures.end()) {
        cerr << "config: unknown ball type '" << spec.type << "', using superman.\n";
        it = textures.find("superman");
    }
    Texture& tex = *(it->second);
    if (spec.type == "batman") return new BallBatman(tex, spec.dim, spec.vx, spec.vy);
    if (spec.type == "hulk") return new BallHulk(tex, spec.dim, spec.vx, spec.vy);
    if (spec.type == "spiderman") return new BallSpiderman(tex, spec.dim, spec.vx, spec.vy);
    if (spec.type == "homelander") return new BallHomelander(tex, spec.dim, spec.vx, spec.vy);
    return new BallSuper(tex, spec.dim, spec.vx, spec.vy);
}

// Overrides are applied after construction so config values beat the hero's
// built-in defaults (e.g. Hulk's restitution / speed cap).
void applyBallOverrides(BallClass* b, const BallSpec& spec) {
    if (spec.health > 0) b->setBallHealth(spec.health);
    b->setRestitution(spec.restitution > 0 ? spec.restitution : e_global);
    b->setTerminalVelocityConfig(spec.vmax > 0 ? spec.vmax : ball_terminal_velocity);
    if (spec.rotConst > 0) b->setRotationConst(spec.rotConst);
}

void drawWinner(RenderWindow& window, const Font* font, const string& winner,
                int w, int h) {
    RectangleShape shade({(float)w, (float)h});
    shade.setFillColor(Color(0, 0, 0, 165));
    window.draw(shade);
    if (!font) return;

    Text label(*font, "WINNER", 70);
    label.setFillColor(Color(255, 220, 80));
    FloatRect lb = label.getLocalBounds();
    label.setOrigin(lb.position + lb.size / 2.f);
    label.setPosition({(float)w / 2.f, (float)h / 2.f - 90.f});
    window.draw(label);

    unsigned int nameSize = winner.size() > 18 ? 58u :
                            winner.size() > 10 ? 74u : 92u;
    Text name(*font, winner, nameSize);
    name.setFillColor(Color::White);
    FloatRect nb = name.getLocalBounds();
    name.setOrigin(nb.position + nb.size / 2.f);
    name.setPosition({(float)w / 2.f, (float)h / 2.f + 40.f});
    window.draw(name);
}

}  // namespace

int main(int argc, char** argv) {
    string configPath = (argc > 1) ? argv[1] : "config.txt";
    vector<RoundConfig> rounds = loadConfig(configPath);
    cout << "Loaded " << rounds.size() << " round(s) from " << configPath << "\n";

    // ---------- one-time assets -------------------------------------------
    map<string, Texture*> textures;
    const vector<pair<string, string>> textureFiles = {
        {"batman", "Data/Images/bat.png"},
        {"superman", "Data/Images/sup.png"},
        {"spiderman", "Data/Images/spider.png"},
        {"hulk", "Data/Images/hulk.png"},
        {"homelander", "Data/Images/homelander.png"},
        {"invincible", "Data/Images/inv.png"},
    };
    for (const auto& entry : textureFiles) {
        Texture* t = new Texture();
        if (!t->loadFromFile(entry.second))
            cerr << "asset: could not load " << entry.second << "\n";
        textures[entry.first] = t;
    }

    SoundBuffer ballCollideBuf, wallCollideBuf, swishBuf, hurtBuf;
    SoundBuffer laserBuf, laserHomeBuf, thwokBuf;
    ballCollideBuf.loadFromFile("Data/Audio/ball_collision.ogg");
    wallCollideBuf.loadFromFile("Data/Audio/wall_collision.ogg");
    swishBuf.loadFromFile("Data/Audio/swish.ogg");
    hurtBuf.loadFromFile("Data/Audio/hurt.ogg");
    laserBuf.loadFromFile("Data/Audio/laser.wav");
    laserHomeBuf.loadFromFile("Data/Audio/laser_home.ogg");
    thwokBuf.loadFromFile("Data/Audio/web.ogg");

    ball_collide_sound = new Sound(ballCollideBuf);
    wall_collide_sound = new Sound(wallCollideBuf);
    hurt_sound = new Sound(hurtBuf);
    swish_sound = new Sound(swishBuf);
    laserSound = new Sound(laserBuf);
    laserSound_home = new Sound(laserHomeBuf);
    thwok_sound = new Sound(thwokBuf);

    Font font;
    Font* fontPtr = nullptr;
    if (font.openFromFile(FONT_PATH)) fontPtr = &font;
    else cerr << "asset: could not load " << FONT_PATH
              << " (winner banner disabled)\n";

    // ---------- sequential rounds -----------------------------------------
    for (size_t r = 0; r < rounds.size(); ++r) {
        RoundConfig& cfg = rounds[r];
        applyConfig(cfg);
        postDeathIdleFrameCount = 0;

        if (cfg.winCondition == WinCondition::OneCertainDies &&
            cfg.winTarget.empty() && !cfg.balls.empty())
            cfg.winTarget = cfg.balls[0].type;

        cout << "\nRound " << (r + 1) << "/" << rounds.size()
             << " [" << cfg.name << "]\n"
             << "  balls=" << cfg.balls.size()
             << "  sides=" << cfg.polygonSides
             << "  music=" << cfg.music << "\n";

        // The recorder is shared across rounds via globals/macros in recorder.h.
        // Reset it so each round becomes its own self-contained clip.
        currentFrameIndex = 0;
        AudioMixer::getInstance().clear();
        recorderOutputFile = cfg.outputFile.empty()
            ? "output_" + to_string(r + 1) + ".mp4"
            : cfg.outputFile;
        cout << "  output: " << recorderOutputFile << "\n";

        ball_collide_sound->setVolume(cfg.volBallCollide);
        wall_collide_sound->setVolume(cfg.volWallCollide);
        swish_sound->setVolume(cfg.volSwish);
        hurt_sound->setVolume(cfg.volHurt);
        laserSound->setVolume(cfg.volLaser);
        laserSound_home->setVolume(cfg.volLaserHome);
        thwok_sound->setVolume(cfg.volThwok);

        RenderWindow window(
            VideoMode({(unsigned)screenWidth, (unsigned)screenHeight}),
            "BallFarm - " + cfg.name);
        window.setFramerateLimit(FPS);

        N_Sided_Polygon_Boundary boundary(PolygonSides);
        pair_custom center = boundary.getcenterPair();

        vector<BallClass*> balls;
        balls.reserve(cfg.balls.size());
        for (size_t i = 0; i < cfg.balls.size(); ++i) {
            const BallSpec& s = cfg.balls[i];
            BallClass* b = createBall(s, textures);
            applyBallOverrides(b, s);
            float offset = (float)i - (float)(cfg.balls.size() - 1) / 2.f;
            float px = s.x >= 0 ? s.x : center.x + offset * 60.f;
            float py = s.y >= 0 ? s.y : center.y + offset * 60.f;
            b->setCOORD_initial((int)px, (int)py);
            balls.push_back(b);
        }

        BackGround background;
        Music music(cfg.music);
        music.setVolume(cfg.musicVolume);
        music.setLooping(true);
        music.play();

        string winner;
        int bannerFrames = 0;
        while (window.isOpen()) {
            while (const optional event = window.pollEvent()) {
                if (event->is<Event::Closed>()) window.close();
                if (event->is<Event::KeyPressed>() &&
                    event->getIf<Event::KeyPressed>()->code == Keyboard::Key::Escape)
                    window.close();
            }

            // Must run before any collision checks.
            boundary.rotate_polygon_and_map_to_SFML_Window();
            for (size_t i = 0; i < balls.size(); ++i)
                balls[i]->callBallPhysicsFunctions(&boundary, balls, (int)i);

            window.clear();
            background.drawBackground(window);
            for (BallClass* b : balls) b->drawBall(window);
            boundary.drawPolygon(window);
            for (BallClass* b : balls)
                b->callHeroFunctions(&boundary, balls, window);

            if (winner.empty()) {
                winner = evaluateWin(cfg, balls);
                if (!winner.empty()) {
                    cout << "  winner: " << winner << "\n";
                    bannerFrames = 0;
                }
            } else {
                drawWinner(window, fontPtr, winner, screenWidth, screenHeight);
                if (++bannerFrames >= cfg.winnerDisplayFrames) window.close();
            }
            window.display();
        }

        music.stop();
        for (BallClass* b : balls) delete b;
    }

    // ---------- cleanup ----------------------------------------------------
    for (auto& entry : textures) delete entry.second;
    delete ball_collide_sound;
    delete wall_collide_sound;
    delete swish_sound;
    delete thwok_sound;
    delete hurt_sound;
    delete laserSound;
    delete laserSound_home;
    return 0;
}
