#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Common.Team.Type;
import Blam.MapModel.Definitions.Type;
import Blam.Layout.Object.Type;
import Blam.Runtime.Object.Type;
import Perception.Details.Type;
import Perception.Players.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.System;
import Tests.Support.Bench;
import Tests.Support.FilmPass;
import Tests.Support.Pipeline;
import std;

// Where a head looks (TV4 D2, R1): a ghost has no aim, only its nodes, so the look of a track comes from the node of the head. This bench compares every axis of
// that node, and the one fixed direction in it that fits best, with the aim of the engine (Body::Aim) in the films of the goldens. The table goes to stdout and to
// build/bench/head_look.txt.

namespace
{
    namespace VecMath = Common::Math::System;

    using Common::Math::Type::Vec3;
    using Blam::MapModel::Definitions::Type::Bipd::Bipd;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using DevTools::Viewer::Director::System::LookFrom;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::Pipeline::Chain;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Viewer::Director::Type::k_HeadLook;
    using DevTools::Viewer::Director::Type::k_SpartanHeadingNode;
    using DevTools::Viewer::Director::Type::k_SpartanParents;

    constexpr std::array<std::string_view, 11> k_Films{ "armas_a", "armas_b", "cgb_displace_1min", "ctf_c", "ctf_d", "explosivos", "lifts",
        "powerups", "suelo", "BenchFilms/alien8v8", "BenchFilms/forge650" };

    // Only one record in this many goes through the pipeline: the look of a head does not depend on history.
    constexpr std::size_t k_RecordEvery{ 32 };

    // Speed in the plane, as the engine gives it, over which an agent has a heading.
    constexpr float k_HeadingSpeed{ 1.0f };

    // Degrees that k_HeadLook may be from the aim at the 90th percentile of every sample.
    constexpr double k_MaxError{ 15.0 };

    constexpr double k_Degrees{ 180.0 / std::numbers::pi };

    // The three axes of a node in the world: forward, left and up.
    using Axes = std::array<Vec3, 3>;

    struct LookSample
    {
        std::size_t Film{};
        std::uint32_t Player{};
        std::size_t Record{};
        std::string Tag{};
        std::int16_t HeadNode{};
        std::size_t NodeCount{};
        bool IsCarrying{};
        Vec3 Aim{};
        Vec3 Velocity{};
        Vec3 Position{};
        Axes Head{};
        std::vector<Axes> Nodes{};
    };

    struct FilmLooks
    {
        std::string Skip{};
        std::string Error{};
        std::vector<LookSample> Samples{};
        std::size_t InVehicle{};
    };

    auto AxesOf(const BoneMatrix& node) -> Axes
    {
        Axes axes{};
        for (std::size_t axis{ 0 }; axis < axes.size(); ++axis)
        {
            const std::size_t first{ axis * 3 };
            axes[axis] = VecMath::Normalize(Vec3{ node.Rotation[first], node.Rotation[first + 1], node.Rotation[first + 2] }, Vec3{});
        }
        return axes;
    }

    auto ToNode(const Axes& axes, const Vec3& world) -> Vec3
    {
        return Vec3{ VecMath::Dot(axes[0], world), VecMath::Dot(axes[1], world), VecMath::Dot(axes[2], world) };
    }

    auto ToWorld(const Axes& axes, const Vec3& local) -> Vec3
    {
        return VecMath::Add(VecMath::Add(VecMath::Scale(axes[0], local.X), VecMath::Scale(axes[1], local.Y)), VecMath::Scale(axes[2], local.Z));
    }

    auto AngleOf(const Vec3& a, const Vec3& b) -> double
    {
        return std::acos(std::clamp(static_cast<double>(VecMath::Dot(a, b)), -1.0, 1.0)) * k_Degrees;
    }

    auto HeadingAngle(const Vec3& a, const Vec3& b) -> double
    {
        const double difference{ (std::atan2(static_cast<double>(a.Y), static_cast<double>(a.X)) - std::atan2(static_cast<double>(b.Y), static_cast<double>(b.X))) * k_Degrees };
        return std::abs(std::remainder(difference, 360.0));
    }

