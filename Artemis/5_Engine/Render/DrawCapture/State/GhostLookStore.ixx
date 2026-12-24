export module Engine.Render.DrawCapture.State:Look;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::State
{
    // The looks with a name (AN.1): the ones read from disk and the ones kept in this session, the request of the panel to keep one and what became of it.
    // note: Everything is behind a mutex. The panel asks on the thread of Present, the engine path (EntryInjectionService) copies the datum on the render thread.
    class GhostLookStore
    {
    private:
        using GhostLook = Engine::Render::DrawCapture::Type::GhostLook;
        using GhostLookRequest = Engine::Render::DrawCapture::Type::GhostLookRequest;

    public:
        GhostLookStore() = default;
        ~GhostLookStore() = default;

        GhostLookStore(const GhostLookStore&) = delete;
        auto operator=(const GhostLookStore&) -> GhostLookStore& = delete;

        // Keeps a look, in the place of the one with its name.
        // return: Its id, never k_NoLook and never one given before: a look kept again has another id, so nothing prepared with the old one is reused.
        auto Set(GhostLook look) -> std::uint32_t;

        // return: The look of an id, or null when it is gone.
        // note: The look stays valid while the pointer is held.
        auto Find(std::uint32_t id) const -> std::shared_ptr<const GhostLook>;

        // return: The id of the look with that name, or k_NoLook.
        auto FindId(std::string_view name) const -> std::uint32_t;

        // return: The names, sorted.
        auto ListNames() const -> std::vector<std::string>;

        // Asks to keep the look of a biped. The render thread takes the request, the last one when there are several.
        auto RequestSave(GhostLookRequest request) -> void;
        auto TakeSaveRequest() -> std::optional<GhostLookRequest>;

        // What became of the last request, for the panel.
        auto SetNote(std::string note) -> void;
        auto GetNote() const -> std::string;

    private:
        mutable std::mutex m_Mutex{};
        std::map<std::uint32_t, std::shared_ptr<const GhostLook>> m_Looks{};
        std::uint32_t m_NextId{ 1 };
        std::optional<GhostLookRequest> m_SaveRequest{};
        std::string m_Note{};
    };
}