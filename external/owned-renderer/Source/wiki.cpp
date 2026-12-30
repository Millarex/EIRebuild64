#include "wiki.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "../ThirdParty/markdown/imgui_md.h"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <set>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace owned::wiki {
namespace {
using Microsoft::WRL::ComPtr;
using std::filesystem::path;

// The game owns the modal stack. Only the renderer touches ImGui resources.
std::atomic_bool active{}, closing{}, dirty{};
std::mutex state_lock;
path folder, config;
std::string article;
int font_index = 2;
constexpr float scales[] = { .60f, .72f, .85f, 1.f, 1.2f };
using Json = nlohmann::json;
Json contents;
std::set<std::string> pages;
struct Location { std::string file; float scroll = 0; };
Location current;
std::vector<Location> history;
std::string requested;
bool restore = false, missing = false;

bool collect(const Json& nodes, unsigned depth)
{
    if (depth > 12 || !nodes.is_array() || nodes.empty()) return false;
    for (const auto& node : nodes) {
        if (!node.is_object() || node.at("title").get<std::string>().empty() ||
            node.contains("children") == node.contains("file")) return false;
        if (node.contains("children")) {
            if (!collect(node.at("children"), depth + 1)) return false;
        } else {
            const auto file = node.at("file").get<std::string>();
            if (file.size() < 4 || file.substr(file.size()-3) != ".md" ||
                file.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_.") != std::string::npos ||
                !pages.insert(file).second) return false;
        }
    }
    return true;
}

void tree(const Json& nodes)
{
    int id = 0;
    for (const auto& node : nodes) {
        ImGui::PushID(id++);
        const auto& title = node.at("title").get_ref<const std::string&>();
        if (node.contains("children")) {
            ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            if (ImGui::TreeNode(title.c_str())) {
                tree(node.at("children"));
                ImGui::TreePop();
            }
        } else {
            const auto& file = node.at("file").get_ref<const std::string&>();
            if (ImGui::Selectable(title.c_str(), file == current.file)) requested = file;
        }
        ImGui::PopID();
    }
}
const ImVec4 gold(1.f, .82f, .46f, 1.f);
ImFont* regular = nullptr;
ImFont* bold = nullptr;
std::unique_ptr<ImTextureData> texture;
UINT width = 0, height = 0;
constexpr UINT limit = 2048;

bool load_png(const path& file)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> rgba;
    UINT w = 0, h = 0;
    GUID format{};
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetContainerFormat(&format)) || format != GUID_ContainerFormatPng ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) ||
        !w || !h || w > limit || h > limit ||
        FAILED(factory->CreateFormatConverter(&rgba)) ||
        FAILED(rgba->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                nullptr, 0, WICBitmapPaletteTypeCustom)))
        return false;

    // Reuse the registered texture on F5, including when the dimensions change.
    if (!texture) {
        texture = std::make_unique<ImTextureData>();
        texture->Create(ImTextureFormat_RGBA32, limit, limit);
        ImGui::RegisterUserTexture(texture.get());
    }
    if (FAILED(rgba->CopyPixels(nullptr, limit * 4, limit * limit * 4,
                                static_cast<BYTE*>(texture->GetPixels()))))
        return false;
    ImTextureDataQueueUpload(texture.get(), 0, 0, static_cast<int>(w), static_cast<int>(h));
    width = w;
    height = h;
    return true;
}

struct Article final : imgui_md {
    float size;
    explicit Article(float pixels) : size(pixels) {}

    void BLOCK_H(const MD_BLOCK_H_DETAIL* heading, bool enter) override
    {
        if (enter) {
            ImGui::PushStyleColor(ImGuiCol_Text, gold);
            ImGui::PushFont(bold, size * (heading->level == 1 ? 1.6f : 1.23f));
        } else {
            ImGui::NewLine();
            ImGui::PopFont();
            ImGui::PopStyleColor();
        }
    }

