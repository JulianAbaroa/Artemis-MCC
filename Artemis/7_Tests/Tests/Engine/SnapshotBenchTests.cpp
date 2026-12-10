#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Engine.Base.Lifecycle.State;
import Engine.Base.Memory.System;
import Engine.Capture.State;
import Engine.Capture.System;
import Services.Telemetry.State;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Snapshot.Type;
import Blam.MapModel.Definitions.Type;
import Blam.Runtime.Game.System;
import Blam.Runtime.Object.System;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Object.State;
import Blam.Runtime.Pose.System;
import Bridge.Codec.Pipeline.System;
import Perception.Flags.System;
import Tests.Support.Bench;
import Tests.Support.EngineMemory;
import Tests.Support.FilmPass;
import Tests.Support.Log;
import Tests.Support.Pipeline;
import std;

// Offline bench of Capture and of the ObjectTable stage (S2.B, D183): what each costs today and in which parts, over the golden
// recordings of Ignore/Regresion, to decide S2.C and S2.O with numbers and to measure before and after with the same bench. Capture
// reads fake memory built from each record, outside the measured time. Nothing here changes the pipeline. The tests are DISABLED_: run
// them with tools/test.py --disabled --filter "DISABLED_SnapshotBench.CtfD".

namespace
{
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_MaxPlayers;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_SaltShift;
    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Engine::Base::Lifecycle::State::LifecycleStore;
    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Capture::State::CaptureStore;
    using Engine::Capture::System::CaptureService;
    using Services::Telemetry::State::TelemetryStore;
    using Tests::Support::Bench::Micros;
    using Tests::Support::Bench::Series;
    using Tests::Support::Bench::Stats;
    using Tests::Support::EngineMemory::FakeEngineMemory;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::Log::CollectingSink;
    using Tests::Support::Pipeline::Chain;
    using Bridge::Codec::Pipeline::System::k_PipelineStageNames;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Blam::MapModel::Definitions::Type::Object::ToObjectKind;
    using Blam::Layout::Snapshot::Type::RawObject;
    using Blam::Layout::Snapshot::Type::RawObjectTable;
    using Blam::Layout::Snapshot::Type::Region;
    using Blam::Layout::Snapshot::Type::RegionId;
    using Blam::Layout::Snapshot::Type::RegionSize;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Layout::Snapshot::Type::k_RegionCount;
    using Blam::Runtime::Object::State::BoneMatricesStore;
    using Blam::Runtime::Object::State::DamageSectionsStore;
    using Blam::Runtime::Object::State::ObjectTableStore;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Alive::ObjectTable;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Runtime::Object::Type::BoneMatrix::BoneMatrixTable;
    using Blam::Runtime::Object::Type::DamageSection::DamageSection;
    using Blam::Runtime::Object::Type::DamageSection::DamageSectionTable;
    using Blam::Runtime::Object::Type::HandleAudit::HandleAudit;
    using Blam::Runtime::Object::Type::RawCopy::RawCopies;
    using std::chrono::steady_clock;

    using Blam::Layout::Object::Type::Constant::k_DataArrayCapacity;
    using Blam::Layout::Object::Type::Constant::k_DataArrayFirstUnusedIndex;
    using Blam::Layout::Object::Type::Constant::k_EntryAddressOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryDatumSizeOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryKindOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySaltOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySize;
    using Blam::Layout::Object::Type::Constant::k_MinDatumSize;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextObjectDataOffset;
    using Blam::Runtime::Object::Type::Constant::k_DamageSectionStride;
    using Blam::Layout::Object::Type::Constant::k_RegionBlockMaxSize;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;
    namespace ProjOffset = Blam::Layout::Object::Type::Proj::Offset;
    namespace PlayerOffset = Blam::Layout::Player::Type::Offset;
    using Blam::Layout::Player::Type::Size::k_Base;

    // The pipeline of the film runs on every record. The measures that copy a whole Snapshot (Capture, its parts, the ObjectTable parts)
    // run every K records: the first record and then each K-th. K = 1 is every record. K = 5 keeps ctf_c (33092 records, 287 s with K = 1)
    // under 150 s. The stages (P0, O0) are timed on every record.
    constexpr std::size_t k_EveryRecords{ 5 };

    // Weapon slots of a unit and the bytes between two handles (as ObjectTableService.cpp).
    constexpr std::uint8_t k_WeaponSlots{ 4 };
    constexpr std::size_t k_WeaponSlotStride{ sizeof(std::uint32_t) };
    // Nodes a model can have (as ObjectTableService.cpp).
    constexpr std::uint32_t k_MaxNodes{ 1024 };

    constexpr std::size_t k_StageCount{ k_PipelineStageNames.size() };

    // Copy of ResolveWorldOrigin of ObjectTableService.cpp (it is private to that file).
    auto ResolveWorldOrigin(const RawObjectTable& raws, const RawObject& datum, int depth = 0) -> Vec3
    {
        const Vec3 local = datum.Read<Vec3>(ObjeOffset::k_Origin);
        const std::uint32_t parentHandle = datum.Read<std::uint32_t>(ObjeOffset::k_ParentHandle);

        if (parentHandle == k_NoHandle || depth >= 8) return local;

        const RawObject* parentFound = raws.Find(parentHandle);
        if (parentFound == nullptr) return local;

        const RawObject& parent = *parentFound;
        const Vec3 parentOrigin = ResolveWorldOrigin(raws, parent, depth + 1);
        const Vec3 forward = parent.Read<Vec3>(ObjeOffset::k_Forward);
        const Vec3 up = parent.Read<Vec3>(ObjeOffset::k_Up);
        const Vec3 left{
            up.Y * forward.Z - up.Z * forward.Y,
            up.Z * forward.X - up.X * forward.Z,
            up.X * forward.Y - up.Y * forward.X };

        return Vec3{
            parentOrigin.X + forward.X * local.X + left.X * local.Y + up.X * local.Z,
            parentOrigin.Y + forward.Y * local.X + left.Y * local.Y + up.Y * local.Z,
            parentOrigin.Z + forward.Z * local.X + left.Z * local.Y + up.Z * local.Z };
    }

