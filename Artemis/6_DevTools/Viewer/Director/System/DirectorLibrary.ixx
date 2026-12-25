export module DevTools.Viewer.Director.System:Library;

import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: The name as the file can hold it: '|' and line breaks become a space and the ends are trimmed. Used for shots and sequences.
    auto SanitizeName(std::string_view name) -> std::string;

    // return: The sequence the bench asks for with the key "director <sequence>": the value sanitized, or nothing when it is empty.
    auto ParseSequenceRequest(std::string_view value) -> std::optional<std::string>;

    // return: The file of the text. A line is a comment when it starts with '#', empty lines are ignored and a line that does not parse is skipped and
    // counted. Numbers use '.', yaw and pitch are in degrees. Ids of sequences that name no shot are dropped and counted, an active sequence that does
    // not exist is cleared. Without the line "version 2" the text is the first version (fixed|name|seconds|..., orbit|..., pov|...): the shots get the ids
    // 1 to N in order, are on, end by seconds and there are no sequences (IsMigrated).
    //   version 2
    //   shot|<id>|fixed|<name>|<on|off>|<end>|<x> <y> <z>|<yaw> <pitch>
    //   shot|<id>|orbit|<name>|<on|off>|<end>|<cx> <cy> <cz>|<radius> <height> <start degrees> <degrees per second>
    //   shot|<id>|pov|<name>|<on|off>|<end>
    //   shot|<id>|follow|<name>|<on|off>|<end>|<distance> <height> <side> <lag seconds>|<none|enemy_flag|own_flag|own_stand|enemy_stand>
    //   ghost|<id>|turn|<start|->|<speed>|<together|realtime>|<theater|real>[|<first update>-<last update>]
    //   fov|<id>|<vertical degrees of the picture>
    //   path|<id>|<file>|<actor|->|<from second>
    //   key|<id>|<second>|<x> <y> <z>|<yaw> <pitch>|<fov|->|<ease|flow>
    //   float|<id>|<world units> <degrees> <seconds of a sway>|<seed>
    //   rail|<id>|<actor|object>|<name>|<node|->|<reference x y z|->|<back> <ahead>|<side share> <up share>|<most side> <most up>|<smooth seconds>
    //   chase|<id>|<actor|object>|<name>|<node|->|<distance>|<lag seconds>
    //   sequence|<name>|<id> <id> ...
    //   active|<name>
    // The end is "s <seconds>", "r <rounds>" or "hold". A shot without a unique id above zero is invalid.
    // The ghost line is the mark of a shot (TV4 D4a), only written for the shots that have one. It may come before its shot.
    // The lines fov, path, float, rail, chase and key (one per point, in any order) are what a shot has apart from its kind (CAM). An Artemis that does not know them keeps the shot without them.
    auto ParseDirectorFile(std::string_view text) -> Director::Type::ParsedDirector;

    // return: The text of the file in the current format, with the version line first and a comment header. ParseDirectorFile reads it back.
    auto FormatDirectorFile(const Director::Type::DirectorFile& file) -> std::string;

    // return: The id a new shot gets in a file that was just read: one more than the highest one, one for an empty library.
    auto NextShotIdOf(const Director::Type::DirectorFile& file) -> std::uint32_t;

    // return: The library position of the shot with the id.
    auto FindShotIndex(const Director::Type::DirectorFile& file, std::uint32_t id) -> std::optional<std::size_t>;

    // return: The sequence with the name, or null. An empty name finds none.
    auto FindSequence(const Director::Type::DirectorFile& file, std::string_view name) -> const Director::Type::Sequence*;
    auto FindSequence(Director::Type::DirectorFile& file, std::string_view name) -> Director::Type::Sequence*;

    // return: The library positions of the shots to play: the active sequence in its order without the shots that are off, or, with no active sequence,
    // the whole library without the shots that are off. An active sequence whose shots are all off gives an empty playlist.
    auto Playlist(const Director::Type::DirectorFile& file) -> Director::Type::ShotIndexList;

    // Moves the shot at from to the place to (the position it has after the move). return: False, and nothing changes, when a position is out of range or
    // they are the same.
    auto MoveShot(Director::Type::ShotList& shots, std::size_t from, std::size_t to) -> bool;
    auto MoveInSequence(Director::Type::Sequence& sequence, std::size_t from, std::size_t to) -> bool;

    // Inserts the id before the slot at (at the end for a slot past it). return: Always true.
    auto AddToSequence(Director::Type::Sequence& sequence, std::uint32_t id, std::size_t at) -> bool;

    // return: Whether the slot existed. The shot stays in the library.
    auto RemoveFromSequence(Director::Type::Sequence& sequence, std::size_t index) -> bool;

    // Adds the shot to the library and, when a sequence is active, at the end of it. The id must be set by the caller.
    auto AddShot(Director::Type::DirectorFile& file, Director::Type::Shot shot) -> void;

    // Removes the shot from the library and every slot of every sequence that holds it. return: Whether the library had it.
    auto RemoveShot(Director::Type::DirectorFile& file, std::uint32_t id) -> bool;

    // Adds an empty sequence. return: Its name, sanitized and made unique ("Sequence" when empty, "Name 2" when taken). It is not made the active one.
    auto NewSequence(Director::Type::DirectorFile& file, std::string_view name) -> std::string;

    // return: The new name (sanitized, unique among the other sequences), or nothing when the sequence does not exist or the name is empty. The active
    // sequence follows the rename.
    auto RenameSequence(Director::Type::DirectorFile& file, std::string_view name, std::string_view newName) -> std::optional<std::string>;

    // return: Whether it existed. Deleting the active sequence leaves none active. The shots stay in the library.
    auto DeleteSequence(Director::Type::DirectorFile& file, std::string_view name) -> bool;

    // Copies shots of the file of another map (TV4 D4a). One the file already has, by its name and kind, is updated in its place: it keeps its id, whether it is on
    // and, when the other one has no start, its mark. The others go at the end of the library with a new id. So an import made twice adds nothing the second time.
    // With several shots of the same name and kind, the ones that are the same shot are matched first and the rest in the order of the library.
    // param ids: The shots of source to copy. One it does not have is left out.
    // param newIds: Ids no shot of the file has (AllocateShotId), as many as ids.
    auto ImportShots(Director::Type::DirectorFile& file, const Director::Type::DirectorFile& source, std::span<const std::uint32_t> ids,
        std::span<const std::uint32_t> newIds) -> Director::Type::ImportCount;

    // Copies a sequence of the file of another map with its shots (ImportShots). The sequence of the same name gets its list, or a new one is added. The active one
    // does not change.
    // param newIds: As many as shots the sequence has.
    auto ImportSequence(Director::Type::DirectorFile& file, const Director::Type::DirectorFile& source, std::string_view name, std::span<const std::uint32_t> newIds)
        -> Director::Type::ImportCount;

    // return: The keys of the maps that have a director file in the folder, by name, without the one given. Never throws.
    auto ListDirectorMaps(const std::filesystem::path& folder, std::string_view exceptKey) -> std::vector<std::string>;

    // return: The file of the map of the key in the folder, or nothing when it cannot be read. It is only read. Never throws.
    auto ReadDirectorMap(const std::filesystem::path& folder, std::string_view key) -> std::optional<Director::Type::DirectorFile>;
}