module DevTools.Viewer.Animator.State;
import :ActorModel;

import Blam.Layout.Object.Type;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using DevTools::Viewer::Animator::Type::ActorModel;

    auto IsSamePlace(const BoneMatrix& a, const BoneMatrix& b) -> bool
    {
        return a.Scale == b.Scale && a.Rotation == b.Rotation && a.Translation == b.Translation;
    }
}

namespace DevTools::Viewer::Animator::State
{
    auto ActorModelStore::Publish(ActorModel model) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (m_Kept && !std::ranges::contains(*m_Kept, model.Actor)) return;

        std::shared_ptr<const ActorModel>& kept{ m_Models[model.Actor] };
        if (kept && kept->Body == model.Body && kept->Clip.Clip == model.Clip.Clip && kept->Clip.List == model.Clip.List && IsSamePlace(kept->Root, model.Root)) return;

        model.Stamp = m_NextStamp++;
        kept = std::make_shared<const ActorModel>(std::move(model));
    }

    auto ActorModelStore::Find(std::uint32_t actor) const -> std::shared_ptr<const ActorModel>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Models.find(actor) };
        return found != m_Models.end() ? found->second : nullptr;
    }

    auto ActorModelStore::Keep(std::span<const std::uint32_t> actors) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Kept = std::vector<std::uint32_t>(actors.begin(), actors.end());
        std::erase_if(m_Models, [actors](const auto& entry) { return !std::ranges::contains(actors, entry.first); });
    }

    auto ActorModelStore::Clear() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Models.clear();
    }
}