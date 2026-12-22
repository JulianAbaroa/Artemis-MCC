export module Blam.Runtime.Theater.Type:Index;

import std;

export namespace Blam::Runtime::Theater::Type::Index
{
    // Version of the .gidx this reads (DA0430, Agent/artemis/theater/index.py). Another version is refused.
    inline constexpr std::uint32_t k_IndexVersion{ 1 };

    // First field of the first line of a .gidx.
    inline constexpr std::string_view k_IndexMagic{ "#gidx" };

    // The second line of a .gidx, column by column. k_IndexMapColumn may follow them. A line may have more fields after them, which are ignored.
    inline constexpr std::array<std::string_view, 11> k_IndexColumns{ "episode", "update", "pid", "match_id", "tick_start", "tick_end", "player",
        "return", "took", "captured", "terminated" };

    // The optional column after k_IndexColumns (TL3): the map variant of the episode, empty when the training did not know it.
    inline constexpr std::string_view k_IndexMapColumn{ "map" };

    // One line of a .gidx: one agent in one episode of a training.
    struct IndexEntry
    {
        // 1-based count of finished episodes of the training.
        std::uint64_t Episode{};
        // Update of the training in which the episode finished.
        std::uint64_t Update{};
        // Process id of the Artemis that played it: the Pid of the header of its .gpose.
        std::uint32_t Pid{};
        // The match the episode started in.
        std::uint32_t MatchId{};
        // GameTick of the first tick and of the last tick the episode saw.
        std::uint32_t TickStart{};
        std::uint32_t TickEnd{};
        // Complete handle of the player of the agent: the OwnerPlayer of its objects in the poses.
        std::uint32_t Player{};
        // Sum of the rewards of the agent in the episode.
        float Return{};
        // The agent took a flag, captured a flag. The episode ended by RoundEnd or GameOver (false: cut by the time limit or another match).
        bool Took{};
        bool Captured{};
        bool Terminated{};
        // Name of the map variant the episode was played on. Empty in an index without the column, or when the training did not know it.
        std::string MapVariantName{};
    };

    // A .gidx read.
    struct IndexFile
    {
        // Why the text is not a .gidx of k_IndexVersion, empty when it is. With a reason the entries are empty.
        std::string Reason{};
        // Name of the training (third field of the first line).
        std::string TrainingName{};
        // The lines in file order.
        std::vector<IndexEntry> Entries{};
    };
}