    // Copy of AuditHandles of ObjectTableService.cpp.
    auto AuditHandles(const Snapshot& snapshot) -> HandleAudit
    {
        std::array<std::uint16_t, k_MaxObjects> salts{};
        for (const RawObject& datum : snapshot.RawObjects)
        {
            const std::uint32_t handle{ datum.Handle };
            const std::uint32_t index{ handle & k_HandleIndexMask };
            if (index < salts.size()) salts[index] = static_cast<std::uint16_t>(handle >> k_SaltShift);
        }

        HandleAudit audit{};
        const auto count{ [&](std::uint32_t handle) {
            if (handle == k_NoHandle || handle == 0) return;

            ++audit.Checked;

            const std::uint32_t index{ handle & k_HandleIndexMask };
            const std::uint16_t salt{ static_cast<std::uint16_t>(handle >> k_SaltShift) };
            if (salt == 0) ++audit.ZeroSalt;

            if (index >= salts.size() || salts[index] == 0) ++audit.Free;
            else if (salts[index] == salt) ++audit.Matching;
            else ++audit.Stale;
        } };

        for (const RawObject& datum : snapshot.RawObjects)
        {
            count(datum.Read<std::uint32_t>(ObjeOffset::k_ParentHandle));
            count(datum.Read<std::uint32_t>(ObjeOffset::k_ChildHandle));
            count(datum.Read<std::uint32_t>(ObjeOffset::k_NextSiblingHandle));

            switch (ToObjectKind(datum.KindId))
            {
            case ObjectKind::Biped:
            case ObjectKind::Vehicle:
                for (std::uint8_t slot{ 0 }; slot < k_WeaponSlots; ++slot)
                {
                    count(datum.Read<std::uint32_t>(UnitOffset::k_PrimaryWeaponHandle + (slot * k_WeaponSlotStride)));
                }
                break;

            case ObjectKind::Projectile:
                count(datum.Read<std::uint32_t>(ObjeOffset::k_OwnerBipedHandle));
                count(datum.Read<std::uint32_t>(ProjOffset::k_ShooterRootHandle));
                break;

            default:
                break;
            }
        }

        if (snapshot.IsCaptured(RegionId::PlayerArray))
        {
            for (std::size_t index{ 0 }; index < k_MaxPlayers; ++index)
            {
                const std::size_t entry{ index * k_Base };
                if (snapshot.Read<std::uint16_t>(RegionId::PlayerArray, entry + PlayerOffset::k_Handle) == 0) continue;

                for (const std::uintptr_t field : { PlayerOffset::k_AliveBipedHandle, PlayerOffset::k_DeadBipedHandle,
                    PlayerOffset::k_CurrentBipedHandle, PlayerOffset::k_PrimaryWeaponHandle, PlayerOffset::k_SecondaryWeaponHandle,
                    PlayerOffset::k_ObjectiveHandle })
                {
                    count(snapshot.Read<std::uint32_t>(RegionId::PlayerArray, entry + field));
                }
            }
        }

        return audit;
    }

    // Copy of ReadBoneMatrixTable of ObjectTableService.cpp, written in place in the store.
    // return: Whether it set a table.
    auto FillBones(const RawObject& datum, std::uint32_t handle, BoneMatricesStore& store) -> bool
    {
        const std::uint16_t size = datum.Read<std::uint16_t>(ObjeOffset::k_NodeMatricesSize);
        const std::uint16_t offset = datum.Read<std::uint16_t>(ObjeOffset::k_NodeMatricesOffset);

        if (offset == 0xFFFF || offset < k_MinDatumSize) return false;
        if (size == 0 || size % sizeof(BoneMatrix) != 0) return false;

        const std::uint32_t nodeCount = static_cast<std::uint32_t>(size / sizeof(BoneMatrix));
        if (nodeCount >= k_MaxNodes || nodeCount == 0) return false;

        BoneMatrixTable& table = store.Write(handle);
        table.Matrices.resize(nodeCount);
        if (!datum.ReadRaw(offset, table.Matrices.data(), nodeCount * sizeof(BoneMatrix)))
        {
            store.Discard(handle);
            return false;
        }

        return true;
    }

    // Copy of ReadDamageSectionTable of ObjectTableService.cpp, written in place in the store.
    // return: Whether it set a table.
    auto FillDamage(const RawObject& datum, std::uint32_t handle, DamageSectionsStore& store) -> bool
    {
        DamageSectionTable& table = store.Write(handle);

        const std::uint16_t regionsSize = datum.Read<std::uint16_t>(ObjeOffset::k_DamageSectionsSize);
        const std::uint16_t regionsOffsetRaw = datum.Read<std::uint16_t>(ObjeOffset::k_DamageSectionsOffset);
        const std::uint16_t count = regionsSize / k_DamageSectionStride;
        if (regionsOffsetRaw != 0xFFFF && count != 0 && count < 256)
        {
            std::array<DamageSection, 256> raw{};
            if (datum.ReadRaw(regionsOffsetRaw, raw.data(), count * sizeof(DamageSection)))
            {
                table.Sections.resize(count);
                for (std::uint16_t section = 0; section < count; ++section)
                {
                    table.Sections[section].DamageLevelMask = raw[section].DamageLevelMask;
                    table.Sections[section].Vitality = raw[section].Vitality;
                }
            }
        }

        const std::uint16_t size = datum.Read<std::uint16_t>(ObjeOffset::k_RegionStateSize);
        const std::uint16_t offset = datum.Read<std::uint16_t>(ObjeOffset::k_RegionStateOffset);
        if (offset != 0xFFFF && size != 0 && size <= k_RegionBlockMaxSize)
        {
            table.Regions.Bytes.resize(size);
            if (datum.ReadRaw(offset, table.Regions.Bytes.data(), size))
            {
                table.Regions.Size = size;
                table.Regions.Offset = offset;
            }
            else
            {
                table.Regions.Bytes.clear();
            }
        }

        if (table.Sections.empty() && table.Regions.Bytes.empty())
        {
            store.Discard(handle);
            return false;
        }

        return true;
    }

    auto TimeRow(std::string_view label, const Series& series) -> std::string
    {
        const Stats s{ series.Summary() };
        return std::format("{:<46} n={:<6} mean={:>9.1f} p50={:>9.1f} p99={:>9.1f} max={:>10.1f} us", label, s.N, s.Mean, s.P50, s.P99, s.Max);
    }

    auto CounterRow(std::string_view label, const Series& series) -> std::string
    {
        const Stats s{ series.Summary() };
        return std::format("{:<46} n={:<6} mean={:>9.2f} p99={:>9.1f} max={:>10.1f}", label, s.N, s.Mean, s.P99, s.Max);
    }

    // The Snapshot of before S2.C: a map with a vector of bytes per object. Capture does not build it anymore: the C1 replica keeps
    // building it, so C1 stays as the reference of the old path and C0 is the production one.
    struct OldSnapshot
    {
        struct OldObject
        {
            std::uint32_t Handle{};
            std::uintptr_t Address{};
            std::uint8_t KindId{};
            std::vector<std::uint8_t> Bytes{};
        };

        std::unordered_map<std::uint32_t, OldObject> RawObjects{};
        std::array<Region, k_RegionCount> Regions{};
    };

    class SnapshotBench
    {
    public:
        SnapshotBench() = default;
        ~SnapshotBench() = default;

        SnapshotBench(const SnapshotBench&) = delete;
        auto operator=(const SnapshotBench&) -> SnapshotBench& = delete;

        // Runs before the pipeline of a record: the measures that need the Snapshot and the state the previous record left.
        // return: The endStage that times the 24 stages.
        auto Before(const Chain& chain, const Snapshot& snapshot, std::size_t record) -> std::function<void()>
        {
            m_Snapshot = &snapshot;
            m_Alive.Add(static_cast<double>(snapshot.RawObjects.Size()));
            m_IsReplicaPending = false;
            m_IsExtraPending = false;

            // The replica of the dirty pass and of the bone and damage stores runs on every record, like production, so its copies and
            // tables are those of the previous tick. It is timed only on the measured records.
            const bool isMeasured{ (record - 1) % k_EveryRecords == 0 };
            this->ReplicaDirtyPass(snapshot, isMeasured);

            if (isMeasured)
            {
                this->MeasureCapture(snapshot);
                this->MeasureLight(chain);
                this->MeasureExtendedLight();
                this->MeasureObjectTable(chain, snapshot);
            }

            m_StageIndex = 0;
            m_Mark = steady_clock::now();
            return [this]() {
                const auto now{ steady_clock::now() };
                if (m_StageIndex < m_Stages.size()) m_Stages[m_StageIndex].Add(Micros(m_Mark, now));
                ++m_StageIndex;
                m_Mark = now;
            };
        }

        // Runs after the pipeline of a record: checks the copies of the ObjectTable stage against what the pipeline published.
        auto After(const Chain& chain) -> void
        {
            const bool isMeasured{ m_IsReplicaPending };
            if (m_IsExtraPending) this->MeasurePoseFrame(chain);
            if (isMeasured) this->VerifyObjectTable(chain);
            this->ReplicaRowsPass(chain, isMeasured);
        }

