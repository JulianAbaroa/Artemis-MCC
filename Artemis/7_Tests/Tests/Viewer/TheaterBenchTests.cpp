#include <gtest/gtest.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <immintrin.h>
// The macro would rename the LoadLibrary of the theater.
#undef LoadLibrary

import Common.Log.Type;
import Common.Log.System;
import Common.Engine.Type;
import Common.Math.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Bench;
import Tests.Support.Log;
import Tests.Support.Theater;
import Tests.Support.TheaterOracle;
import std;

// What the theater costs with the runs of a whole night (TL2), without the game: reading a block, sharing it out, planning, adopting, posing and filling the ghosts,
// each on its own (.Blocks and .Frames) and then in the real player (.Service). By hand, one at a time on a quiet machine, with
//   Artemis.Tests.exe --gtest_also_run_disabled_tests --gtest_filter=DISABLED_TheaterBench.Blocks   (then .Frames and .Service)
// They read the .gpose of %LOCALAPPDATA%\\Artemis\\Poses (never written) and the .gidx of ARTEMIS_THEATER_INDEX, and skip when either is missing. Each writes its report
// to build/bench/theater_<name>.txt. The load of the other processes is measured with every part, because it is what makes two runs differ.

// zstd is owned by Blam.Layout, which only gives whole blocks: the bench times the decompression apart with the function of the library already linked.
extern "C" std::size_t ZSTD_decompress(void* destination, std::size_t capacity, const void* source, std::size_t size);

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace Oracle = Tests::Support::TheaterOracle;
    namespace Player = DevTools::Viewer::Theater::System;
    namespace Theater = Blam::Runtime::Theater::System;

    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockHeader;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseStream;
    using Blam::Runtime::Theater::Type::Run::PlayDirection;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunInstant;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::WindowArrival;
    using DevTools::Viewer::Theater::State::TheaterWindowStore;
    using DevTools::Viewer::Theater::System::TheaterPool;
    using DevTools::Viewer::Theater::System::TheaterWindows;
    using Tests::Support::Bench::Micros;
    using Tests::Support::Bench::Series;
    using Tests::Support::Bench::Stats;

    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::Pose::Type::k_PoseFirstVersion;
    using Blam::Layout::Pose::Type::k_PoseStreamCount;
    using Blam::Layout::Pose::Type::k_PositionStepsPerUnit;
    using DevTools::Viewer::Theater::Type::k_AdoptBudget;
    using DevTools::Viewer::Theater::Type::k_DefaultCopySpacing;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_PoseThreads;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;

    using Clock = std::chrono::steady_clock;

    constexpr double k_MicrosPerMilli{ 1000.0 };
    constexpr double k_BytesPerMegabyte{ 1048576.0 };
    constexpr double k_FrameSeconds{ 1.0 / 60.0 };

    // The windows of the night take about 0.6 of their estimate. A bench does not start without 0.7 of it and this much more free, and Service stops when less than
    // half of this is left: the bench never makes the machine swap.
    constexpr double k_WindowsOfEstimate{ 0.7 };
    constexpr std::uint64_t k_SpareBytes{ 3ull << 30 };

    // A part waits for the other processes to use less than this much of the machine, for at most k_QuietWait.
    constexpr double k_QuietPercent{ 12.0 };
    constexpr std::chrono::seconds k_QuietWait{ 40 };

    auto Variable(const char* name) -> std::string
    {
        char* value{ nullptr };
        std::size_t size{ 0 };
        if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) return {};

        std::string text{ value };
        std::free(value);
        return text;
    }

    auto Millis(Clock::time_point from) -> double
    {
        return Micros(from, Clock::now()) / k_MicrosPerMilli;
    }

    auto Line(std::string_view name, const Series& series) -> std::string
    {
        const Stats stats{ series.Summary() };
        return std::format("{:<46} n {:>5}  mean {:>9.3f}  p50 {:>9.3f}  p99 {:>9.3f}  max {:>9.3f}", name, stats.N, stats.Mean, stats.P50, stats.P99, stats.Max);
    }

    auto Median(std::vector<double> values) -> double
    {
        if (values.empty()) return 0.0;

        std::ranges::sort(values);
        return values[values.size() / 2];
    }

    // The processor time of the machine and of this process, to know what the others used between two instants.
    class LoadMeter
    {
    public:
        LoadMeter() { this->Restart(); }

        auto Restart() -> void { m_Start = Take(); }

        // return: The part of the machine the other processes used since the start, in percent, and the processors this one used.
        auto Others() const -> double
        {
            const Times now{ Take() };
            const double total{ static_cast<double>(now.Total - m_Start.Total) };
            if (total <= 0.0) return 0.0;

            return 100.0 * (std::max)(0.0, static_cast<double>(now.Busy - m_Start.Busy) - static_cast<double>(now.Own - m_Start.Own)) / total;
        }

        // return: The processor seconds this process used since the start.
        auto OwnSeconds() const -> double { return static_cast<double>(Take().Own - m_Start.Own) / 1e7; }

    private:
        struct Times
        {
            std::uint64_t Total{ 0 };
            std::uint64_t Busy{ 0 };
            std::uint64_t Own{ 0 };
        };

        Times m_Start{};

        static auto Ticks(const FILETIME& time) -> std::uint64_t
        {
            return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
        }

        static auto Take() -> Times
        {
            FILETIME idle{};
            FILETIME kernel{};
            FILETIME user{};
            FILETIME created{};
            FILETIME exited{};
            FILETIME ownKernel{};
            FILETIME ownUser{};
            GetSystemTimes(&idle, &kernel, &user);
            GetProcessTimes(GetCurrentProcess(), &created, &exited, &ownKernel, &ownUser);

            // The kernel time of the system includes the idle time.
            const std::uint64_t total{ Ticks(kernel) + Ticks(user) };
            return Times{ .Total = total, .Busy = total - Ticks(idle), .Own = Ticks(ownKernel) + Ticks(ownUser) };
        }
    };

    // Waits until the other processes leave the machine quiet.
    // return: What they used in the last look, in percent.
    auto WaitForQuiet() -> double
    {
        const auto start{ Clock::now() };
        double others{ 0.0 };
        do
        {
            const LoadMeter meter{};
            std::this_thread::sleep_for(std::chrono::milliseconds{ 500 });
            others = meter.Others();
        } while (others > k_QuietPercent && Clock::now() - start < k_QuietWait);

        return others;
    }

    // The processors the parts of one thread are pinned to: a performance core and an efficient one of the machine of the project (i7-13620H: 0 to 11 are the
    // performance ones). The same work takes about twice as long in the second, so a thread that is not pinned gives either number.
    constexpr DWORD_PTR k_PerformanceCore{ DWORD_PTR{ 1 } << 2 };
    constexpr DWORD_PTR k_EfficientCore{ DWORD_PTR{ 1 } << 14 };

    // Asks Windows for the full speed it gives to the process in front, as the game is: a console behind others is sent to the efficient cores.
    auto AskFullSpeed() -> void
    {
        PROCESS_POWER_THROTTLING_STATE state{ .Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION, .ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED };
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
    }

    // Reads every varint of a raw block into flat arrays and adds each to the one a frame before it: the least a decoder can do with the block, with no vector per
    // object. The streams of whole values are not touched, they are a copy.
    // return: The values read.
    auto DecodeLeast(std::span<const std::uint8_t> raw, std::size_t nodesPerFrame, std::vector<std::int32_t>& out) -> std::size_t
    {
        std::array<std::uint32_t, k_PoseStreamCount> sizes{};
        std::memcpy(sizes.data(), raw.data(), sizeof(sizes));
        std::size_t position{ sizeof(sizes) };
        std::size_t written{ 0 };
        const std::size_t back{ (std::max)(nodesPerFrame * 3, std::size_t{ 1 }) };
        for (std::size_t stream{ 0 }; stream < k_PoseStreamCount; ++stream)
        {
            const std::size_t end{ position + sizes[stream] };
            const bool isVarint{ stream == static_cast<std::size_t>(PoseStream::Root) || stream == static_cast<std::size_t>(PoseStream::Relative) ||
                stream == static_cast<std::size_t>(PoseStream::RotationDelta) };
            const std::size_t first{ written };
            while (isVarint && position < end)
            {
                std::uint64_t value{ 0 };
                for (std::uint32_t shift{ 0 }; position < end; shift += 7)
                {
                    const std::uint8_t byte{ raw[position++] };
                    value |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
                    if ((byte & 0x80) == 0) break;
                }

                const auto delta{ static_cast<std::int32_t>(static_cast<std::int64_t>(value >> 1) ^ -static_cast<std::int64_t>(value & 1)) };
                if (written == out.size()) out.resize((out.size() * 2) + 1024);
                out[written] = delta + (written - first >= back ? out[written - back] : 0);
                ++written;
            }
            position = end;
        }

        return written;
    }

    auto FreeBytes() -> std::uint64_t
    {
        MEMORYSTATUSEX memory{ .dwLength = sizeof(MEMORYSTATUSEX) };
        return GlobalMemoryStatusEx(&memory) == FALSE ? 0 : memory.ullAvailPhys;
    }

    auto IsRoomFor(const TheaterLibrary& library) -> bool
    {
        return static_cast<double>(FreeBytes()) >= (static_cast<double>(library.EstimatedBytes) * k_WindowsOfEstimate) + static_cast<double>(k_SpareBytes);
    }

    // Loads every run of the night as the panel does with All.
    // param report: Gets what was loaded.
    // return: Null when the index or the poses are not there.
    auto LoadNight(std::vector<std::string>& report) -> std::shared_ptr<const TheaterLibrary>
    {
        AskFullSpeed();
        const std::string index{ Variable("ARTEMIS_THEATER_INDEX") };
        const std::string local{ Variable("LOCALAPPDATA") };
        if (index.empty() || local.empty() || !std::filesystem::exists(index)) return nullptr;

        const TheaterLoadRequest request{ .IndexPath = index, .Best = k_MaxGhostRuns };
        const auto start{ Clock::now() };
        auto library{ std::make_shared<const TheaterLibrary>(Player::LoadLibrary(request, std::filesystem::path{ local } / "Artemis" / "Poses", 0)) };
        const double millis{ Millis(start) };
        if (!library->Reason.empty())
        {
            report.push_back(std::format("Not loaded: {}", library->Reason));
            return nullptr;
        }

        report.push_back(std::format("{}: {} runs of {} lines, {} .gpose files, estimated windows {:.0f} MB. LoadLibrary {:.0f} ms.", library->Summary.TrainingName,
            library->Runs.size(), library->Summary.IndexLines, library->Summary.PoseFiles, static_cast<double>(library->EstimatedBytes) / k_BytesPerMegabyte, millis));
        report.push_back(std::format("Machine: {} logical processors, {:.1f} GB free. WorkerCount {}.", std::thread::hardware_concurrency(),
            static_cast<double>(FreeBytes()) / (k_BytesPerMegabyte * 1024.0), Player::WorkerCount()));
        return library;
    }

    auto Finish(std::string_view file, const std::vector<std::string>& report) -> void
    {
        const std::filesystem::path path{ Tests::Support::Bench::WriteReport(file, report) };
        EXPECT_FALSE(path.empty());
        for (const std::string& line : report) std::println("{}", line);
    }

    // The runs that use each block, by file and block.
    auto UsersOf(const TheaterLibrary& library) -> std::map<std::pair<std::size_t, std::size_t>, std::vector<const RunLocation*>>
    {
        std::map<std::pair<std::size_t, std::size_t>, std::vector<const RunLocation*>> users{};
        for (const RunLocation& run : library.Runs)
        {
            for (const RunBlock& block : run.Blocks) users[{ block.File, block.Block }].push_back(&run);
        }

        return users;
    }

    // Runs work(thread) on that many threads at once.
    // return: The milliseconds from the start until the last one ended.
    template <typename Work>
    auto OnThreads(std::size_t threads, const Work& work) -> double
    {
        std::barrier ready{ static_cast<std::ptrdiff_t>(threads) + 1 };
        std::vector<std::jthread> pool{};
        for (std::size_t thread{ 0 }; thread < threads; ++thread)
        {
            pool.emplace_back([&, thread]() {
                ready.arrive_and_wait();
                work(thread);
            });
        }

        const auto start{ Clock::now() };
        ready.arrive_and_wait();
        pool.clear();
        return Millis(start);
    }

    // Fills the frame with the ghosts the product makes for every run at an instant.
    auto ProductGhosts(const TheaterWindows& windows, std::size_t runs, double seconds, std::uint32_t copies, TheaterPool& pool, GhostFrame& frame) -> void
    {
        std::vector<RunInstant> instants{};
        for (std::size_t run{ 0 }; run < runs; ++run) instants.push_back(Theater::InstantAt(windows.Window(run), seconds));
        Player::FillGhosts(instants, copies, k_DefaultCopySpacing, pool, frame);
    }

    // Plans the windows for these seconds and adopts until no block is waited for, for at most two minutes.
    auto FillWindows(TheaterWindows& windows, std::span<const std::optional<double>> seconds) -> void
    {
        windows.Plan(seconds, PlayDirection::Forward);
        const auto isReady{ [&]() {
            const auto stats{ windows.GetStats() };
            return stats.QueuedRequired + stats.QueuedPrefetch + stats.InFlight == 0;
        } };
        const auto start{ Clock::now() };
        while (!isReady() && Millis(start) < 120'000.0)
        {
            windows.Adopt(std::chrono::milliseconds{ 50 });
            std::this_thread::sleep_for(std::chrono::milliseconds{ 2 });
        }
        windows.Adopt(std::chrono::seconds{ 10 });
    }

    // Four nodes of a sample, a value per lane.
    struct FourNodes
    {
        alignas(16) std::array<std::array<std::int32_t, 4>, 3> Codes{};
        alignas(16) std::array<std::array<std::int32_t, 4>, 3> Steps{};
        alignas(32) std::array<std::int64_t, 4> Largest{};
    };

    // The nodes posed and those whose turn between the two samples is wide enough for the sines of Slerp.
    struct TurnCount
    {
        std::uint64_t Nodes{ 0 };
        std::uint64_t Wide{ 0 };
    };

    auto TakeFour(const PoseBlockObject& object, std::size_t first, FourNodes& four) -> void
    {
        for (std::size_t lane{ 0 }; lane < 4; ++lane)
        {
            const std::size_t node{ (std::min)(first + lane, object.Positions.size() - 1) };
            four.Largest[lane] = object.Rotations[node].Largest & 3;
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                four.Codes[axis][lane] = object.Rotations[node].Codes[axis];
                four.Steps[axis][lane] = object.Positions[node][axis];
            }
        }
    }

    auto LoadFour(const std::array<std::int32_t, 4>& values) -> __m256d
    {
        return _mm256_cvtepi32_pd(_mm_load_si128(reinterpret_cast<const __m128i*>(values.data())));
    }

    // DequantizeQuaternion of four nodes, with the same operations in the same order.
    auto QuaternionsOf(const FourNodes& four, std::array<__m256d, 4>& out) -> void
    {
        const __m256d limit{ _mm256_set1_pd(Blam::Layout::Pose::Type::k_RotationComponentLimit) };
        const __m256d range{ _mm256_set1_pd(2.0 * Blam::Layout::Pose::Type::k_RotationComponentLimit) };
        const __m256d most{ _mm256_set1_pd(static_cast<double>(Blam::Layout::Pose::Type::k_RotationCodeMax)) };
        std::array<__m256d, 3> part{};
        __m256d sum{ _mm256_setzero_pd() };
        for (std::size_t slot{ 0 }; slot < 3; ++slot)
        {
            part[slot] = _mm256_sub_pd(_mm256_mul_pd(_mm256_div_pd(LoadFour(four.Codes[slot]), most), range), limit);
            sum = _mm256_add_pd(sum, _mm256_mul_pd(part[slot], part[slot]));
        }
        const __m256d largest{ _mm256_sqrt_pd(_mm256_max_pd(_mm256_sub_pd(_mm256_set1_pd(1.0), sum), _mm256_setzero_pd())) };

        // The largest one goes to its place and the others keep their order.
        const __m256i place{ _mm256_load_si256(reinterpret_cast<const __m256i*>(four.Largest.data())) };
        const auto is{ [&](long long index) { return _mm256_castsi256_pd(_mm256_cmpeq_epi64(place, _mm256_set1_epi64x(index))); } };
        const __m256d is0{ is(0) };
        const __m256d is1{ is(1) };
        const __m256d is2{ is(2) };
        const __m256d is3{ is(3) };
        out[0] = _mm256_blendv_pd(part[0], largest, is0);
        out[1] = _mm256_blendv_pd(_mm256_blendv_pd(part[1], part[0], is0), largest, is1);
        out[2] = _mm256_blendv_pd(_mm256_blendv_pd(part[2], part[1], _mm256_or_pd(is0, is1)), largest, is2);
        out[3] = _mm256_blendv_pd(part[2], largest, is3);
    }

    // The nodes of an object blended between two samples, four at a time with AVX2: the operations of Blended in the same order (each is exact to the last bit in
    // both), and the arc cosine and the sines, which are not, one node at a time with the functions of today.
    auto BlendFour(const PoseBlockObject& from, const PoseBlockObject& to, double fraction, std::span<BoneMatrix> out, TurnCount& turns) -> void
    {
        const __m256d zero{ _mm256_setzero_pd() };
        const __m256d one{ _mm256_set1_pd(1.0) };
        const __m256d two{ _mm256_set1_pd(2.0) };
        const __m256d part{ _mm256_set1_pd(fraction) };
        const __m256d rest{ _mm256_set1_pd(1.0 - fraction) };
        const __m256d steps{ _mm256_set1_pd(k_PositionStepsPerUnit) };
        const __m256d signBit{ _mm256_set1_pd(-0.0) };
        FourNodes fromFour{};
        FourNodes toFour{};
        const std::size_t nodes{ out.size() };
        for (std::size_t first{ 0 }; first < nodes; first += 4)
        {
            TakeFour(from, first, fromFour);
            TakeFour(to, first, toFour);
            std::array<__m256d, 4> a{};
            std::array<__m256d, 4> b{};
            QuaternionsOf(fromFour, a);
            QuaternionsOf(toFour, b);

            __m256d dot{ _mm256_mul_pd(a[0], b[0]) };
            for (std::size_t index{ 1 }; index < 4; ++index) dot = _mm256_add_pd(dot, _mm256_mul_pd(a[index], b[index]));
            const __m256d flip{ _mm256_and_pd(_mm256_cmp_pd(dot, zero, _CMP_LT_OQ), signBit) };
            dot = _mm256_xor_pd(dot, flip);

            __m256d weightA{ rest };
            __m256d weightB{ part };
            const int wide{ _mm256_movemask_pd(_mm256_cmp_pd(dot, _mm256_set1_pd(0.9995), _CMP_LT_OQ)) };
            const std::size_t lanes{ (std::min)(std::size_t{ 4 }, nodes - first) };
            turns.Nodes += lanes;
            if (wide != 0)
            {
                alignas(32) std::array<double, 4> dots{};
                alignas(32) std::array<double, 4> weightsA{};
                alignas(32) std::array<double, 4> weightsB{};
                _mm256_store_pd(dots.data(), dot);
                _mm256_store_pd(weightsA.data(), weightA);
                _mm256_store_pd(weightsB.data(), weightB);
                for (std::size_t lane{ 0 }; lane < lanes; ++lane)
                {
                    if ((wide & (1 << lane)) == 0) continue;

                    const double angle{ std::acos((std::min)(dots[lane], 1.0)) };
                    const double sine{ std::sin(angle) };
                    weightsA[lane] = std::sin((1.0 - fraction) * angle) / sine;
                    weightsB[lane] = std::sin(fraction * angle) / sine;
                    ++turns.Wide;
                }
                weightA = _mm256_load_pd(weightsA.data());
                weightB = _mm256_load_pd(weightsB.data());
            }

            const __m256d signedB{ _mm256_xor_pd(weightB, flip) };
            std::array<__m256d, 4> q{};
            __m256d squares{};
            for (std::size_t index{ 0 }; index < 4; ++index)
            {
                q[index] = _mm256_add_pd(_mm256_mul_pd(weightA, a[index]), _mm256_mul_pd(signedB, b[index]));
                const __m256d square{ _mm256_mul_pd(q[index], q[index]) };
                squares = index == 0 ? square : _mm256_add_pd(squares, square);
            }
            const __m256d norm{ _mm256_sqrt_pd(squares) };
            // A norm too small never happens with unit quaternions on the shorter arc: the byte by byte comparison would show it.
            for (__m256d& component : q) component = _mm256_div_pd(component, norm);

            const auto product{ [&](std::size_t i, std::size_t j) { return _mm256_mul_pd(q[i], q[j]); } };
            const auto twice{ [&](__m256d value) { return _mm256_mul_pd(two, value); } };
            alignas(16) std::array<std::array<float, 4>, 12> lane{};
            const auto put{ [&](std::size_t index, __m256d value) { _mm_store_ps(lane[index].data(), _mm256_cvtpd_ps(value)); } };
            put(0, _mm256_sub_pd(one, twice(_mm256_add_pd(product(1, 1), product(2, 2)))));
            put(1, twice(_mm256_add_pd(product(0, 1), product(2, 3))));
            put(2, twice(_mm256_sub_pd(product(0, 2), product(1, 3))));
            put(3, twice(_mm256_sub_pd(product(0, 1), product(2, 3))));
            put(4, _mm256_sub_pd(one, twice(_mm256_add_pd(product(0, 0), product(2, 2)))));
            put(5, twice(_mm256_add_pd(product(1, 2), product(0, 3))));
            put(6, twice(_mm256_add_pd(product(0, 2), product(1, 3))));
            put(7, twice(_mm256_sub_pd(product(1, 2), product(0, 3))));
            put(8, _mm256_sub_pd(one, twice(_mm256_add_pd(product(0, 0), product(1, 1)))));

            // std::lerp for finite ends and a fraction from 0 to 1, not included: its two branches and the bound of the second.
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                const __m256d start{ _mm256_div_pd(LoadFour(fromFour.Steps[axis]), steps) };
                const __m256d end{ _mm256_div_pd(LoadFour(toFour.Steps[axis]), steps) };
                const __m256d isAcross{ _mm256_or_pd(_mm256_and_pd(_mm256_cmp_pd(start, zero, _CMP_LE_OQ), _mm256_cmp_pd(end, zero, _CMP_GE_OQ)),
                    _mm256_and_pd(_mm256_cmp_pd(start, zero, _CMP_GE_OQ), _mm256_cmp_pd(end, zero, _CMP_LE_OQ))) };
                const __m256d across{ _mm256_add_pd(_mm256_mul_pd(part, end), _mm256_mul_pd(rest, start)) };
                const __m256d straight{ _mm256_add_pd(start, _mm256_mul_pd(part, _mm256_sub_pd(end, start))) };
                const __m256d isUp{ _mm256_cmp_pd(end, start, _CMP_GT_OQ) };
                const __m256d isPast{ _mm256_blendv_pd(_mm256_cmp_pd(end, straight, _CMP_GT_OQ), _mm256_cmp_pd(straight, end, _CMP_GT_OQ), isUp) };
                put(9 + axis, _mm256_blendv_pd(_mm256_blendv_pd(straight, end, isPast), across, isAcross));
            }

            for (std::size_t index{ 0 }; index < lanes; ++index)
            {
                BoneMatrix& matrix{ out[first + index] };
                const float scaleA{ from.Scales.empty() ? 1.0f : from.Scales[first + index] };
                const float scaleB{ to.Scales.empty() ? 1.0f : to.Scales[first + index] };
                matrix.Scale = static_cast<float>(std::lerp(static_cast<double>(scaleA), static_cast<double>(scaleB), fraction));
                for (std::size_t value{ 0 }; value < 9; ++value) matrix.Rotation[value] = lane[value][index];
                for (std::size_t axis{ 0 }; axis < 3; ++axis) matrix.Translation[axis] = lane[9 + axis][index];
            }
        }
    }

    // The nodes of a run at an instant, written one after the other with the operations of PoseAt and nothing else: no vector per object, no map of handles.
    // It answers how much of PoseAt is arithmetic. Only an instant between two samples near enough is posed, as almost all are.
    // return: The nodes written, or none when it is not that case.
    // param turns: When given, the nodes are blended four at a time (BlendFour) and counted here.
    auto PoseFlat(const RunRecording& recording, double seconds, std::span<BoneMatrix> out, TurnCount* turns = nullptr) -> std::optional<std::size_t>
    {
        const double tick{ static_cast<double>(recording.Location.Entry.TickStart) + (seconds * static_cast<double>(k_TicksPerSecond)) };
        const auto later{ std::ranges::upper_bound(recording.Samples, tick, {}, [](const RunSample& sample) { return static_cast<double>(sample.GameTick); }) };
        if (later == recording.Samples.begin() || later == recording.Samples.end()) return std::nullopt;

        const RunSample& a{ *std::prev(later) };
        const RunSample& b{ *later };
        const double gap{ static_cast<double>(b.GameTick - a.GameTick) };
        if (gap > static_cast<double>(Blam::Runtime::Theater::Type::Run::k_MaxGapTicks)) return std::nullopt;

        const double fraction{ (tick - static_cast<double>(a.GameTick)) / gap };
        const double maxStep{ static_cast<double>(Blam::Runtime::Theater::Type::Run::k_TeleportStepPerTick) * gap };
        std::size_t written{ 0 };
        for (std::size_t index{ 0 }; index < a.Objects.size(); ++index)
        {
            const PoseBlockObject& from{ *a.Objects[index] };
            // The objects keep their order between samples almost always: the same place is looked at first.
            const PoseBlockObject* to{ index < b.Objects.size() && b.Objects[index]->Handle == from.Handle ? b.Objects[index] : nullptr };
            if (to == nullptr)
            {
                const auto found{ std::ranges::find_if(b.Objects, [&](const PoseBlockObject* other) { return other->Handle == from.Handle; }) };
                if (found != b.Objects.end()) to = *found;
            }

            const std::size_t nodes{ from.Positions.size() };
            if (written + nodes > out.size()) return std::nullopt;

            bool isBlended{ to != nullptr && to->Positions.size() == nodes && nodes > 0 && to->Rotations.size() == from.Rotations.size() };
            if (isBlended)
            {
                double sum{ 0.0 };
                for (std::size_t axis{ 0 }; axis < 3; ++axis)
                {
                    const double delta{ (static_cast<double>(to->Positions[0][axis]) / k_PositionStepsPerUnit) -
                        (static_cast<double>(from.Positions[0][axis]) / k_PositionStepsPerUnit) };
                    sum += delta * delta;
                }
                isBlended = std::sqrt(sum) <= maxStep;
            }

            if (isBlended && turns != nullptr)
            {
                BlendFour(from, *to, fraction, out.subspan(written, nodes), *turns);
                written += nodes;
                continue;
            }

            for (std::size_t node{ 0 }; node < nodes; ++node)
            {
                BoneMatrix& matrix{ out[written++] };
                const float scaleA{ from.Scales.empty() ? 1.0f : from.Scales[node] };
                if (!isBlended)
                {
                    matrix.Scale = scaleA;
                    matrix.Rotation = Codec::DequantizeRotation(from.Rotations[node]);
                    for (std::size_t axis{ 0 }; axis < 3; ++axis) matrix.Translation[axis] = Codec::DequantizePosition(from.Positions[node][axis]);
                    continue;
                }

                const float scaleB{ to->Scales.empty() ? 1.0f : to->Scales[node] };
                matrix.Scale = static_cast<float>(std::lerp(static_cast<double>(scaleA), static_cast<double>(scaleB), fraction));
                matrix.Rotation = Common::Math::System::RotationOfQuaternion(Common::Math::System::Slerp(Codec::DequantizeQuaternion(from.Rotations[node]),
                    Codec::DequantizeQuaternion(to->Rotations[node]), fraction));
                for (std::size_t axis{ 0 }; axis < 3; ++axis)
                {
                    matrix.Translation[axis] = static_cast<float>(std::lerp(static_cast<double>(from.Positions[node][axis]) / k_PositionStepsPerUnit,
                        static_cast<double>(to->Positions[node][axis]) / k_PositionStepsPerUnit, fraction));
                }
            }
        }

        return written;
    }
}

