module;

#include <zstd.h>

module Blam.Layout.MatchFile.System;

import Common.Json.Type;
import Common.Json.System;
import Common.Stream.System;
import Common.Text.System;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;

    using Blam::Layout::MatchFile::Type::MatchBlockHeader;
    using Blam::Layout::MatchFile::Type::MatchBlockKind;
    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEnd;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchGap;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchPlayer;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchRecording;
    using Blam::Layout::MatchFile::Type::MatchSampleIndex;
    using Blam::Layout::MatchFile::Type::MatchSampleRow;
    using Blam::Layout::MatchFile::Type::MatchTeam;

    using Blam::Layout::MatchFile::Type::k_MatchBlockMarker;
    using Blam::Layout::MatchFile::Type::k_MatchFileMagic;
    using Blam::Layout::MatchFile::Type::k_MatchFileVersion;
    using Blam::Layout::MatchFile::Type::k_MatchMaxBlockBytes;
    using Blam::Layout::MatchFile::Type::k_MatchMaxGaps;
    using Blam::Layout::MatchFile::Type::k_MatchSchema;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Stream::System::ReadRaw;
    using Common::Stream::System::ReadValue;
    using Common::Stream::System::WriteValue;
    using Common::Text::System::JsonEscape;

    // Rows a count of one byte can say.
    constexpr std::size_t k_MaxRows{ 255 };

    template <typename T>
    auto Append(std::vector<std::uint8_t>& bytes, std::span<const T> rows) -> void
    {
        const std::size_t offset{ bytes.size() };
        bytes.resize(offset + rows.size_bytes());
        if (!rows.empty()) std::memcpy(bytes.data() + offset, rows.data(), rows.size_bytes());
    }

    // return: Bytes written.
    // note: Throws when zstd fails, which only happens without memory: a block left out in silence would be a hole nobody sees.
    auto WriteBlock(std::ostream& stream, MatchBlockKind kind, std::span<const std::byte> raw, int level) -> std::uint64_t
    {
        std::vector<char> compressed(ZSTD_compressBound(raw.size()));
        const std::size_t size{ ZSTD_compress(compressed.data(), compressed.size(), raw.data(), raw.size(), level) };
        if (ZSTD_isError(size) != 0) throw std::runtime_error{ std::format("zstd failed: {}", ZSTD_getErrorName(size)) };

        const MatchBlockHeader header{ .Marker = k_MatchBlockMarker, .Kind = kind, .RawBytes = static_cast<std::uint32_t>(raw.size()),
            .CompressedBytes = static_cast<std::uint32_t>(size) };
        WriteValue(stream, header);
        stream.write(compressed.data(), static_cast<std::streamsize>(size));
        return sizeof(header) + size;
    }

    auto WriteText(std::ostream& stream, MatchBlockKind kind, std::string_view text, int level) -> std::uint64_t
    {
        return WriteBlock(stream, kind, std::as_bytes(std::span{ text }), level);
    }

    auto Quote(std::string_view text) -> std::string
    {
        return std::format("\"{}\"", JsonEscape(text));
    }

    // return: The JSON list of the items, each one as the function writes it.
    template <typename T, typename Function>
    auto ListOf(const std::vector<T>& items, Function toText) -> std::string
    {
        std::string text{ "[" };
        for (const T& item : items)
        {
            if (text.size() > 1) text += ", ";
            text += toText(item);
        }
        return text + "]";
    }

    auto GapText(const MatchGap& gap) -> std::string
    {
        return std::format("[{}, {}]", gap.Tick, gap.Count);
    }

    auto MetaText(const MatchMeta& meta) -> std::string
    {
        const std::string teams{ ListOf(meta.Teams, [](const MatchTeam& team) {
            return std::format("{{\"id\": {}, \"name\": {}}}", team.Id, Quote(team.Name));
        }) };
        const std::string players{ ListOf(meta.Players, [](const MatchPlayer& player) {
            return std::format("{{\"slot\": {}, \"handle\": {}, \"gamertag\": {}, \"xuid\": {}, \"first_tick\": {}, \"last_tick\": {}}}", player.Slot,
                player.Handle, Quote(player.Gamertag), Quote(player.Xuid), player.FirstTick, player.LastTick);
        }) };
        return std::format("{{\"schema\": {}, \"tick_rate\": {}, \"sample_every\": {}, \"source\": {}, \"missing\": {}, \"film\": {}, \"map\": {}, "
            "\"map_variant\": {}, \"game_type\": {}, \"teams\": {}, \"players\": {}}}", Quote(k_MatchSchema), meta.TickRate, meta.SampleEvery,
            Quote(meta.Source), ListOf(meta.Missing, Quote), Quote(meta.Film), Quote(meta.Map), Quote(meta.MapVariant), Quote(meta.GameType), teams, players);
    }

    auto EndText(const MatchEnd& end) -> std::string
    {
        return std::format("{{\"complete\": {}, \"reason\": {}, \"first_tick\": {}, \"last_tick\": {}, \"samples\": {}, \"events\": {}, \"damage\": {}, "
            "\"dropped_ticks\": {}, \"drops\": {}, \"jumped_ticks\": {}, \"jumps\": {}}}", end.IsComplete, Quote(end.Reason), end.FirstTick, end.LastTick,
            end.Samples, end.Events, end.Damage, end.DroppedTicks, ListOf(end.Drops, GapText), end.JumpedTicks, ListOf(end.Jumps, GapText));
    }

    // return: The text of a value, empty when it is missing or is not a text.
    auto TextOf(const JsonNode& object, std::string_view name) -> std::string
    {
        const JsonNode* node{ FindItem(object, name) };
        return node != nullptr && node->Kind == JsonKind::Text ? node->Text : std::string{};
    }

    // return: The number as the type, or the fallback when it is not a number or does not fit.
    template <typename T>
    auto ToNumber(const JsonNode* node, T fallback) -> T
    {
        if (node == nullptr || node->Kind != JsonKind::Number) return fallback;
        // note: A double holds every integer up to 2^53. The end of the range of a u64 rounds up, so it is left out.
        if (!(node->Number >= 0.0) || node->Number >= static_cast<double>((std::numeric_limits<T>::max)()) + 1.0) return fallback;
        return static_cast<T>(node->Number);
    }

    template <typename T>
    auto NumberOf(const JsonNode& object, std::string_view name, T fallback) -> T
    {
        return ToNumber<T>(FindItem(object, name), fallback);
    }

    // return: The values of a list, none when it is missing or is not a list.
    auto ItemsOf(const JsonNode& object, std::string_view name) -> std::span<const JsonNode>
    {
        const JsonNode* node{ FindItem(object, name) };
        return node != nullptr && node->Kind == JsonKind::List ? std::span<const JsonNode>{ node->Items } : std::span<const JsonNode>{};
    }

    auto GapsOf(const JsonNode& object, std::string_view name) -> std::vector<MatchGap>
    {
        std::vector<MatchGap> gaps{};
        for (const JsonNode& item : ItemsOf(object, name))
        {
            if (item.Kind != JsonKind::List || item.Items.size() != 2) continue;
            gaps.push_back(MatchGap{ .Tick = ToNumber<std::uint32_t>(&item.Items[0], 0), .Count = ToNumber<std::uint32_t>(&item.Items[1], 0) });
        }
        return gaps;
    }

    auto ToMeta(const JsonNode& root) -> MatchMeta
    {
        MatchMeta meta{ .Source = TextOf(root, "source"), .Film = TextOf(root, "film"), .Map = TextOf(root, "map"),
            .MapVariant = TextOf(root, "map_variant"), .GameType = TextOf(root, "game_type") };
        meta.TickRate = NumberOf(root, "tick_rate", meta.TickRate);
        meta.SampleEvery = NumberOf(root, "sample_every", meta.SampleEvery);

        for (const JsonNode& item : ItemsOf(root, "missing"))
        {
            if (item.Kind == JsonKind::Text) meta.Missing.push_back(item.Text);
        }
        for (const JsonNode& item : ItemsOf(root, "teams"))
        {
            meta.Teams.push_back(MatchTeam{ .Id = NumberOf<std::uint8_t>(item, "id", 0), .Name = TextOf(item, "name") });
        }
        for (const JsonNode& item : ItemsOf(root, "players"))
        {
            MatchPlayer player{ .Gamertag = TextOf(item, "gamertag"), .Xuid = TextOf(item, "xuid"),
                .FirstTick = NumberOf<std::uint32_t>(item, "first_tick", 0), .LastTick = NumberOf<std::uint32_t>(item, "last_tick", 0) };
            player.Slot = NumberOf(item, "slot", player.Slot);
            player.Handle = NumberOf(item, "handle", player.Handle);
            meta.Players.push_back(std::move(player));
        }
        return meta;
    }

    auto ToEnd(const JsonNode& root) -> MatchEnd
    {
        const JsonNode* complete{ FindItem(root, "complete") };
        return MatchEnd{ .IsComplete = complete != nullptr && complete->Kind == JsonKind::Bool && complete->IsTrue, .Reason = TextOf(root, "reason"),
            .FirstTick = NumberOf<std::uint32_t>(root, "first_tick", 0), .LastTick = NumberOf<std::uint32_t>(root, "last_tick", 0),
            .Samples = NumberOf<std::uint64_t>(root, "samples", 0), .Events = NumberOf<std::uint64_t>(root, "events", 0),
            .Damage = NumberOf<std::uint64_t>(root, "damage", 0), .DroppedTicks = NumberOf<std::uint64_t>(root, "dropped_ticks", 0),
            .Drops = GapsOf(root, "drops"), .JumpedTicks = NumberOf<std::uint64_t>(root, "jumped_ticks", 0), .Jumps = GapsOf(root, "jumps") };
    }

    // Copies rows out of the bytes from the offset on and moves it.
    // return: False when the bytes end before, with nothing copied.
    template <typename T>
    auto TakeRows(std::span<const std::uint8_t> bytes, std::size_t& offset, std::size_t count, std::vector<T>& rows) -> bool
    {
        if (count > (bytes.size() - offset) / sizeof(T)) return false;
        if (count == 0) return true;

        const std::size_t first{ rows.size() };
        rows.resize(first + count);
        std::memcpy(rows.data() + first, bytes.data() + offset, count * sizeof(T));
        offset += count * sizeof(T);
        return true;
    }

    // Adds the samples of a block to the recording, all of them or none.
    // return: False when a sample does not end inside the block.
    auto TakeSamples(std::span<const std::uint8_t> raw, MatchRecording& recording) -> bool
    {
        const std::size_t samples{ recording.Samples.size() };
        const std::size_t players{ recording.Players.size() };
        const std::size_t flags{ recording.Flags.size() };

        std::vector<MatchSampleRow> row{};
        for (std::size_t offset{ 0 }; offset < raw.size();)
        {
            row.clear();
            const std::size_t firstPlayer{ recording.Players.size() };
            const std::size_t firstFlag{ recording.Flags.size() };
            if (!TakeRows(raw, offset, 1, row) || !TakeRows(raw, offset, row[0].PlayerCount, recording.Players) ||
                !TakeRows(raw, offset, row[0].FlagCount, recording.Flags))
            {
                recording.Samples.resize(samples);
                recording.Players.resize(players);
                recording.Flags.resize(flags);
                return false;
            }

            recording.Samples.push_back(MatchSampleIndex{ .Row = row[0], .FirstPlayer = static_cast<std::uint32_t>(firstPlayer),
                .FirstFlag = static_cast<std::uint32_t>(firstFlag) });
        }
        return true;
    }

    // Adds what a block holds to the recording.
    // return: Why it cannot, empty when it did or when the kind is unknown.
    auto TakeBlock(MatchBlockKind kind, std::span<const std::uint8_t> raw, MatchRecording& recording) -> std::string
    {
        std::size_t offset{ 0 };

        switch (kind)
        {
        case MatchBlockKind::Meta:
        case MatchBlockKind::End:
        {
            const std::string text{ raw.begin(), raw.end() };
            const JsonReading json{ ReadJson(text) };
            if (!json.Root) return std::format("its JSON is broken ({})", json.Problem);
            if (json.Root->Kind != JsonKind::Object) return "its JSON is not an object";

            if (kind == MatchBlockKind::Meta) recording.Meta = ToMeta(*json.Root);
            else recording.End = ToEnd(*json.Root);
            return {};
        }
        case MatchBlockKind::Samples:
            return TakeSamples(raw, recording) ? "" : "a sample does not end inside it";
        case MatchBlockKind::Events:
            if (raw.size() % sizeof(MatchEventRow) != 0) return "it does not hold whole events";
            TakeRows(raw, offset, raw.size() / sizeof(MatchEventRow), recording.Events);
            return {};
        case MatchBlockKind::Damage:
            if (raw.size() % sizeof(MatchDamageRow) != 0) return "it does not hold whole damage rows";
            TakeRows(raw, offset, raw.size() / sizeof(MatchDamageRow), recording.Damage);
            return {};
        }
        return {};
    }

    auto IsKnown(MatchBlockKind kind) -> bool
    {
        return kind >= MatchBlockKind::Meta && kind <= MatchBlockKind::End;
    }
}

