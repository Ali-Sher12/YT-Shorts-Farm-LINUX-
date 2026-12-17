#pragma once
// ---------------------------------------------------------------------------
// sim.h -- the simulation: arena, balls, hero abilities, win logic, drawing.
//
// Big picture:
//   Simulation   owns everything for ONE round. Call step() once per frame,
//                then render() to draw the frame into any sf::RenderTarget.
//   World        a small bundle of "things everybody needs" (config, sounds,
//                the arena, the list of balls) that is handed to every ball
//                instead of using global variables like the old code did.
//   Ball         physics + health + death animation for one ball.
//   Hero classes (Batman, Spiderman, Laser) add their special attack on top.
// ---------------------------------------------------------------------------
#include <SFML/Audio.hpp>
#include <SFML/Graphics.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "assets.h"
#include "audio.h"
#include "config.h"
#include "heroes.h"

namespace sim {

using Vec = sf::Vector2f;
constexpr float kPi = 3.14159265358979f;
constexpr int kContactDamageGap = 30;   // frames between two Hulk smashes on the same victim

inline sf::Color lerpColor(sf::Color a, sf::Color b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    auto m = [&](std::uint8_t x, std::uint8_t y) { return (std::uint8_t)(x + (y - x) * t); };
    return sf::Color(m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a));
}

// ===========================================================================
// Layout: where the arena and the health bars go on the screen.
// The arena is always a square (side = the shorter screen edge); the health
// bars use the leftover strip (below it on tall screens, beside it on wide ones).
// ===========================================================================
struct Layout {
    bool horizontal = false;
    Vec center;
    float radius = 100.f;
    sf::FloatRect hud;
};

inline Layout computeLayout(const RoundConfig& c) {
    Layout L;
    const float W = (float)c.screenWidth, H = (float)c.screenHeight;
    const float S = std::min(W, H);
    L.horizontal = c.autoScreenType ? (W > H) : c.screenTypeHoriz;
    L.center = {S / 2.f, S / 2.f};
    L.radius = S / 2.f - 20.f;
    if (c.polygonRadius > 0.f) L.radius = std::min(c.polygonRadius, S / 2.f - 4.f);
    if (L.horizontal) L.hud = sf::FloatRect({S + 10.f, 10.f}, {std::max(0.f, W - S - 20.f), H - 20.f});
    else              L.hud = sf::FloatRect({10.f, S + 10.f}, {W - 20.f, std::max(0.f, H - S - 20.f)});
    return L;
}

// ===========================================================================
// Polygon: the spinning arena.
// ===========================================================================
struct Contact {
    bool hit = false;
    Vec normal;     // points into the arena
    float depth = 0.f;
    Vec point;      // where the ball touches the wall
    Vec edgeDir;    // direction along the wall (for friction)
};

class Polygon {
public:
    Vec center;
    float radius = 100.f;
    float spin = 0.f;       // radians per time unit (same unit as delta_t)
    float dt = 0.65f;
    float angle = 0.f;
    int n = 5;
    std::vector<Vec> v;     // current corner positions

    Polygon(const RoundConfig& c, const Layout& L)
        : center(L.center), radius(L.radius), spin(c.rotationSpeedPolygon), dt(c.deltaT),
          n(c.polygonSides) {
        v.resize(n);
        shape_.setPointCount((size_t)n);
        shape_.setFillColor(sf::Color::Transparent);
        shape_.setOutlineColor(sf::Color((std::uint8_t)c.polygonColor[0], (std::uint8_t)c.polygonColor[1],
                                         (std::uint8_t)c.polygonColor[2]));
        shape_.setOutlineThickness(c.polygonThickness);
        recompute();
    }

    int sides() const { return n; }

    void update() {
        angle += spin * dt;
        if (angle > 2.f * kPi) angle -= 2.f * kPi;
        if (angle < -2.f * kPi) angle += 2.f * kPi;
        recompute();
    }

    void draw(sf::RenderTarget& t) const { t.draw(shape_); }

    // Does a circle at p (radius r) touch wall i?
    Contact contact(Vec p, float r, int i) const {
        const Vec A = v[i], B = v[(i + 1) % n];
        const Vec AB = B - A;
        const float len = AB.length();
        Contact c;
        if (len < 1e-4f) return c;
        const Vec u = AB / len;
        Vec nIn = u.perpendicular();
        if (nIn.dot(center - A) < 0.f) nIn = -nIn;      // make the normal point inside

        const float s = (p - A).dot(nIn);   // distance from the wall's line (negative = outside!)
        const float t = (p - A).dot(u);     // how far along the wall
        c.edgeDir = u;

        if ((t >= 0.f && t <= len) || s < 0.f) {
            // Flat part of the wall. (s < 0 is an emergency: the ball escaped.)
            if (s < r) {
                c.hit = true;
                c.normal = nIn;
                c.depth = r - s;
                c.point = p - nIn * s;
            }
        } else {
            // Beyond the end of this wall: touching only the corner.
            const Vec E = t < 0.f ? A : B;
            const Vec d = p - E;
            const float dist = d.length();
            if (dist < r) {
                c.hit = true;
                c.normal = dist > 1e-4f ? d / dist : nIn;
                c.depth = r - dist;
                c.point = E;
            }
        }
        return c;
    }

