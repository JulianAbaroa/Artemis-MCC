module DevTools.Viewer.Director.System;
import :Library;
import :Shots;
import :Ghosts;
import :Paths;
import :Movers;

import Common.Math.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using DevTools::Viewer::Director::System::FollowFrameName;
    using DevTools::Viewer::Director::System::FollowRoleName;
    using DevTools::Viewer::Director::System::GhostPickName;
    using DevTools::Viewer::Director::System::IsGhostChoiceValid;
    using DevTools::Viewer::Director::System::IsGhostChosen;
    using DevTools::Viewer::Director::System::IsMarkValid;
    using DevTools::Viewer::Director::System::IsShotEndValid;
    using DevTools::Viewer::Director::System::IsShotValid;
    using DevTools::Viewer::Director::System::KeyPaceName;
    using DevTools::Viewer::Director::System::MoverKindName;
    using DevTools::Viewer::Director::System::SanitizeName;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::GhostChoice;
    using DevTools::Viewer::Director::Type::GhostPick;
    using DevTools::Viewer::Director::Type::ImportCount;
    using DevTools::Viewer::Director::Type::KeyPace;
    using DevTools::Viewer::Director::Type::MoverKind;
    using DevTools::Viewer::Director::Type::ParsedDirector;
    using DevTools::Viewer::Director::Type::Sequence;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotChase;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotIdList;
    using DevTools::Viewer::Director::Type::ShotIndexList;
    using DevTools::Viewer::Director::Type::ShotFloat;
    using DevTools::Viewer::Director::Type::ShotKey;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotList;
    using DevTools::Viewer::Director::Type::ShotMark;
    using DevTools::Viewer::Director::Type::ShotPath;
    using DevTools::Viewer::Director::Type::ShotRail;
    using DevTools::Viewer::Director::Type::ShotScene;
    using DevTools::Viewer::Director::Type::ShotSubject;
    using DevTools::Viewer::Theater::Type::UpdateRange;

    using Common::Math::Type::k_DegreesPerRadian;
    using DevTools::Viewer::Director::Type::k_DefaultFollowFrameLagSeconds;
    using Common::Math::Type::k_RadiansPerDegree;

    constexpr std::string_view k_MapExtension{ ".txt" };
    constexpr std::string_view k_VersionLine{ "version 2" };
    // What a line has where there is no name.
    constexpr std::string_view k_NoName{ "-" };
    constexpr std::string_view k_DefaultSequenceName{ "Sequence" };

    constexpr std::string_view k_FileHeader{
        "version 2\n"
        "# Artemis director file of this map. One item per line, fields separated by '|', numbers with '.', yaw and pitch in degrees.\n"
        "# The end of a shot is 's <seconds>', 'r <rounds>' or 'hold'.\n"
        "#   shot|<id>|fixed|<name>|<on|off>|<end>|<x> <y> <z>|<yaw> <pitch>\n"
        "#   shot|<id>|orbit|<name>|<on|off>|<end>|<cx> <cy> <cz>|<radius> <height> <start degrees> <degrees per second>\n"
        "#   shot|<id>|pov|<name>|<on|off>|<end>\n"
        "#   shot|<id>|follow|<name>|<on|off>|<end>|<distance> <height> <side> <lag seconds>|<none|enemy_flag|own_flag|own_stand|enemy_stand>\n"
        "#   ghost|<id>|<turn|best|first|fastest|random <seed>>[ <first update>-<last update>]|<start in the clock of the theater, seconds or ->|<speed>|<together|realtime>|<theater|real>[|<first update>-<last update>, 0 for no limit]\n"
        "#     the start of best, first, fastest and random is in seconds of the run they take\n"
        "#   fov|<id>|<vertical degrees of the picture>\n"
        "#   path|<id>|<file of the folder Paths, without .json>|<actor or - for the one of the file>|<from second>\n"
        "#   key|<id>|<second>|<x> <y> <z>|<yaw> <pitch>|<fov or - for the one before>|<ease|flow>\n"
        "#   float|<id>|<world units> <degrees> <seconds of a sway>|<seed>\n"
        "#   rail|<id>|<actor|object>|<name>|<node or ->|<reference x y z or - for the middle>|<back> <ahead>|<side share> <up share>|<most side> <most up>|<smooth seconds>\n"
        "#   chase|<id>|<actor|object>|<name>|<node or ->|<distance>|<lag seconds>\n"
        "#   scene|<id>|<actor whose clip gives the time of the shot>|<second of its clip it starts at, or - to go on>\n"
        "#   sequence|<name>|<id> <id> ...\n"
        "#   active|<name>\n" };

    // return: Whether the character separates the numbers of a field.
    auto IsBlank(char c) -> bool
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    auto Trim(std::string_view text) -> std::string_view
    {
        while (!text.empty() && IsBlank(text.front())) text.remove_prefix(1);
        while (!text.empty() && IsBlank(text.back())) text.remove_suffix(1);
        return text;
    }

    auto Lower(std::string_view text) -> std::string
    {
        std::string lower{ text };
        std::ranges::transform(lower, lower.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        return lower;
    }

    auto SplitOn(std::string_view text, char separator) -> std::vector<std::string_view>
    {
        std::vector<std::string_view> parts{};

        std::size_t start{ 0 };
        while (true)
        {
            const std::size_t end{ text.find(separator, start) };
            if (end == std::string_view::npos)
            {
                parts.push_back(text.substr(start));
                return parts;
            }

            parts.push_back(text.substr(start, end - start));
            start = end + 1;
        }
    }

    // return: The blank separated words of the text.
    auto Words(std::string_view text) -> std::vector<std::string_view>
    {
        std::vector<std::string_view> words{};

        std::size_t position{ 0 };
        while (true)
        {
            while (position < text.size() && IsBlank(text[position])) ++position;
            if (position >= text.size()) return words;

            std::size_t end{ position };
            while (end < text.size() && !IsBlank(text[end])) ++end;

            words.push_back(text.substr(position, end - position));
            position = end;
        }
    }

    // return: Whether the text holds exactly out.size() finite numbers separated by blanks. They are written to out.
    auto ParseNumbers(std::string_view text, std::span<float> out) -> bool
    {
        const std::vector<std::string_view> words{ Words(text) };
        if (words.size() != out.size()) return false;

        for (std::size_t i{ 0 }; i < words.size(); ++i)
        {
            float value{ 0.0f };
            const char* first{ words[i].data() };
            const char* last{ words[i].data() + words[i].size() };
            const std::from_chars_result result{ std::from_chars(first, last, value) };
            if (result.ec != std::errc{} || result.ptr != last || !std::isfinite(value)) return false;

            out[i] = value;
        }

        return true;
    }

    // return: The whole number of the text, or nothing when it is not one.
    auto ParseUnsigned(std::string_view text) -> std::optional<std::uint32_t>
    {
        const std::string_view word{ Trim(text) };
        std::uint32_t value{ 0 };
        const char* last{ word.data() + word.size() };
        const std::from_chars_result result{ std::from_chars(word.data(), last, value) };

        if (word.empty() || result.ec != std::errc{} || result.ptr != last) return std::nullopt;
        return value;
    }

    // return: The end of the text ("s 20", "r 2" or "hold"), or nothing when it is not a valid one.
    auto ParseEnd(std::string_view text) -> std::optional<ShotEnd>
    {
        const std::vector<std::string_view> words{ Words(text) };
        if (words.empty()) return std::nullopt;

        const std::string kind{ Lower(words[0]) };

        if (kind == "hold") return words.size() == 1 ? std::optional<ShotEnd>{ ShotEnd{ .Kind = ShotEndKind::Hold, .Value = 0.0f } } : std::nullopt;
        if (words.size() != 2 || (kind != "s" && kind != "r")) return std::nullopt;

        std::array<float, 1> value{};
        if (!ParseNumbers(words[1], value)) return std::nullopt;

        const ShotEnd end{ .Kind = kind == "s" ? ShotEndKind::Seconds : ShotEndKind::Rounds, .Value = value[0] };
        return IsShotEndValid(end) ? std::optional<ShotEnd>{ end } : std::nullopt;
    }

    // return: The text of an end as ParseEnd reads it.
    auto FormatEnd(const ShotEnd& end) -> std::string
    {
        switch (end.Kind)
        {
        case ShotEndKind::Seconds: return std::format("s {}", end.Value);
        case ShotEndKind::Rounds: return std::format("r {}", static_cast<std::int64_t>(end.Value));
        case ShotEndKind::Hold: return "hold";
        }

        return "hold";
    }

    // return: The role of the word (agent, own_flag, enemy_flag, own_stand or enemy_stand), or nothing when it is not one.
    auto ParseFollowRole(std::string_view text) -> std::optional<FollowRole>
    {
        const std::string word{ Lower(Trim(text)) };

        for (const FollowRole role : { FollowRole::Agent, FollowRole::OwnFlag, FollowRole::EnemyFlag, FollowRole::OwnStand, FollowRole::EnemyStand })
        {
            if (word == FollowRoleName(role)) return role;
        }

        return std::nullopt;
    }

    // Reads the second subject: a role, or none (written as the word "none") for no second subject. return: False when it is neither.
    auto ParseFollowSecond(std::string_view text, std::optional<FollowRole>& out) -> bool
    {
        if (Lower(Trim(text)) == "none")
        {
            out.reset();
            return true;
        }

        out = ParseFollowRole(text);
        return out.has_value();
    }

    // return: The frame of the word (aim, motion or world), or nothing when it is not one.
    auto ParseFollowFrame(std::string_view text) -> std::optional<FollowFrame>
    {
        const std::string word{ Lower(Trim(text)) };

        for (const FollowFrame frame : { FollowFrame::Aim, FollowFrame::Motion, FollowFrame::World })
        {
            if (word == FollowFrameName(frame)) return frame;
        }

        return std::nullopt;
    }

    // Reads the pose fields of a follow shot into it. The current form has three fields (<frame> <azimuth> <elevation> <distance> <side> <look ahead> <spin>
    // <lag>, the subject, the second) and the one of VW.14c A two (<distance> <height> <side> <lag>, the second), which is migrated: the frame Aim, azimuth 180,
    // the elevation and distance of the height and the old distance, look ahead 2 and no spin. The subject is a role (DA0419) and the second a role or none.
    // return: False when the fields do not fit.
    auto ParseFollowPose(std::span<const std::string_view> poseFields, Shot& shot) -> bool
    {
        shot.Kind = ShotKind::Follow;

        if (poseFields.size() == 2)
        {
            std::array<float, 4> old{};
            std::optional<FollowRole> second{};
            if (!ParseNumbers(poseFields[0], old) || !ParseFollowSecond(poseFields[1], second)) return false;

            shot.FollowFrameKind = FollowFrame::Aim;
            shot.FollowAzimuth = 180.0f;
            shot.FollowElevation = std::atan2(old[1], old[0]) * k_DegreesPerRadian;
            shot.FollowDistance = std::hypot(old[0], old[1]);
            shot.FollowSide = old[2];
            shot.FollowLookAhead = 2.0f;
            shot.FollowSpin = 0.0f;
            shot.FollowLagSeconds = old[3];
            shot.FollowFrameLagSeconds = k_DefaultFollowFrameLagSeconds;
            shot.FollowSubjectRole = FollowRole::Agent;
            shot.FollowSecond = second;

            // note: A negative distance stays negative (and the shot is not valid), as it was.
            if (old[0] < 0.0f) shot.FollowDistance = old[0];
            return true;
        }

        if (poseFields.size() != 3) return false;

        const std::string_view numbers{ Trim(poseFields[0]) };
        const std::size_t split{ numbers.find_first_of(" \t") };
        if (split == std::string_view::npos) return false;

        // The numbers after the frame are seven (up to the lag) or eight, with the lag of the frame at the end (the lines of B1 and B2a have seven: the default).
        std::array<float, 8> values{};
        values[7] = k_DefaultFollowFrameLagSeconds;
        const std::size_t count{ Words(numbers.substr(split)).size() };
        const std::optional<FollowFrame> frame{ ParseFollowFrame(numbers.substr(0, split)) };
        const std::optional<FollowRole> subject{ ParseFollowRole(poseFields[1]) };
        std::optional<FollowRole> second{};
        if (!frame || !subject || !ParseFollowSecond(poseFields[2], second) || (count != 7 && count != 8)) return false;
        if (!ParseNumbers(numbers.substr(split), std::span<float>{ values.data(), count })) return false;

        shot.FollowFrameKind = *frame;
        shot.FollowAzimuth = values[0];
        shot.FollowElevation = values[1];
        shot.FollowDistance = values[2];
        shot.FollowSide = values[3];
        shot.FollowLookAhead = values[4];
        shot.FollowSpin = values[5];
        shot.FollowLagSeconds = values[6];
        shot.FollowFrameLagSeconds = values[7];
        shot.FollowSubjectRole = *subject;
        shot.FollowSecond = second;
        return true;
    }

    // Reads the pose fields of a shot of the kind into it. return: False when the fields do not fit the kind.
    auto ParsePose(std::string_view kind, std::span<const std::string_view> poseFields, Shot& shot) -> bool
    {
        if (kind == "pov")
        {
            shot.Kind = ShotKind::Pov;
            return poseFields.empty();
        }

        if (kind == "follow") return ParseFollowPose(poseFields, shot);

        if (poseFields.size() != 2) return false;

        if (kind == "fixed")
        {
            std::array<float, 3> eye{};
            std::array<float, 2> angles{};
            if (!ParseNumbers(poseFields[0], eye) || !ParseNumbers(poseFields[1], angles)) return false;

            shot.Kind = ShotKind::Fixed;
            shot.Eye = { eye[0], eye[1], eye[2] };
            shot.Yaw = angles[0] * k_RadiansPerDegree;
            shot.Pitch = angles[1] * k_RadiansPerDegree;
            return true;
        }

        if (kind == "orbit")
        {
            std::array<float, 3> center{};
            std::array<float, 4> turn{};
            if (!ParseNumbers(poseFields[0], center) || !ParseNumbers(poseFields[1], turn)) return false;

            shot.Kind = ShotKind::Orbit;
            shot.Center = { center[0], center[1], center[2] };
            shot.Radius = turn[0];
            shot.Height = turn[1];
            shot.StartDegrees = turn[2];
            shot.DegreesPerSecond = turn[3];
            return true;
        }

        return false;
    }

    // return: The shot of a line of the current version, or nothing when it does not parse or cannot be played.
    auto ParseShotLine(std::span<const std::string_view> fields) -> std::optional<Shot>
    {
        // shot|<id>|<kind>|<name>|<on|off>|<end>|<pose fields>
        constexpr std::size_t k_CommonFields{ 6 };
        if (fields.size() < k_CommonFields) return std::nullopt;

        const std::optional<std::uint32_t> id{ ParseUnsigned(fields[1]) };
        const std::string onOff{ Lower(Trim(fields[4])) };
        const std::optional<ShotEnd> end{ ParseEnd(fields[5]) };
        if (!id || *id == 0 || (onOff != "on" && onOff != "off") || !end) return std::nullopt;

        Shot shot{ .Id = *id, .Name = SanitizeName(fields[3]), .IsEnabled = onOff == "on", .End = *end };
        if (!ParsePose(Lower(Trim(fields[2])), fields.subspan(k_CommonFields), shot)) return std::nullopt;

        return IsShotValid(shot) ? std::optional<Shot>{ shot } : std::nullopt;
    }

    // return: The range of the text ("0-300"), or nothing when it is not one.
    auto ParseUpdates(std::string_view text) -> std::optional<UpdateRange>
    {
        const std::string_view range{ Trim(text) };
        const std::size_t dash{ range.find('-') };
        if (dash == std::string_view::npos) return std::nullopt;

        const std::optional<std::uint32_t> first{ ParseUnsigned(range.substr(0, dash)) };
        const std::optional<std::uint32_t> last{ ParseUnsigned(range.substr(dash + 1)) };
        if (!first || !last) return std::nullopt;

        return UpdateRange{ .First = *first, .Last = *last };
    }

    // return: The run a Follow shot takes ("turn", "best 0-300", "random 7 0-300"), or nothing when it does not parse.
    auto ParseGhostChoice(std::string_view text) -> std::optional<GhostChoice>
    {
        const std::vector<std::string_view> words{ Words(text) };
        if (words.empty()) return std::nullopt;

        constexpr std::array k_Picks{ GhostPick::Turn, GhostPick::Best, GhostPick::First, GhostPick::Random, GhostPick::Fastest };
        const auto pick{ std::ranges::find(k_Picks, Lower(words[0]), [](GhostPick each) { return GhostPickName(each); }) };
        if (pick == k_Picks.end()) return std::nullopt;

        GhostChoice choice{ .Pick = *pick };
        std::size_t next{ 1 };
        if (choice.Pick == GhostPick::Random)
        {
            const std::optional<std::uint32_t> seed{ next < words.size() ? ParseUnsigned(words[next]) : std::nullopt };
            if (!seed) return std::nullopt;

            choice.Seed = *seed;
            ++next;
        }
        if (next < words.size())
        {
            const std::optional<UpdateRange> updates{ ParseUpdates(words[next]) };
            if (!updates) return std::nullopt;

            choice.Updates = *updates;
            ++next;
        }

        return next == words.size() ? std::optional<GhostChoice>{ choice } : std::nullopt;
    }

    // return: The text of a choice as ParseGhostChoice reads it.
    auto FormatGhostChoice(const GhostChoice& choice) -> std::string
    {
        std::string text{ GhostPickName(choice.Pick) };
        if (choice.Pick == GhostPick::Random) text += std::format(" {}", choice.Seed);
        if (choice.Updates != UpdateRange{}) text += std::format(" {}-{}", choice.Updates.First, choice.Updates.Last);
        return text;
    }

    // What a line of the theater says of its shot, read before every shot is known.
    struct RawMark
    {
        std::uint32_t Id{ 0 };
        ShotMark Mark{};
        GhostChoice Ghost{};
    };

    // return: The mark of a line and who its shot follows, or nothing when it does not parse.
    auto ParseMarkLine(std::span<const std::string_view> fields) -> std::optional<RawMark>
    {
        // ghost|<id>|<who>|<start|->|<speed>|<together|realtime>|<theater|real>[|<first>-<last>]
        if (fields.size() != 7 && fields.size() != 8) return std::nullopt;

        const std::optional<std::uint32_t> id{ ParseUnsigned(fields[1]) };
        const std::optional<GhostChoice> ghost{ ParseGhostChoice(fields[2]) };
        const std::string_view start{ Trim(fields[3]) };
        const std::string runs{ Lower(Trim(fields[5])) };
        const std::string clock{ Lower(Trim(fields[6])) };
        std::array<float, 1> speed{};
        if (!id || !ghost || !ParseNumbers(fields[4], speed) || (runs != "together" && runs != "realtime") || (clock != "theater" && clock != "real")) return std::nullopt;

        RawMark raw{ .Id = *id, .Mark = ShotMark{ .Speed = speed[0], .IsRealTime = runs == "realtime", .IsRealClock = clock == "real" }, .Ghost = *ghost };
        if (fields.size() == 8)
        {
            raw.Mark.Updates = ParseUpdates(fields[7]);
            if (!raw.Mark.Updates) return std::nullopt;
        }
        if (start == "-") return raw;

        double seconds{ 0.0 };
        const char* last{ start.data() + start.size() };
        const std::from_chars_result result{ std::from_chars(start.data(), last, seconds) };
        if (start.empty() || result.ec != std::errc{} || result.ptr != last) return std::nullopt;

        raw.Mark.StartSeconds = seconds;
        return raw;
    }

    // return: The line of the mark of a shot and who it follows as ParseMarkLine reads it, empty for the ones every shot has.
    auto FormatMark(const Shot& shot) -> std::string
    {
        const ShotMark& mark{ shot.Mark };
        if (mark == ShotMark{} && shot.Ghost == GhostChoice{}) return {};

        // note: The start and the speed are written with every digit they need, so the shot starts at the same instant after a load.
        return std::format("ghost|{}|{}|{}|{}|{}|{}{}\n", shot.Id, FormatGhostChoice(shot.Ghost), mark.StartSeconds ? std::format("{}", *mark.StartSeconds) : "-", mark.Speed,
            mark.IsRealTime ? "realtime" : "together", mark.IsRealClock ? "real" : "theater",
            mark.Updates ? std::format("|{}-{}", mark.Updates->First, mark.Updates->Last) : "");
    }

    // return: The number of the text with all its digits, or nothing when it is not a finite one.
    auto ParseDouble(std::string_view text) -> std::optional<double>
    {
        const std::string_view word{ Trim(text) };
        double value{ 0.0 };
        const char* last{ word.data() + word.size() };
        const std::from_chars_result result{ std::from_chars(word.data(), last, value) };
        if (word.empty() || result.ec != std::errc{} || result.ptr != last || !std::isfinite(value)) return std::nullopt;

        return value;
    }

    // return: Whether the line is one of what a shot has apart from its kind (AddToShot).
    auto IsMoveLine(std::string_view kind) -> bool
    {
        return kind == "fov" || kind == "path" || kind == "key" || kind == "float" || kind == "rail" || kind == "chase" || kind == "scene";
    }

    // return: The point of a line, or nothing when it is not one.
    auto ParseKey(std::span<const std::string_view> fields) -> std::optional<ShotKey>
    {
        std::array<float, 3> eye{};
        std::array<float, 2> angles{};
        const std::optional<double> seconds{ fields.size() == 7 ? ParseDouble(fields[2]) : std::nullopt };
        if (!seconds || !ParseNumbers(fields[3], eye) || !ParseNumbers(fields[4], angles)) return std::nullopt;

        ShotKey key{ .Seconds = *seconds, .Pose = CameraPose{ .Eye = Vec3{ eye[0], eye[1], eye[2] }, .Yaw = angles[0] * k_RadiansPerDegree, .Pitch = angles[1] * k_RadiansPerDegree } };
        if (Trim(fields[5]) != k_NoName)
        {
            std::array<float, 1> degrees{};
            if (!ParseNumbers(fields[5], degrees)) return std::nullopt;

            key.Pose.FovDegrees = degrees[0];
        }

        const std::string pace{ Lower(Trim(fields[6])) };
        if (pace == KeyPaceName(KeyPace::Flow)) key.Pace = KeyPace::Flow;
        else if (pace != KeyPaceName(KeyPace::Ease)) return std::nullopt;

        return key;
    }

    // return: What a rail or a chase goes with, from the third to the fifth field of its line.
    auto ParseSubject(std::span<const std::string_view> fields) -> std::optional<ShotSubject>
    {
        const std::string kind{ Lower(Trim(fields[2])) };
        const std::string node{ SanitizeName(fields[4]) };
        ShotSubject subject{ .Name = SanitizeName(fields[3]), .Node = node == k_NoName ? std::string{} : node };
        if (kind == MoverKindName(MoverKind::Object)) subject.Kind = MoverKind::Object;
        else if (kind != MoverKindName(MoverKind::Actor)) return std::nullopt;

        return subject;
    }

    auto ParseRail(std::span<const std::string_view> fields) -> std::optional<ShotRail>
    {
        std::array<float, 3> reference{};
        std::array<float, 2> reach{};
        std::array<float, 2> share{};
        std::array<float, 2> most{};
        std::array<float, 1> smooth{};
        const std::optional<ShotSubject> subject{ fields.size() == 10 ? ParseSubject(fields) : std::nullopt };
        const bool isMiddle{ subject && Trim(fields[5]) == k_NoName };
        if (!subject || (!isMiddle && !ParseNumbers(fields[5], reference)) || !ParseNumbers(fields[6], reach) || !ParseNumbers(fields[7], share) ||
            !ParseNumbers(fields[8], most) || !ParseNumbers(fields[9], smooth)) return std::nullopt;

        return ShotRail{ .Subject = *subject, .Reference = isMiddle ? std::nullopt : std::optional<Vec3>{ Vec3{ reference[0], reference[1], reference[2] } },
            .Back = reach[0], .Ahead = reach[1], .SideShare = share[0], .UpShare = share[1], .MaxSide = most[0], .MaxUp = most[1], .Smooth = smooth[0] };
    }

    auto ParseChase(std::span<const std::string_view> fields) -> std::optional<ShotChase>
    {
        std::array<float, 1> distance{};
        std::array<float, 1> lag{};
        const std::optional<ShotSubject> subject{ fields.size() == 7 ? ParseSubject(fields) : std::nullopt };
        if (!subject || !ParseNumbers(fields[5], distance) || !ParseNumbers(fields[6], lag)) return std::nullopt;

        return ShotChase{ .Subject = *subject, .Distance = distance[0], .Lag = lag[0] };
    }

    // return: The three fields of a subject, as ParseSubject reads them.
    auto FormatSubject(const ShotSubject& subject) -> std::string
    {
        const std::string node{ SanitizeName(subject.Node) };
        return std::format("{}|{}|{}", MoverKindName(subject.Kind), SanitizeName(subject.Name), node.empty() ? k_NoName : std::string_view{ node });
    }

    // Gives the shot what a line says. return: False when the line does not parse or the shot has that already.
    auto AddToShot(std::span<const std::string_view> fields, Shot& shot) -> bool
    {
        const std::string kind{ Lower(Trim(fields[0])) };
        if (kind == "fov")
        {
            std::array<float, 1> degrees{};
            if (fields.size() != 3 || shot.FovDegrees || !ParseNumbers(fields[2], degrees)) return false;

            shot.FovDegrees = degrees[0];
            return true;
        }
        if (kind == "path")
        {
            const std::optional<double> from{ fields.size() == 5 ? ParseDouble(fields[4]) : std::nullopt };
            if (!from || shot.Path) return false;

            const std::string actor{ SanitizeName(fields[3]) };
            shot.Path = ShotPath{ .File = SanitizeName(fields[2]), .Actor = actor == k_NoName ? std::string{} : actor, .FromSeconds = *from };
            return true;
        }
        if (kind == "rail" && !shot.Rail)
        {
            shot.Rail = ParseRail(fields);
            return shot.Rail.has_value();
        }
        if (kind == "chase" && !shot.Chase)
        {
            shot.Chase = ParseChase(fields);
            return shot.Chase.has_value();
        }
        if (kind == "scene")
        {
            const bool isGoingOn{ fields.size() == 4 && Trim(fields[3]) == k_NoName };
            const std::optional<double> start{ fields.size() == 4 ? ParseDouble(fields[3]) : std::nullopt };
            if (shot.Scene || (!start && !isGoingOn)) return false;

            shot.Scene = ShotScene{ .Actor = SanitizeName(fields[2]), .StartSeconds = start };
            return true;
        }
        if (kind == "float")
        {
            std::array<float, 3> sway{};
            const std::optional<std::uint32_t> seed{ fields.size() == 4 ? ParseUnsigned(fields[3]) : std::nullopt };
            if (!seed || shot.Float || !ParseNumbers(fields[2], sway)) return false;

            shot.Float = ShotFloat{ .Distance = sway[0], .Degrees = sway[1], .Seconds = sway[2], .Seed = *seed };
            return true;
        }
        if (kind == "key")
        {
            const std::optional<ShotKey> key{ ParseKey(fields) };
            if (!key) return false;

            shot.Keys.insert(std::ranges::upper_bound(shot.Keys, key->Seconds, {}, &ShotKey::Seconds), *key);
            return true;
        }

        return false;
    }

    // return: The lines of what a shot has apart from its kind, as AddToShot reads them. Empty for a shot with nothing.
    auto FormatMoves(const Shot& shot) -> std::string
    {
        std::string text{};
        if (shot.FovDegrees) text += std::format("fov|{}|{}\n", shot.Id, *shot.FovDegrees);
        if (shot.Path)
        {
            const std::string actor{ SanitizeName(shot.Path->Actor) };
            text += std::format("path|{}|{}|{}|{}\n", shot.Id, SanitizeName(shot.Path->File), actor.empty() ? k_NoName : actor, shot.Path->FromSeconds);
        }
        if (shot.Float) text += std::format("float|{}|{} {} {}|{}\n", shot.Id, shot.Float->Distance, shot.Float->Degrees, shot.Float->Seconds, shot.Float->Seed);
        if (shot.Rail)
        {
            const ShotRail& rail{ *shot.Rail };
            const std::string reference{ rail.Reference ? std::format("{} {} {}", rail.Reference->X, rail.Reference->Y, rail.Reference->Z) : std::string{ k_NoName } };
            text += std::format("rail|{}|{}|{}|{} {}|{} {}|{} {}|{}\n", shot.Id, FormatSubject(rail.Subject), reference, rail.Back, rail.Ahead, rail.SideShare, rail.UpShare,
                rail.MaxSide, rail.MaxUp, rail.Smooth);
        }
        if (shot.Chase) text += std::format("chase|{}|{}|{}|{}\n", shot.Id, FormatSubject(shot.Chase->Subject), shot.Chase->Distance, shot.Chase->Lag);
        if (shot.Scene)
        {
            text += std::format("scene|{}|{}|{}\n", shot.Id, SanitizeName(shot.Scene->Actor), shot.Scene->StartSeconds ? std::format("{:.3f}", *shot.Scene->StartSeconds) : std::string{ k_NoName });
        }
        for (const ShotKey& key : shot.Keys)
        {
            // note: Rounded like the pose of the shot, so a save after another never moves an angle by its way to radians and back.
            const CameraPose& pose{ key.Pose };
            text += std::format("key|{}|{}|{:.3f} {:.3f} {:.3f}|{:.3f} {:.3f}|{}|{}\n", shot.Id, key.Seconds, pose.Eye.X, pose.Eye.Y, pose.Eye.Z, pose.Yaw * k_DegreesPerRadian,
                pose.Pitch * k_DegreesPerRadian, pose.FovDegrees ? std::format("{}", *pose.FovDegrees) : std::string{ k_NoName }, KeyPaceName(key.Pace));
        }
        return text;
    }

    // return: The shot of a line of the first version (kind|name|seconds|...), without an id.
    auto ParseFirstVersionLine(std::span<const std::string_view> fields) -> std::optional<Shot>
    {
        constexpr std::size_t k_CommonFields{ 3 };
        if (fields.size() < k_CommonFields) return std::nullopt;

        std::array<float, 1> seconds{};
        if (!ParseNumbers(fields[2], seconds)) return std::nullopt;

        Shot shot{ .Name = SanitizeName(fields[1]), .End = ShotEnd{ .Kind = ShotEndKind::Seconds, .Value = seconds[0] } };
        if (!ParsePose(Lower(Trim(fields[0])), fields.subspan(k_CommonFields), shot)) return std::nullopt;

        return IsShotValid(shot) ? std::optional<Shot>{ shot } : std::nullopt;
    }

    // return: The ids of the text, or nothing when a word is not an id.
    auto ParseIds(std::string_view text) -> std::optional<ShotIdList>
    {
        ShotIdList ids{};

        for (const std::string_view word : Words(text))
        {
            const std::optional<std::uint32_t> id{ ParseUnsigned(word) };
            if (!id) return std::nullopt;

            ids.push_back(*id);
        }

        return ids;
    }

    // Moves the element at from to the place to.
    template <typename Container>
    auto MoveWithin(Container& items, std::size_t from, std::size_t to) -> bool
    {
        if (from >= items.size() || to >= items.size() || from == to) return false;

        const auto begin{ items.begin() };
        if (from < to) std::rotate(begin + static_cast<std::ptrdiff_t>(from), begin + static_cast<std::ptrdiff_t>(from) + 1, begin + static_cast<std::ptrdiff_t>(to) + 1);
        else std::rotate(begin + static_cast<std::ptrdiff_t>(to), begin + static_cast<std::ptrdiff_t>(from), begin + static_cast<std::ptrdiff_t>(from) + 1);

        return true;
    }

    // return: The name the sequence gets: the wanted one, or the wanted one and a number when another sequence has it.
    auto UniqueSequenceName(const DirectorFile& file, std::string_view wanted, const Sequence* except) -> std::string
    {
        const std::string base{ wanted.empty() ? std::string{ k_DefaultSequenceName } : std::string{ wanted } };

        const auto isTaken{ [&](const std::string& name)
        {
            return std::ranges::any_of(file.Sequences, [&](const Sequence& other) { return &other != except && other.Name == name; });
        } };

        std::string name{ base };
        for (int number{ 2 }; isTaken(name); ++number) name = std::format("{} {}", base, number);

        return name;
    }

    // return: What the file says of the camera and the end of a shot, for two shots of different files.
    auto CameraText(Shot shot) -> std::string
    {
        shot.Id = 1;
        shot.IsEnabled = true;
        shot.Mark = ShotMark{};
        shot.Ghost = GhostChoice{};
        DirectorFile file{};
        file.Shots.push_back(std::move(shot));
        return DevTools::Viewer::Director::System::FormatDirectorFile(file);
    }

    // Finds the shots of a file that are the ones of source: the ones chosen and the rest, so a chosen one does not take the place of another of its name.
    // return: By the id in source, the position in the file.
    auto MatchShots(const DirectorFile& file, const DirectorFile& source, std::span<const std::uint32_t> ids) -> std::map<std::uint32_t, std::size_t>
    {
        std::map<std::uint32_t, std::size_t> matches{};
        std::vector<bool> isTaken(file.Shots.size(), false);
        const auto match{ [&](const Shot& shot, bool isExact)
        {
            if (matches.contains(shot.Id)) return;

            for (std::size_t i{ 0 }; i < file.Shots.size(); ++i)
            {
                const Shot& own{ file.Shots[i] };
                if (isTaken[i] || own.Kind != shot.Kind || own.Name != shot.Name || (isExact && CameraText(own) != CameraText(shot))) continue;

                isTaken[i] = true;
                matches.emplace(shot.Id, i);
                return;
            }
        } };

        // The ones that did not change first, then the chosen ones, each in the order of the library.
        for (const Shot& shot : source.Shots) match(shot, true);
        for (const Shot& shot : source.Shots)
        {
            if (std::ranges::contains(ids, shot.Id)) match(shot, false);
        }

        return matches;
    }

    // Copies the shots as ImportShots does.
    // param places: Gets, by the id in source, the id in the file.
    auto CopyShots(DirectorFile& file, const DirectorFile& source, std::span<const std::uint32_t> ids, std::span<const std::uint32_t> newIds,
        std::map<std::uint32_t, std::uint32_t>& places) -> ImportCount
    {
        // note: Matched before anything is added, so a shot just copied is never taken for another one of its name.
        const std::map<std::uint32_t, std::size_t> matches{ MatchShots(file, source, ids) };

        ImportCount count{};
        for (const Shot& shot : source.Shots)
        {
            if (!std::ranges::contains(ids, shot.Id)) continue;

            Shot copy{ shot };
            if (const auto match{ matches.find(shot.Id) }; match != matches.end())
            {
                Shot& own{ file.Shots[match->second] };
                copy.Id = own.Id;
                copy.IsEnabled = own.IsEnabled;

                // note: Whose ghost it was says whether a start is a second of the clock or of a run. One that is of the other kind now goes to 0.
                const bool isOfRun{ IsGhostChosen(shot.Mark.StartSeconds ? shot : own) };
                if (!copy.Mark.StartSeconds) copy.Mark = own.Mark;
                if (copy.Ghost == GhostChoice{}) copy.Ghost = own.Ghost;
                if (copy.Mark.StartSeconds && IsGhostChosen(copy) != isOfRun) copy.Mark.StartSeconds = 0.0;
                own = std::move(copy);
                places.emplace(shot.Id, own.Id);
                ++count.Updated;
                continue;
            }

            if (count.Added >= newIds.size()) continue;

            copy.Id = newIds[count.Added++];
            places.emplace(shot.Id, copy.Id);
            file.Shots.push_back(std::move(copy));
        }

        return count;
    }

    // Reads the lines of the current version into the file. The sequences are resolved by the caller once every shot is known.
    struct RawSequence
    {
        std::string Name{};
        ShotIdList Ids{};
    };
}

