export module Engine.Match.State:LobbyOpen;

import Engine.Match.Type;
import std;

export namespace Engine::Match::State
{
    // The request of a tool to open the custom games lobby of Reach, and how it goes (RE.LOBBY). Without a request nothing is opened: MCC started
    // by hand is never navigated.
    // note: Thread-safe. The bench writes the request and reads the status, the MCC thread serves it.
    class LobbyOpenStore
    {
    private:
        using LobbyOpenRequest = Engine::Match::Type::LobbyOpen::LobbyOpenRequest;
        using LobbyOpenState = Engine::Match::Type::LobbyOpen::LobbyOpenState;
        using LobbyOpenStatus = Engine::Match::Type::LobbyOpen::LobbyOpenStatus;

    public:
        LobbyOpenStore() = default;
        ~LobbyOpenStore() = default;

        LobbyOpenStore(const LobbyOpenStore&) = delete;
        auto operator=(const LobbyOpenStore&) -> LobbyOpenStore& = delete;

        // Asks for the lobby. It fails at once if the lobby cannot be opened in this process.
        // param id: Name the tool gives to the request, to find it in the status.
        // return: False if another request is being served. It goes on.
        auto Request(std::string id) -> bool;

        // return: Whether a request is being served.
        // note: One atomic load, for the hook that asks on every frame.
        auto IsWorking() const -> bool;

        // return: The request being served, empty if there is none.
        auto GetRequest() const -> std::optional<LobbyOpenRequest>;

        auto GetStatus() const -> LobbyOpenStatus;

        // Tells how the request being served goes. Any state but Working ends it. Does nothing without one.
        // return: Whether the status changed.
        auto SetProgress(LobbyOpenState state, std::string message) -> bool;

        // From here on every request fails with the reason, the one being served too.
        auto SetUnavailable(std::string reason) -> void;

    private:
        mutable std::mutex m_Mutex{};
        LobbyOpenRequest m_Request{};
        LobbyOpenStatus m_Status{};
        std::string m_UnavailableReason{};
        std::atomic<bool> m_IsWorking{ false };
    };
}