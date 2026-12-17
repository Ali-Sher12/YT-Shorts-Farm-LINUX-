#pragma once
// ---------------------------------------------------------------------------
// recorder.h -- turns rendered frames into an .mp4 using ffmpeg.
//
//   1. begin()    starts ffmpeg and gives it a "pipe" (a tube we push pixels into)
//   2. addFrame() pushes one picture into the tube
//   3. finish()   closes the tube, mixes the audio and glues both into the file
//
// Step 3 can take a few seconds, so main.cpp runs it on a worker thread.
// ---------------------------------------------------------------------------
#include <SFML/Graphics.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>

#include "audio.h"

namespace rec {

// Wrap text in single quotes so the shell treats it as ONE harmless word,
// even if it contains spaces or quote characters.
inline std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

// Look for ffmpeg next to the program first ("./bin/ffmpeg"), then in PATH.
inline std::string findFfmpeg() {
    namespace fs = std::filesystem;
    for (const char* p : {"./bin/ffmpeg", "./ffmpeg"}) {
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) return p;
    }
    if (std::system("ffmpeg -version > /dev/null 2>&1") == 0) return "ffmpeg";
    return "";
}

}  // namespace rec

class VideoRecorder {
public:
    VideoRecorder() = default;
    VideoRecorder(const VideoRecorder&) = delete;
    VideoRecorder& operator=(const VideoRecorder&) = delete;
    ~VideoRecorder() { abort(); }

    // outFile = final clip. Temp files are created next to it.
    bool begin(const std::string& ffmpeg, const std::string& outFile, unsigned w, unsigned h,
               int fps, int crf, const std::string& preset, std::string& error) {
        ffmpeg_ = ffmpeg;
        out_ = outFile;
        fps_ = fps;
        tmpVideo_ = outFile + ".video.tmp.mp4";
        tmpAudio_ = outFile + ".audio.tmp.wav";
        const unsigned ew = w + (w & 1u), eh = h + (h & 1u);   // x264 wants even sizes

        std::string cmd = rec::shellQuote(ffmpeg) +
            " -y -hide_banner -loglevel error -f rawvideo -pix_fmt rgba -s " + std::to_string(w) + "x" +
            std::to_string(h) + " -framerate " + std::to_string(fps) + " -i - " +
            "-vf scale=" + std::to_string(ew) + ":" + std::to_string(eh) +
            ":out_color_matrix=bt709:out_range=tv,format=yuv420p "
            "-colorspace bt709 -color_primaries bt709 -color_trc bt709 "
            "-c:v libx264 -preset " + rec::shellQuote(preset) + " -crf " + std::to_string(crf) + " " +
            rec::shellQuote(tmpVideo_);

        pipe_ = popen(cmd.c_str(), "w");
        if (!pipe_) {
            error = "Could not start ffmpeg (" + ffmpeg + ").";
            return false;
        }
        width_ = w;
        height_ = h;
        return true;
    }

    bool active() const { return pipe_ != nullptr; }
    std::uint64_t frames() const { return frames_; }

    // Copy the picture from the graphics card and push it into ffmpeg.
    bool addFrame(const sf::Texture& tex) {
        if (!pipe_) return false;
        sf::Image img = tex.copyToImage();
        const size_t bytes = (size_t)width_ * height_ * 4;
        if (img.getSize().x != width_ || img.getSize().y != height_) return false;
        if (fwrite(img.getPixelsPtr(), 1, bytes, pipe_) != bytes) {
            std::cerr << "recorder: ffmpeg closed the pipe early.\n";
            pclose(pipe_);
            pipe_ = nullptr;
            return false;
        }
        ++frames_;
        return true;
    }

    // Close the video, mix audio, mux. Blocking -- call from a worker thread.
    // Returns true and an empty error on success.
    bool finish(const AudioLog& audio, std::string& error) {
        if (pipe_) {
            pclose(pipe_);   // waits for ffmpeg to finish writing the video
            pipe_ = nullptr;
        }
        if (frames_ == 0) {
            error = "No frames were recorded.";
            cleanup();
            return false;
        }
        bool haveAudio = audio.mixToWav(tmpAudio_, frames_, fps_);
        std::string cmd = rec::shellQuote(ffmpeg_) + " -y -hide_banner -loglevel error -i " +
                          rec::shellQuote(tmpVideo_);
        if (haveAudio) cmd += " -i " + rec::shellQuote(tmpAudio_) + " -c:v copy -c:a aac -b:a 192k -shortest ";
        else cmd += " -c:v copy ";
        cmd += rec::shellQuote(out_);
        int rc = std::system(cmd.c_str());
        cleanup();
        if (rc != 0) {
            error = "ffmpeg failed while writing the final file (code " + std::to_string(rc) + ").";
            return false;
        }
        return true;
    }

    // Throw everything away.
    void abort() {
        if (pipe_) {
            pclose(pipe_);
            pipe_ = nullptr;
        }
        cleanup();
    }

private:
    void cleanup() {
        std::error_code ec;
        if (!tmpVideo_.empty()) std::filesystem::remove(tmpVideo_, ec);
        if (!tmpAudio_.empty()) std::filesystem::remove(tmpAudio_, ec);
    }

    FILE* pipe_ = nullptr;
    std::string ffmpeg_, out_, tmpVideo_, tmpAudio_;
    unsigned width_ = 0, height_ = 0;
    int fps_ = 60;
    std::uint64_t frames_ = 0;
};
