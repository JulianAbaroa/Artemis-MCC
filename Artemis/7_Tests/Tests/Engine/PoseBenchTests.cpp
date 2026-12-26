#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Pose.System;
import Tests.Support.Bench;
import Tests.Support.FilmPass;
import Tests.Support.Pipeline;
import Tests.Support.Pose;
import std;

// Offline bench of the .gpose format over the golden recordings (GRAB.1 A, DA0429): the pose of every tick through the pipeline up to Blam.Runtime,
// written at 60 Hz and at 15 Hz with zstd levels 1, 3 and 9. It measures the sizes, the error of the quantization, the error of drawing the three
// ticks between two 15 Hz samples by interpolation, and what writing and reading cost per object. The tests are DISABLED_: run them with
// tools/test.py --disabled --filter "DISABLED_PoseBench.CtfC" (one film per call).

namespace
{
    namespace Codec = Blam::Layout::Pose::System;

    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseFileInfo;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseWriterOptions;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Layout::Snapshot::Type::RawObject;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Alive::ObjectTable;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Equipment::Equipment;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Common::Semantic::Type::Physics;
    using Tests::Support::Bench::Micros;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::Pipeline::Chain;
    using Tests::Support::Pose::AngleBetween;
    using Tests::Support::Pose::QuaternionOf;
    using Tests::Support::Pose::RotationOf;
    using std::chrono::steady_clock;

    using Blam::Layout::Pose::Type::k_SampleEveryTicks;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;

    constexpr std::uint32_t k_MatchId{ 1 };
    constexpr std::uint32_t k_MapId{ 1 };
    // The lane of the bench that samples at half the rate of the recorder.
    constexpr std::uint32_t k_SampleEvery15Hz{ 2 * k_SampleEveryTicks };

    // Bytes of an object sample written with fixed widths and no difference: meta (handle, owner, parent, role, team, definition) and the root as
    // three int32, then per node a rotation of 6 bytes and a position relative to the root of three int16.
    constexpr std::uint64_t k_FixedBytesPerObject{ 18 + 12 };
    constexpr std::uint64_t k_FixedBytesPerNode{ 6 + 6 };

    constexpr std::size_t k_RoleCount{ 4 };

    // Counts the bytes written to it and keeps none.
    class CountingBuffer : public std::streambuf
    {
    public:
        auto Bytes() const -> std::uint64_t { return m_Bytes; }

    protected:
        auto overflow(int character) -> int override
        {
            ++m_Bytes;
            return character;
        }

        auto xsputn(const char*, std::streamsize count) -> std::streamsize override
        {
            m_Bytes += static_cast<std::uint64_t>(count);
            return count;
        }

    private:
        std::uint64_t m_Bytes{};
    };

    // Values of an error in bins of a fixed width: the maximum is exact and the percentiles are the upper edge of their bin.
    class Distribution
    {
    public:
        Distribution(double range, std::size_t bins) : m_Range(range), m_Counts(bins, 0) {}

        auto Add(double value) -> void
        {
            ++m_Count;
            m_Max = (std::max)(m_Max, value);
            const std::size_t bin{ (std::min)(static_cast<std::size_t>((std::max)(value, 0.0) / m_Range * static_cast<double>(m_Counts.size())), m_Counts.size() - 1) };
            ++m_Counts[bin];
        }

        auto Max() const -> double { return m_Max; }
        auto Count() const -> std::uint64_t { return m_Count; }

        auto Percentile(double fraction) const -> double
        {
            const std::uint64_t wanted{ static_cast<std::uint64_t>(std::ceil(fraction * static_cast<double>(m_Count))) };
            std::uint64_t seen{ 0 };
            for (std::size_t bin{ 0 }; bin < m_Counts.size(); ++bin)
            {
                seen += m_Counts[bin];
                if (seen >= wanted) return (std::min)(m_Max, m_Range * static_cast<double>(bin + 1) / static_cast<double>(m_Counts.size()));
            }
            return m_Max;
        }

    private:
        double m_Range{};
        std::vector<std::uint64_t> m_Counts{};
        std::uint64_t m_Count{};
        double m_Max{};
    };

    // One of the worst cases of an error.
    struct Worst
    {
        double Value{};
        std::uint32_t Handle{};
        PoseRole Role{};
        std::size_t Node{};
        std::uint32_t Tick{};
    };

    // Keeps the five largest.
    class WorstFive
    {
    public:
        auto Add(const Worst& worst) -> void
        {
            if (m_Worst.size() == 5 && worst.Value <= m_Worst.back().Value) return;

            m_Worst.push_back(worst);
            std::ranges::sort(m_Worst, [](const Worst& a, const Worst& b) { return a.Value > b.Value; });
            if (m_Worst.size() > 5) m_Worst.pop_back();
        }