namespace DevTools::Viewer::Director::System
{
    auto SanitizeName(std::string_view name) -> std::string
    {
        std::string clean{ name };
        std::ranges::replace_if(clean, [](char c) { return c == '|' || c == '\r' || c == '\n'; }, ' ');
        return std::string{ Trim(clean) };
    }

    auto ParseSequenceRequest(std::string_view value) -> std::optional<std::string>
    {
        std::string name{ SanitizeName(value) };
        if (name.empty()) return std::nullopt;

        return name;
    }

    auto ParseDirectorFile(std::string_view text) -> ParsedDirector
    {
        ParsedDirector parsed{};
        const std::vector<std::string_view> lines{ SplitOn(text, '\n') };

        bool isFirstSignificant{ true };
        bool isCurrentVersion{ false };
        bool isAnyLine{ false };
        std::vector<RawSequence> rawSequences{};
        std::vector<RawMark> rawMarks{};
        std::vector<std::vector<std::string_view>> rawMoves{};
        std::string active{};

        for (const std::string_view rawLine : lines)
        {
            const std::string_view line{ Trim(rawLine) };
            if (line.empty() || line.front() == '#') continue;

            isAnyLine = true;

            if (isFirstSignificant)
            {
                isFirstSignificant = false;
                if (line == k_VersionLine)
                {
                    isCurrentVersion = true;
                    continue;
                }

                // note: A version this code does not know is read as the current one, and its line counts as skipped.
                if (Lower(line).starts_with("version"))
                {
                    isCurrentVersion = true;
                    ++parsed.Skipped;
                    continue;
                }
            }

            const std::vector<std::string_view> fields{ SplitOn(line, '|') };

            if (!isCurrentVersion)
            {
                std::optional<Shot> shot{ ParseFirstVersionLine(fields) };
                if (!shot)
                {
                    ++parsed.Skipped;
                    continue;
                }

                shot->Id = static_cast<std::uint32_t>(parsed.File.Shots.size() + 1);
                parsed.File.Shots.push_back(std::move(*shot));
                continue;
            }

            const std::string kind{ Lower(Trim(fields[0])) };

            if (kind == "shot")
            {
                std::optional<Shot> shot{ ParseShotLine(fields) };
                const bool isDuplicate{ shot && std::ranges::any_of(parsed.File.Shots, [&](const Shot& other) { return other.Id == shot->Id; }) };

                if (shot && !isDuplicate) parsed.File.Shots.push_back(std::move(*shot));
                else ++parsed.Skipped;
            }
            else if (kind == "ghost")
            {
                const std::optional<RawMark> mark{ ParseMarkLine(fields) };
                if (mark) rawMarks.push_back(*mark);
                else ++parsed.Skipped;
            }
            else if (IsMoveLine(kind) && fields.size() > 1)
            {
                rawMoves.push_back(fields);
            }
            else if (kind == "sequence" && fields.size() == 3)
            {
                std::string name{ SanitizeName(fields[1]) };
                std::optional<ShotIdList> ids{ ParseIds(fields[2]) };
                const bool isDuplicate{ std::ranges::any_of(rawSequences, [&](const RawSequence& other) { return other.Name == name; }) };

                if (!name.empty() && ids && !isDuplicate) rawSequences.push_back(RawSequence{ .Name = std::move(name), .Ids = std::move(*ids) });
                else ++parsed.Skipped;
            }
            else if (kind == "active" && fields.size() == 2)
            {
                active = SanitizeName(fields[1]);
            }
            else
            {
                ++parsed.Skipped;
            }
        }

        parsed.IsMigrated = isAnyLine && !isCurrentVersion;

        std::unordered_set<std::uint32_t> marked{};
        for (const RawMark& raw : rawMarks)
        {
            const std::optional<std::size_t> index{ FindShotIndex(parsed.File, raw.Id) };
            Shot* const shot{ index ? &parsed.File.Shots[*index] : nullptr };
            if (!shot || !IsMarkValid(shot->Kind, raw.Mark) || !IsGhostChoiceValid(shot->Kind, raw.Ghost) || !marked.insert(raw.Id).second)
            {
                ++parsed.Skipped;
                continue;
            }

            shot->Mark = raw.Mark;
            shot->Ghost = raw.Ghost;
        }

        // note: A line that would make its shot one that cannot be played is left out, and the shot stays as it was.
        for (const std::vector<std::string_view>& fields : rawMoves)
        {
            const std::optional<std::uint32_t> id{ ParseUnsigned(fields[1]) };
            const std::optional<std::size_t> index{ id ? FindShotIndex(parsed.File, *id) : std::nullopt };
            std::optional<Shot> changed{ index ? std::optional<Shot>{ parsed.File.Shots[*index] } : std::nullopt };
            if (changed && AddToShot(fields, *changed) && IsShotValid(*changed)) parsed.File.Shots[*index] = std::move(*changed);
            else ++parsed.Skipped;
        }

        for (RawSequence& raw : rawSequences)
        {
            Sequence sequence{ .Name = std::move(raw.Name) };

            for (const std::uint32_t id : raw.Ids)
            {
                if (FindShotIndex(parsed.File, id)) sequence.ShotIds.push_back(id);
                else ++parsed.DroppedIds;
            }

            parsed.File.Sequences.push_back(std::move(sequence));
        }

        if (FindSequence(parsed.File, active)) parsed.File.ActiveSequence = active;

        return parsed;
    }