        auto Differences() const -> std::size_t { return m_CaptureDiffs + m_ObjectDiffs; }
        auto Notes() const -> const std::vector<std::string>& { return m_Notes; }
        auto Measured() const -> std::size_t { return m_C0.Summary().N; }
        auto AliveStats() const -> Stats { return m_Alive.Summary(); }

        // return: The report lines.
        auto Lines() const -> std::vector<std::string>
        {
            std::vector<std::string> lines{};
            const auto add{ [&](std::string text) { lines.push_back(std::move(text)); } };

            add(std::format("Capture, over fake memory built from each record: {} records measured.", m_C0.Summary().N));
            add(TimeRow("C0 Capture (production)", m_C0));
            add(TimeRow("C0 + destroying the previous Snapshot", m_C0Destroy));
            add(std::format("C0 check: {} Snapshots compared with the record (handles, KindId and bytes of every object, every region, the flags), {} differences.",
                m_CaptureCompared, m_CaptureDiffs));
            add("");
            add("C1 breakdown of the OLD path of Capture (before S2.C: map, a vector per object, a new Snapshot each tick), with a clock around each step:");
            add(TimeRow("C1 make_shared<Snapshot>", m_C1Make));
            add(TimeRow("C1 objects (walk + vector + ReadRaw + emplace)", m_C1Objects));
            add(TimeRow("C1   of which the walk of the table alone", m_C1Walk));
            add(TimeRow("C1   of which one vector per object (resize)", m_C1Alloc));
            add(TimeRow("C1   of which ReadRaw into prepared buffers", m_C1ReadObjects));
            add(TimeRow("C1 regions (resize + ReadRaw, 9)", m_C1Regions));
            add(TimeRow("C1   of which ReadRaw into prepared buffers", m_C1ReadRegions));
            add(TimeRow("C1 destroy the previous Snapshot", m_C1Destroy));
            add(TimeRow("C1 sum of make + objects + regions", m_C1Sum));
            add(CounterRow("C1 objects copied", m_CObjects));
            add(CounterRow("C1 bytes of objects", m_CObjectBytes));
            add(CounterRow("C1 bytes of regions", m_CRegionBytes));
            add("");
            add("C2 reference (only the memcpy of the same bytes into prepared buffers):");
            add(TimeRow("C2 objects", m_C2Objects));
            add(TimeRow("C2 regions", m_C2Regions));
            add(TimeRow("C2 total", m_C2));
            add("");
            add("Light tick of the sparse mode (Q101.B), over the same fake memory: CaptureLight, the decode of the light snapshot and the flag pass (BuildFlags, without the events):");
            add(TimeRow("L0 CaptureLight (production)", m_L0));
            add(TimeRow("L1 decode: light objects and light game", m_L1));
            add(TimeRow("L2 flag pass: BuildFlags", m_L2));
            add(TimeRow("L3 sum L0 + L1 + L2 (target: under 50 us)", m_L3));
            add(CounterRow("L0 objects in the light snapshot", m_LObjects));
            add(CounterRow("L2 flags built", m_LFlags));
            add("");
            add("Extended light tick (D432), bench-only replica of what CaptureLight would copy besides L0 (PlayerArray + live player bipeds + children chain + parent, whole datums) and the AI side of a sample:");
            add(TimeRow("X0 extra copy (us per sample tick)", m_X0));
            add(TimeRow("X1 decode of the bone matrices of the extra objects (AI)", m_X1));
            add(TimeRow("X2 BuildPoseFrame (AI, on the tables of the full chain)", m_XPose));
            add(CounterRow("X0 extra bytes copied (PlayerArray + datums)", m_XBytes));
            add(CounterRow("X0 extra objects", m_XObjects));
            add(CounterRow("X2 objects of the PoseFrame", m_XPoseObjects));
            add("");
            add("ObjectTable stage:");
            add(TimeRow("O0 stage ObjectTable (production, every record)", m_Stages[0]));
            add(std::format("O1 breakdown on a copy of the previous table, {} records measured:", m_O1Publish.Summary().N));
            add(TimeRow("O1 dead objects: Discard + Prune of the stores", m_O1Clear));
            add(TimeRow("O1 dirty pass (memcmp + copy of the dirty)", m_O1Dirty));
            add(TimeRow("O1 AuditHandles", m_O1Audit));
            add(TimeRow("O1 Publish by rows (replica store, every record)", m_O1Publish));
            add(TimeRow("O1 bones store: Discard + write of the dirty", m_O1Bones));
            add(TimeRow("O1 damage store: Discard + write of the dirty", m_O1Damage));
            add(TimeRow("O1 sum of the parts above", m_O1Sum));
            add(TimeRow("O1 rest of O0 (UpdateObjectData etc.), O0 - sum", m_O1Rest));
            add(CounterRow("O1 alive objects in the table", m_OTable));
            add(CounterRow("O1 new objects of the tick", m_ONew));
            add(CounterRow("O1 dead objects of the tick", m_ODead));
            add(CounterRow("O1 rows changed per publish (every record)", m_ORowsChanged));
            add(CounterRow("O1 dirty objects of the tick (every record)", m_ODirty));
            add(CounterRow("O1 clean objects of the tick (every record)", m_OClean));
            add(CounterRow("O1 bone tables set", m_OBoneSets));
            add(CounterRow("O1 damage tables set", m_ODamageSets));
            add(std::format("O1 check: {} tables compared (WorldOrigin, who is alive, audit, bone and damage tables), {} differences.", m_ObjectCompared, m_ObjectDiffs));
            add("O2 reference for Publish:");
            add(TimeRow("O2 copy of the table into an existing map", m_O2Assign));
            add(TimeRow("O2 publish a shared_ptr without copy", m_O2Pointer));
            add(TimeRow("O2 destroy a whole table (the previous one)", m_O2Destroy));
            add("");
            add("P0 the 24 stages of the pipeline, mean per tick, every record:");
            for (std::size_t index{ 0 }; index < k_StageCount; ++index) add(TimeRow(std::format("P0 {:02} {}", index, k_PipelineStageNames[index]), m_Stages[index]));
            add("");
            add(CounterRow("Alive objects of the Snapshot (every record)", m_Alive));

            return lines;
        }

        // return: The closing lines: the heaviest, and what S2.C and S2.O could save at most.
        auto Summary() const -> std::vector<std::string>
        {
            std::vector<std::string> lines{};
            std::vector<std::pair<std::string, double>> rows{};
            rows.emplace_back("Capture (C0)", m_C0.Summary().Mean);
            for (std::size_t index{ 0 }; index < k_StageCount; ++index) rows.emplace_back(std::format("stage {}", k_PipelineStageNames[index]), m_Stages[index].Summary().Mean);
            std::ranges::sort(rows, [](const auto& a, const auto& b) { return a.second > b.second; });

            lines.push_back("Heaviest per tick (Capture and the 24 stages), mean us:");
            for (std::size_t index{ 0 }; index < (std::min)(rows.size(), std::size_t{ 5 }); ++index) lines.push_back(std::format("  {:<28} {:>9.1f}", rows[index].first, rows[index].second));

            double total{ m_C0.Summary().Mean };
            for (const Series& stage : m_Stages) total += stage.Summary().Mean;
            lines.push_back(std::format("Capture + 24 stages: {:.1f} us. Capture is {:.1f} %, stage ObjectTable {:.1f} %.", total,
                100.0 * m_C0.Summary().Mean / total, 100.0 * m_Stages[0].Summary().Mean / total));

            const double c0{ m_C0.Summary().Mean };
            const double c2{ m_C2.Summary().Mean };
            lines.push_back(std::format("C0 - C2 (the most S2.C can save): {:.1f} - {:.1f} = {:.1f} us per tick ({:.1f} % of Capture).", c0, c2, c0 - c2, 100.0 * (c0 - c2) / c0));

            const double o0{ m_Stages[0].Summary().Mean };
            const double publish{ m_O1Publish.Summary().Mean };
            const double pointer{ m_O2Pointer.Summary().Mean };
            lines.push_back(std::format("O0 - O2 (the most S2.O can save in Publish): Publish {:.1f} - pointer {:.1f} = {:.1f} us per tick, of O0 {:.1f} us ({:.1f} %).",
                publish, pointer, publish - pointer, o0, 100.0 * (publish - pointer) / o0));
            return lines;
        }

