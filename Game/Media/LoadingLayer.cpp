#ifndef NOMINMAX
#define NOMINMAX
#endif
// dcomp.h needs D3DMATRIX from the Direct3D 9 headers, the project asks for version 7.
#undef DIRECT3D_VERSION
#define DIRECT3D_VERSION 0x0900
#include "LoadingLayer.h"
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <chrono>
#include <fstream>
#include <functional>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
constexpr float kFadeInSeconds = .2f, kFadeOutSeconds = .25f;
constexpr double kLookAfterSeconds = .35, kLookAgainSeconds = .15;
constexpr unsigned kLooks = 3; // one unlucky look does not take the layer away
constexpr auto kUpdateInterval = std::chrono::milliseconds(10);

double Now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
struct Failure { const char* step; HRESULT code; };
void Check(HRESULT result, const char* step) { if (FAILED(result)) throw Failure{step, result}; }

struct Image { const std::uint8_t* pixels; std::size_t stride; };
using Images = std::function<Image(unsigned frame)>;

// What the screen shows in a part of the window, after Windows has composed it.
bool LookAtScreen(HWND window, const Loading::Placement& place, unsigned width, unsigned height, Loading::Look& look) {
    if (GetForegroundWindow() != window) return false; // something else may lie over it
    POINT corner = {LONG(place.x), LONG(place.y)};
    if (!ClientToScreen(window, &corner)) return false;
    // Four pixels per cell keep the copy small, GDI does the averaging.
    constexpr unsigned kPixels = 4, kWidth = Loading::kLookWidth * kPixels, kHeight = Loading::kLookHeight * kPixels;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = kWidth;
    info.bmiHeader.biHeight = -LONG(kHeight); // the first row is the upper one
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    const HDC screen = GetDC(nullptr);
    if (!screen) return false;
    void* pixels = nullptr;
    const HDC memory = CreateCompatibleDC(screen);
    const HBITMAP bitmap = memory ? CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0) : nullptr;
    bool copied = false;
    if (bitmap) {
        const HGDIOBJ previous = SelectObject(memory, bitmap);
        SetStretchBltMode(memory, HALFTONE);
        SetBrushOrgEx(memory, 0, 0, nullptr);
        copied = StretchBlt(memory, 0, 0, kWidth, kHeight, screen, corner.x, corner.y,
            int(width * place.scale), int(height * place.scale), SRCCOPY) != FALSE;
        GdiFlush();
        if (copied) look = Loading::LookOf(static_cast<const std::uint8_t*>(pixels), kWidth * 4, kWidth, kHeight);
        SelectObject(memory, previous);
        DeleteObject(bitmap);
    }
    if (memory) DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return copied;
}
}

// The visuals: black bars, the picture, the line of text over it.
class LoadingLayer::Screen {
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDCompositionDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> root, bars;
    ComPtr<IDCompositionEffectGroup> opacity;
    ComPtr<IDCompositionSurface> black;
    static constexpr unsigned kBarsSize = 16;

public:
    // Two neighbouring frames, the second lies over the first. Windows blends
    // them, only a frame that was not there yet is uploaded.
    class Track {
        static constexpr unsigned kNothing = ~0u;
        struct Slot { ComPtr<IDCompositionSurface> surface; unsigned frame = kNothing; } slots[2];
        ComPtr<IDCompositionVisual> first, second;
        ComPtr<IDCompositionEffectGroup> amount;
        unsigned width = 0, height = 0;
        int Find(unsigned frame) const { return slots[0].frame == frame ? 0 : slots[1].frame == frame ? 1 : -1; }
        void Upload(Screen& screen, int slot, unsigned frame, const Images& images) {
            const Image image = images(frame);
            slots[slot].frame = kNothing;
            screen.Fill(slots[slot].surface.Get(), width, height, image);
            slots[slot].frame = frame;
        }
    public:
        explicit operator bool() const { return width != 0; }
        void Create(Screen& screen, unsigned w, unsigned h, bool transparent) {
            for (auto& slot : slots)
                Check(screen.device->CreateSurface(w, h, DXGI_FORMAT_B8G8R8A8_UNORM,
                    transparent ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE, &slot.surface), "picture_surface");
            first = screen.AddVisual();
            second = screen.AddVisual();
            Check(screen.device->CreateEffectGroup(&amount), "picture_opacity");
            Check(second->SetEffect(amount.Get()), "picture_opacity");
            width = w; height = h;
        }
        void Show(Screen& screen, Loading::Blend blend, const Images& images) {
            int low = Find(blend.first), high = Find(blend.second);
            if (low < 0) {
                low = high == 0 ? 1 : 0;
                Upload(screen, low, blend.first, images);
                high = Find(blend.second);
            }
            if (high < 0) {
                high = 1 - low;
                Upload(screen, high, blend.second, images);
            }
            Check(first->SetContent(slots[low].surface.Get()), "picture_content");
            Check(second->SetContent(slots[high].surface.Get()), "picture_content");
            Check(amount->SetOpacity(blend.amount), "picture_opacity");
        }
        void Place(float x, float y, float scale) {
            const D2D_MATRIX_3X2_F matrix = {scale, 0, 0, scale, x, y};
            Check(first->SetTransform(matrix), "picture_place");
            Check(second->SetTransform(matrix), "picture_place");
        }
    };
    Track picture, text;