namespace Blam::Layout::MatchFile::System
{
    auto WriteFileHeader(std::ostream& stream, Type::MatchWriterState& state, const Type::MatchWriterOptions& options) -> std::uint64_t
    {
        state = Type::MatchWriterState{ .Options = options, .IsOpen = true };
        return WriteValue(stream, k_MatchFileMagic) + WriteValue(stream, k_MatchFileVersion);
    }

    auto WriteMeta(std::ostream& stream, const Type::MatchWriterState& state, const Type::MatchMeta& meta) -> std::uint64_t
    {
        return state.IsOpen ? WriteText(stream, MatchBlockKind::Meta, MetaText(meta), state.Options.Level) : 0;
    }

    auto WriteSample(std::ostream& stream, Type::MatchWriterState& state, const Type::MatchSample& sample) -> std::uint64_t
    {
        if (!state.IsOpen) return 0;

        const std::span players{ std::span{ sample.Players }.first((std::min)(sample.Players.size(), k_MaxRows)) };
        const std::span flags{ std::span{ sample.Flags }.first((std::min)(sample.Flags.size(), k_MaxRows)) };
        MatchSampleRow row{ sample.Row };
        row.PlayerCount = static_cast<std::uint8_t>(players.size());
        row.FlagCount = static_cast<std::uint8_t>(flags.size());

        Append(state.Samples, std::span<const MatchSampleRow>{ &row, 1 });
        Append(state.Samples, players);
        Append(state.Samples, flags);
        ++state.PendingSamples;
        ++state.SampleCount;
        return state.PendingSamples >= state.Options.BlockSamples ? Flush(stream, state) : 0;
    }

