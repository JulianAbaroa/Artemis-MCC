module DevTools.Viewer.Director.System;
import :SceneClock;
import :Paths;

import Animation.Clip.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using std::chrono::duration;
    using std::chrono::steady_clock;

    using Animation::Clip::Type::AnimationClip;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::SceneStart;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::StageActor;

    using DevTools::Viewer::Director::Type::k_LoopMarginSeconds;
    using DevTools::Viewer::Director::Type::k_PathWaitSeconds;
    using DevTools::Viewer::Director::Type::k_SceneStillSeconds;

    // How long before the end of a loop is its last moment, in seconds: at the end it is at its start again.
    constexpr double k_LoopEndGap{ 1e-6 };
}

namespace DevTools::Viewer::Director::System
{
    auto SceneClock::Reset() -> void
    {
        // note: Only the hold of the shot is let go. Another one is of who put it there since.
        if (m_Held)
        {
            const auto hold{ m_ClockStore.GetHold(m_Actor) };
            if (hold && hold->Gesture.empty() && hold->Seconds == *m_Held) m_ClockStore.GoOn(m_Actor);
        }

        m_Held.reset();
        m_OldClip.reset();
        m_Actor = 0;
        m_Clip.clear();
        m_IsOn = false;
        m_IsWaiting = false;
        m_Problem.clear();
    }

    auto SceneClock::Forget() -> void
    {
        m_Starts.clear();
    }

    auto SceneClock::Ask(const Shot& shot, const DirectorInput& input) -> bool
    {
        const StageActor* const found{ shot.Scene ? FindStageActor(input.Actors, shot.Scene->Actor) : nullptr };
        const bool isPlaying{ found != nullptr && !found->Clip.empty() };
        const std::uint32_t actor{ isPlaying ? found->Id : 0 };
        const std::string clip{ isPlaying ? found->Clip : std::string{} };

        bool isChanged{ actor != m_Actor || clip != m_Clip };
        if (isChanged)
        {
            m_OldClip = actor == m_Actor ? this->FindClip() : nullptr;
            m_Actor = actor;
            m_Clip = clip;
            m_IsOn = false;
            m_IsWaiting = actor != 0;
            m_Since = input.Now;
        }

        const std::shared_ptr<const AnimationClip> playing{ this->FindClip() };
        const bool isOn{ playing && playing != m_OldClip && m_ClockStore.GetClock(m_Actor) };
        if (isOn != m_IsOn)
        {
            m_IsOn = isOn;
            m_IsWaiting = !isOn;
            if (isOn) m_OldClip.reset();
            m_Since = input.Now;
            isChanged = true;
        }
        if (m_IsWaiting)
        {
            if (!input.HasRoster) m_Since = input.Now;

            m_IsWaiting = duration<double>(input.Now - m_Since).count() < k_PathWaitSeconds;
            isChanged = isChanged || !m_IsWaiting;
            if (!m_IsWaiting) m_OldClip.reset();
        }

        m_Problem.clear();
        if (!shot.Scene) return isChanged;

        const std::string& name{ shot.Scene->Actor };
        if (m_IsWaiting) m_Problem = std::format("the shot waits for the actor {}, which was not drawn yet with its clip", name);
        else if (found == nullptr) m_Problem = std::format("the actor {} is not in the scene of the Animator, so the shot goes by its usual time", name);
        else if (!isPlaying) m_Problem = std::format("the actor {} plays no clip or is not visible, so the shot goes by its usual time", name);
        else if (!m_IsOn) m_Problem = std::format("the actor {} was not drawn with its clip, so the shot goes by its usual time", name);
        else if (!playing->IsLooping && shot.Scene->StartSeconds && *shot.Scene->StartSeconds > playing->Duration) m_Problem = std::format("the shot starts after the end of the clip of {}, which lasts {:.2f} s", name, playing->Duration);
        else if (std::ranges::count(input.Actors, name, &StageActor::Name) > 1) m_Problem = std::format("the scene has more than one actor {}: the first one is used", name);
        return isChanged;
    }

    auto SceneClock::IsOn() const -> bool
    {
        return m_IsOn;
    }

    auto SceneClock::IsWaiting() const -> bool
    {
        return m_IsWaiting;
    }

    auto SceneClock::GetActor() const -> std::uint32_t
    {
        return m_Actor;
    }

    auto SceneClock::GetProblem() const -> const std::string&
    {
        return m_Problem;
    }

