module DevTools.Viewer.Recap.State;

namespace DevTools::Viewer::Recap::State
{
    auto RecapStore::SetMatch(std::shared_ptr<const RecapMatch> match, std::uint64_t engineStarts) -> bool
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        if (engineStarts != m_EngineStarts) return false;

        m_Match = std::move(match);
        return true;
    }

    auto RecapStore::GetMatch() const -> std::shared_ptr<const RecapMatch>
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Match;
    }

    auto RecapStore::ObserveEngineStarts(std::uint64_t starts) -> void
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        if (std::exchange(m_EngineStarts, starts) == starts || !m_Match) return;

        m_Match.reset();
        m_Status.Message = "Another match or film started, so the recap was taken away. Load it again for this one.";
        m_Status.IsProblem = false;
    }

    auto RecapStore::GetEngineStarts() const -> std::uint64_t
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_EngineStarts;
    }

    auto RecapStore::GetMapVariant() const -> std::string
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Match ? m_Match->MapVariant : std::string{};
    }

    auto RecapStore::BeginRead() -> bool
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return !std::exchange(m_Status.IsBusy, true);
    }

    auto RecapStore::EndRead(std::string message, bool isProblem) -> void
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status.IsBusy = false;
        m_Status.Message = std::move(message);
        m_Status.IsProblem = isProblem;
    }

    auto RecapStore::SetFiles(std::vector<RecapFile> files) -> void
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status.Files = std::move(files);
    }

    auto RecapStore::CopyStatus() const -> RecapStatus
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }
}