    private:
        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        LifecycleStore m_Lifecycle{};
        MemoryReaderService m_Reader{};
        CaptureStore m_Store{};
        TelemetryStore m_Telemetry{};
        CaptureService m_Service{ m_Log, m_Lifecycle, m_Reader, m_Store, m_Telemetry };
        FakeEngineMemory m_Memory{};

        const Snapshot* m_Snapshot{};
        steady_clock::time_point m_Mark{};
        std::size_t m_StageIndex{};
        std::array<Series, k_StageCount> m_Stages{};
        Series m_Alive{};

        // Capture.
        std::shared_ptr<const Snapshot> m_PreviousCaptured{};
        std::shared_ptr<OldSnapshot> m_PreviousReplica{};
        std::vector<std::uint8_t> m_ObjectBuffer{};
        std::vector<std::uint8_t> m_RegionBuffer{};
        std::size_t m_CaptureCompared{};
        std::size_t m_CaptureDiffs{};
        Series m_C0{}, m_C0Destroy{};
        Series m_C1Make{}, m_C1Objects{}, m_C1Walk{}, m_C1Alloc{}, m_C1ReadObjects{}, m_C1Regions{}, m_C1ReadRegions{}, m_C1Destroy{}, m_C1Sum{};
        Series m_C2Objects{}, m_C2Regions{}, m_C2{};
        Series m_CObjects{}, m_CObjectBytes{}, m_CRegionBytes{};

        // Light tick.
        Series m_L0{}, m_L1{}, m_L2{}, m_L3{}, m_LObjects{}, m_LFlags{};

        // ObjectTable.
        ObjectTableStore m_ReplicaStore{};
        BoneMatricesStore m_ReplicaBones{};
        BoneMatricesStore m_FreshBones{};
        DamageSectionsStore m_FreshDamage{};
        DamageSectionsStore m_ReplicaDamage{};
        ObjectTable m_O2Target{};
        std::atomic<std::shared_ptr<const ObjectTable>> m_O2Sink{};
        bool m_IsReplicaPending{};
        std::shared_ptr<const ObjectTable> m_ReplicaPrevious{};
        std::vector<std::uint32_t> m_RowHandles{};
        double m_PassAuditUs{};
        Series m_ORowsChanged{};
        HandleAudit m_ReplicaAudit{};
        std::vector<std::uint32_t> m_ReplicaList{};
        std::size_t m_ReplicaBoneSets{};
        std::size_t m_ReplicaDamageSets{};
        std::size_t m_ObjectCompared{};
        std::size_t m_ObjectDiffs{};
        // Replica of the dirty pass of ObjectTableService: the copies live between records.
        RawCopies m_ReplicaCopies{};
        std::vector<std::uint8_t> m_ReplicaDirty{};
        std::vector<std::uint32_t> m_ReplicaHandles{};
        double m_PassClearUs{}, m_PassDirtyUs{}, m_PassBonesUs{}, m_PassDamageUs{};
        Series m_ODirty{}, m_OClean{}, m_O1Dirty{};
        Series m_O1Clear{}, m_O1Audit{}, m_O1Publish{}, m_O1Bones{}, m_O1Damage{}, m_O1Sum{}, m_O1Rest{};
        Series m_OTable{}, m_ONew{}, m_ODead{}, m_OBoneSets{}, m_ODamageSets{};
        Series m_O2Assign{}, m_O2Pointer{}, m_O2Destroy{};
        std::vector<std::string> m_Notes{};

        // Extended light tick (D432): the extra copy of the light tick of a sample, written as CaptureLight would, and the PoseFrame of the AI side.
        Snapshot m_Extra{};
        BoneMatricesStore m_ExtraBones{};
        bool m_IsExtraPending{};
        Series m_X0{}, m_X1{}, m_XBytes{}, m_XObjects{}, m_XPose{}, m_XPoseObjects{};

        auto Note(std::string text) -> void
        {
            if (m_Notes.size() < 20) m_Notes.push_back(std::move(text));
        }

        // Slots of the table to walk, as ObjectSlotLimit of CaptureService.cpp.
        auto SlotLimit() -> std::uint32_t
        {
            const std::uintptr_t objectArray{ m_Reader.Read<std::uintptr_t>(m_Store.GetThreadContext(), k_ThreadContextObjectDataOffset) };
            const std::int32_t capacity{ m_Reader.Read<std::int32_t>(objectArray, k_DataArrayCapacity) };
            const std::int32_t firstUnused{ m_Reader.Read<std::int32_t>(objectArray, k_DataArrayFirstUnusedIndex) };

            std::uint32_t limit{ k_MaxObjects };
            if (capacity > 0) limit = (std::min)(limit, static_cast<std::uint32_t>(capacity));
            if (firstUnused > 0) limit = (std::min)(limit, static_cast<std::uint32_t>(firstUnused));
            return limit;
        }

        // Walks the table as CopyObjects does and calls visit(handle, address, datumSize, kindId) for each live entry.
        template <typename Visit>
        auto WalkTable(Visit&& visit) -> void
        {
            const std::uintptr_t tableBase{ m_Store.GetObjectTableBase() };
            const std::uint32_t slotLimit{ this->SlotLimit() };
            for (std::uint32_t index{ 0 }; index < slotLimit; ++index)
            {
                const std::uintptr_t entryAddress{ tableBase + (index * k_EntrySize) };

                const std::uint16_t salt{ m_Reader.Read<std::uint16_t>(entryAddress, k_EntrySaltOffset) };
                if (salt == 0) continue;

                const std::uintptr_t address{ m_Reader.Read<std::uintptr_t>(entryAddress, k_EntryAddressOffset) };
                if (address == 0) continue;

                const std::uint16_t datumSize{ m_Reader.Read<std::uint16_t>(entryAddress, k_EntryDatumSizeOffset) };
                if (datumSize < k_MinDatumSize) continue;

                const std::uint8_t kindId{ m_Reader.Read<std::uint8_t>(entryAddress, k_EntryKindOffset) };
                visit((static_cast<std::uint32_t>(salt) << 16) | index, address, datumSize, kindId);
            }
        }