    explicit Screen(HWND window) {
        ComPtr<ID3D11Device> d3d;
        Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &context), "d3d11_device");
        ComPtr<IDXGIDevice> dxgi;
        Check(d3d.As(&dxgi), "dxgi_device");
        (void)dxgi->SetGPUThreadPriority(7); // small uploads go ahead of the world's resources
        Check(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&device)), "composition_device");
        Check(device->CreateTargetForHwnd(window, TRUE, &target), "composition_target");
        Check(device->CreateVisual(&root), "composition_visual");
        Check(device->CreateEffectGroup(&opacity), "composition_opacity");
        Check(root->SetEffect(opacity.Get()), "composition_opacity");
        Check(opacity->SetOpacity(0.f), "composition_opacity");
        bars = AddVisual();
        Check(bars->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR), "composition_visual");
        Check(device->CreateSurface(kBarsSize, kBarsSize, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, &black), "bars_surface");
        const std::vector<std::uint8_t> pixels(kBarsSize * kBarsSize * 4);
        Fill(black.Get(), kBarsSize, kBarsSize, {pixels.data(), kBarsSize * 4});
        Check(bars->SetContent(black.Get()), "bars_surface");
        Check(target->SetRoot(root.Get()), "composition_root");
    }
    ~Screen() {
        if (!target) return;
        (void)target->SetRoot(nullptr);
        (void)device->Commit();
    }
    ComPtr<IDCompositionVisual> AddVisual() {
        ComPtr<IDCompositionVisual> visual;
        Check(device->CreateVisual(&visual), "composition_visual");
        Check(visual->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD), "composition_visual");
        Check(visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR), "composition_visual");
        // FALSE with no reference is "below none of them", that is above all the
        // visuals added before. TRUE puts the new one under the black bars.
        Check(root->AddVisual(visual.Get(), FALSE, nullptr), "composition_visual");
        return visual;
    }
    void Fill(IDCompositionSurface* surface, unsigned width, unsigned height, Image image) {
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        Check(surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset), "surface_begin");
        const D3D11_BOX box = {UINT(offset.x), UINT(offset.y), 0, UINT(offset.x) + width, UINT(offset.y) + height, 1};
        context->UpdateSubresource(texture.Get(), 0, &box, image.pixels, UINT(image.stride), 0);
        texture.Reset();
        Check(surface->EndDraw(), "surface_end");
    }
    void PlaceBars(unsigned width, unsigned height) {
        const D2D_MATRIX_3X2_F matrix = {float(width) / kBarsSize, 0, 0, float(height) / kBarsSize, 0, 0};
        Check(bars->SetTransform(matrix), "bars_place");
    }
    void Present(float value) {
        BOOL valid = FALSE;
        Check(device->CheckDeviceState(&valid), "composition_state");
        if (!valid) throw Failure{"device_lost", DXGI_ERROR_DEVICE_REMOVED};
        Check(opacity->SetOpacity(value), "composition_opacity");
        Check(device->Commit(), "composition_commit");
    }
};

// Which frames are on the screen now.
class LoadingLayer::Movie {
    std::vector<std::uint8_t> bytes;
    Video::Player player;
    std::vector<std::shared_ptr<const Video::Frame>> frames; // a progress movie, all of it
    std::vector<std::vector<std::uint8_t>> lines;            // its line of text, one per frame
    std::shared_ptr<const Video::Frame> shown, next;         // an ordinary video
    Loading::Rect band;
    double started = 0, end = 0;
    unsigned number = 0;
    bool progressMovie = false, complete = false;
    const char* mode = "none";