        auto Lines(std::string_view unit) const -> std::vector<std::string>
        {
            std::vector<std::string> lines{};
            for (const Worst& worst : m_Worst)
            {
                lines.push_back(std::format("    {:.6f} {} object {:08X} role {} node {} tick {}", worst.Value, unit, worst.Handle, static_cast<int>(worst.Role), worst.Node, worst.Tick));
            }
            return lines;
        }

    private:
        std::vector<Worst> m_Worst{};
    };

    auto Distance(const BoneMatrix& a, const BoneMatrix& b) -> double
    {
        double sum{ 0.0 };
        for (std::size_t axis{ 0 }; axis < 3; ++axis) sum += std::pow(static_cast<double>(a.Translation[axis]) - static_cast<double>(b.Translation[axis]), 2);
        return std::sqrt(sum);
    }

    // return: The rotation between two matrices at the fraction, slerp of their quaternions (the helper of the test: the theater does it in P5).
    auto Slerp(const std::array<float, 9>& from, const std::array<float, 9>& to, double fraction) -> std::array<float, 9>
    {
        std::array<double, 4> a{ QuaternionOf(from) };
        std::array<double, 4> b{ QuaternionOf(to) };
        double dot{ (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]) + (a[3] * b[3]) };
        if (dot < 0.0)
        {
            for (double& component : b) component = -component;
            dot = -dot;
        }

        double weightA{ 1.0 - fraction };
        double weightB{ fraction };
        if (dot < 0.9995)
        {
            const double angle{ std::acos(dot) };
            weightA = std::sin((1.0 - fraction) * angle) / std::sin(angle);
            weightB = std::sin(fraction * angle) / std::sin(angle);
        }

