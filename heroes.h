#pragma once
// ---------------------------------------------------------------------------
// heroes.h -- everything that makes one hero different from another, in ONE
// table. Want a new hero? Add a row here (plus a class in sim.h if it needs a
// brand-new ability).
// ---------------------------------------------------------------------------
#include <cctype>
#include <string>
#include <vector>

enum class Ability { None, Batarang, Laser, Web };

struct HeroDef {
    const char* key;          // name used in config files ("superman")
    const char* name;         // pretty name shown on screen
    const char* ballImage;    // the round picture that bounces around
    const char* faceImage;    // the portrait shown in the health bar
    float       health;       // default health
    float       bounceBonus;  // added to the global restitution (Hulk = +1)
    float       speedScale;   // multiplied with the global speed cap (Hulk = 17/30)
    Ability     ability;
    const char* immuneKey;    // (unused now - see "Take damage from same" per ball)
};

inline const std::vector<HeroDef>& heroDefs() {
    static const std::vector<HeroDef> defs = {
        {"superman",   "Superman",   "Images/sup.png",       "Images/super_face.png", 10.f, 0.f, 1.f,        Ability::Laser,    ""},
        {"batman",     "Batman",     "Images/bat.png",       "Images/bat_face.png",   12.f, 0.f, 1.f,        Ability::Batarang, ""},
        {"hulk",       "Hulk",       "Images/hulk.png",      "Images/hulk_face.png",  15.f, 1.f, 17.f / 30.f, Ability::None,     ""},
        {"spiderman",  "Spiderman",  "Images/spider.png",    "Images/spider_face.png", 8.f, 0.f, 1.f,        Ability::Web,      ""},
        {"homelander", "Homelander", "Images/homelander.png","Images/home_face.png",  10.f, 0.f, 1.f,        Ability::Laser,    ""},
    };
    return defs;
}

inline const HeroDef* findHero(const std::string& key) {
    for (const HeroDef& h : heroDefs())
        if (key == h.key) return &h;
    return nullptr;
}

inline int heroIndex(const std::string& key) {
    const auto& d = heroDefs();
    for (size_t i = 0; i < d.size(); ++i)
        if (key == d[i].key) return (int)i;
    return 0;
}

inline std::string prettyHero(const std::string& key) {
    if (const HeroDef* h = findHero(key)) return h->name;
    if (key.empty()) return "Unknown";
    std::string s = key;
    s[0] = (char)toupper((unsigned char)s[0]);
    return s;
}
