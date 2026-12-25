export module DevTools.Viewer.Animator.System:WholeFiles;

import std;

export namespace DevTools::Viewer::Animator::System
{
    // return: The bytes of a file, or nothing when it cannot be read now (another program holds it).
    // note: It reads the disk, so never the render thread.
    auto ReadWhole(const std::filesystem::path& file) -> std::optional<std::string>;

    // Writes a file, with its folder when it is not there. It is written aside and renamed over the one there was, so a crash never leaves half a file.
    // return: Whether it was written.
    // note: It writes the disk, so never the render thread.
    auto WriteWhole(const std::filesystem::path& file, std::string_view text) -> bool;
}