        return RotationOf((weightA * a[0]) + (weightB * b[0]), (weightA * a[1]) + (weightB * b[1]), (weightA * a[2]) + (weightB * b[2]),
            (weightA * a[3]) + (weightB * b[3]));
    }

    // return: A number that depends on every value of the frame, to compare what was written with what is read.
    auto Checksum(const QuantizedPoseFrame& frame) -> std::uint64_t
    {
        std::uint64_t hash{ 1469598103934665603ull };
        const auto mix{ [&](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ull; } };

        mix(frame.GameTick);
        for (const auto& object : frame.Objects)
        {
            mix(object.Handle);
            mix(object.Positions.size());
            for (const auto& position : object.Positions)
            {
                for (const std::int32_t axis : position) mix(static_cast<std::uint32_t>(axis));
            }
            for (const auto& rotation : object.Rotations)
            {
                mix(rotation.Largest);
                for (const std::uint16_t code : rotation.Codes) mix(code);
            }
        }
        return hash;
    }

    // One way of writing the file: a rate and a zstd level.
    struct Lane
    {
        std::string Name{};
        std::uint32_t EveryTicks{};
        PoseWriterOptions Options{};
        // The lane that is written to memory (and read back) keeps its bytes, the others only count them.
        bool IsMemory{};
        CountingBuffer Counter{};
        std::ostream Counting{ &Counter };
        std::ostringstream Memory{};
        PoseWriterState State{};
        std::uint64_t Samples{};
        std::uint64_t ObjectSamples{};
        std::uint64_t FixedBytes{};
        std::uint64_t Checksum{};

        auto Out() -> std::ostream& { return IsMemory ? static_cast<std::ostream&>(Memory) : Counting; }
    };

    class PoseBench
    {
    public:
        PoseBench()
        {
            for (const std::uint32_t every : { 1u, k_SampleEvery15Hz })
            {
                for (const int level : { 1, 3, 9 })
                {
                    auto lane{ std::make_unique<Lane>() };
                    lane->Name = std::format("{} Hz level {}", every == 1 ? 60 : 15, level);
                    lane->EveryTicks = every;
                    lane->Options.Level = level;
                    lane->IsMemory = every == k_SampleEvery15Hz && level == 3;
                    Codec::WriteFileHeader(lane->Out(), lane->State, PoseFileInfo{ .Pid = 1, .StartUnixSeconds = 0, .SampleEveryTicks = every }, lane->Options);
                    m_Lanes.push_back(std::move(lane));
                }
            }
        }

        auto Before(const Snapshot& snapshot) -> void { m_Snapshot = &snapshot; }

        auto After(const Chain& chain) -> void
        {
            const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
            const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
            const auto game{ chain.m_Tables.m_GameStore.Acquire() };
            if (!objects || !players || !game || m_Snapshot == nullptr) return;

            const PoseFrame frame{ Blam::Runtime::Pose::System::BuildPoseFrame(*m_Snapshot, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, k_MatchId, k_MapId) };
            if (m_HasTick && frame.GameTick <= m_LastTick) return;
            m_HasTick = true;
            m_LastTick = frame.GameTick;
            ++m_Ticks;

            this->Count(frame);

            const bool isSample{ frame.GameTick % k_SampleEvery15Hz == 0 };
            const steady_clock::time_point quantizeStart{ steady_clock::now() };
            const QuantizedPoseFrame quantized{ Codec::Quantize(frame) };
            if (isSample) m_QuantizeMicros += Micros(quantizeStart, steady_clock::now());

            const PoseFrame decoded{ Codec::Dequantize(quantized) };
            this->MeasureQuantization(frame, decoded);

            for (const auto& lane : m_Lanes)
            {
                if (lane->EveryTicks != 1 && !isSample) continue;

                std::uint64_t fixedBytes{ 0 };
                for (const auto& object : quantized.Objects) fixedBytes += k_FixedBytesPerObject + (k_FixedBytesPerNode * object.Positions.size());

                const steady_clock::time_point writeStart{ steady_clock::now() };
                Codec::WriteFrame(lane->Out(), lane->State, quantized);
                if (lane->IsMemory) m_WriteMicros += Micros(writeStart, steady_clock::now());

                ++lane->Samples;
                lane->ObjectSamples += quantized.Objects.size();
                lane->FixedBytes += fixedBytes;
                if (lane->IsMemory) lane->Checksum ^= Checksum(quantized) + lane->Samples;
            }

            if (isSample)
            {
                this->MeasureInterpolation(decoded);
                m_Samples.clear();
                m_PreviousSample = decoded;
                m_HasPreviousSample = true;
            }
            else if (m_HasPreviousSample)
            {
                m_Samples.push_back(frame);
            }
        }

        // Closes the files and reads the memory one back.
        auto Finish() -> void
        {
            for (const auto& lane : m_Lanes)
            {
                const steady_clock::time_point start{ steady_clock::now() };
                Codec::WriteFooter(lane->Out(), lane->State);
                if (lane->IsMemory) m_WriteMicros += Micros(start, steady_clock::now());
            }

            for (const auto& lane : m_Lanes)
            {
                if (!lane->IsMemory) continue;

                std::istringstream stream{ lane->Memory.str() };
                PoseReaderState state{};
                const steady_clock::time_point start{ steady_clock::now() };
                const std::string reason{ Codec::OpenReader(stream, state) };
                m_ReadReason = reason;

                std::uint64_t checksum{ 0 };
                std::uint64_t frames{ 0 };
                std::uint64_t objectSamples{ 0 };
                std::vector<std::string> blockReasons{};
                for (std::size_t block{ 0 }; reason.empty() && block < state.Blocks.size(); ++block)
                {
                    const auto result{ Codec::ReadBlock(stream, state, block) };
                    if (!result.Reason.empty()) blockReasons.push_back(result.Reason);
                    for (const QuantizedPoseFrame& frame : result.Frames)
                    {
                        const PoseFrame pose{ Codec::Dequantize(frame) };
                        objectSamples += pose.Objects.size();
                        ++frames;
                        checksum ^= Checksum(frame) + frames;
                    }
                }
                m_ReadMicros = Micros(start, steady_clock::now());
                m_ReadFrames = frames;
                m_ReadObjectSamples = objectSamples;
                m_IsReadBackEqual = reason.empty() && blockReasons.empty() && frames == lane->Samples && checksum == lane->Checksum && objectSamples == lane->ObjectSamples;
                m_ReadBlocks = state.Blocks.size();
            }
        }

        auto IsReadBackEqual() const -> bool { return m_IsReadBackEqual; }
        auto Ticks() const -> std::uint64_t { return m_Ticks; }

        auto Lines(std::string_view film) const -> std::vector<std::string>
        {
            std::vector<std::string> lines{};
            const double seconds{ static_cast<double>(m_Ticks) / k_TicksPerSecond };
            const double meanBipeds{ static_cast<double>(m_Counts[0]) / static_cast<double>((std::max)(m_Ticks, std::uint64_t{ 1 })) };
            const double meanObjects{ static_cast<double>(m_ObjectCount) / static_cast<double>((std::max)(m_Ticks, std::uint64_t{ 1 })) };

            lines.push_back(std::format("Pose bench: film {}, {} ticks ({:.1f} s of game), {}.", film, m_Ticks, seconds, Tests::Support::Bench::Configuration()));
            lines.push_back(std::format("Objects per tick: mean {:.2f}, max {}. Bipeds per tick: mean {:.2f}, max {}.", meanObjects, m_MaxObjects, meanBipeds, m_MaxBipeds));
            static constexpr std::array<std::string_view, k_RoleCount> roles{ "Biped", "Child", "Parent", "World" };
            for (std::size_t role{ 0 }; role < k_RoleCount; ++role)
            {
                lines.push_back(std::format("  {:<6} object samples {:>9}, nodes per object: mean {:.1f}, max {}; per tick mean {:.2f}, max {}", roles[role], m_Counts[role],
                    m_Counts[role] == 0 ? 0.0 : static_cast<double>(m_NodeSum[role]) / static_cast<double>(m_Counts[role]), m_NodeMax[role],
                    static_cast<double>(m_Counts[role]) / static_cast<double>((std::max)(m_Ticks, std::uint64_t{ 1 })), m_RoleMaxPerTick[role]));
            }
            lines.push_back("");

            lines.push_back("Sizes (a file per lane, the footer included). Fixed = quantized with fixed widths, no difference. Delta = bytes of the streams before zstd.");
            for (const auto& lane : m_Lanes)
            {
                std::uint64_t raw{ 0 };
                std::uint64_t compressed{ 0 };
                for (const PoseBlockInfo& block : lane->State.Blocks)
                {
                    raw += block.RawBytes;
                    compressed += block.CompressedBytes;
                }

                const std::uint64_t fileBytes{ lane->IsMemory ? lane->Memory.str().size() : lane->Counter.Bytes() };
                const double objectSamples{ static_cast<double>((std::max)(lane->ObjectSamples, std::uint64_t{ 1 })) };
                const double perSecond{ static_cast<double>(fileBytes) / (std::max)(seconds, 1e-9) };
                lines.push_back(std::format("  {:<14} {:>9} samples {:>10} object samples | fixed {:>11} B ({:>6.1f} B/os) | delta {:>10} B ({:>5.1f} B/os) | zstd {:>10} B ({:>5.2f} B/os) | fixed/zstd x{:.1f} delta/zstd x{:.2f} | {:>7.1f} KB/s {:>7.1f} MB/h per film {:>6.1f} MB/h per agent",
                    lane->Name, lane->Samples, lane->ObjectSamples, lane->FixedBytes, static_cast<double>(lane->FixedBytes) / objectSamples, raw, static_cast<double>(raw) / objectSamples,
                    compressed, static_cast<double>(compressed) / objectSamples, static_cast<double>(lane->FixedBytes) / static_cast<double>((std::max)(fileBytes, std::uint64_t{ 1 })),
                    static_cast<double>(raw) / static_cast<double>((std::max)(compressed, std::uint64_t{ 1 })), perSecond / 1024.0, perSecond * 3600.0 / 1048576.0,
                    perSecond * 3600.0 / 1048576.0 / (std::max)(meanBipeds, 1e-9)));
            }
            lines.push_back("");

            lines.push_back("Quantization error over every node of every tick (60 Hz):");
            lines.push_back(std::format("  position: max {:.6f} wu, p99 {:.6f} wu (a step is 1 / 2048 = 0.000488, half a step 0.000244).", m_QuantizePosition.Max(), m_QuantizePosition.Percentile(0.99)));
            lines.push_back(std::format("  angle:    max {:.2e} rad, p99 {:.2e} rad ({} node samples).", m_QuantizeAngle.Max(), m_QuantizeAngle.Percentile(0.99), m_QuantizeAngle.Count()));
            lines.push_back("");

            lines.push_back("Error of drawing the 3 ticks between two 15 Hz samples (lerp of the position and slerp of the rotation of the decoded samples against the real tick):");
            lines.push_back(std::format("  position: max {:.4f} wu, p50 {:.5f}, p99 {:.5f} wu ({} node samples, {} objects skipped for not being in both samples).", m_InterpolatePosition.Max(),
                m_InterpolatePosition.Percentile(0.5), m_InterpolatePosition.Percentile(0.99), m_InterpolatePosition.Count(), m_Skipped));
            lines.push_back(std::format("  angle:    max {:.4f} rad, p50 {:.2e}, p99 {:.2e} rad.", m_InterpolateAngle.Max(), m_InterpolateAngle.Percentile(0.5), m_InterpolateAngle.Percentile(0.99)));
            lines.push_back("  five worst positions:");
            for (std::string& line : m_WorstPosition.Lines("wu")) lines.push_back(std::move(line));
            lines.push_back("  five worst angles:");
            for (std::string& line : m_WorstAngle.Lines("rad")) lines.push_back(std::move(line));
            lines.push_back("");

            const double sampleObjects{ static_cast<double>((std::max)(MemoryObjectSamples(), std::uint64_t{ 1 })) };
            lines.push_back("Cost per object sample (15 Hz, level 3, to memory, one thread, not the game thread):");
            lines.push_back(std::format("  quantize {:.2f} us + write {:.2f} us (the compression of the closed blocks included) = {:.2f} us.", m_QuantizeMicros / sampleObjects,
                m_WriteMicros / sampleObjects, (m_QuantizeMicros + m_WriteMicros) / sampleObjects));
            lines.push_back(std::format("  read + decode (blocks {}, frames {}): {:.2f} us per object sample. Read back equal to what was written: {}. {}", m_ReadBlocks, m_ReadFrames,
                m_ReadMicros / static_cast<double>((std::max)(m_ReadObjectSamples, std::uint64_t{ 1 })), m_IsReadBackEqual ? "yes" : "NO", m_ReadReason));
            return lines;
        }

    private:
        auto MemoryObjectSamples() const -> std::uint64_t
        {
            for (const auto& lane : m_Lanes)
            {
                if (lane->IsMemory) return lane->ObjectSamples;
            }
            return 0;
        }

        auto Count(const PoseFrame& frame) -> void
        {
            std::array<std::uint64_t, k_RoleCount> perTick{};
            for (const PoseObject& object : frame.Objects)
            {
                const std::size_t role{ static_cast<std::size_t>(object.Role) };
                ++perTick[role];
                ++m_Counts[role];
                m_NodeSum[role] += object.Nodes.size();
                m_NodeMax[role] = (std::max)(m_NodeMax[role], object.Nodes.size());
            }

            for (std::size_t role{ 0 }; role < k_RoleCount; ++role) m_RoleMaxPerTick[role] = (std::max)(m_RoleMaxPerTick[role], perTick[role]);
            m_ObjectCount += frame.Objects.size();
            m_MaxObjects = (std::max)(m_MaxObjects, frame.Objects.size());
            m_MaxBipeds = (std::max)(m_MaxBipeds, perTick[0]);
        }

        auto MeasureQuantization(const PoseFrame& real, const PoseFrame& decoded) -> void
        {
            for (std::size_t index{ 0 }; index < real.Objects.size(); ++index)
            {
                const PoseObject& a{ real.Objects[index] };
                const PoseObject& b{ decoded.Objects[index] };
                for (std::size_t node{ 0 }; node < a.Nodes.size(); ++node)
                {
                    m_QuantizePosition.Add(Distance(a.Nodes[node], b.Nodes[node]));
                    m_QuantizeAngle.Add(AngleBetween(a.Nodes[node].Rotation, b.Nodes[node].Rotation));
                }
            }
        }

        // The pending real ticks against the interpolation of the previous sample and this one.
        auto MeasureInterpolation(const PoseFrame& next) -> void
        {
            if (!m_HasPreviousSample || next.GameTick - m_PreviousSample.GameTick != k_SampleEvery15Hz) return;

            std::unordered_map<std::uint32_t, const PoseObject*> before{};
            std::unordered_map<std::uint32_t, const PoseObject*> after{};
            for (const PoseObject& object : m_PreviousSample.Objects) before.emplace(object.Handle, &object);
            for (const PoseObject& object : next.Objects) after.emplace(object.Handle, &object);

            for (const PoseFrame& real : m_Samples)
            {
                const double fraction{ static_cast<double>(real.GameTick - m_PreviousSample.GameTick) / k_SampleEvery15Hz };
                for (const PoseObject& object : real.Objects)
                {
                    const auto from{ before.find(object.Handle) };
                    const auto to{ after.find(object.Handle) };
                    if (from == before.end() || to == after.end() || from->second->Nodes.size() != object.Nodes.size() || to->second->Nodes.size() != object.Nodes.size())
                    {
                        ++m_Skipped;
                        continue;
                    }

                    for (std::size_t node{ 0 }; node < object.Nodes.size(); ++node)
                    {
                        const BoneMatrix& a{ from->second->Nodes[node] };
                        const BoneMatrix& b{ to->second->Nodes[node] };
                        BoneMatrix interpolated{ .Scale = 1.0f };
                        for (std::size_t axis{ 0 }; axis < 3; ++axis)
                        {
                            interpolated.Translation[axis] = static_cast<float>(a.Translation[axis] + (fraction * (static_cast<double>(b.Translation[axis]) - a.Translation[axis])));
                        }
                        interpolated.Rotation = Slerp(a.Rotation, b.Rotation, fraction);

                        const double position{ Distance(interpolated, object.Nodes[node]) };
                        const double angle{ AngleBetween(interpolated.Rotation, object.Nodes[node].Rotation) };
                        m_InterpolatePosition.Add(position);
                        m_InterpolateAngle.Add(angle);
                        m_WorstPosition.Add(Worst{ position, object.Handle, object.Role, node, real.GameTick });
                        m_WorstAngle.Add(Worst{ angle, object.Handle, object.Role, node, real.GameTick });
                    }
                }
            }
        }

        const Snapshot* m_Snapshot{};
        std::vector<std::unique_ptr<Lane>> m_Lanes{};
        bool m_HasTick{};
        std::uint32_t m_LastTick{};
        std::uint64_t m_Ticks{};

        std::array<std::uint64_t, k_RoleCount> m_Counts{};
        std::array<std::uint64_t, k_RoleCount> m_NodeSum{};
        std::array<std::size_t, k_RoleCount> m_NodeMax{};
        std::array<std::uint64_t, k_RoleCount> m_RoleMaxPerTick{};
        std::uint64_t m_ObjectCount{};
        std::size_t m_MaxObjects{};
        std::uint64_t m_MaxBipeds{};

        Distribution m_QuantizePosition{ 0.01, 100000 };
        Distribution m_QuantizeAngle{ 0.001, 100000 };
        Distribution m_InterpolatePosition{ 50.0, 500000 };
        Distribution m_InterpolateAngle{ 3.2, 320000 };
        WorstFive m_WorstPosition{};
        WorstFive m_WorstAngle{};
        std::uint64_t m_Skipped{};

        PoseFrame m_PreviousSample{};
        bool m_HasPreviousSample{};
        std::vector<PoseFrame> m_Samples{};

        double m_QuantizeMicros{};
        double m_WriteMicros{};
        double m_ReadMicros{};
        std::uint64_t m_ReadFrames{};
        std::uint64_t m_ReadObjectSamples{};
        std::size_t m_ReadBlocks{};
        bool m_IsReadBackEqual{};
        std::string m_ReadReason{};
    };

    // What an object without a player is, for the sizes by kind.
    enum class LooseKind : std::size_t
    {
        Vehicle,
        Weapon,
        Equipment,
        MovableCrate,
        Corpse,
        // Not recorded: only its count says whether the rule leaves out something that moves.
        FixedCrate,
        Other,
        Count
    };

    constexpr std::size_t k_LooseKinds{ static_cast<std::size_t>(LooseKind::Count) };
    constexpr std::size_t k_RecordedKinds{ static_cast<std::size_t>(LooseKind::FixedCrate) };
    constexpr std::array<std::string_view, k_LooseKinds> k_LooseNames{ "vehicle", "weapon", "equipment", "movable crate", "corpse", "fixed crate", "other" };

    auto KindOf(const AliveObject& object) -> LooseKind
    {
        if (std::holds_alternative<Vehicle>(object.Specific)) return LooseKind::Vehicle;
        if (std::holds_alternative<Weapon>(object.Specific)) return LooseKind::Weapon;
        if (std::holds_alternative<Equipment>(object.Specific)) return LooseKind::Equipment;
        if (std::holds_alternative<Biped>(object.Specific)) return LooseKind::Corpse;
        if (!std::holds_alternative<Crate>(object.Specific)) return LooseKind::Other;

        return object.Placement && (object.Placement->Physics == Physics::Fixed || object.Placement->Physics == Physics::Phased) ? LooseKind::FixedCrate
            : LooseKind::MovableCrate;
    }

    // Sizes at the rate and level of the recorder of today's frames and of the same frames with the objects that hang from nothing and no player has (BOT3 B1),
    // each kind alone and all together.
    class LooseBench
    {
    public:
        LooseBench()
        {
            for (std::size_t lane{ 0 }; lane < m_Lanes.size(); ++lane)
            {
                Codec::WriteFileHeader(m_Lanes[lane].Counting, m_Lanes[lane].State, PoseFileInfo{ .Pid = 1, .StartUnixSeconds = 0, .SampleEveryTicks = k_SampleEveryTicks });
            }
        }

        auto Before(const Snapshot& snapshot) -> void { m_Snapshot = &snapshot; }

        auto After(const Chain& chain) -> void
        {
            const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
            const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
            const auto game{ chain.m_Tables.m_GameStore.Acquire() };
            if (!objects || !players || !game || m_Snapshot == nullptr || game->EngineTick % k_SampleEveryTicks != 0) return;
            if (m_Samples > 0 && game->EngineTick <= m_LastTick) return;
            m_LastTick = game->EngineTick;
            ++m_Samples;

            const PoseFrame today{ Blam::Runtime::Pose::System::BuildPoseFrame(*m_Snapshot, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, k_MatchId, k_MapId) };
            std::unordered_set<std::uint32_t> known{};
            for (const PoseObject& object : today.Objects) known.insert(object.Handle);

            std::array<std::vector<PoseObject>, k_LooseKinds> loose{};
            for (const auto& [handle, object] : *objects)
            {
                if (object.ParentHandle != k_NoHandle || known.contains(handle)) continue;

                const std::size_t kind{ static_cast<std::size_t>(KindOf(object)) };
                ++m_Present[kind];
                m_Seen[kind].insert(handle);
                const auto place{ m_Places.try_emplace(handle, object.WorldOrigin).first };
                if (std::hypot(place->second.X - object.WorldOrigin.X, place->second.Y - object.WorldOrigin.Y, place->second.Z - object.WorldOrigin.Z) > 0.01f)
                {
                    m_Moved[kind].insert(handle);
                    if (kind >= k_RecordedKinds) m_MovedNames.insert(object.TagName);
                }
                if (kind < k_RecordedKinds) this->AddTree(object, *objects, chain, known, loose[kind], 0);
            }

            for (std::size_t lane{ 0 }; lane < m_Lanes.size(); ++lane)
            {
                PoseFrame frame{ today };
                for (std::size_t kind{ 0 }; kind < k_RecordedKinds; ++kind)
                {
                    if (lane == kind + 1 || lane + 1 == m_Lanes.size()) frame.Objects.insert(frame.Objects.end(), loose[kind].begin(), loose[kind].end());
                }
                const steady_clock::time_point start{ steady_clock::now() };
                const QuantizedPoseFrame quantized{ Codec::Quantize(frame) };
                m_QuantizeMicros[lane] += Micros(start, steady_clock::now());
                m_Lanes[lane].ObjectSamples += frame.Objects.size();
                Codec::WriteFrame(m_Lanes[lane].Counting, m_Lanes[lane].State, quantized);
            }
        }

        auto Lines(std::string_view film) -> std::vector<std::string>
        {
            const double hours{ static_cast<double>(m_Samples) * k_SampleEveryTicks / k_TicksPerSecond / 3600.0 };
            const double samples{ static_cast<double>((std::max)(m_Samples, std::uint64_t{ 1 })) };
            std::vector<std::string> lines{ std::format("Loose bench: film {}, {} samples, {:.1f} s of game.", film, m_Samples, hours * 3600.0) };
            for (std::size_t lane{ 0 }; lane < m_Lanes.size(); ++lane)
            {
                Codec::WriteFooter(m_Lanes[lane].Counting, m_Lanes[lane].State);
                const std::string name{ lane == 0 ? "today" : lane + 1 == m_Lanes.size() ? "all" : std::format("+ {}", k_LooseNames[lane - 1]) };
                lines.push_back(std::format("  {:<16} {:>10} B {:>8.1f} MB/h, {:>6.1f} objects per sample, quantize {:.1f} us per sample", name, m_Lanes[lane].Counter.Bytes(),
                    static_cast<double>(m_Lanes[lane].Counter.Bytes()) / 1e6 / hours, static_cast<double>(m_Lanes[lane].ObjectSamples) / samples, m_QuantizeMicros[lane] / samples));
            }
            for (std::size_t kind{ 0 }; kind < k_LooseKinds; ++kind)
            {
                lines.push_back(std::format("  {:<14} {:>5} objects, {:>4} moved, {:.1f} per sample", k_LooseNames[kind], m_Seen[kind].size(), m_Moved[kind].size(),
                    static_cast<double>(m_Present[kind]) / samples));
            }
            for (const std::string& name : m_MovedNames) lines.push_back("  moved and not recorded: " + name);
            return lines;
        }

    private:
        auto AddTree(const AliveObject& object, const ObjectTable& objects, const Chain& chain, std::unordered_set<std::uint32_t>& known, std::vector<PoseObject>& out,
            std::size_t depth) -> void
        {
            if (depth > 8 || !known.insert(object.Handle).second) return;

            const auto* table{ chain.m_Tables.m_BoneMatricesStore.Get(object.Handle) };
            const RawObject* raw{ m_Snapshot->RawObjects.Find(object.Handle) };
            if (table != nullptr && raw != nullptr && !table->Matrices.empty())
            {
                const auto copy{ [raw](std::size_t descriptor) {
                    const auto block{ raw->FindBlock(descriptor) };
                    if (!block) return std::vector<std::uint8_t>{};
                    const auto bytes{ raw->Bytes.subspan(block->Offset, block->Size) };
                    return std::vector<std::uint8_t>{ bytes.begin(), bytes.end() };
                } };
                out.push_back(PoseObject{ .Handle = object.Handle, .ParentHandle = object.ParentHandle, .Role = PoseRole::World, .DefinitionIndex = object.DatumIndex,
                    .Nodes = table->Matrices, .Appearance = Blam::Layout::Pose::Type::PoseAppearance{
                        .Colors = copy(Blam::Layout::Object::Type::Obje::Offset::k_Block188Size), .Regions = copy(Blam::Layout::Object::Type::Obje::Offset::k_RegionStateSize) } });
            }

            std::uint32_t handle{ object.ChildHandle };
            for (std::size_t visited{ 0 }; visited < 256; ++visited)
            {
                const auto child{ objects.find(handle) };
                if (child == objects.end()) return;

                this->AddTree(child->second, objects, chain, known, out, depth + 1);
                handle = child->second.NextSiblingHandle;
            }
        }

        const Snapshot* m_Snapshot{};
        // Today, each kind alone, and all.
        std::array<Lane, k_RecordedKinds + 2> m_Lanes{};
        std::array<double, k_RecordedKinds + 2> m_QuantizeMicros{};
        std::uint64_t m_Samples{};
        std::uint32_t m_LastTick{};
        std::array<std::uint64_t, k_LooseKinds> m_Present{};
        std::array<std::set<std::uint32_t>, k_LooseKinds> m_Seen{};
        std::array<std::set<std::uint32_t>, k_LooseKinds> m_Moved{};
        std::set<std::string> m_MovedNames{};
        std::unordered_map<std::uint32_t, Common::Math::Type::Vec3> m_Places{};
    };

    auto RunLooseBench(std::string_view film) -> void
    {
        LooseBench bench{};
        const FilmOutcome outcome{ RunFilmPass(film, false, [&](const Chain& chain, std::size_t) { bench.After(chain); },
            [&](const Chain&, const Snapshot& snapshot, std::size_t) { bench.Before(snapshot); return std::function<void()>{}; }) };
        if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
        ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

        const std::vector<std::string> report{ bench.Lines(film) };
        EXPECT_FALSE(Tests::Support::Bench::WriteReport(std::format("pose_loose_{}.txt", film), report).empty());
        for (const std::string& line : report) std::cout << line << "\n";
    }

    // Replays the film, measures, and writes the report to build/bench/pose_<name>.txt of the repository.
    auto RunBench(std::string_view film, std::string_view name) -> void
    {
        PoseBench bench{};
        const FilmOutcome outcome{ RunFilmPass(film, false, [&](const Chain& chain, std::size_t) { bench.After(chain); },
            [&](const Chain&, const Snapshot& snapshot, std::size_t) { bench.Before(snapshot); return std::function<void()>{}; }) };
        if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
        ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

        bench.Finish();
        std::vector<std::string> report{ bench.Lines(film) };
        report.push_back(std::format("Pass: {:.1f} s, {} records.", outcome.Seconds, outcome.Records));

        const std::filesystem::path file{ Tests::Support::Bench::WriteReport(std::format("pose_{}.txt", name), report) };
        ASSERT_FALSE(file.empty()) << "Cannot write the report of " << film;

        ::testing::Test::RecordProperty("ReportFile", file.string());
        for (std::size_t index{ 0 }; index < report.size(); ++index)
        {
            if (!report[index].empty()) ::testing::Test::RecordProperty(std::format("Line{:02}", index), report[index]);
        }
        EXPECT_GT(bench.Ticks(), 0u);
        EXPECT_TRUE(bench.IsReadBackEqual());
    }
}

TEST(DISABLED_PoseBench, CtfC)
{
    RunBench("ctf_c", "ctf_c");
}

TEST(DISABLED_PoseBench, CtfD)
{
    RunBench("ctf_d", "ctf_d");
}

TEST(DISABLED_PoseBench, ArmasA)
{
    RunBench("armas_a", "armas_a");
}

TEST(DISABLED_PoseBench, LooseCgb)
{
    RunLooseBench("cgb_displace_1min");
}

TEST(DISABLED_PoseBench, LooseArmasA)
{
    RunLooseBench("armas_a");
}