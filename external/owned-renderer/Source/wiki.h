#pragma once

#include <filesystem>

namespace owned::wiki {
void open(std::filesystem::path directory, std::filesystem::path settings);
void close();
bool visible() noexcept;
bool wants_close() noexcept;
bool dismiss_image() noexcept;
void reload() noexcept;

// Renderer thread, with the overlay context current.
void initialize();
void prepare();
void draw();
void shutdown();
}
