module DevTools.Viewer.Animator.System;
import :PoseSource;

import Common.Math.Type;
import Common.Math.System;
import Engine.Base.Memory.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::BodyPart;
    using Animation::Player::Type::NodePose;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;

    using Common::Math::System::Dot;
    using Common::Math::System::Subtract;
    using Animation::Clip::System::FormatClip;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::BlendPoses;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::MakeMask;
    using Animation::Player::System::MakeRestPose;
    using Animation::Player::System::SampleClip;
    using DevTools::Viewer::Animator::Type::k_ClipExtension;
    using DevTools::Viewer::Animator::Type::k_MaxPoseName;
    using DevTools::Viewer::Animator::Type::k_PoseFolder;

    // Nearer than this to the plane of the camera, in world units, a point has no pixel.
    constexpr float k_NearestDepth{ 1e-3f };

    auto Sample(const Rig& rig, const AnimationClip& clip, double seconds) -> NodePose
    {
        return SampleClip(clip, BindClip(clip, rig), rig, ClipTime(clip, seconds, 1.0));
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto PoseOfMoment(const Rig& rig, const AnimationClip* clip, double seconds, const AnimationClip* gesture, double gestureSeconds, bool isWaistUp) -> NodePose
    {
        const NodePose pose{ clip != nullptr ? Sample(rig, *clip, seconds) : MakeRestPose(rig) };
        if (gesture == nullptr) return pose;

        return BlendPoses(rig, pose, Sample(rig, *gesture, gestureSeconds), 1.0f, MakeMask(rig, isWaistUp ? BodyPart::WaistUp : BodyPart::Whole));
    }

    auto PixelOf(const GameCamera& camera, const Vec2& size, const Vec3& point) -> std::optional<Vec2>
    {
        const Vec3 way{ Subtract(point, camera.Position) };
        const float depth{ Dot(way, camera.Forward) };
        if (depth < k_NearestDepth) return std::nullopt;

        const float x{ (Dot(way, camera.Right) * camera.M00 / depth) - camera.M20 };
        const float y{ (Dot(way, camera.Up) * camera.M11 / depth) - camera.M21 };
        return Vec2{ (0.5f + (0.5f * x)) * size.X, (0.5f - (0.5f * y)) * size.Y };
    }

    auto PoseNameOf(std::string_view text) -> std::string
    {
        const auto isPlain{ [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_'; } };
        std::string name{ text.substr(0, k_MaxPoseName) };
        std::ranges::replace_if(name, [&isPlain](char c) { return !isPlain(c); }, '_');

        const std::size_t first{ name.find_first_not_of(' ') };
        return first == std::string::npos ? std::string{} : name.substr(first, name.find_last_not_of(' ') - first + 1);
    }

    auto SavedNameOf(const ClipLibrary& library, std::string_view name) -> std::string
    {
        const auto lower{ [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; } };
        const std::string wanted{ std::format("{}\\{}", k_PoseFolder, name) };
        const auto file{ std::ranges::find_if(library.Files, [&](const ClipFile& entry) { return std::ranges::equal(entry.Name, wanted, {}, lower, lower); }) };
        return file != library.Files.end() ? file->Name.substr(k_PoseFolder.size() + 1) : std::string{};
    }

    auto FirstLoopOf(const ClipLibrary& library) -> std::string
    {
        std::string first{};
        for (const ClipFile& file : library.Files)
        {
            if (!file.Clip || !file.Clip->IsLooping) continue;
            if (!file.Name.starts_with(std::format("{}\\", k_PoseFolder))) return file.Name;
            if (first.empty()) first = file.Name;
        }
        return first;
    }

    auto SavePose(const std::filesystem::path& folder, const AnimationClip& pose) -> std::string
    {
        const std::string name{ PoseNameOf(pose.Name) };
        if (name.empty()) return "the pose needs a name";

        const std::filesystem::path poses{ folder / k_PoseFolder };
        std::error_code error{};
        std::filesystem::create_directories(poses, error);

        // note: Written aside and renamed over the file, so a crash never leaves half a file.
        const std::filesystem::path file{ poses / std::format("{}{}", name, k_ClipExtension) };
        std::filesystem::path temporary{ file };
        temporary += ".tmp";
        std::ofstream stream{ temporary, std::ios::binary | std::ios::trunc };
        stream << FormatClip(pose);
        stream.close();
        if (!error && stream) std::filesystem::rename(temporary, file, error);
        return error || !stream ? "its file could not be written" : std::string{};
    }
}