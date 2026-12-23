#pragma once
#include "LoadingProgress.h"
#include "VideoPlayer.h"
#include <windows.h>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// The loading picture as a layer of its own above everything the game window
// shows. It has its own thread, decoder and small D3D11 device, therefore it
// keeps moving while the game thread loads and the renderer builds the world.
// Windows draws the layer, the game renderer does not know about it.
//
// All members are called on the game thread.
class LoadingLayer {
public:
    // The picture appears as soon as its first frame is decoded.
    LoadingLayer(HWND window, std::string path, Loading::Kind kind);
    ~LoadingLayer(); // removes the layer at once
    LoadingLayer(const LoadingLayer&) = delete;
    LoadingLayer& operator=(const LoadingLayer&) = delete;

    void Enter(Loading::Stage);
    void Finish(); // the picture fades out by itself, see Over

    struct Report {
        bool over = false;             // the thread has nothing more to show
        const char* failure = nullptr; // the step that failed, the layer is gone
        long code = 0;
        const char* mode = "none";     // living, steps, clip
        unsigned updates = 0;          // changes of the picture on the screen
        double firstMs = 0, longestGapMs = 0;
        Loading::Seen seen = Loading::Seen::Unknown; // a look at the real screen
    };
    Report State() const;
    // First frame of the movie for the renderer's own picture under the layer.
    std::shared_ptr<const Video::Frame> Still() const;

private:
    class Screen;
    class Movie;
    void Run() noexcept;
    void Play();

    const HWND window;
    const std::string path;
    const Loading::Kind kind;
    mutable std::mutex mutex;
    std::condition_variable wake;
    bool stop = false, finish = false;
    Loading::Stage stage = Loading::Stage::Prepare;
    Report report;
    std::shared_ptr<const Video::Frame> still;
    std::thread thread;
};