    // Distance from p to the wall when travelling in direction d (a laser).
    float rayDistance(Vec p, Vec d) const {
        float best = 1e30f;
        for (int i = 0; i < n; ++i) {
            const Vec A = v[i], e = v[(i + 1) % n] - A;
            const float den = d.cross(e);
            if (std::fabs(den) < 1e-6f) continue;   // parallel: never hits
            const Vec ap = A - p;
            const float t = ap.cross(e) / den;
            const float u = ap.cross(d) / den;
            if (t > 1e-3f && u >= 0.f && u <= 1.f) best = std::min(best, t);
        }
        return best > 1e29f ? radius * 4.f : best;
    }

private:
    void recompute() {
        for (int i = 0; i < n; ++i) {
            const float a = 2.f * kPi * (float)i / (float)n + angle;
            v[i] = {center.x + radius * std::cos(a), center.y + radius * std::sin(a)};
            shape_.setPoint((size_t)i, v[i]);
        }
    }
    sf::ConvexShape shape_;
};

// ===========================================================================
// Background: a sky picture that scrolls sideways without a seam.
// ===========================================================================
class Background {
public:
    Background(const RoundConfig& c, const Assets& a)
        : sprite_(a.sky), W_((float)c.screenWidth), scroll_(c.backgroundScroll), speed_(c.bgScrollVelocity) {
        const sf::Vector2u ts = a.sky.getSize();
        sprite_.setScale({W_ / (float)ts.x, (float)c.screenHeight / (float)ts.y});
    }
    void update() {
        if (scroll_) offset_ = std::fmod(offset_ + speed_, W_);   // wraps cleanly, no jitter
        if (offset_ < 0.f) offset_ += W_;
    }
    void draw(sf::RenderTarget& t) {
        sprite_.setPosition({offset_, 0.f});
        t.draw(sprite_);
        if (scroll_) {
            sprite_.setPosition({offset_ - W_, 0.f});
            t.draw(sprite_);
        }
    }
private:
    sf::Sprite sprite_;
    float W_, offset_ = 0.f;
    bool scroll_;
    float speed_;
};

class Ball;

// ===========================================================================
// World: the shared "toolbox" handed to every ball.
// ===========================================================================
struct World {
    const RoundConfig& cfg;
    Assets& assets;
    AudioLog& audio;
    Polygon& poly;
    std::vector<Ball*> balls;       // not owned
    Sfx hurtSfx, ballHitSfx, wallHitSfx;
    bool ceasefire = false;         // true once the round is decided: nobody takes damage
    std::uint64_t frame = 0;
    std::mt19937 rng;

    World(const RoundConfig& c, Assets& a, AudioLog& l, Polygon& p)
        : cfg(c), assets(a), audio(l), poly(p),
          hurtSfx(&l, &a.sndHurt, c.volHurt),
          ballHitSfx(&l, &a.sndBallCollide, c.volBallCollide),
          wallHitSfx(&l, &a.sndWallCollide, c.volWallCollide),
          rng(c.seed != 0 ? (unsigned)c.seed : std::random_device{}()) {}

    void wallImpact(float speed) {
        if (speed > 3.f && frame - lastWallSound_ >= 6) { wallHitSfx.play(); lastWallSound_ = frame; }
    }
    void ballImpact(float speed) {
        if (speed > 1.5f && frame - lastBallSound_ >= 6) { ballHitSfx.play(); lastBallSound_ = frame; }
    }
private:
    std::uint64_t lastWallSound_ = 0, lastBallSound_ = 0;
};

// ===========================================================================
// Ball: physics + health + death animation. Hero classes below add attacks.
// ===========================================================================
class Ball {
public:
    enum class State { Alive, Dying, Dead };

    const HeroDef* hero;
    BallSpec spec;
    int index;
    std::string label;      // "Superman" or "Superman 2" when there are twins
    Vec pos, vel;
    float diameter, startDiameter, radius, mass;
    float health, maxHealth;
    float e, vmaxBase, vmax, rotConst;
    float rotation = 0.f;
    State state = State::Alive;
    int hurtTimer = 0, dyingFrame = 0, slowTimer = 0, contactCooldown = 0;
    bool slowed = false;
    const sf::Texture* picture;   // what this ball looks like (also used on the winner screen)
    sf::Sprite sprite;

    Ball(World& w, const BallSpec& s, int idx, Vec start)
        : hero(findHero(s.type) ? findHero(s.type) : &heroDefs()[0]), spec(s), index(idx), pos(start),
          picture(&w.assets.ballTexture(s.image, hero->key)), sprite(*picture) {
        const RoundConfig& c = w.cfg;
        label = hero->name;
        diameter = startDiameter = std::max(4.f, s.dim);
        radius = diameter / 2.f;
        mass = radius;
        maxHealth = health = s.health > 0.f ? s.health : hero->health;
        e = s.restitution > 0.f ? s.restitution : c.e + hero->bounceBonus;
        vmaxBase = vmax = s.vmax > 0.f ? s.vmax : c.ballTerminalVelocity * hero->speedScale;
        rotConst = s.rotConst > 0.f ? s.rotConst
                   : (hero->ability == Ability::Laser ? c.supermanRotationConst : c.rotationSpeedBall);
        vel = {s.vx, s.vy};
        if (c.randomStartSpeed > 0.f && vel.x == 0.f && vel.y == 0.f) {
            std::uniform_real_distribution<float> ang(0.f, 2.f * kPi);
            const float a = ang(w.rng);
            vel = {std::cos(a) * c.randomStartSpeed, std::sin(a) * c.randomStartSpeed};
        }
        const sf::Vector2u ts = sprite.getTexture().getSize();
        sprite.setOrigin({ts.x / 2.f, ts.y / 2.f});
        applyScale();
    }
    virtual ~Ball() = default;

