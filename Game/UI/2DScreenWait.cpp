#include "StdAfx.h"
#include "2DScreenWait.h"
#include "../Media/LoadingLayer.h"
#include "../Media/MoviePlayback.h"
#include "../World/WorldClient.h"
#include "I3DCursor.h"
#include "../Core/SettingsProfile.h"
#include "../LiveObserver/AgentBackground.h"
#include "../Modding/ModCliTool.h"
#include "../Modding/ModRuntime.h"
#include "../Diagnostics/EngineDiagnostics.h"
#include "../Diagnostics/GameJournal.h"
#include "../GameMain.h"

bool C2DScreenWait::bIgnoreSteps = false;
const char* C2DScreenWait::pszProgressName = "progres.bik";
namespace {
// Created/updated/destroyed only on the host thread, never a render worker.
std::unique_ptr<Video::Movie> progressVideo;
bool videoAttempted = false, updatingVideo = false;
ULONGLONG nextVideoUpdate = 0;

std::unique_ptr<LoadingLayer> layer;
bool layerInvisible = false; // Windows took the layer but did not show it, no use trying again
bool pictureKept = false; // the renderer has its copy of the picture

// One load from the click to the opened screen.
struct Load {
    bool active = false, opened = false;
    unsigned framesWithoutScreen = 0;
    Loading::Kind kind = Loading::Kind::Start;
    Loading::Stage stage = Loading::Stage::Prepare;
    ULONGLONG started = 0, entered = 0, preparing = 0;
    ULONGLONG spent[Loading::kStages] = {};
    Loading::RevealGate gate;
} load;

bool LayerWanted() {
    static const bool wanted = !strstr(GetCommandLineA(), "--old-loading-screen") &&
        SettingsProfile::Dword(L"Settings", L"LoadingLayer", 1) != 0;
    return wanted && !layerInvisible && !AgentBackground::Enabled();
}
bool Closing() {
    MSG quit;
    return PeekMessage(&quit, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE) != FALSE;
}
CString MoviePath() { return theWorld.GetCDPath() + "Movies\\" + C2DScreenWait::pszProgressName; }

void Enter(Loading::Stage stage) {
    if (!load.active || stage <= load.stage) return;
    const auto now = GetTickCount64();
    load.spent[size_t(load.stage)] = now - load.entered;
    load.stage = stage;
    load.entered = now;
    if (layer) layer->Enter(stage);
}
void ReportLayer(const LoadingLayer::Report& state) {
    GameJournal::Event("LOAD", "layer", "result=%s code=%08lx mode=%s first_ms=%.0f updates=%u longest_gap_ms=%.0f visible=%s",
        state.failure ? state.failure : "ok", static_cast<unsigned long>(state.code), state.mode,
        state.firstMs, state.updates, state.longestGapMs,
        state.seen == Loading::Seen::Yes ? "yes" : state.seen == Loading::Seen::No ? "no" : "unknown");
    if (state.seen == Loading::Seen::No) layerInvisible = true;
}
void DropLayer() {
    if (!layer) return;
    const auto state = layer->State();
    layer.reset();
    ReportLayer(state);
}
void StopFormer() {
    progressVideo.reset();
    videoAttempted = false;
    nextVideoUpdate = 0;
}
// True while the layer shows this load or is about to.
bool LayerShows() {
    if (!layer) return false;
    const auto state = layer->State();
    if (!state.failure) return true;
    DropLayer(); // this load goes on with the former display
    return false;
}
// The renderer covers an unfinished world with a copy of the loading picture,
// and holds the world back only if it has one (apply_load_reveal).
void KeepPicture() {
    if (auto still = layer->Still()) pictureKept = Video::SubmitLoadingStill(std::move(still));
}
void Finish(const char* reason) {
    if (!load.active) return;
    Enter(Loading::Stage::Done);
    GameJournal::Event("LOAD", "done", "kind=%s end=%s total_ms=%llu prepare_ms=%llu server_ms=%llu client_ms=%llu "
        "first_frame_ms=%llu reveal_ms=%llu display=%s", Loading::Name(load.kind), reason,
        load.entered - load.started, load.spent[0], load.spent[1], load.spent[2], load.spent[3], load.spent[4],
        LayerShows() ? "layer" : "former");
    load.active = false;
    if (layer) layer->Finish();
}
}

