module DevTools.Viewer.Recap.System;
import :Video;

import Common.Engine.Type;
import std;

namespace
{
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapPlay;
    using DevTools::Viewer::Theater::Type::SpeedPlan;
    using DevTools::Viewer::Theater::Type::SpeedPoint;

    using Common::Engine::Type::k_TicksPerSecond;
    using DevTools::Viewer::Theater::Type::k_MaxFilmSpeed;
    using DevTools::Viewer::Theater::Type::k_VideoClosingSeconds;

    // The speed in a play.
    constexpr double k_PlaySpeed{ 3.0 };

    // How gradually the speed changes around a play: the deviation of the curve that smooths it, in seconds of the film.
    constexpr double k_SmoothSeconds{ 2.2 };

    // The film between two points of a plan, in seconds.
    constexpr double k_PointSeconds{ 0.1 };

    // The halvings that find the fast speed: enough for a thousandth of it.
    constexpr int k_SpeedHalvings{ 20 };

    auto SecondsOf(const RecapMatch& match, std::uint32_t tick) -> double
    {
        return static_cast<double>(tick - (std::min)(match.FirstTick, tick)) / static_cast<double>(k_TicksPerSecond);
    }

    // return: How much of a play there is around a second of the film, from 0 to 1. The plays are apart, so theirs add up.
    auto PlayWeight(const RecapMatch& match, double seconds) -> double
    {
        double weight{ 0.0 };
        for (const RecapPlay& play : match.Plays)
        {
            const double scale{ k_SmoothSeconds * std::numbers::sqrt2 };
            weight += 0.5 * (std::erf((seconds - SecondsOf(match, play.FirstTick)) / scale) - std::erf((seconds - SecondsOf(match, play.LastTick)) / scale));
        }

        return (std::min)(weight, 1.0);
    }

    // return: The speed at a place of the film with that much of a play.
    auto SpeedAt(double weight, double fast) -> double
    {
        return std::exp(std::lerp(std::log(fast), std::log((std::min)(k_PlaySpeed, fast)), weight));
    }
}

namespace DevTools::Viewer::Recap::System
{
    auto MakeSpeedPlan(const RecapMatch& match, float videoSeconds) -> SpeedPlan
    {
        SpeedPlan plan{ .MatchFile = match.Path, .VideoSeconds = videoSeconds };
        const double length{ SecondsOf(match, match.LastTick) };
        if (length <= 0.0) return plan;

        // The weight in the middle of each step, which is as long as the others.
        const auto steps{ static_cast<std::size_t>(std::ceil(length / k_PointSeconds)) };
        const double step{ length / static_cast<double>(steps) };
        std::vector<double> weights(steps);
        for (std::size_t i{ 0 }; i < steps; ++i) weights[i] = PlayWeight(match, (static_cast<double>(i) + 0.5) * step);

        const double wanted{ static_cast<double>(videoSeconds) - static_cast<double>(k_VideoClosingSeconds) };
        double slow{ 1.0 };
        double fast{ k_MaxFilmSpeed };
        for (int i{ 0 }; i < k_SpeedHalvings; ++i)
        {
            const double middle{ (slow + fast) * 0.5 };
            double seconds{ 0.0 };
            for (const double weight : weights) seconds += step / SpeedAt(weight, middle);
            (seconds > wanted ? slow : fast) = middle;
        }

        plan.FastSpeed = fast;
        plan.Points.reserve(steps + 1);
        plan.Points.push_back(SpeedPoint{});
        for (std::size_t i{ 0 }; i < steps; ++i)
        {
            plan.Points.push_back(SpeedPoint{ .Video = plan.Points.back().Video + step / SpeedAt(weights[i], fast), .Film = static_cast<double>(i + 1) * step });
        }

        return plan;
    }

    auto VideoPlanService::Follow(const std::optional<TheaterFilmTick>& film) -> bool
    {
        if (!film) return false;

        const float seconds{ m_TheaterStore.GetControls().VideoSeconds };
        if (seconds <= 0.0f)
        {
            m_Asked.reset();
            return false;
        }

        const std::shared_ptr<const SpeedPlan> plan{ m_TheaterStore.GetSpeedPlan() };
        if (plan && plan->MatchFile == film->MatchFile && plan->VideoSeconds == seconds) return false;

        const std::shared_ptr<const RecapMatch> match{ m_RecapStore.GetMatch() };
        if (match && match->Path == film->MatchFile)
        {
            m_TheaterStore.SetSpeedPlan(std::make_shared<const SpeedPlan>(MakeSpeedPlan(*match, seconds)));
            return false;
        }

        const std::pair<std::uint64_t, float> asked{ film->Load, seconds };
        return std::exchange(m_Asked, asked) != asked;
    }
}