module DevTools.Viewer.Director.System;
import :Paths;
import :Library;

import Common.Json.Type;
import Common.Json.System;
import Common.Math.Type;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Director::Type::CameraPath;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::PathReading;
    using DevTools::Viewer::Director::Type::PathSpace;
    using DevTools::Viewer::Director::Type::ShotPath;
    using DevTools::Viewer::Director::Type::StageActor;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Math::Type::k_RadiansPerDegree;
    using DevTools::Viewer::Director::Type::k_MaxFovDegrees;
    using DevTools::Viewer::Director::Type::k_MaxPathDistance;
    using DevTools::Viewer::Director::Type::k_MaxPathFps;
    using DevTools::Viewer::Director::Type::k_MaxPathName;
    using DevTools::Viewer::Director::Type::k_MaxPathSamples;
    using DevTools::Viewer::Director::Type::k_MinFovDegrees;
    using DevTools::Viewer::Director::Type::k_MinPathFps;
    using DevTools::Viewer::Director::Type::k_PathVersion;

    // The numbers of a sample: x, y, z, yaw and pitch, and with the field of view one more.
    constexpr std::size_t k_PoseNumbers{ 5 };
    constexpr float k_MaxPitchDegrees{ 90.0f };
    constexpr float k_MaxYawDegrees{ 100000.0f };

    auto Broken(std::string problem) -> PathReading
    {
        return PathReading{ .Problem = std::move(problem) };
    }

    // return: The number, or nothing when it is not one or is out of the range.
    auto NumberIn(const JsonNode& node, float low, float high) -> std::optional<float>
    {
        if (node.Kind != JsonKind::Number || !(node.Number >= low && node.Number <= high)) return std::nullopt;

        return static_cast<float>(node.Number);
    }

    // return: The value of a curve that goes from b to c, with a the one before and d the one after (Catmull-Rom).
    auto Curve(float a, float b, float c, float d, float fraction) -> float
    {
        const float square{ fraction * fraction };
        return b + 0.5f * ((c - a) * fraction + (2.0f * a - 5.0f * b + 4.0f * c - d) * square + (3.0f * b - a - 3.0f * c + d) * square * fraction);
    }

    // return: The angle nearest to the other one, whole turns apart from the one given.
    auto NearestTurn(float angle, float to) -> float
    {
        return to + std::remainder(angle - to, 2.0f * std::numbers::pi_v<float>);
    }

    // return: The pose of a row of the file, or nothing when it is not one.
    auto ReadSample(const JsonNode& row, std::size_t numbers) -> std::optional<CameraPose>
    {
        if (row.Kind != JsonKind::List || row.Items.size() != numbers) return std::nullopt;

        const std::optional<float> x{ NumberIn(row.Items[0], -k_MaxPathDistance, k_MaxPathDistance) };
        const std::optional<float> y{ NumberIn(row.Items[1], -k_MaxPathDistance, k_MaxPathDistance) };
        const std::optional<float> z{ NumberIn(row.Items[2], -k_MaxPathDistance, k_MaxPathDistance) };
        const std::optional<float> yaw{ NumberIn(row.Items[3], -k_MaxYawDegrees, k_MaxYawDegrees) };
        const std::optional<float> pitch{ NumberIn(row.Items[4], -k_MaxPitchDegrees, k_MaxPitchDegrees) };
        if (!x || !y || !z || !yaw || !pitch) return std::nullopt;

        CameraPose pose{ .Eye = Vec3{ *x, *y, *z }, .Yaw = *yaw * k_RadiansPerDegree, .Pitch = *pitch * k_RadiansPerDegree };
        if (numbers == k_PoseNumbers) return pose;

        pose.FovDegrees = NumberIn(row.Items[k_PoseNumbers], k_MinFovDegrees, k_MaxFovDegrees);
        return pose.FovDegrees ? std::optional<CameraPose>{ pose } : std::nullopt;
    }
}

namespace DevTools::Viewer::Director::System
{
    auto IsPathName(std::string_view name) -> bool
    {
        if (name.empty() || name.size() > k_MaxPathName || name.front() == '.' || name.back() == '.' || name.front() == ' ' || name.back() == ' ') return false;

        return std::ranges::none_of(name, [](char c) { return static_cast<unsigned char>(c) < 32 || std::string_view{ "<>:\"/\\|?*" }.contains(c); });
    }

    auto IsPathValid(const ShotPath& path) -> bool
    {
        return IsPathName(path.File) && std::isfinite(path.FromSeconds) && path.FromSeconds >= 0.0;
    }