    auto FormatDirectorFile(const DirectorFile& file) -> std::string
    {
        std::string text{ k_FileHeader };

        for (const Shot& shot : file.Shots)
        {
            const std::string_view onOff{ shot.IsEnabled ? "on" : "off" };
            const std::string name{ SanitizeName(shot.Name) };
            const std::string end{ FormatEnd(shot.End) };

            switch (shot.Kind)
            {
            case ShotKind::Fixed:
                text += std::format("shot|{}|fixed|{}|{}|{}|{:.3f} {:.3f} {:.3f}|{:.3f} {:.3f}\n", shot.Id, name, onOff, end, shot.Eye.X, shot.Eye.Y, shot.Eye.Z,
                    shot.Yaw * k_DegreesPerRadian, shot.Pitch * k_DegreesPerRadian);
                break;

            case ShotKind::Orbit:
                text += std::format("shot|{}|orbit|{}|{}|{}|{:.3f} {:.3f} {:.3f}|{:.3f} {:.3f} {:.3f} {}\n", shot.Id, name, onOff, end, shot.Center.X,
                    shot.Center.Y, shot.Center.Z, shot.Radius, shot.Height, shot.StartDegrees, shot.DegreesPerSecond);
                break;

            case ShotKind::Pov:
                text += std::format("shot|{}|pov|{}|{}|{}\n", shot.Id, name, onOff, end);
                break;

            case ShotKind::Follow:
                text += std::format("shot|{}|follow|{}|{}|{}|{} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}|{}|{}\n", shot.Id, name, onOff, end,
                    FollowFrameName(shot.FollowFrameKind), shot.FollowAzimuth, shot.FollowElevation, shot.FollowDistance, shot.FollowSide, shot.FollowLookAhead,
                    shot.FollowSpin, shot.FollowLagSeconds, shot.FollowFrameLagSeconds, FollowRoleName(shot.FollowSubjectRole), shot.FollowSecond ? FollowRoleName(*shot.FollowSecond) : "none");
                break;
            }

            text += FormatMark(shot);
            text += FormatMoves(shot);
        }

        for (const Sequence& sequence : file.Sequences)
        {
            std::string ids{};
            for (const std::uint32_t id : sequence.ShotIds) ids += std::format("{}{}", ids.empty() ? "" : " ", id);

            text += std::format("sequence|{}|{}\n", SanitizeName(sequence.Name), ids);
        }

        if (!file.ActiveSequence.empty()) text += std::format("active|{}\n", SanitizeName(file.ActiveSequence));

        return text;
    }