    // -------- state helpers --------
    bool alive() const { return state == State::Alive; }
    bool visible() const { return state != State::Dead; }
    // Can `attacker` hurt this ball? Same-hero attacks only count if this ball opted in.
    bool canBeHitBy(const Ball& attacker) const {
        if (&attacker == this) return false;
        return attacker.hero != hero || spec.takesSameDamage;
    }
    bool isHulk() const { return std::strcmp(hero->key, "hulk") == 0; }

    // -------- abilities (overridden by heroes) --------
    virtual void updateAbility(World&) {}
    virtual void drawAbility(sf::RenderTarget&) {}
    virtual void stopAbility() {}

    // -------- combat --------
    void damage(World& w, float amount) {
        if (w.ceasefire || state != State::Alive || amount <= 0.f) return;
        health -= amount;
        hurtTimer = w.cfg.hurtFrames;
        w.hurtSfx.play();
        if (health <= 0.f) {
            health = 0.f;
            state = State::Dying;
            dyingFrame = 0;
            stopAbility();
        }
    }

    void slowDown(World& w) {
        slowed = true;
        slowTimer = 0;
        vmax = w.cfg.slowedTerminalVelocity;
    }

    // -------- per-frame physics, in the order the Simulation calls them --------
    void integrate(World& w) {
        const RoundConfig& c = w.cfg;
        if (contactCooldown > 0) --contactCooldown;

        if (state == State::Alive) {
            if (hurtTimer > 0) --hurtTimer;
            if (slowed && ++slowTimer >= (int)c.slowdownFrames) {
                slowed = false;
                vmax = vmaxBase;
                // Pop out of the web with a little burst of speed.
                vel.x += (vel.x <= 0.f) ? -c.velocityRegain : c.velocityRegain;
                vel.y += (vel.y <= 0.f) ? -c.velocityRegain : c.velocityRegain;
            }
            if (c.gravity) vel.y += c.gravityStrength * c.deltaT;
            pos += vel * c.deltaT;
        } else if (state == State::Dying) {
            ++dyingFrame;
            diameter = std::max(0.f, startDiameter - c.deathShrink * (float)dyingFrame);
            radius = diameter / 2.f;
            applyScale();
            if (dyingFrame > c.dyinFrames) state = State::Dead;
        }
        updateTint(c);
    }

    void collideWalls(World& w) {
        if (state != State::Alive) return;
        const Polygon& P = w.poly;
        for (int pass = 0; pass < 2; ++pass) {          // 2 passes: corners touch two walls
            for (int i = 0; i < P.sides(); ++i) {
                const Contact c = P.contact(pos, radius, i);
                if (!c.hit) continue;
                pos += c.normal * c.depth;               // 1) push the ball out of the wall

                // 2) bounce, measured relative to the wall because the wall moves
                const Vec r = c.point - P.center;
                const Vec wallVel = Vec(-r.y, r.x) * P.spin;
                Vec rel = vel - wallVel;
                const float vn = rel.dot(c.normal);
                if (vn < 0.f) {
                    rel -= c.normal * ((1.f + e) * vn);
                    if (w.cfg.friction)
                        rel -= c.edgeDir * (w.cfg.frictionCoefficient * rel.dot(c.edgeDir));
                    vel = rel + wallVel;
                    w.wallImpact(-vn);
                }
            }
        }
    }

    void limitSpeed() {
        const float s = vel.length();
        if (s > vmax && s > 0.f) vel *= vmax / s;
    }

    void roll(const RoundConfig& c) {
        if (state != State::Alive) return;
        rotation = std::fmod(rotation + vel.x * rotConst * c.deltaT, 2.f * kPi);
        sprite.setRotation(sf::radians(rotation));
    }

    void draw(sf::RenderTarget& t) {
        if (!visible()) return;
        sprite.setPosition(pos);
        t.draw(sprite);
        // Multiplying green by red gives black, so Hulk gets a red glow added on top instead.
        if (isHulk() && (hurtTimer > 0 || state == State::Dying)) {
            const float k = state == State::Dying ? std::max(0.f, 1.f - dyingFrame / 40.f) : 1.f;
            sf::CircleShape glow(radius * 0.97f);
            glow.setOrigin({glow.getRadius(), glow.getRadius()});
            glow.setPosition(pos);
            glow.setFillColor(sf::Color(255, 0, 0, (std::uint8_t)(200.f * k)));
            t.draw(glow, sf::RenderStates(sf::BlendAdd));
        }
    }

protected:
    void applyScale() {
        const sf::Vector2u ts = sprite.getTexture().getSize();
        sprite.setScale({diameter / (float)ts.x, diameter / (float)ts.y});
    }
    void updateTint(const RoundConfig&) {
        const sf::Color hurt = isHulk() ? sf::Color(255, 90, 90) : sf::Color(255, 0, 0);
        if (state == State::Alive) {
            sprite.setColor(hurtTimer > 0 ? hurt : sf::Color::White);
        } else if (state == State::Dying) {
            sf::Color c = hurt;
            const float k = std::clamp((float)dyingFrame / 40.f, 0.f, 1.f);   // fade out
            c.a = (std::uint8_t)(255.f * (1.f - k * 0.8f));
            sprite.setColor(c);
        }
    }
};

// ---------------------------------------------------------------------------
// Heroes that drop a spinning object on the spot (Batarang / Web).
// They share the same life cycle: wait -> drop it -> it lasts a while or hits.
// ---------------------------------------------------------------------------
class DropperBall : public Ball {
public:
    DropperBall(World& w, const BallSpec& s, int idx, Vec start, const sf::Texture& tex, bool isWeb)
        : Ball(w, s, idx, start), item_(tex), web_(isWeb),
          sfx_(&w.audio, isWeb ? &w.assets.sndThwok : &w.assets.sndSwish,
               isWeb ? w.cfg.volThwok : w.cfg.volSwish, !isWeb /* swish loops while airborne */) {
        const sf::Vector2u ts = tex.getSize();
        item_.setOrigin({ts.x / 2.f, ts.y / 2.f});
    }

