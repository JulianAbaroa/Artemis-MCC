module Animation.Clip.System;

import Common.Json.Type;
import Common.Json.System;
import Common.Math.Type;
import Common.Math.System;
import Common.Text.System;
import Animation.Clip.Type;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Common::Math::Type::Vec3;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::ClipReading;
    using Animation::Clip::Type::ClipTrack;
    using Animation::Clip::Type::TrackCurve;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::QuaternionAbout;
    using Common::Text::System::JsonEscape;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Clip::Type::k_ClipVersion;
    using Common::Math::Type::k_RadiansPerDegree;

    constexpr double k_MaxFps{ 240.0 };
    constexpr double k_MaxDuration{ 3600.0 };
    constexpr double k_SameTime{ 1e-3 };

    // A quaternion shorter than this is a mistake, not a turn.
    constexpr double k_MinNorm{ 1e-3 };

    constexpr std::array<std::pair<std::string_view, TrackCurve>, 3> k_CurveNames{ std::pair{ std::string_view{ "linear" }, TrackCurve::Linear },
        std::pair{ std::string_view{ "smooth" }, TrackCurve::Smooth }, std::pair{ std::string_view{ "cubic" }, TrackCurve::Cubic } };

    constexpr std::array<std::string_view, 10> k_ClipFields{ "version", "name", "description", "skeleton", "loop", "duration", "fps", "curve", "bones", "hips" };
    constexpr std::array<std::string_view, 3> k_TrackFields{ "curve", "keys", "samples" };
    constexpr std::array<std::string_view, 3> k_TurnFields{ "t", "r", "q" };
    constexpr std::array<std::string_view, 2> k_OffsetFields{ "t", "p" };

    // Reads the tree of a clip. Every method gives false when a value is wrong, with the problem set.
    class ClipParser
    {
    public:
        auto Read(const JsonNode& root) -> ClipReading
        {
            if (!this->ReadClip(root)) return ClipReading{ .Problem = std::move(m_Problem) };
            return ClipReading{ .Clip = std::move(m_Clip) };
        }

    private:
        AnimationClip m_Clip{};
        TrackCurve m_Curve{ TrackCurve::Smooth };
        std::string m_Problem{};

        // The number of samples of the first sampled track.
        std::size_t m_Samples{ 0 };

        auto Fail(std::string problem) -> bool
        {
            m_Problem = std::move(problem);
            return false;
        }

        auto CheckFields(const JsonNode& object, std::span<const std::string_view> known, std::string_view where) -> bool
        {
            if (object.Kind != JsonKind::Object) return this->Fail(std::format("{} is not an object", where));
            for (const std::string& name : object.Names)
            {
                if (!std::ranges::contains(known, name)) return this->Fail(std::format("{} has a field that is not known: \"{}\"", where, name));
            }
            return true;
        }

        auto TakeText(const JsonNode& object, std::string_view name, std::string& value) -> bool
        {
            const JsonNode* const item{ FindItem(object, name) };
            if (item == nullptr) return true;
            if (item->Kind != JsonKind::Text) return this->Fail(std::format("\"{}\" is not a text", name));

            value = item->Text;
            return true;
        }

        auto TakeNumber(const JsonNode& object, std::string_view name, double low, double high, double& value) -> bool
        {
            const JsonNode* const item{ FindItem(object, name) };
            if (item == nullptr) return true;
            if (item->Kind != JsonKind::Number || item->Number < low || item->Number > high)
            {
                return this->Fail(std::format("\"{}\" is not a number from {} to {}", name, low, high));
            }

            value = item->Number;
            return true;
        }

        auto TakeCurve(const JsonNode& object, std::string_view where, TrackCurve& value) -> bool
        {
            const JsonNode* const item{ FindItem(object, "curve") };
            if (item == nullptr) return true;

            const auto known{ std::ranges::find(k_CurveNames, item->Text, &std::pair<std::string_view, TrackCurve>::first) };
            if (known == k_CurveNames.end()) return this->Fail(std::format("the curve of {} is not linear, smooth or cubic", where));

            value = known->second;
            return true;
        }

        template <std::size_t N>
        auto TakeValues(const JsonNode& list, std::string_view where, std::array<double, N>& values) -> bool
        {
            if (list.Kind != JsonKind::List || list.Items.size() != N ||
                std::ranges::any_of(list.Items, [](const JsonNode& item) { return item.Kind != JsonKind::Number; }))
            {
                return this->Fail(std::format("{} is not a list of {} numbers", where, N));
            }

            for (std::size_t index{ 0 }; index < N; ++index) values[index] = list.Items[index].Number;
            return N != 4 || this->MakeUnit(values, where);
        }

        auto MakeUnit(std::span<double> values, std::string_view where) -> bool
        {
            double norm{ 0.0 };
            for (const double value : values) norm += value * value;
            norm = std::sqrt(norm);
            if (!std::isfinite(norm) || norm < k_MinNorm) return this->Fail(std::format("{} is a quaternion with no length", where));

            for (double& value : values) value /= norm;
            return true;
        }

        auto ReadClip(const JsonNode& root) -> bool
        {
            // The version goes first: a newer file may have fields this code does not know.
            const JsonNode* const version{ root.Kind == JsonKind::Object ? FindItem(root, "version") : nullptr };
            if (version == nullptr || version->Kind != JsonKind::Number) return this->Fail("a clip needs its \"version\"");
            if (version->Number != k_ClipVersion) return this->Fail(std::format("version {} is not known (this build reads {})", version->Number, k_ClipVersion));

            if (!this->CheckFields(root, k_ClipFields, "the clip") || !this->TakeText(root, "name", m_Clip.Name) ||
                !this->TakeText(root, "description", m_Clip.Description) || !this->TakeText(root, "skeleton", m_Clip.Skeleton) ||
                !this->TakeCurve(root, "the clip", m_Curve) || !this->TakeNumber(root, "fps", 1.0, k_MaxFps, m_Clip.Fps) ||
                !this->TakeNumber(root, "duration", k_SameTime, k_MaxDuration, m_Clip.Duration))
            {
                return false;
            }

            if (const JsonNode* const loop{ FindItem(root, "loop") }; loop != nullptr)
            {
                if (loop->Kind != JsonKind::Bool) return this->Fail("\"loop\" is not true or false");
                m_Clip.IsLooping = loop->IsTrue;
            }

            if (const JsonNode* const bones{ FindItem(root, "bones") }; bones != nullptr)
            {
                if (bones->Kind != JsonKind::Object) return this->Fail("\"bones\" is not an object");
                for (std::size_t bone{ 0 }; bone < bones->Items.size(); ++bone)
                {
                    BoneTrack& track{ m_Clip.Bones.emplace_back(BoneTrack{ .Node = bones->Names[bone] }) };
                    if (!this->ReadTrack(bones->Items[bone], track.Node, track.Turns)) return false;
                }
            }
            if (const JsonNode* const hips{ FindItem(root, "hips") }; hips != nullptr && !this->ReadTrack(*hips, "\"hips\"", m_Clip.Hips)) return false;

            return this->SettleDuration();
        }

        template <std::size_t N>
        auto ReadTrack(const JsonNode& node, const std::string& where, ClipTrack<N>& track) -> bool
        {
            track.Curve = m_Curve;
            if (!this->CheckFields(node, k_TrackFields, where) || !this->TakeCurve(node, where, track.Curve)) return false;

            const JsonNode* const keys{ FindItem(node, "keys") };
            const JsonNode* const samples{ FindItem(node, "samples") };
            const JsonNode* const list{ keys != nullptr ? keys : samples };
            if ((keys != nullptr) == (samples != nullptr) || list->Kind != JsonKind::List || list->Items.empty())
            {
                return this->Fail(std::format("{} needs \"keys\" or \"samples\", one of them, with something in it", where));
            }

            track.IsSampled = samples != nullptr;
            for (std::size_t index{ 0 }; index < list->Items.size(); ++index)
            {
                const std::string place{ std::format("{} {} of {}", track.IsSampled ? "sample" : "key", index + 1, where) };
                std::array<double, N>& value{ track.Values.emplace_back() };
                if (!(track.IsSampled ? this->TakeValues(list->Items[index], place, value) : this->ReadKey(list->Items[index], place, track.Times, value))) return false;
            }
            if (!track.IsSampled) return true;

            if (m_Samples == 0) m_Samples = track.Values.size();
            return m_Samples == track.Values.size() || this->Fail(std::format("{} has {} samples and another track has {}", where, track.Values.size(), m_Samples));
        }

        template <std::size_t N>
        auto ReadKey(const JsonNode& key, const std::string& place, std::vector<double>& times, std::array<double, N>& value) -> bool
        {
            constexpr bool k_IsTurn{ N == 4 };
            if (!this->CheckFields(key, k_IsTurn ? std::span<const std::string_view>{ k_TurnFields } : std::span<const std::string_view>{ k_OffsetFields }, place)) return false;

            const JsonNode* const time{ FindItem(key, "t") };
            if (time == nullptr || time->Kind != JsonKind::Number || time->Number < 0.0) return this->Fail(std::format("{} needs its time \"t\" in seconds", place));
            if (!times.empty() && time->Number <= times.back()) return this->Fail(std::format("{} is not after the one before it", place));
            times.push_back(time->Number);

            const JsonNode* const plain{ FindItem(key, k_IsTurn ? "q" : "p") };
            const JsonNode* const degrees{ k_IsTurn ? FindItem(key, "r") : nullptr };
            if ((plain != nullptr) == (degrees != nullptr)) return this->Fail(std::format("{} needs {}", place, k_IsTurn ? "\"r\" or \"q\", one of them" : "\"p\""));
            if (plain != nullptr) return this->TakeValues(*plain, place, value);

            if constexpr (k_IsTurn)
            {
                std::array<double, 3> angles{};
                if (!this->TakeValues(*degrees, place, angles)) return false;
                value = TurnOfDegrees(angles[0], angles[1], angles[2]);
            }
            return true;
        }

        // The duration comes from the samples when there are any, and every key has to fit in it.
        auto SettleDuration() -> bool
        {
            if (m_Samples > 0)
            {
                if (m_Clip.Fps == 0.0) return this->Fail("a clip with samples needs its \"fps\"");

                const double sampled{ static_cast<double>(m_Clip.IsLooping ? m_Samples : (std::max)(m_Samples - 1, std::size_t{ 1 })) / m_Clip.Fps };
                if (m_Clip.Duration != 0.0 && std::abs(m_Clip.Duration - sampled) > k_SameTime)
                {
                    return this->Fail(std::format("\"duration\" is {} and the samples last {:.3f}", m_Clip.Duration, sampled));
                }
                m_Clip.Duration = sampled;
            }
            else
            {
                m_Clip.Fps = 0.0;
                if (m_Clip.Duration == 0.0) return this->Fail("a clip of keys needs its \"duration\"");
            }

            for (const BoneTrack& bone : m_Clip.Bones)
            {
                if (!this->CheckTimes(bone.Turns.Times, bone.Node)) return false;
            }
            return this->CheckTimes(m_Clip.Hips.Times, "\"hips\"");
        }

        auto CheckTimes(const std::vector<double>& times, std::string_view where) -> bool
        {
            if (times.empty()) return true;
            if (times.back() > m_Clip.Duration) return this->Fail(std::format("{} has a key after the end of the clip", where));

            // The first key is also the end of the loop. A last key there would make it jump.
            return !m_Clip.IsLooping || times.back() < m_Clip.Duration ||
                this->Fail(std::format("{} has a key at the end of the loop: the first key closes it, leave the last one out", where));
        }
    };

    template <std::size_t N>
    auto FormatValue(const std::array<double, N>& value) -> std::string
    {
        std::string text{ "[" };
        for (std::size_t index{ 0 }; index < N; ++index)
        {
            // The rounding takes the sign off a value that rounds to zero.
            const double rounded{ std::round(value[index] * 1e6) / 1e6 };
            text += std::format("{}{}", index == 0 ? "" : ", ", rounded == 0.0 ? 0.0 : rounded);
        }
        return text + "]";
    }

    template <std::size_t N>
    auto FormatTrack(const ClipTrack<N>& track) -> std::string
    {
        const auto curve{ std::ranges::find(k_CurveNames, track.Curve, &std::pair<std::string_view, TrackCurve>::second) };
        std::string text{ std::format("{{ \"curve\": \"{}\", \"{}\": [", curve->first, track.IsSampled ? "samples" : "keys") };
        for (std::size_t index{ 0 }; index < track.Values.size(); ++index)
        {
            text += std::format("{}\n            ", index == 0 ? "" : ",");
            const std::string value{ FormatValue(track.Values[index]) };
            text += track.IsSampled ? value : std::format("{{ \"t\": {}, \"{}\": {} }}", track.Times[index], N == 4 ? "q" : "p", value);
        }
        return text + " ] }";
    }
}

