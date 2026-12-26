module DevTools.Viewer.Recap.State;

namespace DevTools::Viewer::Recap::State
{
    auto RecapStore::SetMatch(std::shared_ptr<const RecapMatch> match) -> void
    {
        m_Match.store(std::move(match));
    }

    auto RecapStore::GetMatch() const -> std::shared_ptr<const RecapMatch>
    {
        return m_Match.load();
    }

    auto RecapStore::GetMapVariant() const -> std::string
    {
        const std::shared_ptr<const RecapMatch> match{ m_Match.load() };
        return match ? match->MapVariant : std::string{};
    }
}