    void updateAbility(World& w) override {
        if (!alive()) return;
        const RoundConfig& c = w.cfg;
        const int gap = web_ ? c.gapFramesSpider : c.gapFramesBat;
        const int life = web_ ? c.appearanceFramesSpider : c.appearanceFramesBat;

        if (!active_ && ++idle_ > gap) {                     // time to drop one
            active_ = true;
            idle_ = 0;
            life_ = 0;
            itemPos_ = pos;
            itemRadius_ = radius * (web_ ? c.webSize : c.batarangSize);
            const sf::Vector2u ts = item_.getTexture().getSize();
            item_.setScale({itemRadius_ * 2.f / ts.x, itemRadius_ * 2.f / ts.y});
            sfx_.play();
        }
        if (!active_) return;

        ++life_;
        item_.setRotation(sf::radians((float)life_ * (web_ ? c.webRotateFactor : c.batarangRotateFactor)));

        for (Ball* o : w.balls) {
            if (!o->alive() || !o->canBeHitBy(*this)) continue;
            if ((o->pos - itemPos_).length() <= o->radius + itemRadius_) {
                o->damage(w, web_ ? c.damageWeb : c.damageBatarang);
                if (web_ && c.spidermanSlows) o->slowDown(w);
                stopAbility();
                return;
            }
        }
        if (life_ > life) stopAbility();
    }

    void drawAbility(sf::RenderTarget& t) override {
        if (!active_) return;
        item_.setPosition(itemPos_);
        t.draw(item_);
    }

    void stopAbility() override {
        if (active_) sfx_.stop();
        active_ = false;
        idle_ = 0;
        life_ = 0;
    }

private:
    sf::Sprite item_;
    bool web_;
    Sfx sfx_;
    bool active_ = false;
    int idle_ = 0, life_ = 0;
    Vec itemPos_;
    float itemRadius_ = 0.f;
};

// ---------------------------------------------------------------------------
// Superman and Homelander: an eye-laser that shoots in the direction the ball
// is rolled to, ends at the wall (or at the first enemy it hits).
// ---------------------------------------------------------------------------
class LaserBall : public Ball {
public:
    LaserBall(World& w, const BallSpec& s, int idx, Vec start, bool homelander)
        : Ball(w, s, idx, start), home_(homelander),
          fire_(homelander ? w.assets.fireHome : w.assets.fireSuper),
          sfx_(&w.audio, homelander ? &w.assets.sndLaserHome : &w.assets.sndLaser,
               homelander ? w.cfg.volLaserHome : w.cfg.volLaser, true) {
        const sf::Vector2u ts = fire_.getTexture().getSize();
        const float fw = ts.x / 3.f;                      // the fire picture holds 3 frames side by side
        fire_.setOrigin({fw / 2.f, (float)ts.y});
        if (homelander) fire_.setScale({192.f / ts.x, 128.f / ts.y});
        else fire_.setScale({2.f, 2.f});
        c0_ = sf::Color::Red;
        c1_ = homelander ? sf::Color::Red : sf::Color::Yellow;
    }

    void updateAbility(World& w) override {
        if (!alive()) return;
        const RoundConfig& c = w.cfg;
        const int gap = home_ ? c.gapFramesHome : c.gapFramesSuper;
        const int life = home_ ? c.appearanceFramesHome : c.appearanceFramesSuper;

        if (!active_ && ++idle_ > gap) {
            active_ = true;
            idle_ = 0;
            life_ = 0;
            touching_.assign(w.balls.size(), 0);
            sfx_.play();
        }
        if (!active_) return;
        ++life_;
        if (touching_.size() != w.balls.size()) touching_.assign(w.balls.size(), 0);

        const Vec dir(std::cos(rotation), std::sin(rotation));
        const float wallDist = w.poly.rayDistance(pos, dir);

        // Which enemy does the beam reach first?
        float reach = wallDist;
        Ball* target = nullptr;
        for (Ball* o : w.balls) {
            if (!o->alive() || !o->canBeHitBy(*this)) {
                touching_[o->index] = 0;
                continue;
            }
            const float along = std::clamp((o->pos - pos).dot(dir), 0.f, wallDist);
            const Vec nearest = pos + dir * along;
            const float d2 = (o->pos - nearest).lengthSquared();
            if (d2 > o->radius * o->radius) continue;
            const float entry = std::max(0.f, along - std::sqrt(o->radius * o->radius - d2));
            if (entry < reach) { reach = entry; target = o; }
        }
        end_ = pos + dir * reach;
        dir_ = dir;

        // Damage once when the beam *starts* touching someone; touching again later hurts again.
        for (Ball* o : w.balls) {
            if (o == this) continue;
            const char wasTouching = touching_[o->index];
            const char nowTouching = (o == target) ? 1 : 0;
            if (nowTouching && !wasTouching) o->damage(w, c.damageLaser);
            touching_[o->index] = nowTouching;
        }
        if (life_ > life) stopAbility();
    }

