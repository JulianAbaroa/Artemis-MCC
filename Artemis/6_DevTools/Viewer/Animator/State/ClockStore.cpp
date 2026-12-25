module DevTools.Viewer.Animator.State;
import :Clock;

import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using DevTools::Viewer::Animator::Type::ActorClock;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ClipSection;
    using DevTools::Viewer::Animator::Type::TimeRequest;

    using DevTools::Viewer::Animator::Type::k_MinSection;

    // return: A second a clip can be at: not before its start, and a number.
    auto CleanSeconds(double seconds) -> double
    {
        return std::isfinite(seconds) ? (std::max)(seconds, 0.0) : 0.0;
    }
}

namespace DevTools::Viewer::Animator::State
{
    auto ClockStore::PlayFrom(std::uint32_t actor, double seconds, std::string clip) -> void
    {
        const double start{ CleanSeconds(seconds) };
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Requests.insert_or_assign(actor, TimeRequest{ .Start = start, .Clip = std::move(clip) });
        ActorClock& clock{ m_Clocks[actor] };
        clock.Seconds = start;
        clock.Elapsed = start;
    }

    auto ClockStore::GetClock(std::uint32_t actor) const -> std::optional<ActorClock>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Clocks.find(actor) };
        return found != m_Clocks.end() ? std::optional{ found->second } : std::nullopt;
    }

    auto ClockStore::Stop(const ActorHold& hold) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        TimeRequest& request{ m_Requests[hold.Actor] };
        request.Hold = hold;
        request.Hold->Seconds = CleanSeconds(hold.Seconds);
        request.Start.reset();
    }

    auto ClockStore::GoOn(std::uint32_t actor) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Requests.find(actor) };
        if (found != m_Requests.end()) found->second.Hold.reset();
    }

    auto ClockStore::GetHold(std::uint32_t actor) const -> std::optional<ActorHold>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Requests.find(actor) };
        return found != m_Requests.end() ? found->second.Hold : std::nullopt;
    }

    auto ClockStore::SetSection(std::uint32_t actor, const std::optional<ClipSection>& section) -> void
    {
        if (section && !(section->First >= 0.0 && std::isfinite(section->Last) && section->Last - section->First >= k_MinSection)) return;

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Requests[actor].Section = section;
    }

    auto ClockStore::GetSection(std::uint32_t actor) const -> std::optional<ClipSection>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Requests.find(actor) };
        return found != m_Requests.end() ? found->second.Section : std::nullopt;
    }

    auto ClockStore::TakeRequest(std::uint32_t actor, std::string_view clip) -> TimeRequest
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Requests.find(actor) };
        if (found == m_Requests.end()) return TimeRequest{};

        TimeRequest taken{ found->second };
        if (taken.Clip.empty() || taken.Clip == clip) found->second.Start.reset();
        else taken.Start.reset();
        return taken;
    }

    auto ClockStore::SetClock(std::uint32_t actor, const ActorClock& clock) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (m_Kept && !std::ranges::contains(*m_Kept, actor)) return;

        const auto asked{ m_Requests.find(actor) };
        if (asked != m_Requests.end() && asked->second.Start) return;

        m_Clocks.insert_or_assign(actor, clock);
    }

    auto ClockStore::Keep(std::span<const std::uint32_t> actors) -> void
    {
        const auto isGone = [actors](const auto& entry) { return !std::ranges::contains(actors, entry.first); };
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Kept = std::vector<std::uint32_t>(actors.begin(), actors.end());
        std::erase_if(m_Requests, isGone);
        std::erase_if(m_Clocks, isGone);
    }
}