    void Open() {
        if (!player.OpenFrames(bytes)) throw Failure{"movie_open", E_FAIL};
        const auto info = player.Describe();
        progressMovie = Loading::IsProgressMovie(info.frames);
        // The sound engine belongs to the game thread, such a movie plays the old way.
        if (info.audio && !progressMovie) throw Failure{"movie_with_sound", E_NOTIMPL};
    }
    std::shared_ptr<const Video::Frame> Take() {
        auto frame = player.TakeFrame();
        if (!frame && player.GetState() == Video::State::Failed) throw Failure{"movie_decode", E_FAIL};
        if (frame && shown && (frame->width != shown->width || frame->height != shown->height))
            throw Failure{"movie_size_changed", E_FAIL};
        return frame;
    }
    void Complete(double now) {
        complete = true;
        started = now;
        const auto& first = *frames.front();
        const auto& last = *frames.back();
        band = Loading::TextBand(first.width, first.height);
        mode = "steps";
        if (frames.size() < 2 || !Loading::HasTextBand(Loading::LitText(first.pixels.data(), first.stride, band),
                                                      Loading::LitText(last.pixels.data(), last.stride, band))) return;
        mode = "living";
        for (const auto& frame : frames) {
            std::vector<std::uint8_t> line(std::size_t(band.width) * band.height * 4);
            auto* out = line.data();
            for (unsigned y = 0; y < band.height; ++y) {
                const auto* in = frame->pixels.data() + std::size_t(band.top + y) * frame->stride + std::size_t(band.left) * 4;
                for (unsigned x = 0; x < band.width; ++x, in += 4, out += 4) {
                    const unsigned alpha = Loading::BandAlpha(x, y, band);
                    for (int channel = 0; channel < 3; ++channel) out[channel] = std::uint8_t(in[channel] * alpha / 255);
                    out[3] = std::uint8_t(alpha);
                }
            }
            lines.push_back(std::move(line));
        }
    }
    void DecodeAll(double now) {
        while (auto frame = Take()) {
            if (!shown) shown = frame;
            frames.push_back(std::move(frame));
        }
        // Read the end before a last look into the queue, not after it.
        if (!player.FramesOver()) return;
        if (frames.empty()) throw Failure{"movie_empty", E_FAIL};
        Complete(now);
    }
    void PlayClip(double now) {
        if (!shown) started = now;
        if (!next) next = Take();
        while (next && next->pts <= now - started) {
            shown = std::move(next);
            end = shown->pts + shown->duration;
            ++number;
            next = Take();
        }
        if (!next && shown && player.FramesOver() && now - started >= end) {
            Open();
            started = now;
        }
        mode = "clip";
    }

public:
    explicit Movie(const std::string& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto length = file ? std::streamoff(file.tellg()) : std::streamoff(-1);
        if (length <= 0) throw Failure{"movie_file", E_FAIL};
        bytes.resize(std::size_t(length));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()), length)) throw Failure{"movie_read", E_FAIL};
        Open();
    }
    const char* Mode() const { return mode; }
    std::shared_ptr<const Video::Frame> First() const { return progressMovie && !frames.empty() ? frames.front() : shown; }
    Loading::Rect Band() const { return band; }

    void Advance(double now) {
        if (!progressMovie) PlayClip(now);
        else if (!complete) DecodeAll(now);
    }
    void Draw(Screen& screen, double now, float progress) {
        if (!screen.picture) screen.picture.Create(screen, shown->width, shown->height, false);
        if (!progressMovie) {
            const auto image = [this](unsigned) { return Image{shown->pixels.data(), shown->stride}; };
            screen.picture.Show(screen, {number, number, 0}, image);
            return;
        }
        const auto image = [this](unsigned n) { return Image{frames[n]->pixels.data(), frames[n]->stride}; };
        const unsigned count = unsigned(frames.size());
        const auto byProgress = Loading::At(progress * float(count - 1), count);
        if (!complete) screen.picture.Show(screen, {}, image);
        else if (lines.empty()) screen.picture.Show(screen, byProgress, image);
        else {
            screen.picture.Show(screen, Loading::Sway(now - started, count), image);
            if (!screen.text) screen.text.Create(screen, band.width, band.height, true);
            screen.text.Show(screen, byProgress, [this](unsigned n) { return Image{lines[n].data(), std::size_t(band.width) * 4}; });
        }
    }
};

LoadingLayer::LoadingLayer(HWND owner, std::string file, Loading::Kind loading)
    : window(owner), path(std::move(file)), kind(loading), thread([this] { Run(); }) {}