TEST(DISABLED_TheaterBench, Blocks)
{
    std::vector<std::string> report{};
    const std::shared_ptr<const TheaterLibrary> library{ LoadNight(report) };
    if (library == nullptr) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX or no poses.";

    const auto users{ UsersOf(*library) };
    constexpr std::size_t blocks{ 40 };
    constexpr std::size_t passes{ 5 };
    const std::size_t stride{ (std::max)(users.size() / blocks, std::size_t{ 1 }) };

    double blockSeconds{ 0.0 };
    double usedBlocks{ 0.0 };
    for (const auto& [key, runs] : users)
    {
        const PoseBlockInfo& info{ library->Files[key.first].Blocks[key.second] };
        blockSeconds += static_cast<double>(info.LastTick - info.FirstTick) / static_cast<double>(k_TicksPerSecond);
        usedBlocks += 1.0;
    }
    report.push_back(std::format("{} blocks used, {:.1f} s of game each on average.", users.size(), blockSeconds / usedBlocks));
    report.push_back(std::format("Other processes before: {:.1f} % of the machine.", WaitForQuiet()));

    // One thread, on a performance core.
    const DWORD_PTR before{ SetThreadAffinityMask(GetCurrentThread(), k_PerformanceCore) };
    std::vector<std::unique_ptr<std::ifstream>> streams{};
    for (const auto& path : library->Paths) streams.push_back(std::make_unique<std::ifstream>(path, std::ios::binary));

    Series firstRead{};
    Series read{};
    Series zstd{};
    Series whole{};
    Series share{};
    Series freeBlock{};
    Series extend{};
    Series recount{};
    Series trim{};
    Series objects{};
    Series nodes{};
    Series frames{};
    Series flatFactor{};
    Series least{};
    Series efficientBlock{};
    Series efficientShare{};
    std::vector<std::int32_t> values{};
    const LoadMeter meter{};
    std::size_t counter{ 0 };
    for (const auto& [key, runs] : users)
    {
        if ((counter++ % stride) != 0) continue;

        const RunBlock where{ .File = key.first, .Block = key.second };
        const auto& file{ library->Files[where.File] };
        const PoseBlockInfo& info{ file.Blocks[where.Block] };
        ASSERT_NE(file.Info.Version, k_PoseFirstVersion);
        std::ifstream& stream{ *streams[where.File] };

        std::array<std::vector<double>, 12> times{};
        for (std::size_t pass{ 0 }; pass < passes; ++pass)
        {
            auto start{ Clock::now() };
            std::vector<char> compressed(info.CompressedBytes);
            stream.clear();
            stream.seekg(static_cast<std::streamoff>(info.Offset + sizeof(PoseBlockHeader)));
            stream.read(compressed.data(), static_cast<std::streamsize>(compressed.size()));
            const double readMillis{ Millis(start) };
            ASSERT_TRUE(stream.good());
            if (pass == 0) firstRead.Add(readMillis);
            else times[0].push_back(readMillis);

            start = Clock::now();
            std::vector<std::uint8_t> raw(info.RawBytes);
            const std::size_t size{ ZSTD_decompress(raw.data(), raw.size(), compressed.data(), compressed.size()) };
            times[1].push_back(Millis(start));
            ASSERT_EQ(size, raw.size());

            start = Clock::now();
            const std::size_t read{ DecodeLeast(raw, 194, values) };
            times[9].push_back(Millis(start));
            EXPECT_GT(read, 0u);

            const auto decode{ [&]() { return std::make_shared<const PoseBlock>(Codec::ReadPoses(stream, file, where.Block)); } };
            start = Clock::now();
            std::shared_ptr<const PoseBlock> block{ decode() };
            times[2].push_back(Millis(start));
            ASSERT_EQ(block->Reason, "");

            start = Clock::now();
            std::vector<RunShare> shares{ Theater::DistributeBlock(block, where, runs) };
            times[4].push_back(Millis(start));

            if (pass == 0)
            {
                std::size_t objectCount{ 0 };
                std::size_t nodeCount{ 0 };
                for (const auto& frame : block->Frames)
                {
                    objectCount += frame.Objects.size();
                    for (const auto& object : frame.Objects) nodeCount += object.Positions.size();
                }
                frames.Add(static_cast<double>(block->Frames.size()));
                objects.Add(static_cast<double>(objectCount) / static_cast<double>(block->Frames.size()));
                nodes.Add(static_cast<double>(nodeCount) / static_cast<double>(block->Frames.size()));
                flatFactor.Add(static_cast<double>(Theater::BlockBytes(*block)) / static_cast<double>(info.RawBytes));
            }

            // The first run that has a block after this one: it arrives, the bytes are counted, and this one is dropped.
            for (std::size_t run{ 0 }; run < runs.size(); ++run)
            {
                const auto place{ std::ranges::find(runs[run]->Blocks, where) };
                if (place == runs[run]->Blocks.end() || std::next(place) == runs[run]->Blocks.end()) continue;

                const RunBlock after{ *std::next(place) };
                const auto next{ std::make_shared<const PoseBlock>(Codec::ReadPoses(*streams[after.File], library->Files[after.File], after.Block)) };
                const RunLocation* const one{ runs[run] };
                RunShare nextShare{ std::move(Theater::DistributeBlock(next, after, std::span{ &one, 1 }).front()) };

                RunRecording window{ .Location = *one, .IsWindow = true };
                Theater::ExtendWindow(window, library->Files, std::move(shares[run]));
                start = Clock::now();
                Theater::ExtendWindow(window, library->Files, std::move(nextShare));
                times[6].push_back(Millis(start));

                start = Clock::now();
                const std::uint64_t bytes{ Theater::WindowBytes(window) };
                times[7].push_back(Millis(start));
                EXPECT_GT(bytes, 0u);

                start = Clock::now();
                Theater::TrimWindow(window, library->Files, std::span{ &after, 1 });
                times[8].push_back(Millis(start));
                break;
            }

            shares.clear();
            start = Clock::now();
            block.reset();
            times[5].push_back(Millis(start));

            SetThreadAffinityMask(GetCurrentThread(), k_EfficientCore);
            start = Clock::now();
            block = decode();
            times[10].push_back(Millis(start));
            start = Clock::now();
            shares = Theater::DistributeBlock(block, where, runs);
            times[11].push_back(Millis(start));
            SetThreadAffinityMask(GetCurrentThread(), k_PerformanceCore);
        }

        read.Add(Median(times[0]));
        zstd.Add(Median(times[1]));
        whole.Add(Median(times[2]));
        share.Add(Median(times[4]));
        freeBlock.Add(Median(times[5]));
        least.Add(Median(times[9]));
        efficientBlock.Add(Median(times[10]));
        efficientShare.Add(Median(times[11]));
        if (!times[6].empty())
        {
            extend.Add(Median(times[6]));
            recount.Add(Median(times[7]));
            trim.Add(Median(times[8]));
        }
    }
    report.push_back(std::format("One thread, median of {} passes per block. Other processes: {:.1f} %.", passes, meter.Others()));
    report.push_back(Line("Frames per block", frames));
    report.push_back(Line("Objects per frame", objects));
    report.push_back(Line("Nodes per frame", nodes));
    report.push_back(Line("Decoded block bytes / raw bytes", flatFactor));
    report.push_back(Line("Read of the bytes, first time, ms", firstRead));
    report.push_back(Line("Read of the bytes, again, ms", read));
    report.push_back(Line("ZSTD_decompress, ms", zstd));
    report.push_back(Line("Varints into flat arrays (least decode), ms", least));
    report.push_back(Line("ReadPoses (all of it), ms", whole));
    report.push_back(Line("DistributeBlock to its runs, ms", share));
    report.push_back(Line("Free of the decoded block, ms", freeBlock));
    report.push_back(Line("ExtendWindow (second block, one run), ms", extend));
    report.push_back(Line("WindowBytes (two blocks, one run), ms", recount));
    report.push_back(Line("TrimWindow (first block, one run), ms", trim));
    report.push_back(Line("ReadPoses in an efficient core, ms", efficientBlock));
    report.push_back(Line("DistributeBlock in an efficient core, ms", efficientShare));

    // What Drain does with 64 arrivals: moved one by one into a vector that grows, and into one with their room already taken. Then the rest of Adopt, each arrival
    // into a window of its own. The block is one in the middle of the night, whole inside its first run.
    {
        const auto middle{ std::ranges::find_if(std::next(users.begin(), static_cast<std::ptrdiff_t>(users.size() / 2)), users.end(), [&](const auto& user) {
            const PoseBlockInfo& info{ library->Files[user.first.first].Blocks[user.first.second] };
            const auto& entry{ user.second.front()->Entry };
            return entry.TickStart <= info.FirstTick && info.LastTick <= entry.TickEnd;
        }) };
        ASSERT_NE(middle, users.end());
        const auto& [key, runs]{ *middle };
        const RunBlock where{ .File = key.first, .Block = key.second };
        const auto block{ std::make_shared<const PoseBlock>(Codec::ReadPoses(*streams[where.File], library->Files[where.File], where.Block)) };
        const std::vector<RunShare> shares{ Theater::DistributeBlock(block, where, runs) };
        Series grows{};
        Series reserved{};
        Series put{};
        for (std::size_t round{ 0 }; round < 10; ++round)
        {
            constexpr std::size_t arrivals{ 64 };
            std::deque<WindowArrival> inbox{};
            for (std::size_t index{ 0 }; index < arrivals; ++index) inbox.push_back(WindowArrival{ .Run = index, .Share = shares.front() });

            std::vector<WindowArrival> out{};
            if (round % 2 == 1) out.reserve(arrivals);
            const auto start{ Clock::now() };
            for (WindowArrival& arrival : inbox) out.push_back(std::move(arrival));
            (round % 2 == 1 ? reserved : grows).Add(Millis(start));

            std::vector<RunRecording> windows(arrivals, RunRecording{ .Location = *runs.front(), .IsWindow = true });
            const auto second{ Clock::now() };
            std::uint64_t bytes{ 0 };
            for (std::size_t index{ 0 }; index < arrivals; ++index)
            {
                Theater::ExtendWindow(windows[index], library->Files, std::move(out[index].Share));
                bytes += Theater::WindowBytes(windows[index]);
            }
            put.Add(Millis(second));
            if (round == 0) report.push_back(std::format("An arrival: {} samples, {:.0f} KB.", shares.front().Samples.size(),
                static_cast<double>(bytes) / 1024.0 / static_cast<double>(arrivals)));
        }
        report.push_back(std::format("WindowArrival moves without throwing: {}. RunShare: {}. RunSample: {}.", std::is_nothrow_move_constructible_v<WindowArrival>,
            std::is_nothrow_move_constructible_v<RunShare>, std::is_nothrow_move_constructible_v<RunSample>));
        report.push_back(Line("64 arrivals into a vector that grows, ms", grows));
        report.push_back(Line("64 arrivals into a reserved vector, ms", reserved));
        report.push_back(Line("64 arrivals, ExtendWindow and WindowBytes, ms", put));
    }
    SetThreadAffinityMask(GetCurrentThread(), before);

    // Several workers at once, as TheaterWindows::Work does: reads, decodes, shares out and frees the block. The shares are kept until the end.
    std::vector<std::pair<RunBlock, std::vector<const RunLocation*>>> jobs{};
    counter = 0;
    const std::size_t jobStride{ (std::max)(users.size() / 120, std::size_t{ 1 }) };
    for (const auto& [key, runs] : users)
    {
        if ((counter++ % jobStride) == 0) jobs.emplace_back(RunBlock{ .File = key.first, .Block = key.second }, runs);
    }

    report.push_back(std::format("Workers at once over {} blocks (three rounds each, all three shown):", jobs.size()));
    for (const std::size_t threads : { 1, 2, 4, 6, 8, 12 })
    {
        std::string line{ std::format("  {:>2} workers:", threads) };
        for (std::size_t round{ 0 }; round < 3; ++round)
        {
            std::atomic<std::size_t> taken{ 0 };
            std::vector<std::vector<RunShare>> kept(jobs.size());
            const LoadMeter load{};
            const double millis{ OnThreads(threads, [&](std::size_t) {
                std::vector<std::unique_ptr<std::ifstream>> own(library->Paths.size());
                for (std::size_t job{ taken++ }; job < jobs.size(); job = taken++)
                {
                    const RunBlock& where{ jobs[job].first };
                    if (own[where.File] == nullptr) own[where.File] = std::make_unique<std::ifstream>(library->Paths[where.File], std::ios::binary);
                    const auto block{ std::make_shared<const PoseBlock>(Codec::ReadPoses(*own[where.File], library->Files[where.File], where.Block)) };
                    kept[job] = Theater::DistributeBlock(block, where, jobs[job].second);
                }
            }) };
            line += std::format("  {:>6.1f} blocks/s ({:.1f} ms of CPU each, others {:.0f} %)", static_cast<double>(jobs.size()) * 1000.0 / millis,
                load.OwnSeconds() * 1000.0 / static_cast<double>(jobs.size()), load.Others());
        }
        report.push_back(line);
    }

    Finish("theater_blocks.txt", report);
}