    auto NextShotIdOf(const DirectorFile& file) -> std::uint32_t
    {
        std::uint32_t highest{ 0 };
        for (const Shot& shot : file.Shots) highest = (std::max)(highest, shot.Id);

        return highest + 1;
    }

    auto FindShotIndex(const DirectorFile& file, std::uint32_t id) -> std::optional<std::size_t>
    {
        const auto found{ std::ranges::find(file.Shots, id, &Shot::Id) };
        if (found == file.Shots.end()) return std::nullopt;

        return static_cast<std::size_t>(found - file.Shots.begin());
    }

    auto FindSequence(const DirectorFile& file, std::string_view name) -> const Sequence*
    {
        if (name.empty()) return nullptr;

        const auto found{ std::ranges::find_if(file.Sequences, [name](const Sequence& sequence) { return sequence.Name == name; }) };
        return found != file.Sequences.end() ? &*found : nullptr;
    }

    auto FindSequence(DirectorFile& file, std::string_view name) -> Sequence*
    {
        return const_cast<Sequence*>(FindSequence(std::as_const(file), name));
    }

    auto Playlist(const DirectorFile& file) -> ShotIndexList
    {
        ShotIndexList playlist{};
        const Sequence* sequence{ FindSequence(file, file.ActiveSequence) };

        if (sequence)
        {
            for (const std::uint32_t id : sequence->ShotIds)
            {
                const std::optional<std::size_t> index{ FindShotIndex(file, id) };
                if (index && file.Shots[*index].IsEnabled) playlist.push_back(*index);
            }

            return playlist;
        }

        for (std::size_t i{ 0 }; i < file.Shots.size(); ++i)
        {
            if (file.Shots[i].IsEnabled) playlist.push_back(i);
        }

        return playlist;
    }