    void drawAbility(sf::RenderTarget& t) override {
        if (!active_) return;
        const float w = laserWidth_;
        const Vec n = dir_.perpendicular();
        auto strip = [&](float width, sf::Color a, sf::Color b) {
            const Vec o = n * (width / 2.f);
            std::array<sf::Vertex, 4> q = {sf::Vertex{pos - o, a}, sf::Vertex{pos + o, a},
                                           sf::Vertex{end_ - o, b}, sf::Vertex{end_ + o, b}};
            t.draw(q.data(), 4, sf::PrimitiveType::TriangleStrip);
        };
        auto fade = [](sf::Color c, std::uint8_t a) { c.a = a; return c; };
        strip(w * 2.6f, fade(c0_, 60), fade(c1_, 60));     // soft glow
        strip(w, c0_, c1_);                                // main beam
        strip(w * 0.35f, sf::Color(255, 255, 255, 230), sf::Color(255, 255, 255, 230));  // hot core

        fireAnim_ += 0.15f;
        const sf::Vector2u ts = fire_.getTexture().getSize();
        const int fw = (int)(ts.x / 3), frame = (int)fireAnim_ % 3;
        fire_.setTextureRect(sf::IntRect({fw * frame, 0}, {fw, (int)ts.y}));
        fire_.setPosition(end_);
        t.draw(fire_);
    }

    void stopAbility() override {
        if (active_) sfx_.stop();
        active_ = false;
        idle_ = 0;
        life_ = 0;
        fireAnim_ = 0.f;
    }

    void setLaserWidth(float w) { laserWidth_ = w; }

private:
    bool home_;
    sf::Sprite fire_;
    Sfx sfx_;
    bool active_ = false;
    int idle_ = 0, life_ = 0;
    Vec end_, dir_{1.f, 0.f};
    float fireAnim_ = 0.f, laserWidth_ = 8.f;
    sf::Color c0_, c1_;
    std::vector<char> touching_;
};

inline std::unique_ptr<Ball> makeBall(World& w, const BallSpec& s, int idx, Vec start) {
    const HeroDef* h = findHero(s.type);
    if (!h) h = &heroDefs()[0];
    switch (h->ability) {
        case Ability::Batarang: return std::make_unique<DropperBall>(w, s, idx, start, w.assets.batarang, false);
        case Ability::Web:      return std::make_unique<DropperBall>(w, s, idx, start, w.assets.web, true);
        case Ability::Laser: {
            auto b = std::make_unique<LaserBall>(w, s, idx, start, std::string(h->key) == "homelander");
            b->setLaserWidth(w.cfg.laserWidth);
            return b;
        }
        default: return std::make_unique<Ball>(w, s, idx, start);
    }
}

// ===========================================================================
// Simulation: one complete round.
// ===========================================================================
enum class Phase { Running, Waiting, Banner, Finished };

struct Outcome {
    std::vector<int> winners;   // ball indices (empty = draw)
    std::string title;          // "WINNER", "WINNERS", "DRAW"
    std::string names;          // "Superman & Homelander"
    std::string subtitle;       // "Last hero standing"
};

class Simulation {
public:
    Simulation(const RoundConfig& config, Assets& assets)
        : cfg_(config), assets_(assets), layout_(computeLayout(cfg_)), poly_(cfg_, layout_),
          bg_(cfg_, assets), world_(cfg_, assets_, audio_, poly_) {
        buildBalls();
        if (!cfg_.music.empty())
            audio_.music.push_back({assets.path(cfg_.music), 0, cfg_.musicVolume});
    }

    // ---- driving the round ----
    void step() {
        if (phase_ == Phase::Finished) return;
        audio_.frame = frame_;
        world_.frame = frame_;

        bg_.update();
        poly_.update();

        for (auto& b : owned_) b->integrate(world_);
        if (cfg_.ballCollision) collideBalls();
        for (auto& b : owned_) {
            b->collideWalls(world_);
            b->limitSpeed();
            b->roll(cfg_);
        }
        if (phase_ == Phase::Running)
            for (auto& b : owned_) b->updateAbility(world_);

        switch (phase_) {
            case Phase::Running: checkWin(); break;
            case Phase::Waiting:
                if (++phaseTimer_ >= cfg_.postDeathIdleFrames) startBanner();
                break;
            case Phase::Banner:
                if (++bannerFrame_ >= cfg_.winnerDisplayFrames) phase_ = Phase::Finished;
                break;
            default: break;
        }
        ++frame_;
    }

    // Skip straight to the end (used by "Stop & save").
    void finishNow() {
        for (auto& b : owned_) b->stopAbility();
        phase_ = Phase::Finished;
    }

    void render(sf::RenderTarget& t) {
        t.clear(sf::Color::Black);
        bg_.draw(t);
        for (auto& b : owned_) b->draw(t);
        poly_.draw(t);
        for (auto& b : owned_) b->drawAbility(t);
        drawHud(t);
        if (phase_ == Phase::Banner || phase_ == Phase::Finished) drawBanner(t);
    }

    // GUI helper: pretend the first hero won and show the banner at animation frame f.
    void previewBanner(int f) {
        if (owned_.empty()) return;
        fillOutcome({0}, "Preview of the winner screen");
        phase_ = Phase::Banner;
        bannerFrame_ = f;
    }

