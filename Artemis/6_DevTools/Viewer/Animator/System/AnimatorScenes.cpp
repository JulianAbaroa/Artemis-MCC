module DevTools.Viewer.Animator.System;
import :Scenes;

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
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using DevTools::Viewer::Animator::State::AnimatorStore;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::SceneReading;
    using DevTools::Viewer::Animator::Type::StageCastFunction;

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

    // The deepest nesting of the text that is read.
    constexpr std::size_t k_MaxDepth{ 16 };
    constexpr double k_LastTeam{ 7.0 };

    constexpr std::array<std::pair<PoseKind, std::string_view>, 3> k_PoseNames{ std::pair{ PoseKind::None, std::string_view{ "none" } },
        std::pair{ PoseKind::Braids, std::string_view{ "braids" } }, std::pair{ PoseKind::SixSeven, std::string_view{ "sixseven" } } };

    // The numbers of a pose in the file, by name.
    constexpr std::array<std::pair<std::string_view, float GhostPoseOptions::*>, 10> k_PoseNumbers{
        std::pair{ std::string_view{ "handHeight" }, &GhostPoseOptions::HandHeight }, std::pair{ std::string_view{ "handWidth" }, &GhostPoseOptions::HandWidth },
        std::pair{ std::string_view{ "handForward" }, &GhostPoseOptions::HandForward }, std::pair{ std::string_view{ "headTilt" }, &GhostPoseOptions::HeadTiltDegrees },
        std::pair{ std::string_view{ "handRoll" }, &GhostPoseOptions::HandRollDegrees }, std::pair{ std::string_view{ "shoulders" }, &GhostPoseOptions::ClavicleShare },
        std::pair{ std::string_view{ "cycle" }, &GhostPoseOptions::CycleSeconds }, std::pair{ std::string_view{ "amplitude" }, &GhostPoseOptions::Amplitude },
        std::pair{ std::string_view{ "handBend" }, &GhostPoseOptions::HandBendDegrees }, std::pair{ std::string_view{ "handSide" }, &GhostPoseOptions::HandSideDegrees } };

    enum class JsonKind : std::uint8_t
    {
        Null,
        Bool,
        Number,
        Text,
        List,
        Object
    };

    // A value of the text. Names has the name of each item of an object.
    struct JsonNode
    {
        JsonKind Kind{ JsonKind::Null };
        bool IsTrue{ false };
        double Number{ 0.0 };
        std::string Text{};
        std::vector<JsonNode> Items{};
        std::vector<std::string> Names{};
    };

    // Reads one JSON text. Every method gives false when the text is broken there.
    class JsonReader
    {
    public:
        explicit JsonReader(std::string_view text) : m_Text(text) {}

        // return: The value of the whole text, or nothing when it is broken or has something after the value.
        auto Read() -> std::optional<JsonNode>
        {
            JsonNode node{};
            if (!this->ReadNode(node, 0)) return std::nullopt;

            this->SkipSpace();
            return m_At == m_Text.size() ? std::optional{ std::move(node) } : std::nullopt;
        }

    private:
        std::string_view m_Text{};
        std::size_t m_At{ 0 };

        auto SkipSpace() -> void
        {
            while (m_At < m_Text.size() && (m_Text[m_At] == ' ' || m_Text[m_At] == '\t' || m_Text[m_At] == '\r' || m_Text[m_At] == '\n')) ++m_At;
        }

        // Takes a character after any space. return: Whether it was there.
        auto Take(char wanted) -> bool
        {
            this->SkipSpace();
            if (m_At >= m_Text.size() || m_Text[m_At] != wanted) return false;

            ++m_At;
            return true;
        }

        auto TakeWord(std::string_view word) -> bool
        {
            if (!m_Text.substr(m_At).starts_with(word)) return false;

            m_At += word.size();
            return true;
        }

        auto ReadNode(JsonNode& node, std::size_t depth) -> bool
        {
            this->SkipSpace();
            if (m_At >= m_Text.size() || depth > k_MaxDepth) return false;

            switch (m_Text[m_At])
            {
            case '{': return this->ReadItems(node, depth, JsonKind::Object, '}');
            case '[': return this->ReadItems(node, depth, JsonKind::List, ']');
            case '"':
                node.Kind = JsonKind::Text;
                return this->ReadText(node.Text);
            case 'n': return this->TakeWord("null");
            case 't':
                node.Kind = JsonKind::Bool;
                node.IsTrue = true;
                return this->TakeWord("true");
            case 'f':
                node.Kind = JsonKind::Bool;
                return this->TakeWord("false");
            default: return this->ReadNumber(node);
            }
        }

        auto ReadItems(JsonNode& node, std::size_t depth, JsonKind kind, char end) -> bool
        {
            ++m_At;
            node.Kind = kind;
            if (this->Take(end)) return true;

            do
            {
                if (kind == JsonKind::Object)
                {
                    this->SkipSpace();
                    if (m_At >= m_Text.size() || m_Text[m_At] != '"' || !this->ReadText(node.Names.emplace_back()) || !this->Take(':')) return false;
                }
                if (!this->ReadNode(node.Items.emplace_back(), depth + 1)) return false;
            } while (this->Take(','));

            return this->Take(end);
        }

        auto ReadNumber(JsonNode& node) -> bool
        {
            // note: from_chars also takes inf and nan, which are not JSON.
            const char first{ m_Text[m_At] };
            if (first != '-' && (first < '0' || first > '9')) return false;

            const auto [end, error]{ std::from_chars(m_Text.data() + m_At, m_Text.data() + m_Text.size(), node.Number) };
            if (error != std::errc{} || !std::isfinite(node.Number)) return false;

            node.Kind = JsonKind::Number;
            m_At = static_cast<std::size_t>(end - m_Text.data());
            return true;
        }

        // Reads the four digits of a \u escape.
        auto ReadUnit(char32_t& unit) -> bool
        {
            const std::string_view digits{ m_Text.substr(m_At, 4) };
            std::uint32_t value{ 0 };
            const auto [end, error]{ std::from_chars(digits.data(), digits.data() + digits.size(), value, 16) };
            if (digits.size() != 4 || error != std::errc{} || end != digits.data() + digits.size()) return false;

            m_At += digits.size();
            unit = value;
            return true;
        }

        auto ReadText(std::string& text) -> bool
        {
            ++m_At;
            while (m_At < m_Text.size())
            {
                const char c{ m_Text[m_At++] };
                if (c == '"') return true;
                if (c >= 0 && c < ' ') return false;
                if (c != '\\')
                {
                    text += c;
                    continue;
                }

                if (m_At >= m_Text.size()) return false;
                switch (const char escaped{ m_Text[m_At++] })
                {
                case '"':
                case '\\':
                case '/': text += escaped; break;
                case 'b': text += '\b'; break;
                case 'f': text += '\f'; break;
                case 'n': text += '\n'; break;
                case 'r': text += '\r'; break;
                case 't': text += '\t'; break;
                case 'u':
                {
                    std::array<char16_t, 2> units{};
                    char32_t unit{ 0 };
                    if (!this->ReadUnit(unit)) return false;

                    units[0] = static_cast<char16_t>(unit);
                    std::size_t count{ 1 };
                    if (IsHighSurrogate(unit))
                    {
                        if (!this->TakeWord("\\u") || !this->ReadUnit(unit)) return false;
                        units[count++] = static_cast<char16_t>(unit);
                    }
                    text += Common::Text::System::WideToUtf8(std::span{ units.data(), count });
                    break;
                }
                default: return false;
                }
            }

            return false;
        }

        static auto IsHighSurrogate(char32_t unit) -> bool
        {
            return unit >> 10 == 0b110110;
        }
    };

    // return: The item of an object with a name, or null when it is not there.
    auto Find(const JsonNode& object, std::string_view name) -> const JsonNode*
    {
        const auto found{ std::ranges::find(object.Names, name) };
        return found != object.Names.end() ? &object.Items[static_cast<std::size_t>(found - object.Names.begin())] : nullptr;
    }

    // The fields of an object, each one left as it is when it is not there.
    // return: False when it is there and is of another type or out of its range.
    auto TakeText(const JsonNode& object, std::string_view name, std::string& value) -> bool
    {
        const JsonNode* const node{ Find(object, name) };
        if (node == nullptr) return true;
        if (node->Kind != JsonKind::Text) return false;

        value = CleanLookName(node->Text);
        return true;
    }

    auto TakeBool(const JsonNode& object, std::string_view name, bool& isTrue) -> bool
    {
        const JsonNode* const node{ Find(object, name) };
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
        const JsonNode* const node{ Find(object, name) };
        return node == nullptr || ToFloat(*node, value);
    }

    auto TakePosition(const JsonNode& object, Vec3& position) -> bool
    {
        const JsonNode* const node{ Find(object, "position") };
        if (node == nullptr) return true;

        return node->Kind == JsonKind::List && node->Items.size() == 3 && ToFloat(node->Items[0], position.X) && ToFloat(node->Items[1], position.Y) &&
            ToFloat(node->Items[2], position.Z);
    }

    auto TakeTeam(const JsonNode& object, std::uint8_t& team) -> bool
    {
        const JsonNode* const node{ Find(object, "team") };
        if (node == nullptr || node->Kind == JsonKind::Null) return true;
        if (node->Kind != JsonKind::Number || node->Number < 0.0 || node->Number > k_LastTeam || node->Number != std::floor(node->Number)) return false;

        team = static_cast<std::uint8_t>(node->Number);
        return true;
    }

    auto TakePose(const JsonNode& object, GhostPoseOptions& pose) -> bool
    {
        const JsonNode* const node{ Find(object, "pose") };
        if (node == nullptr) return true;
        if (node->Kind != JsonKind::Object) return false;

        std::string kind{ k_PoseNames.front().second };
        if (!TakeText(*node, "kind", kind)) return false;

        const auto named{ std::ranges::find(k_PoseNames, std::string_view{ kind }, [](const auto& entry) { return entry.second; }) };
        if (named == k_PoseNames.end()) return false;

        pose.Kind = named->first;
        return std::ranges::all_of(k_PoseNumbers, [&](const auto& entry) { return TakeFloat(*node, entry.first, pose.*entry.second); });
    }

    auto TakeActor(const JsonNode& node, Actor& actor) -> bool
    {
        return node.Kind == JsonKind::Object && TakeText(node, "name", actor.Name) && TakeText(node, "look", actor.Look) && TakePosition(node, actor.Position) &&
            TakeFloat(node, "yaw", actor.YawDegrees) && TakeTeam(node, actor.Team) && TakeBool(node, "visible", actor.IsVisible) && TakePose(node, actor.Pose);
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
            const std::string team{ actor.Team == k_NoTeam ? std::string{ "null" } : std::format("{}", static_cast<std::uint32_t>(actor.Team)) };
            text += std::format("{}\n    {{ \"name\": \"{}\", \"look\": \"{}\", \"position\": [{}, {}, {}], \"yaw\": {}, \"team\": {}, \"visible\": {}, \"pose\": {} }}",
                isFirst ? "" : ",", JsonEscape(actor.Name), JsonEscape(actor.Look), actor.Position.X, actor.Position.Y, actor.Position.Z, actor.YawDegrees, team,
                actor.IsVisible, FormatPose(actor.Pose));
            isFirst = false;
        }

        return text + "\n  ]\n}\n";
    }

    auto ParseScene(std::string_view text) -> SceneReading
    {
        const std::optional<JsonNode> root{ JsonReader{ text }.Read() };
        if (!root || root->Kind != JsonKind::Object) return Problem("the file is broken (it is not JSON)");

        const JsonNode* const version{ Find(*root, "version") };
        if (version == nullptr || version->Kind != JsonKind::Number) return Problem("the file is not a scene (it has no version)");
        if (version->Number != static_cast<double>(k_SceneVersion)) return Problem("the file is of another version of Artemis");

        Scene scene{};
        if (!TakeText(*root, "name", scene.Name)) return Problem("the name of the scene is not a text");

        const JsonNode* const actors{ Find(*root, "actors") };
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