namespace Animation::Clip::System
{
    auto ParseClip(std::string_view text) -> ClipReading
    {
        const JsonReading reading{ ReadJson(text) };
        return reading.Root ? ClipParser{}.Read(*reading.Root) : ClipReading{ .Problem = reading.Problem };
    }

    auto FormatClip(const AnimationClip& clip) -> std::string
    {
        std::string text{ std::format("{{\n    \"version\": {},\n    \"name\": \"{}\",\n", k_ClipVersion, JsonEscape(clip.Name)) };
        if (!clip.Description.empty()) text += std::format("    \"description\": \"{}\",\n", JsonEscape(clip.Description));
        if (!clip.Skeleton.empty()) text += std::format("    \"skeleton\": \"{}\",\n", JsonEscape(clip.Skeleton));
        text += std::format("    \"loop\": {},\n", clip.IsLooping);
        text += clip.Fps > 0.0 ? std::format("    \"fps\": {},\n", clip.Fps) : std::format("    \"duration\": {},\n", clip.Duration);
        if (!clip.Hips.Values.empty()) text += std::format("    \"hips\": {},\n", FormatTrack(clip.Hips));

        text += "    \"bones\": {";
        for (std::size_t bone{ 0 }; bone < clip.Bones.size(); ++bone)
        {
            text += std::format("{}\n        \"{}\": {}", bone == 0 ? "" : ",", JsonEscape(clip.Bones[bone].Node), FormatTrack(clip.Bones[bone].Turns));
        }
        return text + "\n    }\n}\n";
    }

    auto TurnOfDegrees(double x, double y, double z) -> std::array<double, 4>
    {
        const std::array<double, 4> aboutX{ QuaternionAbout(Vec3{ 1.0f, 0.0f, 0.0f }, x * k_RadiansPerDegree) };
        const std::array<double, 4> aboutY{ QuaternionAbout(Vec3{ 0.0f, 1.0f, 0.0f }, y * k_RadiansPerDegree) };
        const std::array<double, 4> aboutZ{ QuaternionAbout(Vec3{ 0.0f, 0.0f, 1.0f }, z * k_RadiansPerDegree) };
        return MultiplyQuaternions(aboutZ, MultiplyQuaternions(aboutY, aboutX));
    }
}