    auto SceneClock::FindStart(const Shot& shot, bool isRetake) const -> std::optional<double>
    {
        if (shot.Scene && shot.Scene->StartSeconds) return shot.Scene->StartSeconds;
        if (!isRetake) return std::nullopt;

        const auto kept{ m_Starts.find(shot.Id) };
        if (kept != m_Starts.end() && kept->second.Actor == m_Actor && kept->second.Clip == m_Clip) return kept->second.Seconds;

        const auto clock{ m_ClockStore.GetClock(m_Actor) };
        return clock ? clock->Elapsed : 0.0;
    }

    auto SceneClock::PutAt(double seconds) -> void
    {
        m_ClockStore.PlayFrom(m_Actor, this->Wrap(seconds), m_Clip);
    }

    auto SceneClock::Start(std::uint32_t shotId, steady_clock::time_point now, double late) -> void
    {
        const auto clock{ m_ClockStore.GetClock(m_Actor) };
        m_Last = clock ? clock->Elapsed : 0.0;
        m_Start = m_Last - late;
        m_Looped = 0.0;
        m_ShotId = shotId;
        m_MovedAt = now;
        this->KeepStart();
    }

    auto SceneClock::Step(steady_clock::time_point now) -> void
    {
        const auto clock{ m_ClockStore.GetClock(m_Actor) };
        if (!clock) return;

        const double before{ std::exchange(m_Last, clock->Elapsed) };
        if (m_Last != before || m_ClockStore.GetHold(m_Actor)) m_MovedAt = now;
        if (m_Problem.empty() && duration<double>(now - m_MovedAt).count() >= k_SceneStillSeconds)
        {
            m_Problem = "the actor of the shot stands still: its time is stopped, it is not being drawn or its clip has no speed";
        }

        if (const std::shared_ptr<const AnimationClip> clip{ m_Last < before ? this->FindClip() : nullptr })
        {
            // The part that goes around: the one that is repeated, or all of a loop.
            const auto section{ m_ClockStore.GetSection(m_Actor) };
            const double first{ section ? section->First : 0.0 };
            const double last{ section ? (std::min)(section->Last, clip->Duration) : clip->IsLooping ? clip->Duration : 0.0 };

            // note: A frame may be a good part of a short one, so there any step back is the way around.
            const double span{ last - first };
            const double margin{ span > 2.0 * k_LoopMarginSeconds ? k_LoopMarginSeconds : span };
            if (before > last - margin && before <= last && m_Last < first + margin && m_Last >= first) m_Looped += span;
        }
        if (m_Last + m_Looped >= m_Start) return;

        m_Start = m_Last;
        m_Looped = 0.0;
        this->KeepStart();
    }

    auto SceneClock::GetElapsed() const -> double
    {
        return (std::max)(0.0, m_Last + m_Looped - m_Start);
    }

    auto SceneClock::HoldAt(double elapsed) -> double
    {
        const std::shared_ptr<const AnimationClip> clip{ this->FindClip() };
        double seconds{ this->Wrap(m_Start + elapsed - m_Looped) };
        if (!clip || seconds > clip->Duration) return seconds;

        const bool isAtEnd{ seconds < k_LoopEndGap || seconds > clip->Duration - k_LoopEndGap };
        if (clip->IsLooping && elapsed > 0.0 && isAtEnd) seconds = clip->Duration - k_LoopEndGap;

        m_ClockStore.Stop(ActorHold{ .Actor = m_Actor, .Seconds = seconds });
        m_Held = seconds;
        return seconds;
    }

    auto SceneClock::FindClip() const -> std::shared_ptr<const AnimationClip>
    {
        const auto model{ m_Actor != 0 ? m_ModelStore.Find(m_Actor) : nullptr };
        return model && model->Clip.Clip && model->Clip.Clip->Duration > 0.0 ? model->Clip.Clip : nullptr;
    }

    auto SceneClock::Wrap(double seconds) const -> double
    {
        const std::shared_ptr<const AnimationClip> clip{ this->FindClip() };
        if (!clip || !clip->IsLooping) return (std::max)(seconds, 0.0);
        if (seconds >= 0.0 && seconds <= clip->Duration) return seconds;

        const double inside{ std::fmod(seconds, clip->Duration) };
        return inside < 0.0 ? inside + clip->Duration : inside;
    }

    auto SceneClock::KeepStart() -> void
    {
        m_Starts.insert_or_assign(m_ShotId, SceneStart{ .Actor = m_Actor, .Clip = m_Clip, .Seconds = this->Wrap(m_Start) });
    }
}