    auto AddEvent(Type::MatchWriterState& state, const Type::MatchEventRow& event) -> void
    {
        if (!state.IsOpen) return;

        state.Events.push_back(event);
        ++state.EventCount;
    }

    auto AddDamage(Type::MatchWriterState& state, const Type::MatchDamageRow& damage) -> void
    {
        if (!state.IsOpen) return;

        state.Damage.push_back(damage);
        ++state.DamageCount;
    }

    auto Flush(std::ostream& stream, Type::MatchWriterState& state) -> std::uint64_t
    {
        if (!state.IsOpen) return 0;

        std::uint64_t bytes{ 0 };
        if (!state.Events.empty()) bytes += WriteBlock(stream, MatchBlockKind::Events, std::as_bytes(std::span{ state.Events }), state.Options.Level);
        if (!state.Damage.empty()) bytes += WriteBlock(stream, MatchBlockKind::Damage, std::as_bytes(std::span{ state.Damage }), state.Options.Level);
        if (!state.Samples.empty()) bytes += WriteBlock(stream, MatchBlockKind::Samples, std::as_bytes(std::span{ state.Samples }), state.Options.Level);

        state.Events.clear();
        state.Damage.clear();
        state.Samples.clear();
        state.PendingSamples = 0;
        return bytes;
    }