    auto MoveShot(ShotList& shots, std::size_t from, std::size_t to) -> bool
    {
        return MoveWithin(shots, from, to);
    }

    auto MoveInSequence(Sequence& sequence, std::size_t from, std::size_t to) -> bool
    {
        return MoveWithin(sequence.ShotIds, from, to);
    }

    auto AddToSequence(Sequence& sequence, std::uint32_t id, std::size_t at) -> bool
    {
        const std::size_t slot{ (std::min)(at, sequence.ShotIds.size()) };
        sequence.ShotIds.insert(sequence.ShotIds.begin() + static_cast<std::ptrdiff_t>(slot), id);
        return true;
    }

    auto RemoveFromSequence(Sequence& sequence, std::size_t index) -> bool
    {
        if (index >= sequence.ShotIds.size()) return false;

        sequence.ShotIds.erase(sequence.ShotIds.begin() + static_cast<std::ptrdiff_t>(index));
        return true;
    }

    auto AddShot(DirectorFile& file, Shot shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        file.Shots.push_back(std::move(shot));

        if (Sequence* active{ FindSequence(file, file.ActiveSequence) }) active->ShotIds.push_back(id);
    }

    auto RemoveShot(DirectorFile& file, std::uint32_t id) -> bool
    {
        for (Sequence& sequence : file.Sequences) std::erase(sequence.ShotIds, id);

        const std::optional<std::size_t> index{ FindShotIndex(file, id) };
        if (!index) return false;

        file.Shots.erase(file.Shots.begin() + static_cast<std::ptrdiff_t>(*index));
        return true;
    }

