#pragma once
// ---------------------------------------------------------------------------
// audio.h -- "offline" audio.
//
// The simulation never plays sound through speakers. Instead, every time
// something *would* make a sound we write a note in a logbook ("at frame 120,
// play laser.wav at volume 160"). When the round ends we read the logbook and
// mix all the sounds into one WAV file that gets glued onto the video.
//
// Think of it as a music producer's session notes -- not the live concert.
// ---------------------------------------------------------------------------
#include <SFML/Audio.hpp>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

struct SoundEvent {
    const sf::SoundBuffer* buffer = nullptr;
    std::uint64_t startFrame = 0;
    std::uint64_t endFrame = std::numeric_limits<std::uint64_t>::max();
    float volume = 100.f;   // 100 = original loudness
    bool looping = false;
};

struct MusicEvent {
    std::string file;       // full path
    std::uint64_t startFrame = 0;
    float volume = 40.f;
};

class AudioLog {
public:
    std::uint64_t frame = 0;  // the frame currently being simulated (set by Simulation)
    std::vector<SoundEvent> sounds;
    std::vector<MusicEvent> music;

    size_t addSound(const sf::SoundBuffer* buf, float volume, bool looping) {
        SoundEvent e;
        e.buffer = buf;
        e.startFrame = frame;
        e.volume = volume;
        e.looping = looping;
        sounds.push_back(e);
        return sounds.size() - 1;
    }
    void stopSound(size_t idx) {
        if (idx < sounds.size() && sounds[idx].endFrame == std::numeric_limits<std::uint64_t>::max())
            sounds[idx].endFrame = frame;
    }

    // Mix everything into a 16-bit stereo WAV. Safe to call from another thread
    // as long as nobody modifies this log at the same time (we pass a copy).
    bool mixToWav(const std::string& path, std::uint64_t totalFrames, int fps,
                  unsigned sampleRate = 44100) const {
        if (totalFrames == 0 || fps <= 0) return false;
        const std::uint64_t totalSamples =
            (std::uint64_t)std::llround((double)totalFrames * sampleRate / fps);
        std::vector<float> L(totalSamples, 0.f), R(totalSamples, 0.f);

        for (const MusicEvent& m : music) {
            sf::SoundBuffer buf;
            if (!buf.loadFromFile(m.file)) {
                std::cerr << "audio: could not load music '" << m.file << "'\n";
                continue;
            }
            mixBuffer(L, R, buf, m.startFrame, std::numeric_limits<std::uint64_t>::max(),
                      m.volume, true, fps, sampleRate);
        }
        for (const SoundEvent& s : sounds)
            if (s.buffer)
                mixBuffer(L, R, *s.buffer, s.startFrame, s.endFrame, s.volume, s.looping, fps, sampleRate);

        return writeWav(path, L, R, sampleRate);
    }

private:
    static void mixBuffer(std::vector<float>& L, std::vector<float>& R, const sf::SoundBuffer& buf,
                          std::uint64_t startFrame, std::uint64_t endFrame, float volume,
                          bool looping, int fps, unsigned sampleRate) {
        const std::int16_t* data = buf.getSamples();
        const std::uint64_t count = buf.getSampleCount();
        const unsigned ch = buf.getChannelCount();
        if (!data || count == 0 || ch == 0) return;

        const std::uint64_t srcFrames = count / ch;
        auto toSample = [&](std::uint64_t f) {
            return (std::uint64_t)std::llround((double)f * sampleRate / fps);
        };
        const std::uint64_t first = toSample(startFrame);
        std::uint64_t last = (endFrame == std::numeric_limits<std::uint64_t>::max()) ? L.size()
                                                                                    : toSample(endFrame);
        if (last > L.size()) last = L.size();
        if (first >= last) return;

        const double step = (double)buf.getSampleRate() / (double)sampleRate;  // source samples per output sample
        const float gain = volume / 100.f;

        for (std::uint64_t i = first; i < last; ++i) {
            double pos = (double)(i - first) * step;
            if (looping) pos = std::fmod(pos, (double)srcFrames);
            else if (pos >= (double)(srcFrames - 1)) break;      // sound finished

            const std::uint64_t i0 = (std::uint64_t)pos;
            std::uint64_t i1 = i0 + 1;
            if (i1 >= srcFrames) i1 = looping ? 0 : i0;
            const float frac = (float)(pos - (double)i0);

            auto sample = [&](std::uint64_t frame, unsigned channel) {
                return data[frame * ch + (channel < ch ? channel : 0)] / 32768.f;
            };
            const float l = sample(i0, 0) * (1.f - frac) + sample(i1, 0) * frac;
            const float r = (ch >= 2) ? sample(i0, 1) * (1.f - frac) + sample(i1, 1) * frac : l;
            L[i] += l * gain;
            R[i] += r * gain;
        }
    }