void C2DScreenWait::Begin(Loading::Kind kind) {
    if (load.active || ModCliTool::GeneratingGraph() || bIgnoreSteps || Closing()) return;
    DropLayer(); // still fading out after the previous load
    load = {};
    load.active = true;
    load.kind = kind;
    load.started = load.entered = GetTickCount64();
    pictureKept = false;
    if (!LayerWanted() || !pszProgressName || !*pszProgressName) return;
    try {
        layer = std::make_unique<LoadingLayer>(NGame::hWnd, ModRuntime::MoviePath(MoviePath()), kind);
        theCursor.Show(false);
    } catch (const std::exception& error) {
        EngineDiagnostics::Event("Loading layer failed reason=%s", error.what());
    }
}
void C2DScreenWait::Clear() {
    StopFormer();
    Video::ClearLoadingStill();
    Enter(Loading::Stage::FirstFrame);
    theCursor.Show(true);
}
void C2DScreenWait::ScreenOpened() {
    if (!load.active || load.opened) return;
    load.opened = true;
    Enter(Loading::Stage::FirstFrame);
    theCursor.Show(true);
}
void C2DScreenWait::Presented(bool worldHeld, unsigned long long worldDraws) {
    if (layer && !load.active && layer->State().over) DropLayer();
    if (!load.active) return;
    if (!load.opened) {
        // Nobody opened a screen after the last step, so this was no zone load.
        if (++load.framesWithoutScreen >= 60) Finish("no_screen");
        return;
    }
    Enter(Loading::Stage::Reveal);
    if (load.gate.Presented(worldHeld, worldDraws)) Finish("shown");
}
void C2DScreenWait::PreparingGraphics() {
    if (!load.active) return;
    // Ready pipelines take a moment, only a real wait gives up the picture.
    if (!load.preparing) load.preparing = GetTickCount64();
    else if (GetTickCount64() - load.preparing > 500) Finish("preparing_graphics");
}
void C2DScreenWait::Cancel() {
    const bool loading = load.active;
    Finish("cancelled");
    DropLayer();
    if (!loading) return;
    StopFormer();
    Video::ClearLoadingStill();
    theCursor.Show(true);
}
void C2DScreenWait::Stop() {
    Cancel();
    Clear();
}
void C2DScreenWait::Step(int nNumb) {
    if (ModCliTool::GeneratingGraph() || bIgnoreSteps) return;
    if (Closing()) {
        Stop(); // leave WM_QUIT for the host, join the decoder now
        return;
    }
    // Loads that nobody announced, and the rest of a load after a movie.
    if (!load.active) Begin(nNumb < 8 ? Loading::Kind::Menu : Loading::Kind::Zone);
    load.opened = false;
    load.framesWithoutScreen = 0;
    load.gate = {};
    // Step 0 also stands for reading the databases when the game starts.
    if (nNumb || load.kind != Loading::Kind::Start) Enter(nNumb < 8 ? Loading::Stage::Server : Loading::Stage::Client);
    theCursor.Show(false);
    if (LayerShows()) {
        if (nNumb == 8 || nNumb == 11) KeepPicture();
        if (nNumb < 11 || pictureKept) return;
        // The last step before the world, and the layer still has no picture.
        DropLayer();
    }
    if (!videoAttempted) {
        videoAttempted = true;
        try {
            if (!pszProgressName || !*pszProgressName) return;
            std::unique_ptr<Video::Movie> candidate(new Video::Movie);
            if (!candidate->BeginPlay(MoviePath(), false, false, true)) return;
            progressVideo = std::move(candidate);
        } catch (const std::exception& error) {
            EngineDiagnostics::Event("Loading video failed reason=%s", error.what());
            return;
        }
    }
    Update();
}
void C2DScreenWait::Update() {
    if (!progressVideo || updatingVideo || bIgnoreSteps) return;
    const auto now = GetTickCount64();
    if (now < nextVideoUpdate) return;
    nextVideoUpdate = now + 16;
    updatingVideo = true;
    struct EndUpdate { ~EndUpdate() { updatingVideo = false; } } endUpdate;
    if (Closing()) { Stop(); return; }
    progressVideo->PlayNextFrame(true);
}