    // ---- information for the GUI ----
    bool finished() const { return phase_ == Phase::Finished; }
    Phase phase() const { return phase_; }
    std::uint64_t frames() const { return frame_; }
    const AudioLog& audio() const { return audio_; }
    const std::vector<std::unique_ptr<Ball>>& balls() const { return owned_; }
    const Outcome& outcome() const { return outcome_; }
    const RoundConfig& config() const { return cfg_; }
    int aliveCount() const {
        int n = 0;
        for (auto& b : owned_) n += b->alive();
        return n;
    }

private:
    // ------------------------------------------------------------------ setup
    void buildBalls() {
        const int n = (int)cfg_.balls.size();
        float biggest = 0.f;
        for (const BallSpec& s : cfg_.balls) biggest = std::max(biggest, s.dim / 2.f);

        // "Auto" start positions: spread on a ring so nobody starts inside somebody else.
        float ring = 0.f;
        if (n > 1) {
            ring = (biggest + 12.f) / std::sin(kPi / (float)n);
            ring = std::min(ring, std::max(0.f, layout_.radius - biggest - 14.f));
        }
        for (int i = 0; i < n; ++i) {
            const BallSpec& s = cfg_.balls[i];
            const float a = -kPi / 2.f + 2.f * kPi * (float)i / (float)std::max(1, n);
            Vec p(layout_.center.x + std::cos(a) * ring, layout_.center.y + std::sin(a) * ring);
            if (s.x >= 0.f) p.x = s.x;
            if (s.y >= 0.f) p.y = s.y;
            owned_.push_back(makeBall(world_, s, i, p));
            world_.balls.push_back(owned_.back().get());
        }
        // Twins get numbers so the health bars and the winner screen are unambiguous.
        for (auto& b : owned_) {
            int same = 0, ordinal = 0;
            for (auto& o : owned_) {
                if (o->hero == b->hero) {
                    ++same;
                    if (o->index <= b->index) ++ordinal;
                }
            }
            if (same > 1) b->label += " " + std::to_string(ordinal);
        }
    }

    // ---------------------------------------------------------------- physics
    void collideBalls() {
        for (size_t i = 0; i < owned_.size(); ++i) {
            for (size_t j = i + 1; j < owned_.size(); ++j) {
                Ball& a = *owned_[i];
                Ball& b = *owned_[j];
                if (!a.alive() || !b.alive()) continue;

                Vec d = a.pos - b.pos;
                float dist = d.length();
                const float minDist = a.radius + b.radius;
                if (dist >= minDist) continue;
                const Vec n = dist > 1e-4f ? d / dist : Vec(1.f, 0.f);
                if (dist < 1e-4f) dist = 0.f;

                // Separate: the lighter ball moves further than the heavy one.
                const float push = minDist - dist, total = a.mass + b.mass;
                a.pos += n * (push * b.mass / total);
                b.pos -= n * (push * a.mass / total);

                // Bounce.
                const float vn = (a.vel - b.vel).dot(n);
                if (vn < 0.f) {
                    const float e = std::max(a.e, b.e);
                    const float j2 = -(1.f + e) * vn / (1.f / a.mass + 1.f / b.mass);
                    a.vel += n * (j2 / a.mass);
                    b.vel -= n * (j2 / b.mass);
                    world_.ballImpact(-vn);
                }

                // Hulk smash (with a cooldown so one touch is not 30 hits).
                if (a.isHulk() && b.canBeHitBy(a) && b.contactCooldown == 0) {
                    b.damage(world_, cfg_.damageHulk);
                    b.contactCooldown = kContactDamageGap;
                }
                if (b.isHulk() && a.canBeHitBy(b) && a.contactCooldown == 0) {
                    a.damage(world_, cfg_.damageHulk);
                    a.contactCooldown = kContactDamageGap;
                }
            }
        }
    }

    // -------------------------------------------------------------- win logic
    void checkWin() {
        const int n = (int)owned_.size();
        const int alive = aliveCount();
        bool done = false;
        std::vector<int> winners;
        std::string sub;

        auto survivors = [&]() {
            std::vector<int> v;
            for (auto& b : owned_)
                if (b->alive()) v.push_back(b->index);
            return v;
        };

        switch (cfg_.winCondition) {
            case WinCondition::AllDie:
                if (alive == 0) { done = true; sub = "Everybody fell"; }
                break;
            case WinCondition::AnyOneDies:
                if (alive < n) { done = true; winners = survivors(); sub = "First blood"; }
                break;
            case WinCondition::OneCertainDies: {
                bool present = false, targetAlive = false;
                for (auto& b : owned_)
                    if (b->hero->key == cfg_.winTarget) { present = true; targetAlive |= b->alive(); }
                if (present && !targetAlive) {
                    done = true;
                    winners = survivors();
                    sub = prettyHero(cfg_.winTarget) + " has fallen";
                }
                break;
            }
            case WinCondition::OnlyOneLives:
                if (alive <= 1) { done = true; winners = survivors(); sub = "Last hero standing"; }
                break;
        }

        // Safety net: never record forever.
        if (!done && cfg_.maxRoundSeconds > 0.f &&
            (float)frame_ >= cfg_.maxRoundSeconds * (float)cfg_.fps) {
            done = true;
            sub = "Time limit reached";
            float best = -1.f;
            for (auto& b : owned_) if (b->alive()) best = std::max(best, b->health);
            for (auto& b : owned_) if (b->alive() && b->health >= best) winners.push_back(b->index);
        }
        if (!done) return;

        fillOutcome(winners, sub);
        for (auto& b : owned_) b->stopAbility();    // lasers and sounds off
        world_.ceasefire = true;                    // the fight is over
        phase_ = Phase::Waiting;
        phaseTimer_ = 0;
        if (cfg_.postDeathIdleFrames <= 0) startBanner();
    }

    void fillOutcome(const std::vector<int>& winners, const std::string& sub) {
        outcome_ = Outcome{};
        outcome_.winners = winners;
        outcome_.subtitle = sub;
        if (winners.empty()) {
            outcome_.title = "DRAW";
            outcome_.names = "Nobody won";
            return;
        }
        outcome_.title = (winners.size() > 1 && cfg_.winnerTitle == "WINNER") ? "WINNERS" : cfg_.winnerTitle;
        for (size_t i = 0; i < winners.size(); ++i) {
            if (i) outcome_.names += " & ";
            outcome_.names += owned_[winners[i]]->label;
        }
    }

