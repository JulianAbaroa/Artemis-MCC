module Animation.Bvh.System;

import Common.Math.Type;
import Common.Math.System;
import Animation.Bvh.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Bvh::Type::BvhChannel;
    using Animation::Bvh::Type::BvhJoint;
    using Animation::Bvh::Type::BvhMotion;
    using Animation::Bvh::Type::BvhPose;
    using Animation::Bvh::Type::BvhReading;

    using Common::Math::System::Add;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::Turn;
    using Common::Math::Type::k_RadiansPerDegree;

    constexpr std::size_t k_MaxJoints{ 512 };
    constexpr std::size_t k_MaxChannels{ 6 };

    // Values of a whole file: an hour of 100 joints at 30 Hz is 32 million.
    constexpr std::size_t k_MaxValues{ 64'000'000 };

    constexpr std::array<std::pair<std::string_view, BvhChannel>, 6> k_ChannelNames{
        std::pair{ std::string_view{ "xposition" }, BvhChannel::XPosition }, std::pair{ std::string_view{ "yposition" }, BvhChannel::YPosition },
        std::pair{ std::string_view{ "zposition" }, BvhChannel::ZPosition }, std::pair{ std::string_view{ "xrotation" }, BvhChannel::XRotation },
        std::pair{ std::string_view{ "yrotation" }, BvhChannel::YRotation }, std::pair{ std::string_view{ "zrotation" }, BvhChannel::ZRotation } };

    auto Lower(std::string_view word) -> std::string
    {
        std::string lower{ word };
        for (char& c : lower)
        {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return lower;
    }

    // Reads the words of the file, whatever the lines they are in. Every method gives false when the file is broken there, with the problem set.
    class BvhParser
    {
    public:
        explicit BvhParser(std::string_view text) : m_Text(text) {}

        auto Read() -> BvhReading
        {
            if (this->ReadHierarchy() && this->ReadMotion()) return BvhReading{ .Motion = std::move(m_Motion) };
            return BvhReading{ .Problem = std::format("line {}: {}", m_WordLine, m_Problem) };
        }

    private:
        std::string_view m_Text{};
        std::size_t m_At{ 0 };
        std::size_t m_Line{ 1 };

        // The line of the last word.
        std::size_t m_WordLine{ 1 };
        BvhMotion m_Motion{};
        std::string m_Problem{};

        auto Fail(std::string problem) -> bool
        {
            m_Problem = std::move(problem);
            return false;
        }

        static auto IsSpace(char c) -> bool
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        }

        // return: The next word, empty at the end of the file.
        auto Next() -> std::string_view
        {
            for (; m_At < m_Text.size() && IsSpace(m_Text[m_At]); ++m_At)
            {
                if (m_Text[m_At] == '\n') ++m_Line;
            }
            m_WordLine = m_Line;
            const std::size_t start{ m_At };
            while (m_At < m_Text.size() && !IsSpace(m_Text[m_At])) ++m_At;
            return m_Text.substr(start, m_At - start);
        }

        // return: The rest of the line, for the names with spaces ("Bip01 L Thigh").
        auto RestOfLine() -> std::string
        {
            const std::size_t end{ (std::min)(m_Text.find_first_of("\r\n{", m_At), m_Text.size()) };
            std::string_view rest{ m_Text.substr(m_At, end - m_At) };
            m_At = end;
            while (!rest.empty() && IsSpace(rest.front())) rest.remove_prefix(1);
            while (!rest.empty() && IsSpace(rest.back())) rest.remove_suffix(1);
            return std::string{ rest };
        }

        auto Expect(std::string_view wanted) -> bool
        {
            const std::string_view word{ this->Next() };
            return Lower(word) == Lower(wanted) || this->Fail(std::format("expected {} and there is {}", wanted, Shown(word)));
        }

        static auto Shown(std::string_view word) -> std::string
        {
            return word.empty() ? std::string{ "the end of the file" } : std::format("\"{}\"", word.substr(0, 40));
        }

        template <typename T>
        auto ReadNumber(T& value) -> bool
        {
            std::string_view word{ this->Next() };
            const std::string_view shown{ word };
            if (word.starts_with('+')) word.remove_prefix(1);
            const auto [end, error]{ std::from_chars(word.data(), word.data() + word.size(), value) };
            bool isGood{ error == std::errc{} && end == word.data() + word.size() };
            if constexpr (std::is_floating_point_v<T>) isGood = isGood && std::isfinite(value);
            return isGood || this->Fail(std::format("expected a number and there is {}", Shown(shown)));
        }

        auto ReadHierarchy() -> bool
        {
            if (!this->Expect("HIERARCHY") || !this->Expect("ROOT") || !this->OpenJoint(-1, this->RestOfLine())) return false;

            // The joints that are open, the innermost last.
            std::vector<std::int32_t> open{ 0 };
            while (!open.empty())
            {
                const std::string word{ Lower(this->Next()) };
                const auto joint{ static_cast<std::size_t>(open.back()) };
                const bool isEnd{ m_Motion.Joints[joint].Name.empty() };
                if (word == "}") open.pop_back();
                else if (word == "offset")
                {
                    Vec3& offset{ m_Motion.Joints[joint].Offset };
                    if (!this->ReadNumber(offset.X) || !this->ReadNumber(offset.Y) || !this->ReadNumber(offset.Z)) return false;
                }
                else if (word == "channels" && !isEnd)
                {
                    if (!this->ReadChannels(m_Motion.Joints[joint])) return false;
                }
                else if ((word == "joint" || word == "end") && !isEnd)
                {
                    // "End Site" has no name of its own.
                    std::string name{ this->RestOfLine() };
                    if (word == "end") name.clear();
                    else if (name.empty()) return this->Fail("a joint without a name");
                    if (!this->OpenJoint(open.back(), std::move(name))) return false;
                    open.push_back(static_cast<std::int32_t>(m_Motion.Joints.size() - 1));
                }
                else return this->Fail(std::format("expected OFFSET, CHANNELS, JOINT, End Site or }} and there is {}", Shown(word)));
            }
            return true;
        }

        auto OpenJoint(std::int32_t parent, std::string name) -> bool
        {
            if (parent < 0 && name.empty()) return this->Fail("a root without a name");
            if (m_Motion.Joints.size() >= k_MaxJoints) return this->Fail("too many joints");
            if (!name.empty() && std::ranges::contains(m_Motion.Joints, name, &BvhJoint::Name)) return this->Fail(std::format("the joint {} is there twice", name));

            m_Motion.Joints.push_back(BvhJoint{ .Name = std::move(name), .Parent = parent });
            return this->Expect("{");
        }

        auto ReadChannels(BvhJoint& joint) -> bool
        {
            std::size_t count{ 0 };
            if (!joint.Channels.empty()) return this->Fail(std::format("{} has CHANNELS twice", joint.Name));
            if (!this->ReadNumber(count)) return false;
            if (count > k_MaxChannels) return this->Fail(std::format("{} has {} channels", joint.Name, count));

            joint.FirstChannel = m_Motion.ChannelCount;
            for (std::size_t index{ 0 }; index < count; ++index)
            {
                const std::string_view word{ this->Next() };
                const auto known{ std::ranges::find(k_ChannelNames, Lower(word), &std::pair<std::string_view, BvhChannel>::first) };
                if (known == k_ChannelNames.end()) return this->Fail(std::format("the channel {} of {} is not known", Shown(word), joint.Name));
                if (std::ranges::contains(joint.Channels, known->second)) return this->Fail(std::format("{} has the channel {} twice", joint.Name, word));
                joint.Channels.push_back(known->second);
            }
            m_Motion.ChannelCount += count;
            return true;
        }

        auto ReadMotion() -> bool
        {
            if (!this->Expect("MOTION") || !this->Expect("Frames:") || !this->ReadNumber(m_Motion.FrameCount) || !this->Expect("Frame") || !this->Expect("Time:") ||
                !this->ReadNumber(m_Motion.FrameSeconds)) return false;
            if (m_Motion.FrameCount == 0 || m_Motion.ChannelCount == 0) return this->Fail("a motion without frames or channels");
            if (m_Motion.FrameSeconds <= 0.0) return this->Fail("the time of a frame is not above zero");
            if (m_Motion.FrameCount > k_MaxValues / m_Motion.ChannelCount) return this->Fail("too many frames");

            // note: Not reserved from the count of the file, which may be wrong.
            for (std::size_t frame{ 0 }; frame < m_Motion.FrameCount; ++frame)
            {
                for (std::size_t channel{ 0 }; channel < m_Motion.ChannelCount; ++channel)
                {
                    if (this->ReadNumber(m_Motion.Values.emplace_back())) continue;
                    return this->Fail(std::format("frame {} of {}, value {} of {}: {}", frame + 1, m_Motion.FrameCount, channel + 1, m_Motion.ChannelCount, m_Problem));
                }
            }

            const std::string_view after{ this->Next() };
            return after.empty() || this->Fail(std::format("expected the end of the file after {} frames and there is {}", m_Motion.FrameCount, Shown(after)));
        }
    };

    // param values: The channels of a frame, or nothing for the pose of the offsets.
    auto PoseOf(const BvhMotion& motion, std::span<const float> values) -> BvhPose
    {
        BvhPose pose{};
        for (const BvhJoint& joint : motion.Joints)
        {
            Vec3 offset{ joint.Offset };
            std::array<double, 4> local{ 0.0, 0.0, 0.0, 1.0 };
            for (std::size_t index{ 0 }; index < joint.Channels.size() && !values.empty(); ++index)
            {
                // A position takes the place of the offset. The turns go one inside the other, in the order of the file.
                const float value{ values[joint.FirstChannel + index] };
                switch (joint.Channels[index])
                {
                case BvhChannel::XPosition: offset.X = value; break;
                case BvhChannel::YPosition: offset.Y = value; break;
                case BvhChannel::ZPosition: offset.Z = value; break;
                case BvhChannel::XRotation: local = MultiplyQuaternions(local, QuaternionAbout(Vec3{ 1.0f, 0.0f, 0.0f }, value * k_RadiansPerDegree)); break;
                case BvhChannel::YRotation: local = MultiplyQuaternions(local, QuaternionAbout(Vec3{ 0.0f, 1.0f, 0.0f }, value * k_RadiansPerDegree)); break;
                case BvhChannel::ZRotation: local = MultiplyQuaternions(local, QuaternionAbout(Vec3{ 0.0f, 0.0f, 1.0f }, value * k_RadiansPerDegree)); break;
                }
            }

            if (joint.Parent < 0)
            {
                pose.Positions.push_back(offset);
                pose.Turns.push_back(local);
                continue;
            }
            const auto parent{ static_cast<std::size_t>(joint.Parent) };
            pose.Positions.push_back(Add(pose.Positions[parent], Turn(pose.Turns[parent], offset)));
            pose.Turns.push_back(MultiplyQuaternions(pose.Turns[parent], local));
        }
        return pose;
    }
}

namespace Animation::Bvh::System
{
    auto ParseBvh(std::string_view text) -> BvhReading
    {
        return BvhParser{ text }.Read();
    }

    auto OffsetPose(const BvhMotion& motion) -> BvhPose
    {
        return PoseOf(motion, {});
    }

    auto FramePose(const BvhMotion& motion, std::size_t frame) -> BvhPose
    {
        return PoseOf(motion, std::span{ motion.Values }.subspan(frame * motion.ChannelCount, motion.ChannelCount));
    }
}