TEST(DISABLED_TheaterBench, Frames)
{
    std::vector<std::string> report{};
    const std::shared_ptr<const TheaterLibrary> library{ LoadNight(report) };
    if (library == nullptr) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX or no poses.";
    if (!IsRoomFor(*library)) GTEST_SKIP() << "Not enough free memory for the windows of the night.";

    constexpr double at{ 60.0 };
    constexpr std::size_t rounds{ 8 };
    constexpr std::size_t steps{ 12 };
    const std::size_t runs{ library->Runs.size() };
    TheaterWindowStore store{};
    TheaterWindows windows{ store, 8 };
    windows.Begin(library);
    std::vector<std::optional<double>> seconds(runs);
    for (std::size_t run{ 0 }; run < runs; ++run)
    {
        if (at <= library->Summary.Runs[run].Seconds) seconds[run] = at;
    }
    const auto filling{ Clock::now() };
    FillWindows(windows, seconds);
    report.push_back(std::format("Windows at {} s ready in {:.1f} s with 8 workers, {:.0f} MB.", at, Millis(filling) / 1000.0,
        static_cast<double>(windows.Bytes()) / k_BytesPerMegabyte));
    report.push_back(std::format("Other processes before: {:.1f} % of the machine.", WaitForQuiet()));

    const DWORD_PTR before{ SetThreadAffinityMask(GetCurrentThread(), k_PerformanceCore) };
    const LoadMeter meter{};

    // One thread, each part of a frame.
    Series plan{};
    Series adopt{};
    Series pose{};
    Series count{};
    Series fill{};
    Series fillMost{};
    Series flat{};
    Series four{};
    TurnCount turns{};
    std::size_t differentFour{ 0 };
    Series objects{};
    Series nodes{};
    std::vector<RunPose> poses{};
    std::vector<RunInstant> instants{};
    GhostFrame frame{};
    GhostFrame most{};
    std::vector<BoneMatrix> arena(std::size_t{ 4096 } * 400);
    std::size_t different{ 0 };
    std::size_t compared{ 0 };
    std::size_t notFlat{ 0 };
    for (std::size_t round{ 0 }; round < rounds; ++round)
    {
        for (std::size_t step{ 0 }; step < steps; ++step)
        {
            // Half of the instants fall on a tick, as at x1 and 60 fps, and half between two.
            const double now{ at + (static_cast<double>(step) * k_FrameSeconds) + (step % 4 < 2 ? 0.0 : 0.0037) };
            poses.clear();
            auto start{ Clock::now() };
            for (std::size_t run{ 0 }; run < runs; ++run) poses.push_back(Theater::PoseAt(windows.Window(run), now, {}));
            pose.Add(Millis(start));

            instants.clear();
            for (std::size_t run{ 0 }; run < runs; ++run) instants.push_back(Theater::InstantAt(windows.Window(run), now, {}));
            start = Clock::now();
            const auto playback{ Player::CountPlayback(instants) };
            count.Add(Millis(start));
            objects.Add(playback.Objects);

            start = Clock::now();
            Tests::Support::TheaterOracle::FillGhostFrame(poses, 1, k_DefaultCopySpacing, frame);
            fill.Add(Millis(start));

            start = Clock::now();
            Tests::Support::TheaterOracle::FillGhostFrame(poses, Player::CopiesForGhosts(static_cast<std::uint32_t>(k_MaxGhosts), playback.Playing), k_DefaultCopySpacing, most);
            fillMost.Add(Millis(start));

            start = Clock::now();
            std::size_t written{ 0 };
            for (std::size_t run{ 0 }; run < runs; ++run)
            {
                written += PoseFlat(windows.Window(run), now, std::span{ arena }.subspan(written)).value_or(0);
            }
            flat.Add(Millis(start));
            nodes.Add(static_cast<double>(written));

            start = Clock::now();
            written = 0;
            for (std::size_t run{ 0 }; run < runs; ++run)
            {
                written += PoseFlat(windows.Window(run), now, std::span{ arena }.subspan(written), &turns).value_or(0);
            }
            four.Add(Millis(start));

            // The same bytes as PoseAt, once per step.
            if (round != 0) continue;
            std::vector<BoneMatrix> one(4096);
            std::vector<BoneMatrix> other(4096);
            for (std::size_t run{ 0 }; run < runs; ++run)
            {
                if (poses[run].Phase != RunPhase::Playing) continue;

                const std::optional<std::size_t> size{ PoseFlat(windows.Window(run), now, one) };
                if (!size)
                {
                    ++notFlat;
                    continue;
                }

                std::size_t place{ 0 };
                bool isSame{ true };
                for (const auto& object : poses[run].Objects)
                {
                    const std::size_t bytes{ object.Nodes.size() * sizeof(BoneMatrix) };
                    isSame = isSame && place + object.Nodes.size() <= *size && std::memcmp(object.Nodes.data(), one.data() + place, bytes) == 0;
                    place += object.Nodes.size();
                }
                ++compared;
                if (!isSame || place != *size) ++different;

                const std::optional<std::size_t> sizeFour{ PoseFlat(windows.Window(run), now, other, &turns) };
                if (sizeFour != size || std::memcmp(one.data(), other.data(), *size * sizeof(BoneMatrix)) != 0) ++differentFour;
            }
        }
    }

    // A plan where nothing changes: what the plan costs for looking at every run.
    for (std::size_t round{ 0 }; round < 40; ++round)
    {
        auto start{ Clock::now() };
        windows.Plan(seconds, PlayDirection::Forward);
        plan.Add(Millis(start));

        start = Clock::now();
        windows.Adopt(k_AdoptBudget);
        adopt.Add(Millis(start));
    }
    report.push_back(std::format("One thread. Other processes: {:.1f} %.", meter.Others()));
    report.push_back(Line("Objects posed per frame", objects));
    report.push_back(Line("Nodes posed per frame", nodes));
    report.push_back(Line("Plan where nothing changes, ms", plan));
    report.push_back(Line("Adopt with nothing to adopt, ms", adopt));
    report.push_back(Line("PoseAt of every run, ms", pose));
    report.push_back(Line("CountPlayback, ms", count));
    report.push_back(Line("Oracle FillGhostFrame, a ghost per run, ms", fill));
    report.push_back(Line("Oracle FillGhostFrame, 4096 ghosts, ms", fillMost));
    report.push_back(Line("PoseFlat of every run, ms", flat));
    report.push_back(Line("PoseFlat four nodes at a time (AVX2), ms", four));
    report.push_back(std::format("Nodes that need the sines of Slerp: {:.1f} %.", 100.0 * static_cast<double>(turns.Wide) / static_cast<double>(turns.Nodes)));
    report.push_back(std::format("Against PoseAt: {} runs compared byte by byte, {} different flat, {} different four at a time, {} not posed flat.", compared, different,
        differentFour, notFlat));
    EXPECT_EQ(different, 0u);
    EXPECT_EQ(differentFour, 0u);
    SetThreadAffinityMask(GetCurrentThread(), before);

    // The runs shared between threads, in pieces of 32: PoseAt as it is, and the flat one.
    constexpr std::size_t piece{ 32 };
    std::vector<RunPose> parallel(runs);
    std::vector<BoneMatrix> flats(runs * 400);
    for (const std::size_t threads : { 1, 2, 4, 6, 8 })
    {
        Series wall{};
        Series flatWall{};
        const LoadMeter load{};
        for (std::size_t round{ 0 }; round < 60; ++round)
        {
            const double now{ at + (static_cast<double>(round % steps) * k_FrameSeconds) };
            std::atomic<std::size_t> taken{ 0 };
            wall.Add(OnThreads(threads, [&](std::size_t) {
                for (std::size_t first{ taken.fetch_add(piece) }; first < runs; first = taken.fetch_add(piece))
                {
                    for (std::size_t run{ first }; run < (std::min)(first + piece, runs); ++run) parallel[run] = Theater::PoseAt(windows.Window(run), now, {});
                }
            }));

            taken = 0;
            flatWall.Add(OnThreads(threads, [&](std::size_t) {
                TurnCount own{};
                for (std::size_t first{ taken.fetch_add(piece) }; first < runs; first = taken.fetch_add(piece))
                {
                    for (std::size_t run{ first }; run < (std::min)(first + piece, runs); ++run)
                    {
                        const auto written{ PoseFlat(windows.Window(run), now, std::span{ flats }.subspan(run * 400, 400), &own) };
                        if (!written) flats[run * 400].Scale = 0.0f;
                    }
                }
            }));
        }
        report.push_back(std::format("{} threads (others {:.0f} %):", threads, load.Others()));
        report.push_back(Line("  PoseAt of every run, wall ms", wall));
        report.push_back(Line("  PoseFlat AVX2 of every run, wall ms", flatWall));
    }

    // The product: the instants and the ghosts of them, a ghost per run, by the threads of the pool.
    for (const std::size_t threads : { 1uz, 2uz, 4uz, 6uz })
    {
        TheaterPool pool{ threads };
        Series wall{};
        const LoadMeter load{};
        for (std::size_t round{ 0 }; round < 60; ++round)
        {
            const double now{ at + (static_cast<double>(round % steps) * k_FrameSeconds) };
            const auto start{ Clock::now() };
            ProductGhosts(windows, runs, now, 1, pool, frame);
            wall.Add(Millis(start));
        }
        report.push_back(Line(std::format("InstantAt + FillGhosts, {} threads (others {:.0f} %), ms", threads, load.Others()), wall));
    }

    // The windows as the player finds them: gigabytes that no cache holds. Counting their bytes, dropping them all (what the plan of a seek does) and adopting what the
    // workers left, 64 arrivals at a time, with the workers idle.
    SetThreadAffinityMask(GetCurrentThread(), k_PerformanceCore);
    Series cold{};
    Series warm{};
    for (std::size_t run{ 0 }; run < runs; ++run)
    {
        const RunRecording& window{ windows.Window(run) };
        if (window.Samples.empty()) continue;

        auto start{ Clock::now() };
        std::uint64_t bytes{ Theater::WindowBytes(window) };
        cold.Add(Millis(start));
        start = Clock::now();
        bytes += Theater::WindowBytes(window);
        warm.Add(Millis(start));
        EXPECT_GT(bytes, 0u);
    }
    report.push_back(Line("WindowBytes of a run, first touch, ms", cold));
    report.push_back(Line("WindowBytes of a run, again, ms", warm));

    for (std::size_t round{ 0 }; round < 2; ++round)
    {
        const double held{ static_cast<double>(windows.Bytes()) / k_BytesPerMegabyte };
        const std::vector<std::optional<double>> none(runs);
        auto start{ Clock::now() };
        windows.Plan(none, PlayDirection::Forward);
        report.push_back(std::format("Plan that drops every window ({:.0f} MB): {:.0f} ms.", held, Millis(start)));

        windows.Plan(seconds, PlayDirection::Forward);
        while (windows.GetStats().QueuedRequired + windows.GetStats().QueuedPrefetch + windows.GetStats().InFlight > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds{ 100 });
        }

        Series batch{};
        for (std::size_t index{ 0 }; index < 20; ++index)
        {
            const std::uint64_t last{ windows.Bytes() };
            start = Clock::now();
            windows.Adopt(std::chrono::microseconds{ 0 });
            const double millis{ Millis(start) };
            if (windows.Bytes() == last) break;

            batch.Add(millis);
        }
        report.push_back(Line("Adopt of 64 arrivals, workers idle, ms", batch));
    }
    SetThreadAffinityMask(GetCurrentThread(), before);

    Finish("theater_frames.txt", report);
}

