#pragma once
// ---------------------------------------------------------------------------
// assets.h -- loads every picture, sound and font ONCE when the program starts.
// (The old code re-loaded textures from disk for every ball of every round.)
// A missing file never crashes the program: you get a pink placeholder picture
// and a line in the "problems" list instead.
// ---------------------------------------------------------------------------
#include <SFML/Audio.hpp>
#include <SFML/Graphics.hpp>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "heroes.h"

struct Assets {
    std::string dir = "Data";

    std::map<std::string, sf::Texture> ball;   // hero key -> round picture
    std::map<std::string, sf::Texture> face;   // hero key -> portrait for the health bar
    sf::Texture batarang, web, fireSuper, fireHome, sky;

    sf::SoundBuffer sndBallCollide, sndWallCollide, sndSwish, sndHurt, sndLaser, sndLaserHome, sndThwok;

    sf::Font font;
    bool haveFont = false;
    std::string fontPath;                      // where the font really came from

    std::vector<std::string> musicFiles;       // relative to `dir`, e.g. "Audio/song1.ogg"
    std::vector<std::string> problems;         // shown in the GUI

    std::vector<std::string> imageFiles;       // every picture in Data/Images, for the GUI

    // The picture for one ball: its custom image if it has one, else the hero's own.
    const sf::Texture& ballTexture(const std::string& custom, const std::string& heroKey) {
        if (!custom.empty()) {
            auto it = custom_.find(custom);
            if (it == custom_.end()) {
                sf::Texture t;
                const std::string full = (custom[0] == '/') ? custom : path(custom);
                if (!t.loadFromFile(full)) {
                    problems.push_back("Could not load ball image: " + full);
                    sf::Image img(sf::Vector2u(64, 64), sf::Color(255, 0, 200));
                    (void)t.loadFromImage(img);
                }
                t.setSmooth(true);
                (void)t.generateMipmap();
                it = custom_.emplace(custom, std::move(t)).first;
            }
            return it->second;
        }
        return ball.at(heroKey);
    }

    std::string path(const std::string& rel) const { return dir + "/" + rel; }

    void load(const std::string& dataDir = "Data") {
        dir = dataDir;
        problems.clear();

        for (const HeroDef& h : heroDefs()) {
            loadTex(ball[h.key], h.ballImage, true);
            loadTex(face[h.key], h.faceImage, true);
        }
        loadTex(batarang, "Images/batrang.png", true);
        loadTex(web, "Images/web.png", true);
        loadTex(fireSuper, "Images/fire.png", false);
        loadTex(fireHome, "Images/fire_home.png", false);
        loadTex(sky, "Images/sky.png", true);

        loadSnd(sndBallCollide, "Audio/ball_collision.ogg");
        loadSnd(sndWallCollide, "Audio/wall_collision.ogg");
        loadSnd(sndSwish, "Audio/swish.ogg");
        loadSnd(sndHurt, "Audio/hurt.ogg");
        loadSnd(sndLaser, "Audio/laser.wav");
        loadSnd(sndLaserHome, "Audio/laser_home.ogg");
        loadSnd(sndThwok, "Audio/web.ogg");

        const char* fonts[] = {"Fonts/LiberationSans-Regular.ttf"};
        haveFont = font.openFromFile(path(fonts[0]));
        if (haveFont) fontPath = path(fonts[0]);
        if (!haveFont) {
            for (const char* f : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                  "/usr/share/fonts/TTF/DejaVuSans.ttf",
                                  "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
                                  "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"})
                if (font.openFromFile(f)) { haveFont = true; fontPath = f; break; }
        }
        if (!haveFont) problems.push_back("Font not found: " + path(fonts[0]) + " (winner text disabled)");

        scanMusic();
        scanImages();
    }

private:
    std::map<std::string, sf::Texture> custom_;

    void scanImages() {
        namespace fs = std::filesystem;
        imageFiles.clear();
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(path("Images"), ec)) {
            if (!e.is_regular_file()) continue;
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp")
                imageFiles.push_back("Images/" + e.path().filename().string());
        }
        std::sort(imageFiles.begin(), imageFiles.end());
    }

    void loadTex(sf::Texture& t, const std::string& rel, bool smooth) {
        if (!t.loadFromFile(path(rel))) {
            problems.push_back("Missing image: " + path(rel));
            sf::Image img(sf::Vector2u(64, 64), sf::Color(255, 0, 200));
            for (unsigned y = 0; y < 64; ++y)
                for (unsigned x = 0; x < 64; ++x)
                    if (((x / 8) + (y / 8)) % 2) img.setPixel({x, y}, sf::Color(60, 0, 60));
            (void)t.loadFromImage(img);
        }
        t.setSmooth(smooth);
        if (smooth) (void)t.generateMipmap();
    }

    void loadSnd(sf::SoundBuffer& b, const std::string& rel) {
        if (!b.loadFromFile(path(rel))) problems.push_back("Missing sound: " + path(rel));
    }

    void scanMusic() {
        namespace fs = std::filesystem;
        static const std::set<std::string> sfx = {"ball_collision.ogg", "hurt.ogg", "laser_home.ogg", "laser.wav",
                                                  "swish.ogg", "wall_collision.ogg", "web.ogg"};
        musicFiles.clear();
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(path("Audio"), ec)) {
            if (!e.is_regular_file()) continue;
            std::string name = e.path().filename().string();
            std::string ext = e.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (sfx.count(name)) continue;
            if (ext == ".ogg" || ext == ".wav" || ext == ".flac" || ext == ".mp3")
                musicFiles.push_back("Audio/" + name);
        }
        std::sort(musicFiles.begin(), musicFiles.end());
    }
};