LoadingLayer::~LoadingLayer() {
    { std::lock_guard<std::mutex> lock(mutex); stop = true; }
    wake.notify_all();
    // The window belongs to this thread. Should Windows ask it something while
    // the layer goes away, answer instead of waiting for each other forever.
    const HANDLE handle = thread.native_handle();
    MSG message;
    while (MsgWaitForMultipleObjects(1, &handle, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
        PeekMessage(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    thread.join();
}
void LoadingLayer::Enter(Loading::Stage next) { std::lock_guard<std::mutex> lock(mutex); stage = (std::max)(stage, next); }
void LoadingLayer::Finish() {
    { std::lock_guard<std::mutex> lock(mutex); finish = true; }
    wake.notify_all();
}
LoadingLayer::Report LoadingLayer::State() const { std::lock_guard<std::mutex> lock(mutex); return report; }
std::shared_ptr<const Video::Frame> LoadingLayer::Still() const { std::lock_guard<std::mutex> lock(mutex); return still; }

void LoadingLayer::Run() noexcept {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    Failure failure{nullptr, S_OK};
    try { Play(); }
    catch (const Failure& error) { failure = error; }
    catch (const std::exception&) { failure = {"exception", E_OUTOFMEMORY}; }
    std::lock_guard<std::mutex> lock(mutex);
    report.over = true;
    report.failure = failure.step;
    report.code = failure.code;
}
void LoadingLayer::Play() {
    const double opened = Now();
    Loading::Progress progress(kind, opened);
    Movie movie(path);
    std::unique_ptr<Screen> screen;
    double appeared = 0, vanishing = 0, last = 0, nextLook = 0;
    unsigned looks = 0;
    Loading::Placement fit;
    unsigned width = 0, height = 0;
    bool textPlaced = false;
    for (;;) {
        const double now = Now();
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (stop || (finish && !appeared)) return;
            if (finish && !vanishing) { vanishing = now; progress.Enter(Loading::Stage::Done, now); }
            else progress.Enter(stage, now);
        }
        if (vanishing && now - vanishing >= kFadeOutSeconds) return;
        movie.Advance(now);
        const float value = progress.Update(now);
        RECT client{};
        if (const auto first = movie.First(); first && GetClientRect(window, &client) && client.right > 0 && client.bottom > 0) {
            if (!screen) screen = std::make_unique<Screen>(window);
            movie.Draw(*screen, now, value);
            const bool text = bool(screen->text);
            if (width != unsigned(client.right) || height != unsigned(client.bottom) || text != textPlaced) {
                width = unsigned(client.right); height = unsigned(client.bottom); textPlaced = text;
                fit = Loading::Fit(first->width, first->height, width, height);
                screen->PlaceBars(width, height);
                screen->picture.Place(fit.x, fit.y, fit.scale);
                const auto band = movie.Band();
                if (text) screen->text.Place(fit.x + band.left * fit.scale, fit.y + band.top * fit.scale, fit.scale);
            }
            if (!appeared) { appeared = now; nextLook = now + kLookAfterSeconds; }
            const float in = (std::min)(1.f, float(now - appeared) / kFadeInSeconds);
            const float out = vanishing ? 1.f - float(now - vanishing) / kFadeOutSeconds : 1.f;
            screen->Present(in * out);

            const double done = Now();
            std::lock_guard<std::mutex> lock(mutex);
            still = first;
            report.mode = movie.Mode();
            if (!report.updates++) report.firstMs = (done - opened) * 1000;
            else report.longestGapMs = (std::max)(report.longestGapMs, (done - last) * 1000);
            last = done;
        }
        if (appeared && !vanishing && looks < kLooks && now >= nextLook) {
            const auto shown = movie.First();
            Loading::Look seen;
            if (LookAtScreen(window, fit, shown->width, shown->height, seen)) {
                const auto result = Loading::Compare(
                    Loading::LookOf(shown->pixels.data(), shown->stride, shown->width, shown->height), seen);
                looks = result == Loading::Seen::No ? looks + 1 : kLooks;
                if (result != Loading::Seen::No || looks == kLooks) {
                    std::lock_guard<std::mutex> lock(mutex);
                    report.seen = result;
                }
                if (result == Loading::Seen::No && looks == kLooks) throw Failure{"picture_not_visible", E_FAIL};
            }
            nextLook = now + kLookAgainSeconds;
        }
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait_for(lock, kUpdateInterval, [&] { return stop || (finish && !vanishing); });
    }
}