        auto VerifyCapture(const Snapshot& record, const Snapshot& captured) -> void
        {
            ++m_CaptureCompared;
            std::size_t before{ m_CaptureDiffs };

            if (captured.HasThreadContext != record.HasThreadContext) ++m_CaptureDiffs;
            if (captured.HasObjectTable != record.HasObjectTable) ++m_CaptureDiffs;
            if (captured.RawObjects.Size() != record.RawObjects.Size()) ++m_CaptureDiffs;
            for (const RawObject& raw : record.RawObjects)
            {
                const RawObject* found{ captured.RawObjects.Find(raw.Handle) };
                if (found == nullptr || found->Handle != raw.Handle || found->KindId != raw.KindId || !std::ranges::equal(found->Bytes, raw.Bytes)) ++m_CaptureDiffs;
            }
            for (std::size_t id{ 0 }; id < k_RegionCount; ++id)
            {
                if (captured.Regions[id].Bytes != record.Regions[id].Bytes) ++m_CaptureDiffs;
            }

            if (m_CaptureDiffs != before) this->Note(std::format("Capture differs from the record in {} things (record {}).", m_CaptureDiffs - before, m_CaptureCompared));
        }

        // C0, C1 and C2 for the Snapshot of this record.
        // Times the light capture over the memory MeasureCapture just loaded, then the decode of its snapshot and the flag pass on the chain.
        // note: The chain is only touched in its light stores. The flag pass is timed without the events service, which keeps memory.
        auto MeasureLight(const Chain& chain) -> void
        {
            auto start{ steady_clock::now() };
            const std::shared_ptr<const Snapshot> light{ m_Service.CaptureLight() };
            auto end{ steady_clock::now() };
            const double captureUs{ Micros(start, end) };

            Chain& target{ const_cast<Chain&>(chain) };
            start = steady_clock::now();
            target.m_Tables.m_LightObjectService.UpdateObjectTable(*light);
            target.m_Tables.m_LightGameService.Update(*light);
            end = steady_clock::now();
            const double decodeUs{ Micros(start, end) };

            start = steady_clock::now();
            const auto flags{ target.m_Environment.m_FlagPassService.BuildFlags() };
            end = steady_clock::now();
            const double flagsUs{ Micros(start, end) };

            m_L0.Add(captureUs);
            m_L1.Add(decodeUs);
            m_L2.Add(flagsUs);
            m_L3.Add(captureUs + decodeUs + flagsUs);
            m_LObjects.Add(static_cast<double>(light->RawObjects.Size()));
            m_LFlags.Add(static_cast<double>(flags.Flags.size()));
        }

        // Copies the datum of the handle into m_Extra as the extended CaptureLight would.
        // return: The copied object, or null when the slot does not hold that handle or the datum could not be read.
        auto CopyExtra(std::uint32_t handle, std::uintptr_t tableBase) -> const RawObject*
        {
            const std::uintptr_t entryAddress{ tableBase + ((handle & k_HandleIndexMask) * k_EntrySize) };
            if (m_Reader.Read<std::uint16_t>(entryAddress, k_EntrySaltOffset) != (handle >> k_SaltShift)) return nullptr;

            const RawObject* existing{ m_Extra.RawObjects.Find(handle) };
            if (existing != nullptr) return existing;

            const std::uintptr_t address{ m_Reader.Read<std::uintptr_t>(entryAddress, k_EntryAddressOffset) };
            const std::uint16_t datumSize{ m_Reader.Read<std::uint16_t>(entryAddress, k_EntryDatumSizeOffset) };
            if (address == 0 || datumSize < k_MinDatumSize) return nullptr;

            const std::uint8_t kindId{ m_Reader.Read<std::uint8_t>(entryAddress, k_EntryKindOffset) };
            const std::optional<std::span<std::uint8_t>> bytes{ m_Extra.RawObjects.Emplace(handle, address, kindId, datumSize) };
            if (!bytes) return nullptr;

            if (!m_Reader.ReadRaw(address, bytes->data(), datumSize))
            {
                m_Extra.RawObjects.PopLast();
                return nullptr;
            }
            return m_Extra.RawObjects.Find(handle);
        }

        // Copies a chain of siblings and, recursively, the children of each.
        auto CopyExtraChain(std::uint32_t first, std::uintptr_t tableBase) -> void
        {
            std::uint32_t handle{ first };
            for (std::uint32_t visited{ 0 }; visited < k_MaxObjects && handle != k_NoHandle; ++visited)
            {
                const RawObject* child{ this->CopyExtra(handle, tableBase) };
                if (child == nullptr) return;

                this->CopyExtraChain(child->Read<std::uint32_t>(ObjeOffset::k_ChildHandle), tableBase);
                handle = child->Read<std::uint32_t>(ObjeOffset::k_NextSiblingHandle);
            }
        }

        // Times the extra copy of the extended light tick over the memory MeasureCapture just loaded, and the decode of the bone matrices of what it copied.
        // note: Bench-only replica: CaptureService has no such copy yet. The weapons (light kind) are already in the light snapshot, so they are not counted.
        auto MeasureExtendedLight() -> void
        {
            const std::uintptr_t tableBase{ m_Store.GetObjectTableBase() };
            const std::uintptr_t playerBase{ m_Store.GetPlayerTableBase() };
            if (tableBase == 0 || playerBase == 0) return;

            auto start{ steady_clock::now() };
            m_Extra.RawObjects.Clear();
            Region& players{ m_Extra.Regions[static_cast<std::size_t>(RegionId::PlayerArray)] };
            players.OriginalAddress = playerBase;
            players.Bytes.resize(RegionSize(RegionId::PlayerArray));
            if (!m_Reader.ReadRaw(playerBase, players.Bytes.data(), players.Bytes.size())) return;

            for (std::size_t index{ 0 }; index < k_MaxPlayers; ++index)
            {
                const std::size_t entry{ index * k_Base };
                std::uint16_t playerHandle{};
                std::uint32_t bipedHandle{};
                std::memcpy(&playerHandle, players.Bytes.data() + entry + PlayerOffset::k_Handle, sizeof(playerHandle));
                if (playerHandle == 0) continue;
                std::memcpy(&bipedHandle, players.Bytes.data() + entry + PlayerOffset::k_AliveBipedHandle, sizeof(bipedHandle));
                if (bipedHandle == k_NoHandle) continue;

                const RawObject* biped{ this->CopyExtra(bipedHandle, tableBase) };
                if (biped == nullptr) continue;

                this->CopyExtra(biped->Read<std::uint32_t>(ObjeOffset::k_ParentHandle), tableBase);
                this->CopyExtraChain(biped->Read<std::uint32_t>(ObjeOffset::k_ChildHandle), tableBase);
            }
            auto end{ steady_clock::now() };
            m_X0.Add(Micros(start, end));

            std::size_t bytes{ players.Bytes.size() };
            start = steady_clock::now();
            for (const RawObject& object : m_Extra.RawObjects)
            {
                bytes += object.Bytes.size();
                m_ExtraBones.Discard(object.Handle);
                FillBones(object, object.Handle, m_ExtraBones);
            }
            end = steady_clock::now();
            m_X1.Add(Micros(start, end));
            m_XBytes.Add(static_cast<double>(bytes) / 1024.0);
            m_XObjects.Add(static_cast<double>(m_Extra.RawObjects.Size()));
            m_IsExtraPending = true;
        }

        // Times BuildPoseFrame on the tables the pipeline just published (the same objects the light tables would hold on a sample tick).
        auto MeasurePoseFrame(const Chain& chain) -> void
        {
            m_IsExtraPending = false;
            const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
            const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
            const auto game{ chain.m_Tables.m_GameStore.Acquire() };
            if (!objects || !players || !game || m_Snapshot == nullptr) return;

            const auto start{ steady_clock::now() };
            const auto frame{ Blam::Runtime::Pose::System::BuildPoseFrame(*m_Snapshot, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, 1, 1) };
            const auto end{ steady_clock::now() };
            m_XPose.Add(Micros(start, end));
            m_XPoseObjects.Add(static_cast<double>(frame.Objects.size()));
        }