    auto PitchOf(const Vec3& direction) -> double
    {
        return std::asin(std::clamp(static_cast<double>(direction.Z), -1.0, 1.0)) * k_Degrees;
    }

    auto Observe(FilmLooks& looks, std::size_t film, const Chain& chain, std::size_t record) -> void
    {
        const auto players{ chain.m_Environment.m_PlayersStore.Acquire() };
        const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
        const auto objectives{ chain.m_Environment.m_ObjectiveDetailsStore.Acquire() };
        if (!players || !objects) return;

        for (const auto& player : players->Rows)
        {
            if (!player.IsAlive()) continue;

            const auto object{ objects->find(player.BipedHandle) };
            if (object == objects->end()) continue;

            if (object->second.ParentHandle != k_NoHandle)
            {
                ++looks.InVehicle;
                continue;
            }

            const Bipd* definition{ chain.m_Resolved.m_DefinitionsStore.m_Bipd.Get(object->second.TagName) };
            const auto* bones{ chain.m_Tables.m_BoneMatricesStore.Get(player.BipedHandle) };
            if (!definition || !bones || definition->HeadNodeIndex < 0 || static_cast<std::size_t>(definition->HeadNodeIndex) >= bones->Matrices.size()) continue;

            LookSample sample{ .Film = film, .Player = player.Handle, .Record = record, .Tag = object->second.TagName, .HeadNode = definition->HeadNodeIndex,
                .NodeCount = bones->Matrices.size(), .Aim = VecMath::Normalize(player.Body->Aim, Vec3{}), .Velocity = player.Body->OwnVelocity,
                .Position = object->second.WorldOrigin };
            if (!(VecMath::Length(sample.Aim) > 0.5f)) continue;

            sample.IsCarrying = objectives && std::ranges::any_of(objectives->Flags, [&player](const auto& flag) { return flag.second.CarrierPlayer == player.Handle; });
            sample.Head = AxesOf(bones->Matrices[static_cast<std::size_t>(definition->HeadNodeIndex)]);
            for (const BoneMatrix& node : bones->Matrices) sample.Nodes.push_back(AxesOf(node));
            looks.Samples.push_back(std::move(sample));
        }
    }

    auto MeasureFilm(std::size_t film) -> FilmLooks
    {
        FilmLooks looks{};
        const FilmOutcome outcome{ RunFilmPass(k_Films[film], false, [&](const Chain& chain, std::size_t record) { Observe(looks, film, chain, record); }, {}, k_RecordEvery) };
        looks.Skip = outcome.Skip;
        looks.Error = outcome.Error;
        return looks;
    }

    struct Percentiles
    {
        std::size_t N{};
        double P50{};
        double P90{};
        double P99{};
    };