    ImFont* get_font() const override { return m_is_strong ? bold : regular; }
    ImVec4 get_color() const override { return m_href.empty() ? imgui_md::get_color() : gold; }
    void open_url() const override { if (!m_is_image) requested = m_href; }

    bool get_image(image_info& image) const override
    {
        if (!width || m_href != "combat-log.png") {
            ImGui::TextColored(gold, "Изображение недоступно");
            return false;
        }
        const float w = std::min(float(width), ImGui::GetContentRegionAvail().x);
        image.texture_id = texture->GetTexRef();
        image.size = { w, w * float(height) / float(width) };
        image.uv0 = { 0, 0 };
        image.uv1 = { float(width) / limit, float(height) / limit };
        return true;
    }
};
}

void open(path directory, path settings)
{
    std::lock_guard<std::mutex> guard(state_lock);
    if (folder != directory) {
        current = {};
        history.clear();
    }
    folder = std::move(directory);
    config = std::move(settings);
    const UINT old = config.empty() ? 0 : GetPrivateProfileIntW(L"wiki", L"size", 0, config.c_str());
    const UINT saved = config.empty() ? 2 : GetPrivateProfileIntW(L"wiki", L"step", old <= 2 ? int(old)+2 : 2, config.c_str());
    font_index = saved < 5 ? int(saved) : 2;
    closing = false;
    dirty = true;
    active = true;
}

void close() { active = false; }
bool visible() noexcept { return active.load(); }
bool wants_close() noexcept { return closing.load(); }
void reload() noexcept { dirty = true; }

void initialize()
{
    wchar_t windows[MAX_PATH]{};
    const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
    auto font = [&](const wchar_t* name) -> ImFont* {
        if (!length || length >= MAX_PATH) return nullptr;
        const path file = path(windows) / L"Fonts" / name;
        if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(file.u8string().c_str(), 20.f);
    };
    regular = font(L"georgia.ttf");
    if (!regular) regular = ImGui::GetIO().FontDefault;
    bold = font(L"georgiab.ttf");
    if (!bold) bold = regular;
}

void shutdown()
{
    if (texture) ImGui::UnregisterUserTexture(texture.get());
    texture.reset();
    regular = bold = nullptr;
    dirty = true;
}

void prepare()
{
    if (!active || !dirty.exchange(false)) return;
    std::lock_guard<std::mutex> guard(state_lock);
    width = height = 0;
    article.clear();
    contents = nullptr;
    pages.clear();
    missing = false;
    if (folder.empty()) return;
    try {
        std::ifstream index(folder / L"index.json", std::ios::binary);
        if (!index) return;
        const auto data = Json::parse(index);
        const auto start = data.at("start").get<std::string>();
        if (!collect(data.at("items"), 0) || !pages.count(start)) return;
        contents = data.at("items");
        if (!pages.count(current.file)) current = {start};
        history.erase(std::remove_if(history.begin(), history.end(),
            [](const Location& entry) { return !pages.count(entry.file); }), history.end());
    } catch (const Json::exception&) { return; }
    restore = true;
    std::ifstream input(folder / current.file, std::ios::binary | std::ios::ate);
    const std::streamoff length = input.tellg();
    if (length <= 0 || length > 1024 * 1024) return;
    article.resize(static_cast<size_t>(length));
    if (!input.seekg(0).read(article.data(), length) ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, article.data(), static_cast<int>(length), nullptr, 0)) {
        article.clear();
        return;
    }
    if (article.find("combat-log.png") == std::string::npos) return;
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) load_png(folder / L"combat-log.png");
    if (SUCCEEDED(hr)) CoUninitialize();
}