        auto MeasureCapture(const Snapshot& snapshot) -> void
        {
            m_Memory.Load(snapshot, m_Store);

            std::size_t objectBytes{};
            for (const auto& object : m_Memory.m_Live) objectBytes += object.Size;
            std::size_t regionBytes{};
            for (const auto& source : m_Memory.m_Sources) regionBytes += source.Size;
            m_CObjects.Add(static_cast<double>(m_Memory.m_Live.size()));
            m_CObjectBytes.Add(static_cast<double>(objectBytes));
            m_CRegionBytes.Add(static_cast<double>(regionBytes));
            m_ObjectBuffer.resize(objectBytes);
            m_RegionBuffer.resize(regionBytes);

            // C0: the production call.
            auto start{ steady_clock::now() };
            std::shared_ptr<const Snapshot> captured{ m_Service.Capture() };
            auto end{ steady_clock::now() };
            m_C0.Add(Micros(start, end));
            this->VerifyCapture(snapshot, *captured);

            // The store held the previous one until Capture published: this reference is the last, so this is its destruction.
            const double c0Us{ Micros(start, end) };
            start = steady_clock::now();
            m_PreviousCaptured = std::move(captured);
            end = steady_clock::now();
            m_C0Destroy.Add(c0Us + Micros(start, end));

            // C1: the steps of Capture.
            start = steady_clock::now();
            auto replica{ std::make_shared<OldSnapshot>() };
            end = steady_clock::now();
            const double makeUs{ Micros(start, end) };
            m_C1Make.Add(makeUs);

            start = steady_clock::now();
            this->CopyObjectsReplica(*replica);
            end = steady_clock::now();
            const double objectsUs{ Micros(start, end) };
            m_C1Objects.Add(objectsUs);

            start = steady_clock::now();
            this->CopyRegionsReplica(*replica);
            end = steady_clock::now();
            const double regionsUs{ Micros(start, end) };
            m_C1Regions.Add(regionsUs);

            start = steady_clock::now();
            m_PreviousReplica = std::move(replica);
            end = steady_clock::now();
            m_C1Destroy.Add(Micros(start, end));
            m_C1Sum.Add(makeUs + objectsUs + regionsUs);

            // The parts of the objects.
            std::size_t live{};
            start = steady_clock::now();
            this->WalkTable([&](std::uint32_t, std::uintptr_t, std::uint16_t, std::uint8_t) { ++live; });
            end = steady_clock::now();
            m_C1Walk.Add(Micros(start, end));

            {
                std::vector<std::vector<std::uint8_t>> vectors(m_Memory.m_Live.size());
                start = steady_clock::now();
                for (std::size_t index{ 0 }; index < vectors.size(); ++index) vectors[index].resize(m_Memory.m_Live[index].Size);
                end = steady_clock::now();
                m_C1Alloc.Add(Micros(start, end));
            }

            std::size_t used{};
            start = steady_clock::now();
            for (const auto& object : m_Memory.m_Live)
            {
                m_Reader.ReadRaw(object.Address, m_ObjectBuffer.data() + used, object.Size);
                used += object.Size;
            }
            end = steady_clock::now();
            m_C1ReadObjects.Add(Micros(start, end));

            used = 0;
            start = steady_clock::now();
            for (const auto& source : m_Memory.m_Sources)
            {
                if (source.Address == 0) continue;
                m_Reader.ReadRaw(source.Address, m_RegionBuffer.data() + used, source.Size);
                used += source.Size;
            }
            end = steady_clock::now();
            m_C1ReadRegions.Add(Micros(start, end));

            // C2: memcpy into the same prepared buffers.
            used = 0;
            start = steady_clock::now();
            for (const auto& object : m_Memory.m_Live)
            {
                std::memcpy(m_ObjectBuffer.data() + used, reinterpret_cast<const void*>(object.Address), object.Size);
                used += object.Size;
            }
            end = steady_clock::now();
            m_C2Objects.Add(Micros(start, end));

            used = 0;
            const auto startRegions{ steady_clock::now() };
            for (const auto& source : m_Memory.m_Sources)
            {
                if (source.Address == 0) continue;
                std::memcpy(m_RegionBuffer.data() + used, reinterpret_cast<const void*>(source.Address), source.Size);
                used += source.Size;
            }
            const auto endRegions{ steady_clock::now() };
            m_C2Regions.Add(Micros(startRegions, endRegions));
            m_C2.Add(Micros(start, endRegions));
        }

        // C1 objects: a copy of CopyObjects of CaptureService.cpp as it was before S2.C (a vector per object, a map).
        auto CopyObjectsReplica(OldSnapshot& snapshot) -> void
        {
            this->WalkTable([&](std::uint32_t handle, std::uintptr_t address, std::uint16_t datumSize, std::uint8_t kindId) {
                OldSnapshot::OldObject object{};
                object.Handle = handle;
                object.Address = address;
                object.KindId = kindId;

                object.Bytes.resize(datumSize);
                if (!m_Reader.ReadRaw(address, object.Bytes.data(), datumSize)) return;

                snapshot.RawObjects.emplace(object.Handle, std::move(object));
            });
        }

        // C1 regions: a copy of CopyRegion of CaptureService.cpp for each region the fake memory holds.
        auto CopyRegionsReplica(OldSnapshot& snapshot) -> void
        {
            for (std::size_t id{ 0 }; id < k_RegionCount; ++id)
            {
                const std::uintptr_t address{ m_Memory.m_Sources[id].Address };
                if (address == 0) continue;

                Region& region{ snapshot.Regions[id] };
                region.OriginalAddress = address;
                region.Bytes.resize(RegionSize(static_cast<RegionId>(id)));

                if (!m_Reader.ReadRaw(address, region.Bytes.data(), region.Bytes.size()))
                {
                    region.Bytes.clear();
                    region.OriginalAddress = 0;
                }
            }
        }

