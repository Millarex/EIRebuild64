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
#include <map>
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
std::string requested;
bool restore = false, missing = false;

std::string resolve(const path& base, const std::string& ref, const std::string& extension)
{
    if (ref.empty() || ref.front() == '/' || ref.find("//") != std::string::npos ||
        ref.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_./") != std::string::npos) return {};
    const auto relative = (base / ref).lexically_normal();
    if (relative.extension() != extension) return {};
    for (const auto& part : relative)
        if (part == ".." || part.empty() || part.native().back() == L'.') return {};
    return relative.generic_string();
}

bool safe_file(const path& relative)
{
    if (GetFileAttributesW(folder.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    path file = folder;
    for (const auto& part : relative) {
        file /= part;
        const DWORD flags = GetFileAttributesW(file.c_str());
        if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    return true;
}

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
            if (file.empty() || resolve({}, file, ".md") != file || !pages.insert(file).second) return false;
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
using Texture = std::unique_ptr<ImTextureData>;
std::map<std::string, Texture> images;
Texture background;
std::atomic_bool refresh_background{true};
std::vector<Texture> retired;
ImTextureData* preview = nullptr;
std::atomic_bool zoomed{};
constexpr UINT limit = 4096;

bool load_png(const path& file, Texture& result)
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

    auto texture = std::make_unique<ImTextureData>();
    texture->Create(ImTextureFormat_RGBA32, int(w), int(h));
    if (FAILED(rgba->CopyPixels(nullptr, w * 4, w * h * 4,
                                static_cast<BYTE*>(texture->GetPixels()))))
        return false;
    ImGui::RegisterUserTexture(texture.get());
    ImTextureDataQueueUpload(texture.get(), 0, 0, static_cast<int>(w), static_cast<int>(h));
    result = std::move(texture);
    return true;
}

// Discover images with the same parser before ImGui starts its frame.
void load_images()
{
    MD_PARSER parser{};
    parser.flags = MD_FLAG_NOHTML | MD_FLAG_STRIKETHROUGH | MD_FLAG_TABLES;
    parser.enter_block = parser.leave_block = [](MD_BLOCKTYPE, void*, void*) { return 0; };
    parser.text = [](MD_TEXTTYPE, const MD_CHAR*, MD_SIZE, void*) { return 0; };
    parser.leave_span = [](MD_SPANTYPE, void*, void*) { return 0; };
    parser.enter_span = [](MD_SPANTYPE type, void* detail, void*) {
        if (type == MD_SPAN_IMG) {
            const auto& src = static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src;
            const auto name = resolve(path(current.file).parent_path(), std::string(src.text, src.size), ".png");
            if (!name.empty()) images.try_emplace(name);
        }
        return 0;
    };
    md_parse(article.data(), MD_SIZE(article.size()), &parser, nullptr);
    for (auto& entry : images)
        if (safe_file(entry.first)) load_png(folder / entry.first, entry.second);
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
    void open_url() const override
    {
        if (m_is_image) {
            const auto it = images.find(resolve(path(current.file).parent_path(), m_href, ".png"));
            if (it != images.end() && it->second) {
                preview = it->second.get();
                zoomed = true;
            }
        } else {
            requested = resolve(path(current.file).parent_path(), m_href, ".md");
            missing = requested.empty();
        }
    }

    int table_id = 0;
    bool table = false;
    void BLOCK_TABLE(const MD_BLOCK_TABLE_DETAIL* d, bool enter) override
    {
        if (enter) {
            ImGui::PushID(table_id++);
            table = d->col_count <= IMGUI_TABLE_MAX_COLUMNS && ImGui::BeginTable("##wiki-table", int(d->col_count),
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame);
        } else {
            if (table) ImGui::EndTable();
            ImGui::PopID();
            ImGui::Spacing();
        }
    }
    void BLOCK_THEAD(bool enter) override
    {
        if (enter) ImGui::PushStyleColor(ImGuiCol_Text, gold);
        else ImGui::PopStyleColor();
    }
    void BLOCK_TBODY(bool) override {}
    void BLOCK_TR(bool enter) override { if (enter && table) ImGui::TableNextRow(); }
    void BLOCK_TD(const MD_BLOCK_TD_DETAIL*, bool enter) override
    {
        if (enter && table) ImGui::TableNextColumn();
        if (!enter) ImGui::NewLine();
    }
    void BLOCK_TH(const MD_BLOCK_TD_DETAIL* d, bool enter) override { BLOCK_TD(d, enter); }

    bool get_image(image_info& image) const override
    {
        const auto it = images.find(resolve(path(current.file).parent_path(), m_href, ".png"));
        if (it == images.end() || !it->second) {
            ImGui::TextColored(gold, "Изображение недоступно");
            return false;
        }
        const auto& texture = it->second;
        const float width = float(texture->Width), height = float(texture->Height);
        const float w = std::min({width, ImGui::GetContentRegionAvail().x,
                                  ImGui::GetIO().DisplaySize.y * .55f * width / height});
        image.texture_id = texture->GetTexRef();
        image.size = { w, w * float(height) / float(width) };
        image.uv0 = { 0, 0 };
        image.uv1 = { 1, 1 };
        return true;
    }
};
}

void open(path directory, path settings)
{
    std::lock_guard<std::mutex> guard(state_lock);
    if (folder != directory) {
        current = {};
    }
    folder = std::move(directory);
    config = std::move(settings);
    const UINT old = config.empty() ? 0 : GetPrivateProfileIntW(L"wiki", L"size", 0, config.c_str());
    const UINT saved = config.empty() ? 2 : GetPrivateProfileIntW(L"wiki", L"step", old <= 2 ? int(old)+2 : 2, config.c_str());
    font_index = saved < 5 ? int(saved) : 2;
    closing = false;
    refresh_background = true;
    dirty = true;
    active = true;
}

void close() { active = false; }
bool visible() noexcept { return active.load(); }
bool wants_close() noexcept { return closing.load(); }
bool dismiss_image() noexcept { return zoomed.exchange(false); }
void reload() noexcept { refresh_background = true; dirty = true; }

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
    if (background) ImGui::UnregisterUserTexture(background.get());
    background.reset();
    refresh_background = true;
    for (auto& entry : images) if (entry.second) ImGui::UnregisterUserTexture(entry.second.get());
    for (auto& texture : retired) ImGui::UnregisterUserTexture(texture.get());
    images.clear();
    retired.clear();
    preview = nullptr;
    zoomed = false;
    regular = bold = nullptr;
    dirty = true;
}

void prepare()
{
    // Keep ownership until the backend acknowledges destruction.
    retired.erase(std::remove_if(retired.begin(), retired.end(), [](const Texture& texture) {
        if (texture->Status != ImTextureStatus_Destroyed) return false;
        ImGui::UnregisterUserTexture(texture.get());
        return true;
    }), retired.end());
    if (!active || !dirty.exchange(false)) return;
    std::lock_guard<std::mutex> guard(state_lock);
    zoomed = false;
    preview = nullptr;
    const bool refresh = refresh_background.exchange(false);
    if (refresh && background) {
        background->WantDestroyNextFrame = true;
        retired.push_back(std::move(background));
    }
    for (auto& entry : images) if (entry.second) {
        entry.second->WantDestroyNextFrame = true;
        retired.push_back(std::move(entry.second));
    }
    images.clear();
    article.clear();
    contents = nullptr;
    pages.clear();
    missing = false;
    if (folder.empty() || !safe_file(L"index.json")) return;
    try {
        std::ifstream index(folder / L"index.json", std::ios::binary);
        if (!index) return;
        const auto data = Json::parse(index);
        const auto start = data.at("start").get<std::string>();
        if (!collect(data.at("items"), 0) || !pages.count(start)) return;
        contents = data.at("items");
        if (!pages.count(current.file) || !safe_file(current.file)) current = {start};
    } catch (const Json::exception&) { return; }
    restore = true;
    if (!safe_file(current.file)) return;
    std::ifstream input(folder / current.file, std::ios::binary | std::ios::ate);
    const std::streamoff length = input.tellg();
    if (length <= 0 || length > 1024 * 1024) return;
    article.resize(static_cast<size_t>(length));
    if (!input.seekg(0).read(article.data(), length) ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, article.data(), static_cast<int>(length), nullptr, 0)) {
        article.clear();
        return;
    }
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) {
        if (refresh && safe_file(L"background.png")) load_png(folder / L"background.png", background);
        load_images();
    }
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
    if (zoomed && preview) {
        const float scale = std::min(screen.x / float(preview->Width), screen.y / float(preview->Height)) * .96f;
        const float x = float(preview->Width) * scale, y = float(preview->Height) * scale;
        auto* draw = ImGui::GetForegroundDrawList();
        draw->AddRectFilled({0, 0}, screen, IM_COL32(0, 0, 0, 215));
        draw->AddImage(preview->GetTexRef(), {(screen.x-x)/2, (screen.y-y)/2}, {(screen.x+x)/2, (screen.y+y)/2});
        if (ImGui::IsMouseReleased(0) || ImGui::IsMouseReleased(1)) zoomed = false;
        return;
    }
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
        if (background) {
            const auto pos = ImGui::GetWindowPos();
            const auto extent = ImGui::GetWindowSize();
            const float ratio = (extent.x / extent.y) * float(background->Height) / float(background->Width);
            const float u = .5f * (1.f - std::min(1.f, ratio));
            const float v = .5f * (1.f - std::min(1.f, 1.f / ratio));
            ImGui::GetWindowDrawList()->AddImage(background->GetTexRef(), pos,
                {pos.x + extent.x, pos.y + extent.y}, {u, v}, {1.f - u, 1.f - v}, IM_COL32(255, 255, 255, 225));
        }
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
        if (ImGui::BeginChild("contents", {left, 0})) {
            ImGui::PushFont(regular, base);
            const float side = 42.f * unit;
            const float buttonX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - side;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.f, (side - ImGui::GetFontSize()) * .5f});
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(gold, "Оглавление");
            ImGui::PopStyleVar();
            ImGui::SameLine(buttonX);
            const bool collapse = ImGui::Button("##collapseAll", {side, side});
            const auto corner = ImGui::GetItemRectMin();
            const ImVec2 center(corner.x + side * .5f, corner.y + side * .5f);
            const auto ink = ImGui::GetColorU32(ImGuiCol_Text);
            for (float dy : {-unit, unit}) {
                const ImVec2 tip(center.x, center.y + 4.f * dy);
                const float y = center.y + 11.f * dy;
                auto* draw = ImGui::GetWindowDrawList();
                draw->AddLine({center.x - 9.f * unit, y}, tip, ink, 2.5f * unit);
                draw->AddLine(tip, {center.x + 9.f * unit, y}, ink, 2.5f * unit);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Свернуть все");
            ImGui::PopFont();
            ImGui::Separator();
            if (ImGui::BeginChild("sections", {0, 0})) {
                if (collapse) {
                    ImGui::GetStateStorage()->Clear();
                    ImGui::SetScrollY(0.f);
                }
                ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(98, 79, 37, 255));
                tree(contents);
                ImGui::PopStyleColor();
            }
            ImGui::EndChild();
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
                ImGui::TextWrapped("Ошибка wiki/index.json. Проверьте оглавление и нажмите F2.");
            else if (article.empty())
                ImGui::TextWrapped("Не удалось прочитать wiki/%s. Нажмите F2.", current.file.c_str());
            else if (Article(size).print(article.data(), article.data() + article.size()) != 0)
                ImGui::TextWrapped("Ошибка разбора статьи.");
        }
        ImGui::EndChild();
        if (!requested.empty()) {
            missing = !pages.count(requested);
            if (!missing) {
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