void draw()
{
    if (!active) return;
    std::lock_guard<std::mutex> guard(state_lock);
    const auto screen = ImGui::GetIO().DisplaySize;
    if (screen.x < 320 || screen.y < 240) return;
    const float w = std::min(screen.x * .91f, screen.y * 1.68f);
    const float h = screen.y * .92f;
    const float unit = std::clamp(std::min(w / 1450.f, h / 860.f), .62f, 2.f);
    const float base = unit * 26.f / ImGui::GetStyle().FontScaleMain;
    const float size = base * scales[font_index];
    ImGui::SetNextWindowPos({ (screen.x - w) / 2, (screen.y - h) / 2 });
    ImGui::SetNextWindowSize({w, h});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {22 * unit, 14 * unit});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 14 * unit);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(9, 31, 35, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(254, 241, 212, 255));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(179, 144, 82, 255));
    ImGui::PushStyleColor(ImGuiCol_Separator, IM_COL32(157, 125, 68, 255));
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(27, 49, 48, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(117, 89, 41, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(95, 71, 32, 255));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(202, 166, 97, 255));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, gold);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, gold);
    ImGui::PushFont(regular, size);
    if (ImGui::Begin("##Wiki", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, screen, IM_COL32(0, 0, 0, 96));
        ImGui::PushFont(bold, base * 1.55f);
        ImGui::SetCursorPosX((w - ImGui::CalcTextSize("Справочник").x) / 2);
        ImGui::TextColored(gold, "Справочник");
        ImGui::PopFont();
        ImGui::SameLine(w - 338 * unit);
        for (int i = 0; i < 5; ++i) {
            ImGui::PushID(i);
            ImGui::PushFont(regular, base * scales[i]);
            if (i == font_index) ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(115, 86, 38, 255));
            const bool clicked = ImGui::Button("А", {42 * unit, 42 * unit});
            if (i == font_index) ImGui::PopStyleColor();
            if (clicked) {
                font_index = i;
                if (!config.empty()) WritePrivateProfileStringW(L"wiki", L"step", std::to_wstring(i).c_str(), config.c_str());
            }
            ImGui::PopFont();
            ImGui::PopID();
            ImGui::SameLine(0, 8 * unit);
        }
        if (ImGui::Button("×", {42 * unit, 42 * unit})) closing = true;
        ImGui::Separator();
        const float left = w * .245f;
        bool back = false;
        if (ImGui::BeginChild("contents", {left, 0})) {
            ImGui::TextColored(gold, "Оглавление");
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(98, 79, 37, 255));
            tree(contents);
            ImGui::PopStyleColor();
            ImGui::Separator();
            ImGui::BeginDisabled(history.empty());
            back = ImGui::Button("Назад");
            ImGui::EndDisabled();
        }
        ImGui::EndChild();
        ImGui::SameLine();
        const auto start = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(start, {start.x, start.y + ImGui::GetContentRegionAvail().y},
                                            IM_COL32(157, 125, 68, 255));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20 * unit);
        if (ImGui::BeginChild("article", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
            if (restore) {
                ImGui::SetScrollY(current.scroll);
                restore = false;
            } else current.scroll = ImGui::GetScrollY();
            if (missing) ImGui::TextColored(gold, "Страница отсутствует в оглавлении");
            if (contents.is_null())
                ImGui::TextWrapped("Ошибка wiki/index.json. Проверьте оглавление и нажмите F5.");
            else if (article.empty())
                ImGui::TextWrapped("Не удалось прочитать wiki/%s. Нажмите F5.", current.file.c_str());
            else if (Article(size).print(article.data(), article.data() + article.size()) != 0)
                ImGui::TextWrapped("Ошибка разбора статьи.");
        }
        ImGui::EndChild();
        if (back) {
            current = history.back();
            history.pop_back();
            dirty = true;
        } else if (!requested.empty()) {
            missing = !pages.count(requested);
            if (!missing) {
                if (requested != current.file) history.push_back(current);
                current = {requested};
                dirty = true;
            }
            requested.clear();
        }
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleColor(10);
    ImGui::PopStyleVar(4);
}
}