// The real player, from the thread of Present: what OnFrame takes there at 60 fps, how often new ghosts come and how long a seek waits. The frame of the game draws the
// ghosts too, which is not here.
TEST(DISABLED_TheaterBench, Service)
{
    std::vector<std::string> report{};
    const std::shared_ptr<const TheaterLibrary> library{ LoadNight(report) };
    if (library == nullptr) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX or no poses.";
    if (!IsRoomFor(*library)) GTEST_SKIP() << "Not enough free memory for the windows of the night.";

    Tests::Support::Log::CollectingSink sink{};
    Common::Log::System::Log log{ sink };
    Services::Settings::State::SettingsStore settings{};
    settings.SetAppDataDirectory((std::filesystem::path{ Variable("LOCALAPPDATA") } / "Artemis").string());
    Services::Telemetry::State::TelemetryStore telemetry{};
    DevTools::Viewer::Theater::State::TheaterStore store{};
    TheaterWindowStore windowStore{};
    Engine::Render::DrawCapture::State::GhostFrameStore ghosts{};
    Player::TheaterService service{ log, settings, telemetry, store, windowStore, ghosts };

    // Gives frames at 60 fps at most for this long, or until new ghosts at this instant or after it come.
    // return: The seconds it took.
    const auto play{ [&](std::string_view name, float speed, double length, std::optional<double> until) {
        store.ChangeControls([speed](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls = { .Speed = speed, .IsRealTime = false }; });
        Series frames{};
        Series makes{};
        const LoadMeter load{};
        const double own{ load.OwnSeconds() };
        const double clock{ store.GetPlayback().Seconds };
        std::uint64_t seen{ 0 };
        if (const auto last{ ghosts.ShareIfNewer(0) }) seen = last->Version;
        std::size_t made{ 0 };
        std::size_t pending{ 0 };
        std::size_t count{ 0 };
        const auto start{ Clock::now() };
        while (Millis(start) < length * 1000.0 && FreeBytes() > k_SpareBytes / 2)
        {
            const auto frame{ Clock::now() };
            telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
            service.OnFrame();
            frames.Add(Millis(frame));
            ++count;

            const auto playback{ store.GetPlayback() };
            if (playback.Pending != 0) ++pending;
            if (const auto newer{ ghosts.ShareIfNewer(seen) })
            {
                seen = newer->Version;
                if (!newer->Ghosts.empty()) ++made;
                makes.Add(static_cast<double>(playback.MakeMicroseconds) / k_MicrosPerMilli);
                if (until && !newer->Ghosts.empty() && newer->Seconds >= *until) break;
            }
            while (Clock::now() - frame < std::chrono::duration<double>(k_FrameSeconds)) std::this_thread::yield();
        }

        const double elapsed{ Millis(start) / 1000.0 };
        const auto playback{ store.GetPlayback() };
        report.push_back(std::format("{} x{}: {:.1f} s, Present {:.1f} fps, new ghosts {:.1f} a second, the clock went {:.0f} % of its pace, {} of {} frames waited, {} runs play, "
            "{:.0f} MB, this process {:.1f} processors, others {:.0f} %.", name, speed, elapsed, static_cast<double>(count) / elapsed, static_cast<double>(made) / elapsed,
            100.0 * (playback.Seconds - clock) / (elapsed * speed), pending, count, playback.Playing, static_cast<double>(playback.PoseBytes) / k_BytesPerMegabyte,
            (load.OwnSeconds() - own) / elapsed, load.Others()));
        report.push_back(Line("  OnFrame (render thread), ms", frames));
        report.push_back(Line("  making the ghosts (thread of the player), ms", makes));
    } };

    report.push_back(std::format("Other processes before: {:.1f} % of the machine.", WaitForQuiet()));
    store.RequestLoad({ .IndexPath = Variable("ARTEMIS_THEATER_INDEX"), .Best = k_MaxGhostRuns });
    play("Load and start", 1.0f, 60.0, 0.0);
    play("Play", 1.0f, 15.0, std::nullopt);
    play("Play", 1.0f, 15.0, std::nullopt);
    store.RequestSeek(120.0);
    play("Seek to 120", 1.0f, 60.0, 120.0);
    play("Play", 1.0f, 8.0, std::nullopt);
    play("Play", 0.1f, 6.0, std::nullopt);

    Finish("theater_service.txt", report);
}