    auto PercentilesOf(std::vector<double> values) -> Percentiles
    {
        if (values.empty()) return {};

        std::ranges::sort(values);
        const auto at{ [&values](double fraction) { return values[static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1))]; } };
        return Percentiles{ values.size(), at(0.5), at(0.9), at(0.99) };
    }

    using SampleRefs = std::vector<const LookSample*>;

    // return: How far the look made by lookOf is from the aim, as a line of the report. A look with no length does not count.
    template <typename TLook>
    auto ErrorLine(std::string_view name, const SampleRefs& samples, const TLook& lookOf) -> std::string
    {
        std::vector<double> angles{};
        std::vector<double> headings{};
        for (const LookSample* sample : samples)
        {
            const Vec3 look{ lookOf(*sample) };
            if (!(VecMath::Length(look) > 0.5f)) continue;

            angles.push_back(AngleOf(look, sample->Aim));
            headings.push_back(HeadingAngle(look, sample->Aim));
        }

        const Percentiles angle{ PercentilesOf(std::move(angles)) };
        const Percentiles heading{ PercentilesOf(std::move(headings)) };
        return std::format("  {:<26} n={:<6} angle p50={:>6.1f} p90={:>6.1f} p99={:>6.1f}   heading p50={:>6.1f} p90={:>6.1f} p99={:>6.1f}", name, angle.N, angle.P50,
            angle.P90, angle.P99, heading.P50, heading.P90, heading.P99);
    }

    auto MeanInNode(const SampleRefs& samples, std::size_t node, const std::function<bool(const LookSample&)>& isTaken) -> Vec3
    {
        std::array<double, 3> sum{};
        std::size_t count{ 0 };
        for (const LookSample* sample : samples)
        {
            if (!isTaken(*sample)) continue;

            const Vec3 local{ ToNode(sample->Nodes[node], sample->Aim) };
            sum[0] += local.X;
            sum[1] += local.Y;
            sum[2] += local.Z;
            ++count;
        }

        const double scale{ count == 0 ? 0.0 : 1.0 / static_cast<double>(count) };
        return Vec3{ static_cast<float>(sum[0] * scale), static_cast<float>(sum[1] * scale), static_cast<float>(sum[2] * scale) };
    }

    auto HeadLook(const LookSample& sample, std::size_t axis, float sign) -> Vec3
    {
        return VecMath::Scale(sample.Head[axis], sign);
    }

    // return: The look the track of a ghost has: the inclination of the head and the heading of the node of the spartan that is always level (DA0545).
    auto TrackLook(const LookSample& sample) -> Vec3
    {
        const Vec3 head{ ToWorld(sample.Head, k_HeadLook) };
        if (sample.NodeCount != k_SpartanParents.size()) return head;

        const Axes& heading{ sample.Nodes[k_SpartanHeadingNode] };
        return LookFrom(head, heading[0], heading[2]);
    }

    // return: The heading of the motion, nothing under k_HeadingSpeed.
    auto HeadingOf(const LookSample& sample) -> Vec3
    {
        const Vec3 flat{ sample.Velocity.X, sample.Velocity.Y, 0.0f };
        return VecMath::Length(flat) > k_HeadingSpeed ? VecMath::Normalize(flat, Vec3{}) : Vec3{};
    }

    // The tables of a group of samples of one biped.
    auto Report(std::string_view name, const SampleRefs& samples, std::vector<std::string>& report) -> void
    {
        report.push_back("");
        report.push_back(std::format("{}: {} samples", name, samples.size()));
        if (samples.empty()) return;

        constexpr std::array<std::string_view, 3> names{ "forward", "left", "up" };
        for (std::size_t axis{ 0 }; axis < names.size(); ++axis)
        {
            for (const float sign : { 1.0f, -1.0f })
            {
                report.push_back(ErrorLine(std::format("head {}{}", sign > 0.0f ? "+" : "-", names[axis]), samples,
                    [axis, sign](const LookSample& sample) { return HeadLook(sample, axis, sign); }));
            }
        }

        // The direction fitted for a film never sees that film.
        const std::size_t head{ static_cast<std::size_t>(samples.front()->HeadNode) };
        std::array<Vec3, k_Films.size()> fits{};
        for (std::size_t film{ 0 }; film < fits.size(); ++film)
        {
            fits[film] = VecMath::Normalize(MeanInNode(samples, head, [film](const LookSample& sample) { return sample.Film != film; }), Vec3{});
        }
        report.push_back(ErrorLine("head, fitted elsewhere", samples, [&fits](const LookSample& sample) { return ToWorld(sample.Head, fits[sample.Film]); }));

        report.push_back(ErrorLine("head, k_HeadLook", samples, [](const LookSample& sample) { return ToWorld(sample.Head, k_HeadLook); }));

        report.push_back(ErrorLine("the track, node 3 and head", samples, TrackLook));

        const Vec3 all{ MeanInNode(samples, head, [](const LookSample&) { return true; }) };
        report.push_back(std::format("  the mean aim in the head node is ({:.3f}, {:.3f}, {:.3f}), length {:.3f}", all.X, all.Y, all.Z, VecMath::Length(all)));

        report.push_back(ErrorLine("heading of the motion", samples, HeadingOf));

        // The nodes that follow the aim best with some fixed direction: the length of the mean is 1 when it never moves in the node.
        std::vector<std::pair<float, std::size_t>> nodes{};
        for (std::size_t node{ 0 }; node < samples.front()->NodeCount; ++node) nodes.emplace_back(VecMath::Length(MeanInNode(samples, node, [](const LookSample&) { return true; })), node);
        std::ranges::sort(nodes, std::greater{});
        std::string best{ "  steadiest nodes:" };
        for (std::size_t index{ 0 }; index < (std::min)(nodes.size(), std::size_t{ 8 }); ++index) best += std::format(" {}={:.3f}", nodes[index].second, nodes[index].first);
        report.push_back(best);

        for (std::size_t index{ 0 }; index < (std::min)(nodes.size(), std::size_t{ 8 }); ++index)
        {
            const Vec3 aim{ VecMath::Normalize(MeanInNode(samples, nodes[index].second, [](const LookSample&) { return true; }), Vec3{}) };
            report.push_back(std::format("    node {}: the aim is ({:.3f}, {:.3f}, {:.3f})", nodes[index].second, aim.X, aim.Y, aim.Z));
        }

        // The spine and the neck share how far the aim is up or down, so the head may follow only a part of it.
        constexpr std::array<double, 8> edges{ -91.0, -45.0, -25.0, -10.0, 10.0, 25.0, 45.0, 91.0 };
        for (std::size_t edge{ 1 }; edge < edges.size(); ++edge)
        {
            SampleRefs taken{};
            for (const LookSample* sample : samples)
            {
                const double pitch{ PitchOf(sample->Aim) };
                if (pitch < edges[edge - 1] || pitch >= edges[edge]) continue;

                taken.push_back(sample);
            }
            const std::string bin{ std::format("  aim pitch {:.0f} to {:.0f}", edges[edge - 1], edges[edge]) };
            report.push_back(ErrorLine(bin, taken, [](const LookSample& sample) { return ToWorld(sample.Head, k_HeadLook); }));
            report.push_back(ErrorLine("    the track", taken, TrackLook));
            report.push_back(ErrorLine("    head -left", taken, [](const LookSample& sample) { return HeadLook(sample, 1, -1.0f); }));
            report.push_back(ErrorLine("    motion", taken, HeadingOf));

            // The steadiest nodes with the direction fitted to every sample.
            for (std::size_t index{ 0 }; index < (std::min)(nodes.size(), std::size_t{ 8 }); ++index)
            {
                const std::size_t node{ nodes[index].second };
                const Vec3 aim{ VecMath::Normalize(MeanInNode(samples, node, [](const LookSample&) { return true; }), Vec3{}) };
                if (node != head) report.push_back(ErrorLine(std::format("    node {}", node), taken, [node, &aim](const LookSample& sample) { return ToWorld(sample.Nodes[node], aim); }));
            }
        }
    }
}

