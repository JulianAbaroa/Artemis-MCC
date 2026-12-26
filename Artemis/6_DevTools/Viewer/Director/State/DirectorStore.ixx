export module DevTools.Viewer.Director.State;

export import :Tracks;
export import :Paths;

import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::State
{
    // Holds the file of the map (the shot library, the sequences and the active one), whether the director plays, the requests of the panel, the keys and the
    // bench, the map it plays for and where playback is (VW.14, VW.16).
    // note: Thread-safe. The window thread asks and the render thread answers. The file and the strings are behind one short mutex, the rest is atomic.
    class DirectorStore
    {
    private:
        using DirectorFile = DevTools::Viewer::Director::Type::DirectorFile;
        using DirectorFileInfo = DevTools::Viewer::Director::Type::DirectorFileInfo;
        using DirectorStatus = DevTools::Viewer::Director::Type::DirectorStatus;
        using KeyRequest = DevTools::Viewer::Director::Type::KeyRequest;
        using WallRequest = DevTools::Viewer::Director::Type::WallRequest;
        using WallResult = DevTools::Viewer::Director::Type::WallResult;

    public:
        DirectorStore() = default;
        ~DirectorStore() = default;

        DirectorStore(const DirectorStore&) = delete;
        auto operator=(const DirectorStore&) -> DirectorStore& = delete;

        // return: A copy of the file.
        auto CopyFile() const -> DirectorFile;

        // Replaces the file with one that was loaded. It changes the load serial and not the revision, so it is not saved back.
        auto SetFile(DirectorFile file) -> void;

        // Runs the edit on the file under the lock. The pure functions of Director.System (MoveShot, AddShot, RemoveShot...) are the edits.
        // param edit: Changes the file and returns whether it did.
        // return: What the edit returned. A true makes the revision change, which makes the file be saved.
        auto Edit(const std::function<bool(DirectorFile&)>& edit) -> bool;

        // return: A shot id that is above every one of the file and was never given in this session, so an id is not reused after its shot is deleted.
        auto AllocateShotId() -> std::uint32_t;

        // return: How many edits the file had, and how many times it was replaced by a load.
        auto GetRevision() const -> std::uint64_t;
        auto GetLoadSerial() const -> std::uint64_t;

        auto IsPlaying() const -> bool;
        auto SetPlaying(bool value) -> void;

        // Requests of the panel and the keys. They are consumed by the render thread, once each.
        auto RequestTogglePlay() -> void;
        auto ConsumeTogglePlay() -> bool;

        // Plays one shot from its mark and stays at its last frame (TV4 D4a). An id of 0 asks for the shot that plays, or the last one that did. It starts the
        // playback, so the Viewer must be active.
        auto RequestRetake(std::uint32_t shotId) -> void;
        auto ConsumeRetake() -> std::optional<std::uint32_t>;

        // Steps add up. A positive one goes to the next shot and a negative one to the previous.
        auto RequestStep(int delta) -> void;
        auto ConsumeStep() -> int;
        auto RequestAddFixed() -> void;
        auto ConsumeAddFixed() -> bool;
        auto RequestAddOrbit() -> void;
        auto ConsumeAddOrbit() -> bool;

        // The camera that is seen as a point of a shot (CAM.2). The last one asked for is the one that counts.
        auto RequestKey(KeyRequest request) -> void;
        auto ConsumeKey() -> std::optional<KeyRequest>;

        // Where the subject of the rail of a shot is now as its reference (CAM.4).
        auto RequestReference(std::uint32_t shotId) -> void;
        auto ConsumeReference() -> std::optional<std::uint32_t>;

        // Starts playing from the first shot of the playlist, for a match that just loaded. An empty sequence plays the active one of the file.
        auto RequestPlayFromStart(std::string sequence) -> void;
        auto ConsumePlayFromStart() -> std::optional<std::string>;

        // The sequence the bench asks for the match that follows the engine start count it gives. The request belongs to the first start above that
        // count: TakeLoadRequest gives it only to a start that is newer, so a start that was already there (or the one of another match) never takes it.
        // Nothing but a take, ClearLoadRequest or a new request removes it.
        auto SetLoadRequest(std::string sequence, std::uint64_t afterStarts) -> void;
        auto TakeLoadRequest(std::uint64_t observedStarts) -> std::optional<std::string>;
        auto ClearLoadRequest() -> void;

        // Drops every pending request of the panel and the keys (not the one of the bench).
        auto ClearRequests() -> void;

        // The map variant that is loaded (empty for none) and the engine starts, as the render thread last saw them. The file of the map follows the name.
        // param recapName: The map variant of the match of the recap, for a film that gives no name. Only the file takes it: GetMapName stays the one of the game.
        auto SetMapName(std::string name, std::string recapName = {}) -> void;
        auto GetMapName() const -> std::string;

        // return: The name the file of the map goes by: the one of the game, else the one of the recap, else empty.
        auto GetFileMapName() const -> std::string;
        auto SetMatchId(std::uint64_t matchId) -> void;
        auto GetMatchId() const -> std::uint64_t;

        auto SetFileInfo(DirectorFileInfo info) -> void;
        auto GetFileInfo() const -> DirectorFileInfo;

        auto SetStatus(const DirectorStatus& status) -> void;
        auto GetStatus() const -> DirectorStatus;

        // return: The player the director shows in first person, or k_NoHandle.
        auto GetPovPlayer() const -> std::uint32_t;

        // The wall ray of the follow camera (DA0418). The render thread publishes the request every frame a Follow shot plays, the AI thread takes it in its
        // observer after the tick and publishes the answer, and the render thread reads the last answer. Each has its own short lock, apart from the one
        // of the file, so the AI thread never waits for an edit of the panel.
        auto SetWallRequest(const WallRequest& request) -> void;

        // return: The last request, whatever its age. The caller decides with the Stamp whether a Follow shot still plays.
        auto GetWallRequest() const -> std::optional<WallRequest>;
        auto SetWallResult(const WallResult& result) -> void;
        auto GetWallResult() const -> std::optional<WallResult>;

    private:
        mutable std::mutex m_Mutex{};
        DirectorFile m_File{};
        std::string m_MapName{};
        std::string m_RecapName{};
        DirectorFileInfo m_FileInfo{};
        DirectorStatus m_Status{};
        std::optional<std::string> m_PlayFromStart{};
        std::optional<KeyRequest> m_Key{};
        std::optional<std::uint32_t> m_Reference{};
        std::optional<std::uint32_t> m_Retake{};
        std::optional<std::string> m_LoadRequest{};
        std::uint64_t m_LoadRequestAfterStarts{ 0 };
        std::uint32_t m_NextShotId{ 1 };

        mutable std::mutex m_WallMutex{};
        std::optional<WallRequest> m_WallRequest{};
        std::optional<WallResult> m_WallResult{};

        std::atomic<std::uint64_t> m_Revision{ 0 };
        std::atomic<std::uint64_t> m_LoadSerial{ 0 };
        std::atomic<std::uint64_t> m_MatchId{ 0 };
        std::atomic<bool> m_IsPlaying{ false };
        std::atomic<bool> m_IsTogglePending{ false };
        std::atomic<bool> m_IsAddFixedPending{ false };
        std::atomic<bool> m_IsAddOrbitPending{ false };
        std::atomic<int> m_PendingSteps{ 0 };

        // Keeps the next id above the ids of the file. The lock is held by the caller.
        auto RaiseNextShotId() -> void;
    };
}