    void startBanner() {
        phase_ = Phase::Banner;
        bannerFrame_ = 0;
    }

    // ---------------------------------------------------------------- drawing
    sf::Text makeText(const std::string& s, unsigned size, sf::Color color) const {
        sf::Text t(assets_.font, s, size);
        t.setFillColor(color);
        return t;
    }
    static void centerOrigin(sf::Text& t) {
        const sf::FloatRect b = t.getLocalBounds();
        t.setOrigin(b.position + b.size / 2.f);
    }

    // Health bars: one card per hero. Cards shrink to fit however many heroes there are.
    void drawHud(sf::RenderTarget& t) {
        if (!cfg_.drawHealth) return;
        const sf::FloatRect area = layout_.hud;
        const int n = (int)owned_.size();
        if (n == 0 || area.size.x < 80.f || area.size.y < 80.f) return;

        int cols = 1;
        while (cols < 4 && area.size.y / std::ceil((float)n / cols) < 150.f) ++cols;
        const int rows = (int)std::ceil((float)n / cols);
        const float slotW = area.size.x / cols;
        const float slotH = std::min(290.f, area.size.y / rows);

        for (int i = 0; i < n; ++i) {
            const Ball& b = *owned_[i];
            const int row = i % rows, col = i / rows;
            const float x0 = area.position.x + col * slotW, y0 = area.position.y + row * slotH;
            const float pad = slotH * 0.07f;
            const float fs = std::min(slotH - 2.f * pad, slotW * 0.32f);   // portrait size
            const bool dead = !b.alive();

            sf::RectangleShape card({slotW - pad, slotH - pad});
            card.setPosition({x0, y0});
            card.setFillColor(sf::Color(0, 0, 0, dead ? 80 : 120));
            card.setOutlineColor(sf::Color(255, 255, 255, dead ? 30 : 70));
            card.setOutlineThickness(2.f);
            t.draw(card);

            sf::Sprite face(b.spec.image.empty() ? assets_.face.at(b.hero->key) : *b.picture);
            const sf::Vector2u ts = face.getTexture().getSize();
            face.setScale({fs / ts.x, fs / ts.y});
            face.setPosition({x0 + pad, y0 + (slotH - pad - fs) / 2.f});
            if (dead) face.setColor(sf::Color(110, 110, 110, 200));
            t.draw(face);

            const float tx = x0 + pad * 2.f + fs;
            const float tw = slotW - pad * 3.f - fs;
            const float nameSize = std::clamp(fs * 0.22f, 16.f, 44.f);

            if (assets_.haveFont) {
                sf::Text name = makeText(dead ? b.label + "  -  K.O." : b.label, (unsigned)nameSize,
                                         dead ? sf::Color(170, 170, 170) : sf::Color::White);
                const float nw = name.getLocalBounds().size.x;
                if (nw > tw) name.setScale({tw / nw, tw / nw});     // shrink long names to fit the card
                name.setPosition({tx, y0 + pad});
                t.draw(name);
            }

            // Health pips (or a smooth bar when there are too many to count).
            const int pips = (int)std::ceil(b.maxHealth);
            const float frac = std::clamp(b.health / std::max(1.f, b.maxHealth), 0.f, 1.f);
            const sf::Color barCol = frac > 0.5f ? lerpColor(sf::Color(240, 200, 30), sf::Color(60, 220, 70), (frac - 0.5f) * 2.f)
                                              : lerpColor(sf::Color(230, 40, 40), sf::Color(240, 200, 30), frac * 2.f);
            const float barY = y0 + pad + nameSize * 1.5f;
            const float barH = std::min(80.f, std::max(14.f, (slotH - pad - nameSize * 1.5f - pad * 2.f)));
            if (pips <= 30) {
                const float gap = std::min(4.f, tw / (float)pips * 0.2f);
                const float pw = std::min(40.f, (tw - gap * (pips - 1)) / (float)pips);
                const int filled = (int)std::ceil(b.health - 1e-4f);
                for (int k = 0; k < pips; ++k) {
                    sf::RectangleShape r({pw, barH});
                    r.setPosition({tx + k * (pw + gap), barY});
                    if (k < filled) r.setFillColor(barCol);
                    else { r.setFillColor(sf::Color(0, 0, 0, 90)); r.setOutlineColor(sf::Color(255, 255, 255, 60)); r.setOutlineThickness(1.f); }
                    t.draw(r);
                }
            } else {
                sf::RectangleShape back({tw, barH}), fill({tw * frac, barH});
                back.setPosition({tx, barY}); fill.setPosition({tx, barY});
                back.setFillColor(sf::Color(0, 0, 0, 90)); fill.setFillColor(barCol);
                t.draw(back); t.draw(fill);
            }
        }
    }

