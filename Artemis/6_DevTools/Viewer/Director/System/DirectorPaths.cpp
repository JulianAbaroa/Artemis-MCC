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
    using DevTools::Viewer::Director::Type::KeyPace;
    using DevTools::Viewer::Director::Type::PathReading;
    using DevTools::Viewer::Director::Type::PathSpace;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotFloat;
    using DevTools::Viewer::Director::Type::ShotKey;
    using DevTools::Viewer::Director::Type::ShotPath;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::StageActor;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Math::Type::k_RadiansPerDegree;
    using DevTools::Viewer::Director::Type::k_MaxFloatDegrees;
    using DevTools::Viewer::Director::Type::k_MaxFloatDistance;
    using DevTools::Viewer::Director::Type::k_MaxFloatSeconds;
    using DevTools::Viewer::Director::Type::k_MaxFovDegrees;
    using DevTools::Viewer::Director::Type::k_MaxKeySeconds;
    using DevTools::Viewer::Director::Type::k_MaxPathDistance;
    using DevTools::Viewer::Director::Type::k_MaxPathFps;
    using DevTools::Viewer::Director::Type::k_MaxPathName;
    using DevTools::Viewer::Director::Type::k_MaxPathSamples;
    using DevTools::Viewer::Director::Type::k_MaxShotKeys;
    using DevTools::Viewer::Director::Type::k_MinFloatSeconds;
    using DevTools::Viewer::Director::Type::k_MinFovDegrees;
    using DevTools::Viewer::Director::Type::k_MinKeyGapSeconds;
    using DevTools::Viewer::Director::Type::k_MinPathFps;
    using DevTools::Viewer::Director::Type::k_NewKeySeconds;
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

    // The numbers of a point that move: x, y, z, yaw, pitch and field of view.
    constexpr std::size_t k_Channels{ 6 };

    struct MovePoint
    {
        double Seconds{ 0.0 };
        std::array<float, k_Channels> Values{};
        KeyPace Pace{ KeyPace::Ease };
    };

    // return: The speed at a point between two slopes that never makes the curve pass a point (Fritsch and Butland): zero where it turns back.
    // param before: The slope and the seconds of the segment before, and of the one after.
    auto EvenSpeed(double before, double beforeSeconds, double after, double afterSeconds) -> double
    {
        if (before * after <= 0.0) return 0.0;

        const double total{ 3.0 * (beforeSeconds + afterSeconds) };
        return total / ((2.0 * afterSeconds + beforeSeconds) / before + (afterSeconds + 2.0 * beforeSeconds) / after);
    }

    // return: The speed of a number at a point.
    auto SpeedAt(std::span<const MovePoint> points, std::size_t index, std::size_t channel) -> double
    {
        if (points[index].Pace == KeyPace::Ease) return 0.0;

        const auto seconds{ [points](std::size_t from) { return points[from + 1].Seconds - points[from].Seconds; } };
        const auto slope{ [points, channel, &seconds](std::size_t from)
        {
            return (static_cast<double>(points[from + 1].Values[channel]) - static_cast<double>(points[from].Values[channel])) / seconds(from);
        } };
        if (index == 0) return slope(0);
        if (index + 1 == points.size()) return slope(index - 1);

        return EvenSpeed(slope(index - 1), seconds(index - 1), slope(index), seconds(index));
    }

    // The sines of a sway: how fast each one is against the slowest and how much of the whole it has. No ratio is a fraction, so it does not repeat in a take.
    struct Sine
    {
        double Rate{ 0.0 };
        double Share{ 0.0 };
    };
    constexpr std::array<Sine, 3> k_Sines{ Sine{ 1.0, 0.55 }, Sine{ 1.618, 0.3 }, Sine{ 2.732, 0.15 } };

    // return: A number from 0 to 1 that only depends on the seed and the index (the mixer of SplitMix64).
    auto PhaseOf(std::uint32_t seed, std::uint32_t index) -> double
    {
        std::uint64_t value{ ((static_cast<std::uint64_t>(seed) << 32) | index) + 0x9E3779B97F4A7C15ull };
        value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
        value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
        value ^= value >> 31;
        return static_cast<double>(value >> 11) / static_cast<double>(1ull << 53);
    }

    // return: The sway of an axis at the second, from -1 to 1.
    auto SwayAt(const ShotFloat& sway, std::uint32_t axis, double seconds) -> float
    {
        double value{ 0.0 };
        for (std::size_t index{ 0 }; index < k_Sines.size(); ++index)
        {
            const double phase{ PhaseOf(sway.Seed, axis * static_cast<std::uint32_t>(k_Sines.size()) + static_cast<std::uint32_t>(index)) };
            value += k_Sines[index].Share * std::sin(2.0 * std::numbers::pi * (seconds * k_Sines[index].Rate / static_cast<double>(sway.Seconds) + phase));
        }
        return static_cast<float>(value);
    }

    auto IsKeyValid(const ShotKey& key) -> bool
    {
        const CameraPose& pose{ key.Pose };
        const auto isPlace{ [](float value) { return std::abs(value) <= k_MaxPathDistance; } };
        return key.Seconds <= k_MaxKeySeconds && isPlace(pose.Eye.X) && isPlace(pose.Eye.Y) && isPlace(pose.Eye.Z) && std::isfinite(pose.Yaw) &&
            std::abs(pose.Pitch) <= (k_MaxPitchDegrees + 0.01f) * k_RadiansPerDegree &&
            (!pose.FovDegrees || (*pose.FovDegrees >= k_MinFovDegrees && *pose.FovDegrees <= k_MaxFovDegrees));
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

    auto KeyPaceName(KeyPace pace) -> std::string_view
    {
        return pace == KeyPace::Flow ? "flow" : "ease";
    }

    auto AreKeysValid(std::span<const ShotKey> keys) -> bool
    {
        if (keys.size() > k_MaxShotKeys) return false;

        // note: The slack is for two seconds with decimals that have no exact number.
        double last{ 0.0 };
        for (const ShotKey& key : keys)
        {
            if (!IsKeyValid(key) || !(key.Seconds - last >= k_MinKeyGapSeconds - 1e-6)) return false;

            last = key.Seconds;
        }
        return true;
    }

    auto SampleKeys(const Shot& shot, double seconds) -> CameraPose
    {
        const CameraPose base{ .Eye = shot.Eye, .Yaw = shot.Yaw, .Pitch = shot.Pitch, .FovDegrees = shot.FovDegrees };
        if (shot.Keys.empty()) return base;

        const auto withFov{ std::ranges::find_if(shot.Keys, [](const ShotKey& key) { return key.Pose.FovDegrees.has_value(); }) };
        const bool hasFov{ base.FovDegrees || withFov != shot.Keys.end() };
        float yaw{ base.Yaw };
        float fov{ base.FovDegrees ? *base.FovDegrees : hasFov ? *withFov->Pose.FovDegrees : 0.0f };

        std::vector<MovePoint> points{};
        points.reserve(shot.Keys.size() + 1);
        points.push_back(MovePoint{ .Values = { base.Eye.X, base.Eye.Y, base.Eye.Z, yaw, base.Pitch, fov }, .Pace = shot.Keys.front().Pace });
        for (const ShotKey& key : shot.Keys)
        {
            yaw = NearestTurn(key.Pose.Yaw, yaw);
            fov = key.Pose.FovDegrees.value_or(fov);
            points.push_back(MovePoint{ .Seconds = key.Seconds, .Values = { key.Pose.Eye.X, key.Pose.Eye.Y, key.Pose.Eye.Z, yaw, key.Pose.Pitch, fov }, .Pace = key.Pace });
        }

        const auto poseOf{ [hasFov](const std::array<float, k_Channels>& values)
        {
            return CameraPose{ .Eye = Vec3{ values[0], values[1], values[2] }, .Yaw = values[3], .Pitch = values[4],
                .FovDegrees = hasFov ? std::optional<float>{ values[5] } : std::nullopt };
        } };
        if (!(seconds > 0.0)) return poseOf(points.front().Values);
        if (seconds >= points.back().Seconds) return poseOf(points.back().Values);

        const std::size_t to{ static_cast<std::size_t>(std::ranges::upper_bound(points, seconds, {}, &MovePoint::Seconds) - points.begin()) };
        const MovePoint& a{ points[to - 1] };
        const MovePoint& b{ points[to] };
        const double length{ b.Seconds - a.Seconds };
        const double at{ (seconds - a.Seconds) / length };

        // The cubic that has the two values and the two speeds (Hermite), as a change over the first value.
        const double toEnd{ at * at * (3.0 - 2.0 * at) };
        const double fromSpeed{ at * (1.0 - at) * (1.0 - at) * length };
        const double toSpeed{ at * at * (at - 1.0) * length };
        std::array<float, k_Channels> values{};
        for (std::size_t channel{ 0 }; channel < k_Channels; ++channel)
        {
            const double change{ static_cast<double>(b.Values[channel]) - static_cast<double>(a.Values[channel]) };
            values[channel] = static_cast<float>(static_cast<double>(a.Values[channel]) + toEnd * change + fromSpeed * SpeedAt(points, to - 1, channel) +
                toSpeed * SpeedAt(points, to, channel));
        }
        return poseOf(values);
    }

    auto PutKey(Shot& shot, std::optional<std::size_t> index, const CameraPose& pose) -> bool
    {
        if (shot.Kind != ShotKind::Fixed || shot.Path || shot.Rail || shot.Chase) return false;

        if (index)
        {
            if (*index >= shot.Keys.size()) return false;

            CameraPose& kept{ shot.Keys[*index].Pose };
            kept = CameraPose{ .Eye = pose.Eye, .Yaw = pose.Yaw, .Pitch = pose.Pitch, .FovDegrees = pose.FovDegrees ? pose.FovDegrees : kept.FovDegrees };
            return true;
        }

        std::vector<ShotKey> keys{ shot.Keys };
        keys.push_back(ShotKey{ .Seconds = (keys.empty() ? 0.0 : keys.back().Seconds) + k_NewKeySeconds, .Pose = pose, .Pace = keys.empty() ? KeyPace::Ease : keys.back().Pace });
        if (!AreKeysValid(keys)) return false;

        shot.Keys = std::move(keys);
        return true;
    }

    auto IsFloatValid(const ShotFloat& sway) -> bool
    {
        return sway.Distance >= 0.0f && sway.Distance <= k_MaxFloatDistance && sway.Degrees >= 0.0f && sway.Degrees <= k_MaxFloatDegrees &&
            sway.Seconds >= k_MinFloatSeconds && sway.Seconds <= k_MaxFloatSeconds;
    }

    auto AddFloat(const CameraPose& pose, const ShotFloat& sway, double seconds) -> CameraPose
    {
        constexpr float k_Straight{ k_MaxPitchDegrees * k_RadiansPerDegree };
        const float turn{ sway.Degrees * k_RadiansPerDegree };

        CameraPose moved{ pose };
        moved.Eye.X += sway.Distance * SwayAt(sway, 0, seconds);
        moved.Eye.Y += sway.Distance * SwayAt(sway, 1, seconds);
        moved.Eye.Z += sway.Distance * SwayAt(sway, 2, seconds);
        moved.Yaw += turn * SwayAt(sway, 3, seconds);
        moved.Pitch = std::clamp(pose.Pitch + turn * SwayAt(sway, 4, seconds), -k_Straight, k_Straight);
        return moved;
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