        // O1 and O2 on a copy of the table the previous record left, for the Snapshot of this record. The chain is not touched.
        // The dirty pass and the bone and damage stores of ObjectTableService::UpdateObjectTable, over every object of the Snapshot.
        // note: Runs on every record. The times are kept in m_Pass* and added to the series when measured.
        auto ReplicaDirtyPass(const Snapshot& snapshot, bool isMeasured) -> void
        {
            std::size_t dirty{};
            m_ReplicaDirty.assign(snapshot.RawObjects.Size(), 0);
            auto start{ steady_clock::now() };
            std::size_t index{ 0 };
            for (const RawObject& datum : snapshot.RawObjects)
            {
                const std::uint32_t slot{ datum.Handle & k_HandleIndexMask };
                bool isDirty{ true };
                if (slot < k_MaxObjects)
                {
                    auto& copy{ m_ReplicaCopies[slot] };
                    if (copy.Handle == datum.Handle && copy.Bytes.size() == datum.Bytes.size() &&
                        (datum.Bytes.empty() || std::memcmp(copy.Bytes.data(), datum.Bytes.data(), datum.Bytes.size()) == 0)) isDirty = false;
                    else
                    {
                        copy.Handle = datum.Handle;
                        copy.Bytes.assign(datum.Bytes.begin(), datum.Bytes.end());
                    }
                }

                m_ReplicaDirty[index++] = isDirty ? 1 : 0;
                if (isDirty) ++dirty;
            }
            auto end{ steady_clock::now() };
            m_PassDirtyUs = Micros(start, end);

            start = steady_clock::now();
            index = 0;
            for (const RawObject& datum : snapshot.RawObjects)
            {
                if (m_ReplicaDirty[index++] == 0) continue;

                m_ReplicaBones.Discard(datum.Handle);
                FillBones(datum, datum.Handle, m_ReplicaBones);
            }
            end = steady_clock::now();
            m_PassBonesUs = Micros(start, end);

            start = steady_clock::now();
            index = 0;
            for (const RawObject& datum : snapshot.RawObjects)
            {
                if (m_ReplicaDirty[index++] == 0) continue;

                m_ReplicaDamage.Discard(datum.Handle);
                FillDamage(datum, datum.Handle, m_ReplicaDamage);
            }
            end = steady_clock::now();
            m_PassDamageUs = Micros(start, end);

            // The objects of the last record that are gone lose their tables, then the stores prune.
            start = steady_clock::now();
            for (const std::uint32_t handle : m_ReplicaHandles)
            {
                if (snapshot.RawObjects.Contains(handle)) continue;

                m_ReplicaBones.Discard(handle);
                m_ReplicaDamage.Discard(handle);
            }
            m_ReplicaBones.Prune();
            m_ReplicaDamage.Prune();
            end = steady_clock::now();
            m_PassClearUs = Micros(start, end);

            m_ReplicaHandles.clear();
            for (const RawObject& datum : snapshot.RawObjects) m_ReplicaHandles.push_back(datum.Handle);

            m_ODirty.Add(static_cast<double>(dirty));
            m_OClean.Add(static_cast<double>(snapshot.RawObjects.Size() - dirty));
            if (isMeasured)
            {
                m_O1Clear.Add(m_PassClearUs);
                m_O1Dirty.Add(m_PassDirtyUs);
                m_O1Bones.Add(m_PassBonesUs);
                m_O1Damage.Add(m_PassDamageUs);
            }
        }

        auto MeasureObjectTable(const Chain& chain, const Snapshot& snapshot) -> void
        {
            m_ReplicaPrevious = chain.m_Tables.m_ObjectStore.Acquire();
            if (!m_ReplicaPrevious || m_ReplicaPrevious->empty() || !snapshot.HasObjectTable) return;

            std::size_t added{};
            for (const RawObject& datum : snapshot.RawObjects)
            {
                if (!m_ReplicaPrevious->contains(datum.Handle)) ++added;
            }

            std::size_t dead{};
            // The objects the stores of bones and damage are checked for: the ones of the table that the Snapshot still has.
            m_ReplicaList.clear();
            for (const auto& [handle, object] : *m_ReplicaPrevious)
            {
                if (snapshot.RawObjects.Contains(handle)) m_ReplicaList.push_back(handle);
                else ++dead;
            }

            auto start{ steady_clock::now() };
            m_ReplicaAudit = AuditHandles(snapshot);
            auto end{ steady_clock::now() };
            m_PassAuditUs = Micros(start, end);
            m_O1Audit.Add(m_PassAuditUs);

            // The dirty pass already ran for this record: its parts are the ones kept by ReplicaDirtyPass.
            m_ReplicaBoneSets = 0;
            m_ReplicaDamageSets = 0;
            for (const std::uint32_t handle : m_ReplicaList)
            {
                if (m_ReplicaBones.Get(handle) != nullptr) ++m_ReplicaBoneSets;
                if (m_ReplicaDamage.Get(handle) != nullptr) ++m_ReplicaDamageSets;
            }

            // The truth for the check: every table read in full from the Snapshot, as the code did before the dirty pass.
            for (const std::uint32_t handle : m_ReplicaList)
            {
                const RawObject* datum{ snapshot.RawObjects.Find(handle) };
                m_FreshBones.Discard(handle);
                m_FreshDamage.Discard(handle);
                FillBones(*datum, handle, m_FreshBones);
                FillDamage(*datum, handle, m_FreshDamage);
            }

            m_OTable.Add(static_cast<double>(m_ReplicaPrevious->size()));
            m_ONew.Add(static_cast<double>(added));
            m_ODead.Add(static_cast<double>(dead));
            m_OBoneSets.Add(static_cast<double>(m_ReplicaBoneSets));
            m_ODamageSets.Add(static_cast<double>(m_ReplicaDamageSets));

            // O2: the same table copied onto a map that already exists, and published as a pointer.
            start = steady_clock::now();
            m_O2Target = *m_ReplicaPrevious;
            end = steady_clock::now();
            m_O2Assign.Add(Micros(start, end));

            // Dropping the table of the last measure is a cost of its own (the destruction of a whole table): it is timed apart.
            start = steady_clock::now();
            m_O2Sink.store(nullptr, std::memory_order_release);
            end = steady_clock::now();
            m_O2Destroy.Add(Micros(start, end));

            start = steady_clock::now();
            m_O2Sink.store(m_ReplicaPrevious, std::memory_order_release);
            end = steady_clock::now();
            m_O2Pointer.Add(Micros(start, end));

            m_IsReplicaPending = true;
        }

        // The rows of ObjectTableStore as ObjectTableService uses them, over the table the pipeline published: the replica store brings its rows
        // to the production ones (a row is written only when the object is new or dirty or its placement or world origin moved) and publishes.
        // note: Runs on every record, after the pipeline, so the pooled tables of the replica see the same changes per publish as production.
        auto ReplicaRowsPass(const Chain& chain, bool isMeasured) -> void
        {
            const auto published{ chain.m_Tables.m_ObjectStore.Acquire() };
            if (!published || !m_Snapshot->HasObjectTable) return;

            ObjectTableStore& store{ m_ReplicaStore };
            std::size_t changed{};
            store.Edit([&] {
                std::size_t index{ 0 };
                for (const RawObject& datum : m_Snapshot->RawObjects)
                {
                    const bool isDirty{ m_ReplicaDirty[index++] != 0 };
                    const auto it{ published->find(datum.Handle) };
                    if (it == published->end()) continue;

                    AliveObject* row{ store.FindRow(datum.Handle) };
                    if (row == nullptr)
                    {
                        store.AddRow(datum.Handle, it->second);
                        ++changed;
                    }
                    else if (isDirty || row->Placement != it->second.Placement || std::memcmp(&row->WorldOrigin, &it->second.WorldOrigin, sizeof(Vec3)) != 0)
                    {
                        *row = it->second;
                        store.MarkChanged(datum.Handle);
                        ++changed;
                    }
                }

                for (const std::uint32_t handle : m_RowHandles)
                {
                    if (!published->contains(handle)) store.RemoveRow(handle);
                }
            });

            m_RowHandles.clear();
            for (const auto& [handle, object] : *published) m_RowHandles.push_back(handle);

            const auto start{ steady_clock::now() };
            store.Publish();
            const auto end{ steady_clock::now() };
            m_ORowsChanged.Add(static_cast<double>(changed));
            if (!isMeasured) return;

            const double publishUs{ Micros(start, end) };
            m_O1Publish.Add(publishUs);

            // The table the replica published must be the table of the pipeline.
            const std::size_t before{ m_ObjectDiffs };
            const auto replica{ store.Acquire() };
            if (replica->size() != published->size()) ++m_ObjectDiffs;
            for (const auto& [handle, object] : *published)
            {
                const auto it{ replica->find(handle) };
                if (it == replica->end()) ++m_ObjectDiffs;
                else if (it->second.Handle != object.Handle || it->second.Placement != object.Placement ||
                    std::memcmp(&it->second.WorldOrigin, &object.WorldOrigin, sizeof(Vec3)) != 0 || std::memcmp(&it->second.Origin, &object.Origin, sizeof(Vec3)) != 0) ++m_ObjectDiffs;
            }
            if (m_ObjectDiffs != before) this->Note(std::format("The Publish by rows replica differs from the published table in {} things.", m_ObjectDiffs - before));

            const double partsUs{ m_PassClearUs + m_PassDirtyUs + m_PassBonesUs + m_PassDamageUs + m_PassAuditUs + publishUs };
            m_O1Sum.Add(partsUs);
            m_O1Rest.Add(m_Stages[0].Summary().N == 0 ? 0.0 : m_Stages[0].Summary().Mean - partsUs);
        }