    auto ParseCameraPath(std::string_view text) -> PathReading
    {
        const JsonReading reading{ ReadJson(text) };
        if (!reading.Root) return Broken(reading.Problem);

        const JsonNode& root{ *reading.Root };
        const JsonNode* const version{ FindItem(root, "version") };
        if (version == nullptr || version->Kind != JsonKind::Number || version->Number != k_PathVersion) return Broken("its version is not 1");

        const JsonNode* const fps{ FindItem(root, "fps") };
        const std::optional<float> rate{ fps != nullptr ? NumberIn(*fps, k_MinPathFps, k_MaxPathFps) : std::nullopt };
        if (!rate) return Broken(std::format("its fps is not a number from {} to {}", k_MinPathFps, k_MaxPathFps));

        CameraPath path{ .Fps = *rate };
        const JsonNode* const space{ FindItem(root, "space") };
        if (space == nullptr || space->Kind != JsonKind::Text || (space->Text != "world" && space->Text != "actor")) return Broken("its space is not \"world\" or \"actor\"");
        if (space->Text == "actor") path.Space = PathSpace::Actor;

        if (const JsonNode* const actor{ FindItem(root, "actor") })
        {
            if (actor->Kind != JsonKind::Text) return Broken("its actor is not a name");
            path.Actor = SanitizeName(actor->Text);
        }

        const JsonNode* const samples{ FindItem(root, "samples") };
        if (samples == nullptr || samples->Kind != JsonKind::List || samples->Items.empty()) return Broken("it has no samples");
        if (samples->Items.size() > k_MaxPathSamples) return Broken(std::format("it has {} samples, more than {}", samples->Items.size(), k_MaxPathSamples));

        const std::size_t numbers{ samples->Items.front().Items.size() };
        if (numbers != k_PoseNumbers && numbers != k_PoseNumbers + 1) return Broken("its samples do not have 5 or 6 numbers");

        path.Samples.reserve(samples->Items.size());
        for (const JsonNode& row : samples->Items)
        {
            std::optional<CameraPose> pose{ ReadSample(row, numbers) };
            if (!pose)
            {
                return Broken(std::format("the sample {} is not {} numbers in range (x y z, yaw, pitch from -90 to 90{})", path.Samples.size(), numbers,
                    numbers > k_PoseNumbers ? std::format(", field of view from {} to {}", k_MinFovDegrees, k_MaxFovDegrees) : ""));
            }

            if (!path.Samples.empty()) pose->Yaw = NearestTurn(pose->Yaw, path.Samples.back().Yaw);
            path.Samples.push_back(*pose);
        }

        return PathReading{ .Path = std::move(path) };
    }

    auto PathLength(const CameraPath& path) -> double
    {
        return path.Samples.empty() ? 0.0 : static_cast<double>(path.Samples.size() - 1) / static_cast<double>(path.Fps);
    }

    auto SamplePath(const CameraPath& path, double seconds) -> CameraPose
    {
        const std::size_t last{ path.Samples.size() - 1 };
        const double place{ std::isfinite(seconds) ? seconds * static_cast<double>(path.Fps) : 0.0 };
        if (place <= 0.0) return path.Samples.front();
        if (place >= static_cast<double>(last)) return path.Samples.back();

        const std::size_t index{ static_cast<std::size_t>(place) };
        const float fraction{ static_cast<float>(place - static_cast<double>(index)) };
        const CameraPose& a{ path.Samples[index > 0 ? index - 1 : 0] };
        const CameraPose& b{ path.Samples[index] };
        const CameraPose& c{ path.Samples[index + 1] };
        const CameraPose& d{ path.Samples[(std::min)(index + 2, last)] };

        CameraPose pose{ .Eye = Vec3{ Curve(a.Eye.X, b.Eye.X, c.Eye.X, d.Eye.X, fraction), Curve(a.Eye.Y, b.Eye.Y, c.Eye.Y, d.Eye.Y, fraction),
                             Curve(a.Eye.Z, b.Eye.Z, c.Eye.Z, d.Eye.Z, fraction) },
            .Yaw = Curve(a.Yaw, b.Yaw, c.Yaw, d.Yaw, fraction), .Pitch = Curve(a.Pitch, b.Pitch, c.Pitch, d.Pitch, fraction) };
        if (b.FovDegrees && c.FovDegrees)
        {
            pose.FovDegrees = std::clamp(Curve(a.FovDegrees.value_or(*b.FovDegrees), *b.FovDegrees, *c.FovDegrees, d.FovDegrees.value_or(*c.FovDegrees), fraction),
                k_MinFovDegrees, k_MaxFovDegrees);
        }
        return pose;
    }

    auto PlaceAtActor(const CameraPose& pose, const StageActor& actor) -> CameraPose
    {
        const float yaw{ actor.YawDegrees * k_RadiansPerDegree };
        const float cosine{ std::cos(yaw) };
        const float sine{ std::sin(yaw) };

        CameraPose placed{ pose };
        placed.Eye = Vec3{ actor.Position.X + pose.Eye.X * cosine - pose.Eye.Y * sine, actor.Position.Y + pose.Eye.X * sine + pose.Eye.Y * cosine,
            actor.Position.Z + pose.Eye.Z };
        placed.Yaw = pose.Yaw + yaw;
        return placed;
    }

    auto FindStageActor(std::span<const StageActor> actors, std::string_view name) -> const StageActor*
    {
        const auto found{ std::ranges::find(actors, name, &StageActor::Name) };
        return found != actors.end() ? &*found : nullptr;
    }
}