TEST(DISABLED_HeadLookTests, WhichAxisOfTheHeadFollowsTheAim)
{
    std::vector<std::future<FilmLooks>> jobs{};
    for (std::size_t film{ 0 }; film < k_Films.size(); ++film) jobs.push_back(std::async(std::launch::async, MeasureFilm, film));

    std::vector<std::string> report{ std::format("The look of the head against the aim of the engine, degrees, a record every {}, {}.", k_RecordEvery, Tests::Support::Bench::Configuration()) };
    std::vector<FilmLooks> films{};
    std::string skipped{};
    for (std::size_t film{ 0 }; film < jobs.size(); ++film)
    {
        films.push_back(jobs[film].get());
        const FilmLooks& looks{ films.back() };
        EXPECT_TRUE(looks.Error.empty()) << k_Films[film] << ": " << looks.Error;
        if (!looks.Skip.empty()) skipped = std::string{ k_Films[film] } + ": " + looks.Skip;

        const auto carrying{ std::ranges::count_if(looks.Samples, &LookSample::IsCarrying) };
        report.push_back(std::format("Film {}: {} samples, {} with a flag, {} in a vehicle (left out){}", k_Films[film], looks.Samples.size(), carrying, looks.InVehicle,
            looks.Skip.empty() ? "" : ", skipped: " + looks.Skip));
    }

    // Seconds of a tick by the velocity: the distance between two records over the speed tells whether the engine gives it by second or by tick.
    std::vector<double> ratios{};
    std::map<std::string, SampleRefs> bipeds{};
    for (const FilmLooks& looks : films)
    {
        std::unordered_map<std::uint32_t, const LookSample*> last{};
        for (const LookSample& sample : looks.Samples)
        {
            bipeds[std::format("{} ({} nodes, head {})", sample.Tag, sample.NodeCount, sample.HeadNode)].push_back(&sample);

            const LookSample* const before{ std::exchange(last[sample.Player], &sample) };
            const double speed{ VecMath::Length(sample.Velocity) };
            if (before && sample.Record == before->Record + k_RecordEvery && speed > 0.02) ratios.push_back(VecMath::Distance(before->Position, sample.Position) / speed / k_RecordEvery);
        }
    }
    const Percentiles ratio{ PercentilesOf(ratios) };
    report.push_back(std::format("Distance by record over the speed: p50={:.4f} (1/60 = {:.4f} by second, 1 by tick), n={}", ratio.P50, 1.0 / 60.0, ratio.N));

    std::size_t measured{ 0 };
    EXPECT_NEAR(VecMath::Length(k_HeadLook), 1.0f, 0.001f);
    for (const auto& [name, samples] : bipeds)
    {
        std::vector<double> errors{};
        std::vector<double> tracks{};
        std::vector<double> headHeadings{};
        std::vector<double> trackHeadings{};
        for (const LookSample* sample : samples)
        {
            const Vec3 head{ ToWorld(sample->Head, k_HeadLook) };
            const Vec3 track{ TrackLook(*sample) };
            errors.push_back(AngleOf(head, sample->Aim));
            tracks.push_back(AngleOf(track, sample->Aim));
            headHeadings.push_back(HeadingAngle(head, sample->Aim));
            trackHeadings.push_back(HeadingAngle(track, sample->Aim));
        }
        EXPECT_LE(PercentilesOf(std::move(errors)).P90, k_MaxError) << name;
        EXPECT_LE(PercentilesOf(std::move(tracks)).P90, k_MaxError) << name;

        // The heading is what the level node is for. How far the look is up or down still is the one of the head, and so most of the whole angle.
        const Percentiles head{ PercentilesOf(std::move(headHeadings)) };
        const Percentiles track{ PercentilesOf(std::move(trackHeadings)) };
        EXPECT_LE(track.P50, head.P50) << name;
        EXPECT_LE(track.P90, head.P90) << name;

        measured += samples.size();
        Report(name, samples, report);

        const auto part{ [&samples](const auto& isTaken)
        {
            SampleRefs taken{};
            std::ranges::copy_if(samples, std::back_inserter(taken), isTaken);
            return taken;
        } };
        Report(name + ", with a flag", part([](const LookSample* sample) { return sample->IsCarrying; }), report);
        Report(name + ", moving", part([](const LookSample* sample) { return VecMath::Length(Vec3{ sample->Velocity.X, sample->Velocity.Y, 0.0f }) > k_HeadingSpeed; }), report);
    }

    const std::filesystem::path file{ Tests::Support::Bench::WriteReport("head_look.txt", report) };
    for (const std::string& line : report) std::println("{}", line);
    EXPECT_FALSE(file.empty());
    if (measured == 0 && !skipped.empty()) GTEST_SKIP() << skipped;
    EXPECT_GT(measured, 0u);
}