    // The winner screen: dark shade, sunburst, hero picture(s), name, confetti.
    void drawBanner(sf::RenderTarget& t) {
        const float W = (float)cfg_.screenWidth, H = (float)cfg_.screenHeight;
        const float tf = (float)bannerFrame_;
        const float fadeIn = std::clamp(tf / 18.f, 0.f, 1.f);

        sf::RectangleShape shade({W, H});
        shade.setFillColor(sf::Color(0, 0, 0, (std::uint8_t)(185 * fadeIn)));
        t.draw(shade);

        const int k = (int)outcome_.winners.size();
        const float cx = W / 2.f, cy = H * 0.47f;
        const float imgSize = k == 0 ? 0.f : std::min({W * 0.46f, H * 0.3f, (W * 0.9f) / (float)k - 30.f});
        const sf::Color gold(255, 214, 70);

        // Pop-in with a little overshoot.
        const float p = std::clamp(tf / 26.f, 0.f, 1.f);
        const float c1 = 1.70158f, c3 = c1 + 1.f;
        const float pop = 1.f + c3 * std::pow(p - 1.f, 3.f) + c1 * std::pow(p - 1.f, 2.f);

        // Sunburst rays turning slowly behind the picture.
        if (k > 0) {
            const int rays = 14;
            for (int i = 0; i < rays; ++i) {
                sf::RectangleShape ray({std::min(W, H) * 0.62f * pop, imgSize * 0.16f});
                ray.setOrigin({0.f, ray.getSize().y / 2.f});
                ray.setPosition({cx, cy});
                ray.setRotation(sf::degrees(360.f / rays * i + tf * 0.35f));
                ray.setFillColor(sf::Color(255, 220, 120, (std::uint8_t)(34 * fadeIn)));
                t.draw(ray);
            }
        }

        // Pictures.
        const float gap = 30.f;
        const float rowW = k * imgSize + (k - 1) * gap;
        for (int i = 0; i < k; ++i) {
            const Ball& b = *owned_[outcome_.winners[i]];
            const float x = cx - rowW / 2.f + imgSize / 2.f + i * (imgSize + gap);
            const float y = cy + std::sin(tf * 0.07f + i) * 7.f;
            const float r = imgSize / 2.f * pop;

            for (int g = 3; g >= 1; --g) {           // soft glow
                sf::CircleShape glow(r * (1.f + 0.07f * g));
                glow.setOrigin({glow.getRadius(), glow.getRadius()});
                glow.setPosition({x, y});
                glow.setFillColor(sf::Color(255, 214, 70, (std::uint8_t)(26 * fadeIn)));
                t.draw(glow);
            }
            sf::CircleShape back(r);
            back.setOrigin({r, r});
            back.setPosition({x, y});
            back.setFillColor(sf::Color(20, 20, 30, 230));
            back.setOutlineColor(gold);
            back.setOutlineThickness(std::max(4.f, imgSize * 0.025f));
            t.draw(back);

            sf::Sprite pic(*b.picture);
            const sf::Vector2u ts = pic.getTexture().getSize();
            pic.setOrigin({ts.x / 2.f, ts.y / 2.f});
            pic.setScale({(r * 2.f) / ts.x, (r * 2.f) / ts.y});
            pic.setPosition({x, y});
            t.draw(pic);
        }

        // Text.
        if (assets_.haveFont) {
            const float maxW = W * 0.92f;
            auto put = [&](const std::string& s, float size, sf::Color col, float y, float outline) {
                sf::Text tx = makeText(s, (unsigned)size, col);
                tx.setOutlineColor(sf::Color(0, 0, 0, 220));
                tx.setOutlineThickness(outline);
                centerOrigin(tx);
                const float w = tx.getLocalBounds().size.x;
                const float sc = (w > maxW ? maxW / w : 1.f) * (0.6f + 0.4f * pop);
                tx.setScale({sc, sc});
                tx.setPosition({cx, y});
                sf::Color c = col;
                c.a = (std::uint8_t)(255 * fadeIn);
                tx.setFillColor(c);
                t.draw(tx);
            };
            const float topY = cy - (k ? imgSize / 2.f : 0.f);
            const float botY = cy + (k ? imgSize / 2.f : 0.f);
            put(outcome_.title, W * 0.085f, gold, topY - W * 0.11f, 4.f);
            put(outcome_.names, W * 0.085f, sf::Color::White, botY + W * 0.10f, 4.f);
            put(outcome_.subtitle, W * 0.038f, sf::Color(220, 220, 235), botY + W * 0.19f, 2.f);
            put(cfg_.name, W * 0.028f, sf::Color(160, 170, 200), H - W * 0.06f, 1.f);
        }

        // Confetti: every piece's position is a formula of the frame number, so no state is needed.
        const sf::Color palette[] = {{255, 90, 90}, {255, 214, 70}, {90, 200, 255}, {120, 255, 140}, {255, 130, 220}};
        for (int i = 0; i < 90; ++i) {
            const float h1 = std::fmod(std::sin(i * 12.9898f) * 43758.5453f, 1.f);
            const float h2 = std::fmod(std::sin(i * 78.233f) * 12543.531f, 1.f);
            const float fx = std::fabs(h1), fy = std::fabs(h2);
            const float speed = 3.f + fy * 5.f;
            const float y = std::fmod(fy * (H + 60.f) + tf * speed, H + 60.f) - 30.f;
            const float x = fx * W + std::sin(tf * 0.05f + i) * 24.f;
            sf::RectangleShape c({W * 0.012f, W * 0.007f});
            c.setOrigin(c.getSize() / 2.f);
            c.setPosition({x, y});
            c.setRotation(sf::degrees(tf * (2.f + fx * 6.f) + i * 20.f));
            sf::Color col = palette[i % 5];
            col.a = (std::uint8_t)(220 * fadeIn);
            c.setFillColor(col);
            t.draw(c);
        }
    }

    // ------------------------------------------------------------------ data
    RoundConfig cfg_;
    Assets& assets_;
    AudioLog audio_;
    Layout layout_;
    Polygon poly_;
    Background bg_;
    World world_;
    std::vector<std::unique_ptr<Ball>> owned_;

    Phase phase_ = Phase::Running;
    std::uint64_t frame_ = 0;
    int phaseTimer_ = 0, bannerFrame_ = 0;
    Outcome outcome_;
};

}  // namespace sim
