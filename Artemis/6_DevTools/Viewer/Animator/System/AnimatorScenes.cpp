module DevTools.Viewer.Animator.System;
import :Scenes;

import Common.Json.Type;
import Common.Json.System;
import Common.Math.Type;
import Common.Math.System;
import Common.Text.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using DevTools::Viewer::Animator::State::AnimatorStore;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::SceneReading;
    using DevTools::Viewer::Animator::Type::StageCastFunction;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Math::System::Add;
    using Common::Math::System::Scale;
    using Common::Math::Type::k_DegreesPerRadian;
    using Common::Text::System::JsonEscape;
    using Engine::Render::DrawCapture::System::CleanLookName;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using DevTools::Viewer::Animator::Type::k_FloorLength;
    using DevTools::Viewer::Animator::Type::k_MaxActors;
    using DevTools::Viewer::Animator::Type::k_PlaceLength;
    using DevTools::Viewer::Animator::Type::k_PlaceStepBack;
    using DevTools::Viewer::Animator::Type::k_SceneVersion;
    using DevTools::Viewer::Animator::Type::k_WallStepBack;

    constexpr double k_LastTeam{ 7.0 };

    constexpr std::array<std::pair<PoseKind, std::string_view>, 3> k_PoseNames{ std::pair{ PoseKind::None, std::string_view{ "none" } },
        std::pair{ PoseKind::Braids, std::string_view{ "braids" } }, std::pair{ PoseKind::SixSeven, std::string_view{ "sixseven" } } };

    constexpr std::array<std::pair<ActorMotion, std::string_view>, 2> k_MotionNames{ std::pair{ ActorMotion::Pose, std::string_view{ "pose" } },
        std::pair{ ActorMotion::Clip, std::string_view{ "clip" } } };

    // The numbers of a pose in the file, by name.
    constexpr std::array<std::pair<std::string_view, float GhostPoseOptions::*>, 10> k_PoseNumbers{
        std::pair{ std::string_view{ "handHeight" }, &GhostPoseOptions::HandHeight }, std::pair{ std::string_view{ "handWidth" }, &GhostPoseOptions::HandWidth },
        std::pair{ std::string_view{ "handForward" }, &GhostPoseOptions::HandForward }, std::pair{ std::string_view{ "headTilt" }, &GhostPoseOptions::HeadTiltDegrees },
        std::pair{ std::string_view{ "handRoll" }, &GhostPoseOptions::HandRollDegrees }, std::pair{ std::string_view{ "shoulders" }, &GhostPoseOptions::ClavicleShare },
        std::pair{ std::string_view{ "cycle" }, &GhostPoseOptions::CycleSeconds }, std::pair{ std::string_view{ "amplitude" }, &GhostPoseOptions::Amplitude },
        std::pair{ std::string_view{ "handBend" }, &GhostPoseOptions::HandBendDegrees }, std::pair{ std::string_view{ "handSide" }, &GhostPoseOptions::HandSideDegrees } };

    // The fields of an object, each one left as it is when it is not there.
    // return: False when it is there and is of another type or out of its range.
    auto TakeText(const JsonNode& object, std::string_view name, std::string& value) -> bool
    {
        const JsonNode* const node{ FindItem(object, name) };
        if (node == nullptr) return true;
        if (node->Kind != JsonKind::Text) return false;

        value = CleanLookName(node->Text);
        return true;
    }

    auto TakeBool(const JsonNode& object, std::string_view name, bool& isTrue) -> bool
    {
        const JsonNode* const node{ FindItem(object, name) };
        if (node == nullptr) return true;

        isTrue = node->IsTrue;
        return node->Kind == JsonKind::Bool;
    }

    auto ToFloat(const JsonNode& node, float& value) -> bool
    {
        value = static_cast<float>(node.Number);
        return node.Kind == JsonKind::Number && std::isfinite(value);
    }

    auto TakeFloat(const JsonNode& object, std::string_view name, float& value) -> bool
    {
        const JsonNode* const node{ FindItem(object, name) };
        return node == nullptr || ToFloat(*node, value);
    }

    auto TakePosition(const JsonNode& object, Vec3& position) -> bool
    {
        const JsonNode* const node{ FindItem(object, "position") };
        if (node == nullptr) return true;

        return node->Kind == JsonKind::List && node->Items.size() == 3 && ToFloat(node->Items[0], position.X) && ToFloat(node->Items[1], position.Y) &&
            ToFloat(node->Items[2], position.Z);
    }

    auto TakeTeam(const JsonNode& object, std::uint8_t& team) -> bool
    {
        const JsonNode* const node{ FindItem(object, "team") };
        if (node == nullptr || node->Kind == JsonKind::Null) return true;
        if (node->Kind != JsonKind::Number || node->Number < 0.0 || node->Number > k_LastTeam || node->Number != std::floor(node->Number)) return false;

        team = static_cast<std::uint8_t>(node->Number);
        return true;
    }

    auto TakePose(const JsonNode& object, GhostPoseOptions& pose) -> bool
    {
        const JsonNode* const node{ FindItem(object, "pose") };
        if (node == nullptr) return true;
        if (node->Kind != JsonKind::Object) return false;

        std::string kind{ k_PoseNames.front().second };
        if (!TakeText(*node, "kind", kind)) return false;

        const auto named{ std::ranges::find(k_PoseNames, std::string_view{ kind }, [](const auto& entry) { return entry.second; }) };
        if (named == k_PoseNames.end()) return false;

        pose.Kind = named->first;
        return std::ranges::all_of(k_PoseNumbers, [&](const auto& entry) { return TakeFloat(*node, entry.first, pose.*entry.second); });
    }

    auto TakeMotion(const JsonNode& object, Actor& actor) -> bool
    {
        std::string motion{ k_MotionNames.front().second };
        if (!TakeText(object, "motion", motion)) return false;

        const auto named{ std::ranges::find(k_MotionNames, std::string_view{ motion }, [](const auto& entry) { return entry.second; }) };
        if (named == k_MotionNames.end()) return false;

        actor.Motion = named->first;
        // note: The name of a file, so it is taken as it is.
        const JsonNode* const clip{ FindItem(object, "clip") };
        if (clip != nullptr && clip->Kind != JsonKind::Text) return false;
        if (clip != nullptr) actor.Clip = clip->Text;
        return TakeFloat(object, "speed", actor.ClipSpeed);
    }

    auto TakeActor(const JsonNode& node, Actor& actor) -> bool
    {
        return node.Kind == JsonKind::Object && TakeText(node, "name", actor.Name) && TakeText(node, "look", actor.Look) && TakePosition(node, actor.Position) &&
            TakeFloat(node, "yaw", actor.YawDegrees) && TakeTeam(node, actor.Team) && TakeBool(node, "visible", actor.IsVisible) && TakePose(node, actor.Pose) && TakeMotion(node, actor);
    }

    auto FormatPose(const GhostPoseOptions& pose) -> std::string
    {
        const auto named{ std::ranges::find(k_PoseNames, pose.Kind, [](const auto& entry) { return entry.first; }) };
        std::string text{ std::format("{{ \"kind\": \"{}\"", named != k_PoseNames.end() ? named->second : k_PoseNames.front().second) };
        for (const auto& [name, field] : k_PoseNumbers) text += std::format(", \"{}\": {}", name, pose.*field);
        return text + " }";
    }

    auto Problem(std::string text) -> SceneReading
    {
        return SceneReading{ .Problem = std::move(text) };
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto FormatScene(const Scene& scene) -> std::string
    {
        std::string text{ std::format("{{\n  \"version\": {},\n  \"name\": \"{}\",\n  \"actors\": [", k_SceneVersion, JsonEscape(scene.Name)) };
        bool isFirst{ true };
        for (const Actor& actor : scene.Actors)
        {
            const auto motion{ std::ranges::find(k_MotionNames, actor.Motion, [](const auto& entry) { return entry.first; }) };
            const std::string team{ actor.Team == k_NoTeam ? std::string{ "null" } : std::format("{}", static_cast<std::uint32_t>(actor.Team)) };
            text += std::format("{}\n    {{ \"name\": \"{}\", \"look\": \"{}\", \"position\": [{}, {}, {}], \"yaw\": {}, \"team\": {}, \"visible\": {}, \"pose\": {}, "
                "\"motion\": \"{}\", \"clip\": \"{}\", \"speed\": {} }}",
                isFirst ? "" : ",", JsonEscape(actor.Name), JsonEscape(actor.Look), actor.Position.X, actor.Position.Y, actor.Position.Z, actor.YawDegrees, team,
                actor.IsVisible, FormatPose(actor.Pose), motion != k_MotionNames.end() ? motion->second : k_MotionNames.front().second, JsonEscape(actor.Clip), actor.ClipSpeed);
            isFirst = false;
        }

        return text + "\n  ]\n}\n";
    }

    auto ParseScene(std::string_view text) -> SceneReading
    {
        const JsonReading reading{ ReadJson(text) };
        if (!reading.Root) return Problem(std::format("the file is broken: {}", reading.Problem));

        const JsonNode& root{ *reading.Root };
        if (root.Kind != JsonKind::Object) return Problem("the file is broken (it is not an object)");

        const JsonNode* const version{ FindItem(root, "version") };
        if (version == nullptr || version->Kind != JsonKind::Number) return Problem("the file is not a scene (it has no version)");
        if (version->Number != static_cast<double>(k_SceneVersion)) return Problem("the file is of another version of Artemis");

        Scene scene{};
        if (!TakeText(root, "name", scene.Name)) return Problem("the name of the scene is not a text");

        const JsonNode* const actors{ FindItem(root, "actors") };
        if (actors == nullptr || actors->Kind != JsonKind::List) return Problem("the file has no list of actors");
        if (actors->Items.size() > k_MaxActors) return Problem(std::format("the scene has {} actors, more than {}", actors->Items.size(), k_MaxActors));

        for (const JsonNode& node : actors->Items)
        {
            Actor& actor{ scene.Actors.emplace_back() };
            if (!TakeActor(node, actor) || !AnimatorStore::IsValidActor(actor)) return Problem(std::format("actor {} has a field that does not read", scene.Actors.size()));
        }

        return SceneReading{ .Read = std::move(scene) };
    }

    auto YawToward(const Vec3& position, const Vec3& point) -> std::optional<float>
    {
        const float x{ point.X - position.X };
        const float y{ point.Y - position.Y };
        if (x == 0.0f && y == 0.0f) return std::nullopt;

        return std::atan2(y, x) * k_DegreesPerRadian;
    }

    auto FindFloor(const StageCastFunction& cast, const PlaceRequest& request) -> std::optional<Vec3>
    {
        const std::optional<Vec3> hit{ cast(request.Origin, request.Direction, k_PlaceLength) };
        if (!hit) return std::nullopt;

        const Vec3 down{ 0.0f, 0.0f, -1.0f };
        const Vec3 beside{ Add(*hit, Scale(request.Direction, -k_PlaceStepBack)) };
        const std::optional<Vec3> floor{ cast(beside, down, k_FloorLength) };
        if (floor && beside.Z - floor->Z <= k_WallStepBack) return floor;

        // A wall or a ceiling: the body would be inside it, so it goes in front.
        const std::optional<Vec3> front{ cast(Add(*hit, Scale(request.Direction, -k_WallStepBack)), down, k_FloorLength) };
        return front ? front : floor;
    }
}