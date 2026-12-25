module DevTools.Viewer.Animator.System;
import :WholeFiles;

import std;

namespace DevTools::Viewer::Animator::System
{
    auto ReadWhole(const std::filesystem::path& file) -> std::optional<std::string>
    {
        std::ifstream stream{ file, std::ios::binary };
        if (!stream) return std::nullopt;

        std::string text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
        return stream.bad() ? std::nullopt : std::optional{ std::move(text) };
    }

    auto WriteWhole(const std::filesystem::path& file, std::string_view text) -> bool
    {
        std::error_code error{};
        std::filesystem::create_directories(file.parent_path(), error);

        std::filesystem::path temporary{ file };
        temporary += ".tmp";
        std::ofstream stream{ temporary, std::ios::binary | std::ios::trunc };
        stream << text;
        stream.close();
        if (!error && stream) std::filesystem::rename(temporary, file, error);
        return !error && stream;
    }
}