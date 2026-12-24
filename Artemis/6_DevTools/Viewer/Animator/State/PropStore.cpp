module DevTools.Viewer.Animator.State;
import :Props;

import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropMoment;
}

namespace DevTools::Viewer::Animator::State
{
    auto PropStore::Publish(std::vector<Prop> props) -> void
    {
        auto shared{ std::make_shared<const std::vector<Prop>>(std::move(props)) };
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Props = std::move(shared);
        std::erase_if(m_Moments, [this](const auto& moment) { return !std::ranges::contains(*m_Props, moment.first, &Prop::Id); });
    }

    auto PropStore::Share() const -> std::shared_ptr<const std::vector<Prop>>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Props;
    }

    auto PropStore::SetMoment(PropMoment moment) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!std::ranges::contains(*m_Props, moment.Prop, &Prop::Id)) return;

        const std::uint32_t prop{ moment.Prop };
        m_Moments.insert_or_assign(prop, std::move(moment));
    }

    auto PropStore::GetMoment(std::uint32_t prop) const -> std::optional<PropMoment>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Moments.find(prop) };
        return found != m_Moments.end() ? std::optional{ found->second } : std::nullopt;
    }

    auto PropStore::SetHold(std::optional<ActorHold> hold) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Hold = std::move(hold);
    }

    auto PropStore::GetHold() const -> std::optional<ActorHold>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Hold;
    }
}