        // Compares what the replica of the ObjectTable stage got with what the pipeline published for this record.
        auto VerifyObjectTable(const Chain& chain) -> void
        {
            ++m_ObjectCompared;
            const std::size_t before{ m_ObjectDiffs };
            const auto published{ chain.m_Tables.m_ObjectStore.Acquire() };
            if (!published)
            {
                ++m_ObjectDiffs;
                return;
            }

            const HandleAudit audit{ chain.m_Tables.m_ObjectService.GetHandleAudit() };
            if (audit.Checked != m_ReplicaAudit.Checked || audit.Matching != m_ReplicaAudit.Matching || audit.Stale != m_ReplicaAudit.Stale ||
                audit.Free != m_ReplicaAudit.Free || audit.ZeroSalt != m_ReplicaAudit.ZeroSalt) ++m_ObjectDiffs;

            // Where each object is: the world origin of the pipeline is the one the Snapshot gives.
            for (const auto& [handle, object] : *published)
            {
                const RawObject* datum{ m_Snapshot->RawObjects.Find(handle) };
                if (datum == nullptr) continue;

                const Vec3 expected{ ResolveWorldOrigin(m_Snapshot->RawObjects, *datum) };
                if (std::memcmp(&expected, &object.WorldOrigin, sizeof(Vec3)) != 0) ++m_ObjectDiffs;
            }

            // Who is alive: what the Snapshot has stays, what it lost goes, and the rest of the published table is new.
            for (const auto& [handle, object] : *m_ReplicaPrevious)
            {
                if (published->contains(handle) != m_Snapshot->RawObjects.Contains(handle)) ++m_ObjectDiffs;
            }
            for (const auto& [handle, object] : *published)
            {
                if (!m_ReplicaPrevious->contains(handle) && !m_Snapshot->RawObjects.Contains(handle)) ++m_ObjectDiffs;
            }

            std::size_t bones{};
            std::size_t damage{};
            for (const std::uint32_t handle : m_ReplicaList)
            {
                if (chain.m_Tables.m_BoneMatricesStore.Get(handle) != nullptr) ++bones;
                if (chain.m_Tables.m_DamageSectionsStore.Get(handle) != nullptr) ++damage;
            }
            if (bones != m_ReplicaBoneSets || damage != m_ReplicaDamageSets) ++m_ObjectDiffs;

            // The tables of the pipeline, kept for the clean objects, must be what a full read of the Snapshot gives.
            for (const std::uint32_t handle : m_ReplicaList)
            {
                const BoneMatrixTable* have{ chain.m_Tables.m_BoneMatricesStore.Get(handle) };
                const BoneMatrixTable* want{ m_FreshBones.Get(handle) };
                if ((have == nullptr) != (want == nullptr)) ++m_ObjectDiffs;
                else if (have != nullptr && (have->Matrices.size() != want->Matrices.size() ||
                    std::memcmp(have->Matrices.data(), want->Matrices.data(), want->Matrices.size() * sizeof(BoneMatrix)) != 0)) ++m_ObjectDiffs;

                const DamageSectionTable* haveDamage{ chain.m_Tables.m_DamageSectionsStore.Get(handle) };
                const DamageSectionTable* wantDamage{ m_FreshDamage.Get(handle) };
                if ((haveDamage == nullptr) != (wantDamage == nullptr)) ++m_ObjectDiffs;
                else if (haveDamage != nullptr)
                {
                    bool isSame{ haveDamage->Sections.size() == wantDamage->Sections.size() && haveDamage->Regions.Size == wantDamage->Regions.Size &&
                        haveDamage->Regions.Offset == wantDamage->Regions.Offset && haveDamage->Regions.Bytes == wantDamage->Regions.Bytes };
                    for (std::size_t section{ 0 }; isSame && section < wantDamage->Sections.size(); ++section)
                    {
                        isSame = haveDamage->Sections[section].DamageLevelMask == wantDamage->Sections[section].DamageLevelMask &&
                            haveDamage->Sections[section].Vitality == wantDamage->Sections[section].Vitality;
                    }
                    if (!isSame) ++m_ObjectDiffs;
                }
            }

            if (m_ObjectDiffs != before) this->Note(std::format("The ObjectTable replica differs from the pipeline in {} things (record {}).", m_ObjectDiffs - before, m_ObjectCompared));
        }
    };

    // Replays the film, measures, and writes the report to build/bench/snapshot_<name>.txt of the repository.
    auto RunBench(std::string_view film, std::string_view name) -> void
    {
        SnapshotBench bench{};
        const FilmOutcome outcome{ RunFilmPass(film, false,
            [&](const Chain& chain, std::size_t) { bench.After(chain); },
            [&](const Chain& chain, const Snapshot& snapshot, std::size_t record) { return bench.Before(chain, snapshot, record); }) };
        if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
        ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

        const Stats alive{ bench.AliveStats() };
        const auto now{ std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()) };
        std::vector<std::string> report{};
        report.push_back(std::format("Snapshot bench: film {}, {} records ({} measured with every part, K = {}), {:%Y-%m-%d %H:%M:%S} UTC, {}.",
            film, outcome.Records, bench.Measured(), k_EveryRecords, now, Tests::Support::Bench::Configuration()));
        report.push_back(std::format("Pass: {:.1f} s. Alive objects per Snapshot: mean {:.1f}, max {:.0f}. Times in microseconds per tick.",
            outcome.Seconds, alive.Mean, alive.Max));
        report.push_back("The fake memory is built outside the measured time and is warm in the cache: C0 is a lower bound of the capture of the game.");
        report.push_back("The O1 replicas run on stores that live between measures, like those of production (pool of published tables, kept buffers).");
        report.push_back("");
        for (std::string& line : bench.Lines()) report.push_back(std::move(line));
        report.push_back("");
        for (std::string& line : bench.Summary()) report.push_back(std::move(line));
        report.push_back(std::format("Differences found in the checks: {}.", bench.Differences()));
        for (const std::string& note : bench.Notes()) report.push_back("  " + note);

        const std::filesystem::path file{ Tests::Support::Bench::WriteReport(std::format("snapshot_{}.txt", name), report) };
        ASSERT_FALSE(file.empty()) << "Cannot write the report of " << film;

        ::testing::Test::RecordProperty("ReportFile", file.string());
        for (std::size_t index{ 0 }; index < report.size(); ++index)
        {
            if (!report[index].empty()) ::testing::Test::RecordProperty(std::format("Line{:02}", index), report[index]);
        }
        EXPECT_GT(outcome.Records, 0u);
        EXPECT_EQ(bench.Differences(), 0u);
    }
}

TEST(DISABLED_SnapshotBench, CtfD)
{
    RunBench("ctf_d", "ctf_d");
}

TEST(DISABLED_SnapshotBench, CtfC)
{
    RunBench("ctf_c", "ctf_c");
}

// Forge World with about 650 pieces (D300). The film is in BenchFilms so the replay tests do not walk it.
TEST(DISABLED_SnapshotBench, Forge650)
{
    RunBench("BenchFilms/forge650", "forge650");
}