    // Gentle limiter: transparent below 0.8, smoothly squeezes louder peaks
    // instead of the harsh crackle of hard clipping.
    static float softClip(float x) {
        const float a = std::fabs(x);
        if (a <= 0.8f) return x;
        const float s = x < 0 ? -1.f : 1.f;
        return s * (0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f));
    }

    static bool writeWav(const std::string& path, const std::vector<float>& L,
                         const std::vector<float>& R, unsigned sampleRate) {
        std::ofstream f(path, std::ios::binary);
        if (!f) return false;
        const std::uint32_t n = (std::uint32_t)L.size();
        const std::uint16_t channels = 2, bits = 16, fmtPcm = 1;
        const std::uint32_t byteRate = sampleRate * channels * bits / 8;
        const std::uint16_t blockAlign = channels * bits / 8;
        const std::uint32_t dataSize = n * channels * bits / 8;
        const std::uint32_t riffSize = 36 + dataSize, fmtSize = 16;

        f.write("RIFF", 4); f.write((const char*)&riffSize, 4); f.write("WAVE", 4);
        f.write("fmt ", 4); f.write((const char*)&fmtSize, 4);
        f.write((const char*)&fmtPcm, 2); f.write((const char*)&channels, 2);
        f.write((const char*)&sampleRate, 4); f.write((const char*)&byteRate, 4);
        f.write((const char*)&blockAlign, 2); f.write((const char*)&bits, 2);
        f.write("data", 4); f.write((const char*)&dataSize, 4);

        std::vector<std::int16_t> out(n * 2);
        for (std::uint32_t i = 0; i < n; ++i) {
            out[2 * i] = (std::int16_t)(softClip(L[i]) * 32767.f);
            out[2 * i + 1] = (std::int16_t)(softClip(R[i]) * 32767.f);
        }
        f.write((const char*)out.data(), (std::streamsize)(out.size() * sizeof(std::int16_t)));
        return (bool)f;
    }
};

// One "virtual speaker". play()/stop() just write notes into the AudioLog.
// Every hero owns its own Sfx, so Batman stopping his swish never cuts off
// somebody else's sound (the old code shared one sound between everyone).
class Sfx {
public:
    Sfx() = default;
    Sfx(AudioLog* log, const sf::SoundBuffer* buf, float volume, bool loop = false)
        : log_(log), buf_(buf), volume_(volume), loop_(loop) {}

    void play() {
        if (!log_ || !buf_ || !buf_->getSampleCount()) return;
        stop();  // restarting a sound that is still playing cuts the old one
        idx_ = log_->addSound(buf_, volume_, loop_);
        playing_ = true;
    }
    void stop() {
        if (log_ && playing_) log_->stopSound(idx_);
        playing_ = false;
    }

private:
    AudioLog* log_ = nullptr;
    const sf::SoundBuffer* buf_ = nullptr;
    float volume_ = 100.f;
    bool loop_ = false;
    bool playing_ = false;
    size_t idx_ = 0;
};