// How even the ghosts move (TL2 P3): the real player at 60 frames a second, with each frame drawn a few milliseconds after Present as the engine does (2 to 8, from a
// fixed seed), at x0.1, x1 and x8, and then a seek. An even step is the speed by the time of a frame.
//   ARTEMIS_THEATER_MAP: only the runs of this map variant.
TEST(DISABLED_TheaterBench, Smooth)
{
    std::vector<std::string> report{};
    if (Variable("ARTEMIS_THEATER_INDEX").empty()) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX.";

    Tests::Support::Log::CollectingSink sink{};
    Common::Log::System::Log log{ sink };
    Services::Settings::State::SettingsStore settings{};
    settings.SetAppDataDirectory((std::filesystem::path{ Variable("LOCALAPPDATA") } / "Artemis").string());
    Services::Telemetry::State::TelemetryStore telemetry{};
    DevTools::Viewer::Theater::State::TheaterStore store{};
    TheaterWindowStore windowStore{};
    Engine::Render::DrawCapture::State::GhostFrameStore ghosts{};
    Player::TheaterService service{ log, settings, telemetry, store, windowStore, ghosts };

    std::mt19937 random{ 20261222 };
    std::uniform_real_distribution<double> draw{ 0.002, 0.008 };
    std::uint64_t seen{ 0 };
    double shown{ 0.0 };
    auto next{ Clock::now() };
    const auto until{ [](Clock::time_point when) {
        while (Clock::now() < when) std::this_thread::yield();
    } };

    // One frame of the game: Present, and the ghosts taken when it draws.
    // return: Whether the frame drawn is a new one with ghosts.
    const auto step{ [&]() -> bool {
        until(next);
        next = (std::max)(next + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(k_FrameSeconds)), Clock::now());
        const auto present{ Clock::now() };
        telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
        service.OnFrame();
        until(present + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(draw(random))));
        const auto newer{ ghosts.ShareIfNewer(seen) };
        if (newer == nullptr) return false;

        seen = newer->Version;
        shown = newer->Seconds;
        return !newer->Ghosts.empty();
    } };

    // return: The seconds until ghosts of this instant or after it are drawn.
    const auto waitFor{ [&](double seconds) -> double {
        const auto start{ Clock::now() };
        while (Millis(start) < 40'000.0 && FreeBytes() > k_SpareBytes / 2)
        {
            if (step() && shown >= seconds) break;
        }
        return Millis(start) / 1000.0;
    } };

    const auto play{ [&](float speed, double length) {
        store.ChangeControls([speed](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls = { .Speed = speed, .IsRealTime = false }; });
        for (int frame{ 0 }; frame < 30; ++frame) step();

        Series intervals{};
        Series steps{};
        Series makes{};
        const double even{ static_cast<double>(speed) * k_FrameSeconds };
        std::size_t none{ 0 };
        std::size_t uneven{ 0 };
        std::size_t waits{ 0 };
        std::size_t made{ 0 };
        double before{ shown };
        const double first{ shown };
        const LoadMeter load{};
        const double own{ load.OwnSeconds() };
        const auto start{ Clock::now() };
        auto last{ start };
        while (Millis(start) < length * 1000.0 && FreeBytes() > k_SpareBytes / 2)
        {
            const bool isNew{ step() };
            const auto playback{ store.GetPlayback() };
            if (playback.Pending != 0) ++waits;
            const double moved{ (shown - before) / even };
            before = shown;
            steps.Add(moved);
            if (moved < 0.05) ++none;
            else if (moved < 0.75 || moved > 1.25) ++uneven;
            if (!isNew) continue;

            ++made;
            intervals.Add(Millis(last));
            last = Clock::now();
            makes.Add(static_cast<double>(playback.MakeMicroseconds) / k_MicrosPerMilli);
        }

        const double elapsed{ Millis(start) / 1000.0 };
        const auto playback{ store.GetPlayback() };
        report.push_back(std::format("x{}: {:.1f} s, {:.1f} ghost frames a second, clock at {:.0f} % of its pace, {} frames: {} did not move and {} moved more than a quarter off an even step, "
            "{} waited for poses. {} runs play, {:.0f} MB, {:.0f} blocks a second, this process {:.1f} processors, others {:.0f} %.", speed, elapsed,
            static_cast<double>(made) / elapsed, 100.0 * (shown - first) / (elapsed * speed), steps.Summary().N, none, uneven, waits, playback.Playing,
            static_cast<double>(playback.PoseBytes) / k_BytesPerMegabyte, playback.BlocksPerSecond, (load.OwnSeconds() - own) / elapsed, load.Others()));
        report.push_back(Line("  between ghost frames, ms", intervals));
        report.push_back(Line("  step of the clock by frame, even = 1", steps));
        report.push_back(Line("  making the ghosts, ms", makes));
    } };

    report.push_back(std::format("Other processes before: {:.1f} % of the machine.", WaitForQuiet()));
    store.ChangeControls([](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls = { .IsRealTime = false }; });
    store.RequestLoad({ .IndexPath = Variable("ARTEMIS_THEATER_INDEX"), .Best = k_MaxGhostRuns, .MapVariantName = Variable("ARTEMIS_THEATER_MAP") });
    const double loading{ waitFor(0.0) };
    report.push_back(std::format("Load and first ghosts: {:.2f} s, {} runs.", loading, store.GetStatus().Summary.Runs.size()));
    play(1.0f, 12.0);
    play(0.1f, 5.0);
    play(8.0f, 10.0);
    store.ChangeControls([](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls.Speed = 1.0f; });
    for (const double place : { 200.0, 60.0, 140.0 })
    {
        for (int frame{ 0 }; frame < 30; ++frame) step();
        seen = 0;
        shown = -1.0;
        store.RequestSeek(place);
        const auto start{ Clock::now() };
        double worst{ 0.0 };
        while (Millis(start) < 40'000.0 && FreeBytes() > k_SpareBytes / 2)
        {
            const auto frame{ Clock::now() };
            const bool isNew{ step() };
            worst = (std::max)(worst, Millis(frame));
            if (isNew && std::abs(shown - place) < 1.0) break;
        }
        report.push_back(std::format("Seek to {} s: {:.2f} s, worst frame {:.1f} ms, {:.0f} MB.", place, Millis(start) / 1000.0, worst,
            static_cast<double>(store.GetPlayback().PoseBytes) / k_BytesPerMegabyte));
    }

    Finish("theater_smooth.txt", report);
}

// The first seconds of a play and those after a jump of the clock (TL2 start): how long until the ghosts of the place are drawn, and how many times they stop
// after that. Black box as Smooth. ARTEMIS_THEATER_INDEX and ARTEMIS_THEATER_MAP choose the runs. Writes theater_start.txt.
TEST(DISABLED_TheaterBench, Start)
{
    std::vector<std::string> report{};
    if (Variable("ARTEMIS_THEATER_INDEX").empty()) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX.";

    Tests::Support::Log::CollectingSink sink{};
    Common::Log::System::Log log{ sink };
    Services::Settings::State::SettingsStore settings{};
    settings.SetAppDataDirectory((std::filesystem::path{ Variable("LOCALAPPDATA") } / "Artemis").string());
    Services::Telemetry::State::TelemetryStore telemetry{};
    DevTools::Viewer::Theater::State::TheaterStore store{};
    TheaterWindowStore windowStore{};
    Engine::Render::DrawCapture::State::GhostFrameStore ghosts{};
    Player::TheaterService service{ log, settings, telemetry, store, windowStore, ghosts };

    std::uint64_t seen{ 0 };
    double shown{ -1.0 };
    double peakPoses{ 0.0 };
    double peakProcess{ 0.0 };
    auto next{ Clock::now() };
    // One frame of the game at 60 a second, whose draw comes 5 ms after Present.
    // return: Whether it draws new ghosts.
    const auto step{ [&]() -> bool {
        while (Clock::now() < next) std::this_thread::yield();
        next = (std::max)(next + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(k_FrameSeconds)), Clock::now());
        telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
        service.OnFrame();
        std::this_thread::sleep_for(std::chrono::milliseconds{ 5 });

        PROCESS_MEMORY_COUNTERS memory{ .cb = sizeof(PROCESS_MEMORY_COUNTERS) };
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)) != FALSE)
        {
            peakProcess = (std::max)(peakProcess, static_cast<double>(memory.PagefileUsage) / k_BytesPerMegabyte);
        }
        peakPoses = (std::max)(peakPoses, static_cast<double>(store.GetPlayback().PoseBytes) / k_BytesPerMegabyte);

        const auto newer{ ghosts.ShareIfNewer(seen) };
        if (newer == nullptr) return false;

        seen = newer->Version;
        shown = newer->Seconds;
        return !newer->Ghosts.empty();
    } };

    // Watches the five seconds after a jump of the clock to a place. A stop is a frame with nothing new after one that moved.
    const auto watch{ [&](std::string_view name, double place, float speed) {
        const auto start{ Clock::now() };
        const LoadMeter load{};
        peakPoses = 0.0;
        peakProcess = 0.0;
        double arrived{ -1.0 };
        double lastStill{ 0.0 };
        std::size_t stops{ 0 };
        std::size_t still{ 0 };
        bool isMoving{ false };
        while (Millis(start) < 5000.0 && FreeBytes() > k_SpareBytes / 2)
        {
            const bool isNew{ step() };
            const double seconds{ Millis(start) / 1000.0 };
            if (arrived < 0.0)
            {
                if (!isNew || std::abs(shown - place) > 1.0) continue;

                arrived = seconds;
                isMoving = true;
                continue;
            }
            if (!isNew)
            {
                ++still;
                lastStill = seconds;
                if (isMoving) ++stops;
            }
            isMoving = isNew;
        }
        report.push_back(std::format("{:<22} x{:<3} first ghosts {:5.2f} s, then {:3} stops, {:3} frames still, even from {:4.2f} s | poses {:5.0f} MB, process {:5.0f} MB at most, others {:2.0f} %",
            name, speed, arrived, stops, still, (std::max)(arrived, lastStill), peakPoses, peakProcess, load.Others()));
    } };
    const auto jump{ [&](std::string_view name, double place, float speed) {
        store.ChangeControls([speed](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls = { .Speed = speed, .IsRealTime = false }; });
        store.RequestSeek(place);
        watch(name, place, speed);
    } };

    report.push_back(std::format("Other processes before: {:.1f} % of the machine.", WaitForQuiet()));
    next = Clock::now();
    store.ChangeControls([](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls = { .IsRealTime = false }; });
    store.RequestLoad({ .IndexPath = Variable("ARTEMIS_THEATER_INDEX"), .Best = k_MaxGhostRuns, .MapVariantName = Variable("ARTEMIS_THEATER_MAP") });
    watch("load and start", 0.0, 1.0f);
    jump("seek to 200 s", 200.0, 8.0f);
    jump("seek to the start", 0.0, 8.0f);
    jump("seek to 60 s", 60.0, 8.0f);
    jump("seek to the start", 0.0, 1.0f);
    jump("seek to 60 s", 60.0, 1.0f);

    // The end of the loop: the last seconds play and the clock goes to the start by itself.
    const double length{ store.GetPlayback().Length };
    store.ChangeControls([](DevTools::Viewer::Theater::Type::TheaterControls& controls) { controls = { .Speed = 8.0f, .IsRealTime = false }; });
    store.RequestSeek(length - 32.0);
    const auto last{ Clock::now() };
    double lastEnd{ 0.0 };
    double firstStart{ -1.0 };
    bool isAtEnd{ false };
    while (Millis(last) < 15'000.0 && firstStart < 0.0)
    {
        if (!step()) continue;

        if (std::abs(shown - length) < 33.0)
        {
            isAtEnd = true;
            lastEnd = Millis(last);
        }
        else if (isAtEnd) firstStart = Millis(last);
    }
    report.push_back(std::format("The loop: {:.2f} s between the last ghosts of the end and the first of the start (at {:.2f} s).", (firstStart - lastEnd) / 1000.0, shown));
    watch("after the loop", shown, 8.0f);

    // Seeks one after another, before the blocks of the one before come: the memory must not grow with them.
    peakPoses = 0.0;
    peakProcess = 0.0;
    for (int seek{ 0 }; seek < 24; ++seek)
    {
        constexpr std::array<double, 4> places{ 0.0, 25.0, 60.0, 45.0 };
        store.RequestSeek(places[static_cast<std::size_t>(seek) % places.size()]);
        for (int frame{ 0 }; frame < 12; ++frame) step();
        if (seek % 8 == 7) report.push_back(std::format("After {} seeks in a row: poses {:.0f} MB, process {:.0f} MB at most.", seek + 1, peakPoses, peakProcess));
    }

    Finish("theater_start.txt", report);
}