    auto NewSequence(DirectorFile& file, std::string_view name) -> std::string
    {
        std::string unique{ UniqueSequenceName(file, SanitizeName(name), nullptr) };
        file.Sequences.push_back(Sequence{ .Name = unique });
        return unique;
    }

    auto RenameSequence(DirectorFile& file, std::string_view name, std::string_view newName) -> std::optional<std::string>
    {
        Sequence* sequence{ FindSequence(file, name) };
        const std::string clean{ SanitizeName(newName) };
        if (!sequence || clean.empty()) return std::nullopt;

        const bool isActive{ file.ActiveSequence == sequence->Name };
        sequence->Name = UniqueSequenceName(file, clean, sequence);

        if (isActive) file.ActiveSequence = sequence->Name;
        return sequence->Name;
    }

    auto DeleteSequence(DirectorFile& file, std::string_view name) -> bool
    {
        const Sequence* sequence{ FindSequence(file, name) };
        if (!sequence) return false;

        if (file.ActiveSequence == sequence->Name) file.ActiveSequence.clear();
        file.Sequences.erase(file.Sequences.begin() + (sequence - file.Sequences.data()));
        return true;
    }

    auto ImportShots(DirectorFile& file, const DirectorFile& source, std::span<const std::uint32_t> ids, std::span<const std::uint32_t> newIds) -> ImportCount
    {
        std::map<std::uint32_t, std::uint32_t> places{};
        return CopyShots(file, source, ids, newIds, places);
    }