    auto WriteEnd(std::ostream& stream, Type::MatchWriterState& state, Type::MatchEnd end) -> std::uint64_t
    {
        if (!state.IsOpen) return 0;

        const std::uint64_t bytes{ Flush(stream, state) };
        end.Samples = state.SampleCount;
        end.Events = state.EventCount;
        end.Damage = state.DamageCount;
        if (end.Drops.size() > k_MatchMaxGaps) end.Drops.resize(k_MatchMaxGaps);
        if (end.Jumps.size() > k_MatchMaxGaps) end.Jumps.resize(k_MatchMaxGaps);

        const std::uint64_t endBytes{ WriteText(stream, MatchBlockKind::End, EndText(end), state.Options.Level) };
        state.IsOpen = false;
        return bytes + endBytes;
    }

    auto ReadMatch(std::istream& stream) -> Type::MatchReading
    {
        Type::MatchReading reading{};

        std::array<char, 4> magic{};
        std::uint32_t version{ 0 };
        if (!ReadValue(stream, magic) || !ReadValue(stream, version) || magic != k_MatchFileMagic)
        {
            reading.Problem = "It is not a .gmatch file.";
            return reading;
        }
        if (version != k_MatchFileVersion)
        {
            reading.Problem = std::format("Version {} of the format, this reader knows {}.", version, k_MatchFileVersion);
            return reading;
        }

        std::vector<char> compressed{};
        std::vector<std::uint8_t> raw{};
        for (std::size_t block{ 0 };; ++block)
        {
            MatchBlockHeader header{};
            const std::size_t headerBytes{ ReadRaw(stream, std::as_writable_bytes(std::span{ &header, 1 })) };
            if (headerBytes == 0) return reading;
            if (headerBytes != sizeof(header))
            {
                reading.CutReason = std::format("The file ends inside the header of block {}.", block);
                return reading;
            }
            if (header.Marker != k_MatchBlockMarker || header.RawBytes > k_MatchMaxBlockBytes || header.CompressedBytes > k_MatchMaxBlockBytes)
            {
                reading.CutReason = std::format("Block {} has a corrupt header.", block);
                return reading;
            }

            compressed.resize(header.CompressedBytes);
            stream.read(compressed.data(), static_cast<std::streamsize>(compressed.size()));
            if (stream.gcount() != static_cast<std::streamsize>(compressed.size()))
            {
                reading.CutReason = std::format("The file ends inside block {}.", block);
                return reading;
            }
            if (!IsKnown(header.Kind)) continue;

            raw.resize(header.RawBytes);
            const std::size_t size{ ZSTD_decompress(raw.data(), raw.size(), compressed.data(), compressed.size()) };
            if (ZSTD_isError(size) != 0 || size != raw.size())
            {
                reading.CutReason = std::format("Block {} does not decompress.", block);
                return reading;
            }
            if (const std::string problem{ TakeBlock(header.Kind, raw, reading.Recording) }; !problem.empty())
            {
                reading.CutReason = std::format("Block {} is corrupt: {}.", block, problem);
                return reading;
            }
        }
    }
}