// The ghosts of the whole night against Tests.Support.TheaterOracle, bit by bit: ten places of the clock and 4 instants from each, alone and with the copies of 4096 ghosts.
// The oracle has windows of its own, made with ReadBlock a group of runs at a time and dropped: 4 instants and not more, because the poses of every run of the
// night at each of them are too much memory.
TEST(DISABLED_TheaterEqual, TheNight)
{
    std::vector<std::string> report{};
    const std::shared_ptr<const TheaterLibrary> library{ LoadNight(report) };
    if (library == nullptr) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX or no poses.";
    if (!IsRoomFor(*library)) GTEST_SKIP() << "Not enough free memory for the windows of the night.";

    TheaterWindowStore store{};
    TheaterWindows windows{ store, 8 };
    windows.Begin(library);
    std::mt19937 random{ 20261222 };
    std::uniform_real_distribution<double> place{ 0.0, library->Summary.Seconds * 0.8 };
    std::uniform_real_distribution<double> after{ 0.0, 0.2 };
    const std::size_t runs{ library->Runs.size() };
    std::size_t compared{ 0 };
    TheaterPool pool{ k_PoseThreads };
    GhostFrame made{};
    GhostFrame expected{};
    for (int stop{ 0 }; stop < 10; ++stop)
    {
        const double at{ place(random) };
        std::vector<std::optional<double>> seconds(runs);
        for (std::size_t run{ 0 }; run < runs; ++run)
        {
            if (at + 0.2 <= library->Summary.Runs[run].Seconds) seconds[run] = at;
        }

        FillWindows(windows, seconds);

        std::array<double, 4> clocks{ at };
        for (std::size_t instant{ 1 }; instant < clocks.size(); ++instant) clocks[instant] = at + after(random);

        std::array<std::vector<RunPose>, 4> old{};
        for (std::size_t first{ 0 }; first < runs; first += 256)
        {
            const std::size_t last{ (std::min)(first + 256, runs) };
            std::vector<Oracle::RunRecording> oldWindows{};
            // By block, the runs of the group that need it (their place in the group).
            std::map<std::pair<std::size_t, std::size_t>, std::vector<std::size_t>> needed{};
            for (std::size_t run{ first }; run < last; ++run)
            {
                oldWindows.push_back(Oracle::RunRecording{ .Location = library->Runs[run], .IsWindow = true });
                if (!seconds[run]) continue;

                for (const double end : { at, at + 0.2 })
                {
                    for (const RunBlock& block : Theater::NeededBlocks(library->Runs[run], library->Files, end, PlayDirection::Forward).Required)
                    {
                        std::vector<std::size_t>& users{ needed[{ block.File, block.Block }] };
                        if (users.empty() || users.back() != run - first) users.push_back(run - first);
                    }
                }
            }

            for (const auto& [key, users] : needed)
            {
                const RunBlock where{ .File = key.first, .Block = key.second };
                std::ifstream stream{ library->Paths[where.File], std::ios::binary };
                std::vector<const RunLocation*> sharing{};
                for (const std::size_t user : users) sharing.push_back(&oldWindows[user].Location);
                std::vector<Oracle::RunShare> shares{ Oracle::DistributeBlock(Codec::ReadBlock(stream, library->Files[where.File], where.Block), where, sharing) };
                for (std::size_t index{ 0 }; index < users.size(); ++index) Oracle::ExtendWindow(oldWindows[users[index]], library->Files, std::move(shares[index]));
            }

            for (std::size_t instant{ 0 }; instant < clocks.size(); ++instant)
            {
                for (const Oracle::RunRecording& window : oldWindows) old[instant].push_back(Oracle::PoseAt(window, clocks[instant]));
            }
        }

        for (std::size_t instant{ 0 }; instant < clocks.size(); ++instant)
        {
            const double clock{ clocks[instant] };
            const std::vector<RunPose>& poses{ old[instant] };
            // A block chosen wrong would leave the run waiting on both sides, and its ghost out of both frames.
            for (std::size_t run{ 0 }; run < runs; ++run)
            {
                if (seconds[run]) ASSERT_NE(poses[run].Phase, RunPhase::Pending) << "run " << run << " at " << clock;
            }
            const auto playing{ static_cast<std::size_t>(std::ranges::count(poses, RunPhase::Playing, &RunPose::Phase)) };
            const std::uint32_t most{ Player::CopiesForGhosts(static_cast<std::uint32_t>(k_MaxGhosts), static_cast<std::uint32_t>(playing)) };
            for (const std::uint32_t copies : { 1u, most })
            {
                Oracle::FillGhostFrame(poses, copies, k_DefaultCopySpacing, expected);
                ProductGhosts(windows, runs, clock, copies, pool, made);
                ASSERT_EQ(Tests::Support::Theater::Difference(made, expected), "") << copies << " copies at " << clock;
                compared += expected.Ghosts.size();
            }
        }
    }

    report.push_back(std::format("{} ghosts compared, no byte differs.", compared));
    EXPECT_GT(compared, 100'000u);
    Finish("theater_night.txt", report);
}