    auto ImportSequence(DirectorFile& file, const DirectorFile& source, std::string_view name, std::span<const std::uint32_t> newIds) -> ImportCount
    {
        const Sequence* sequence{ FindSequence(source, name) };
        if (!sequence) return ImportCount{};

        std::map<std::uint32_t, std::uint32_t> places{};
        const ImportCount count{ CopyShots(file, source, sequence->ShotIds, newIds, places) };

        ShotIdList ids{};
        for (const std::uint32_t id : sequence->ShotIds)
        {
            if (const auto place{ places.find(id) }; place != places.end()) ids.push_back(place->second);
        }

        if (Sequence* own{ FindSequence(file, name) }) own->ShotIds = std::move(ids);
        else file.Sequences.push_back(Sequence{ .Name = std::string{ name }, .ShotIds = std::move(ids) });

        return count;
    }

    auto ListDirectorMaps(const std::filesystem::path& folder, std::string_view exceptKey) -> std::vector<std::string>
    {
        try
        {
            std::vector<std::string> keys{};
            std::error_code error{};
            for (std::filesystem::directory_iterator entry{ folder, error }; !error && entry != std::filesystem::directory_iterator{}; entry.increment(error))
            {
                std::error_code entryError{};
                if (!entry->is_regular_file(entryError) || entry->path().extension() != k_MapExtension) continue;

                std::string key{ entry->path().stem().string() };
                if (key != exceptKey) keys.push_back(std::move(key));
            }

            std::ranges::sort(keys);
            return keys;
        }
        catch (...)
        {
            // note: A name that cannot be converted, or no memory, gives no maps.
            return {};
        }
    }

    auto ReadDirectorMap(const std::filesystem::path& folder, std::string_view key) -> std::optional<DirectorFile>
    {
        try
        {
            std::ifstream file{ folder / std::format("{}{}", key, k_MapExtension), std::ios::binary };
            if (!file) return std::nullopt;

            const std::string text{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
            return ParseDirectorFile(text).File;
        }
        catch (...)
        {
            return std::nullopt;
        }
    }
}