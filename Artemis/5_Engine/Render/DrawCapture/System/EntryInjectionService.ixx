export module Engine.Render.DrawCapture.System:InjectionService;

import Common.Log.System;
import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-H1: the test of the render entry table (A24 sec. 11). At the exit of every call of the pass list of objects 0x29A600 it reads the counters of
    // the render entry table, of the visible lists and of the palette cache, and lists the visible entries with the most matrices. While the test is on and
    // the pass is one of its passes, it copies a group of entries of the game (the chosen one, or the visible one with the most matrices, and the visible
    // entries around it: a spartan, its weapons, its armor ability) N times into Artemis memory, gives each copy a palette of the cache moved on a grid, and
    // draws them with the model render of the engine 0x298EC0, as the pass list draws its own entries. The copies never enter the table of the engine, so
    // they are not bound by its capacity. Calls inside a batch drawn apart (between the marks 0x14ED10 and 0x14EF38) are skipped. The copies outside the view
    // of the camera the pass draws with (s_render_projection) are left out, and while the source is out of view the copies are laid out again each frame
    // from its last bytes.
    // note: Render thread only for OnPassList (inside the pass list, after its original). ResolveFunctions and Stop run on the game thread while the hook
    // is not installed. The copies are drawn with defer 0, so their transparent parts are left out and nothing of theirs is read after the call.
    class EntryInjectionService
    {
    private:
        using Log = Common::Log::System::Log;

        using Vec3 = Common::Math::Type::Vec3;

        using Signature = Engine::Base::Memory::Type::Signature::Signature;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;

        using EntryCandidate = Engine::Render::DrawCapture::Type::EntryCandidate;
        using EntryInjectionStatus = Engine::Render::DrawCapture::Type::EntryInjectionStatus;
        using EntryTableReading = Engine::Render::DrawCapture::Type::EntryTableReading;
        using GroupMember = Engine::Render::DrawCapture::Type::GroupMember;
        using InjectedEntry = Engine::Render::DrawCapture::Type::InjectedEntry;
        using InjectionPass = Engine::Render::DrawCapture::Type::InjectionPass;
        using InjectionSlot = Engine::Render::DrawCapture::Type::InjectionSlot;
        using PassKind = Engine::Render::DrawCapture::Type::PassKind;
        using ModelDrawOptions = Engine::Render::DrawCapture::Type::ModelDrawOptions;
        using RenderModelFunction = Engine::Render::DrawCapture::Type::RenderModelFunction;

        using EntryInjectionStore = Engine::Render::DrawCapture::State::EntryInjectionStore;

    public:
        EntryInjectionService(Log& log, AOBService& aobService, GameCameraService& gameCamera, EntryInjectionStore& store) :
            m_Log(log), m_AOBService(aobService), m_GameCamera(gameCamera), m_Store(store) {}
        ~EntryInjectionService() = default;

        EntryInjectionService(const EntryInjectionService&) = delete;
        auto operator=(const EntryInjectionService&) -> EntryInjectionService& = delete;

        // Finds the model render by its RVA and logs its first bytes (its prologue is not pinned yet). Called when the engine is created, before the pass
        // list is hooked.
        // return: Whether it was found. Without it the counters still work and the injection draws nothing.
        auto ResolveFunctions() -> bool;

        // Turns the injection off and forgets the functions and the copies. Called when the engine is unhooked, after the pass list hook is removed.
        auto Stop() -> void;

        // Marks the pass list as hooked or not, for the panel.
        auto SetHooked(bool isHooked) -> void;

        // Reads the counters and, while the test is on and the pass is one of its passes, draws the copies.
        // param pass: The pass of the call (0xB depth, 0 albedo, 2 color, 3 shadow, ...).
        // param flags: The flags of the call, passed on to the model render.
        // param outer: The kind of the pass of the game around the call (the mark of the thread): the copies are only drawn in the world passes.
        // note: Never throws. Allocates only the list of candidates of a pass and a rebuild of the copies (once per frame with own palettes).
        auto OnPassList(std::uint32_t pass, std::uint32_t flags, PassKind outer) -> void;

        // return: The bytes at the address as hex separated by spaces, for the log.
        static auto FormatCodeBytes(std::uintptr_t address, std::size_t count) -> std::string;

        // return: The bit of the pass among the passes of the test, or nullopt for a pass the test never draws in.
        static auto ToInjectionPass(std::uint32_t pass) -> std::optional<InjectionPass>;

        // return: Whether a call of the pass list inside that pass of the game draws the world: outside every marked pass (the depth, albedo and shadow passes of
        // the view) or inside its opaque color pass. Not the first person pass 0x26DA08 (it draws the arms with their own camera) nor the transparent pass.
        static auto IsWorldPass(PassKind outer) -> bool;

        // return: The options the pass list 0x29A960 builds for an entry with no fade, from the draw flags of the entry (+0x54), the flags of the pass and
        // the pass.
        static auto BuildOptions(std::uint8_t drawFlags, std::uint32_t flags, std::uint32_t pass) -> ModelDrawOptions;

        // return: The candidates in the radius of the source (its first matrix to theirs), the source first and the nearest next, at most k_MaxGroupMembers.
        // An empty list when the source is not a candidate.
        static auto SelectGroup(const std::vector<EntryCandidate>& candidates, std::uint16_t source, float radius) -> std::vector<std::uint16_t>;

        // return: Where copy k (from 1) goes, relative to its source: cell k of a square grid of count + 1 cells on X and Y, the source in cell 0.
        static auto GridOffset(std::uint32_t copy, std::uint32_t count, float spacing) -> Vec3;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        GameCameraService& m_GameCamera;
        EntryInjectionStore& m_Store;

        std::atomic<std::uintptr_t> m_Module{ 0 };
        std::atomic<RenderModelFunction> m_RenderModel{ nullptr };
        std::atomic<bool> m_IsHooked{ false };

        // The status of the frame in progress, published when the next frame starts, and the frame number of the palette cache it belongs to.
        EntryInjectionStatus m_Status{};
        std::uint32_t m_Frame{ 0 };

        // The peaks since the last reset.
        std::uint16_t m_PeakEntriesUsed{ 0 };
        std::uint16_t m_PeakListsUsed{ 0 };
        std::int32_t m_PeakPaletteOffset{ 0 };

        // The outer depth of the marks of the entry table (the lowest seen), and the model and place of the last source chosen by itself, so the choice
        // keeps to the same object while it moves.
        std::optional<std::int32_t> m_OuterMarkDepth{};
        std::optional<std::uint16_t> m_LastModel{};
        Vec3 m_LastPosition{};

        // The copies, the group they copy and the settings they were built with.
        std::vector<InjectedEntry> m_Entries{};
        std::vector<GroupMember> m_Members{};
        std::uint32_t m_BuiltCount{ 0 };
        float m_BuiltSpacing{ 0.0f };
        InjectionSlot m_BuiltSlot{ InjectionSlot::Own };
        std::uint32_t m_LayoutFrame{ 0 };

        // return: The address of the function at the rva, or 0 with an ERROR.
        auto FindFunction(const char* name, const Signature& prologue, std::uint32_t rva) -> std::uintptr_t;

        auto ReadTables(std::uintptr_t module) const -> EntryTableReading;

        // Reserves the bytes in the palette cache as the engine's reservation 0x25093C does (it is a leaf function with no unwind entry, so it is not
        // called): rounds them up, moves the offset of the cache and its peak. Keeps k_PaletteHeadroom free for the engine.
        // return: (frame << k_PaletteFrameShift | offset), or k_NoPalette when the bytes do not fit.
        // note: Only on the render thread, inside the pass list, where the engine reserves too.
        auto ReservePalette(std::uintptr_t module, std::uint32_t bytes) const -> std::uint32_t;

        // Publishes the status of the frame that ended and starts the one of the frame number.
        auto StartFrame(std::uint32_t frame) -> void;

        // return: The visible entries with a palette among the used ones, the most matrices first (all of them, the panel keeps k_MaxEntryCandidates).
        auto ScanCandidates(std::uintptr_t module, std::uint16_t used) const -> std::vector<EntryCandidate>;

        // Writes every used entry to the log (index, model, regions, visible, flags, palettes, place), for the RE of what a spartan is made of.
        auto LogEntries(std::uintptr_t module, const EntryTableReading& reading, std::int32_t markDepth) const -> void;

        // return: The entry the copies are made of, or -1 with the reason in the note of the status. By itself: the entry of the last model nearest to where
        // it was, else the one with the most matrices.
        auto ChooseSource(const std::vector<EntryCandidate>& candidates) -> std::int32_t;

        // Copies the entries of the group, their palettes and the place of their first matrix into the members.
        auto Capture(std::uintptr_t module, const std::vector<std::uint16_t>& group) -> void;

        // Lays the copies of the members out on the grid with the settings of the panel and gives each copy a palette of the cache of this frame (its own,
        // or the one its member shares).
        // return: Whether at least one copy has a palette.
        auto Layout(std::uintptr_t module) -> bool;

        // return: Whether the copies were laid out in this frame with the settings of the panel.
        auto IsLaidOut() const -> bool;

        // return: Whether a sphere of the radius at the point is not entirely outside the view of the camera (behind it, or past a side of the
        // projection, the off-center terms left out, which are 0 for a full screen view).
        static auto IsInView(const GameCamera& camera, const Vec3& point, float radius) -> bool;

        // Writes the palette of the member, moved by the offset, at the index of the cache.
        auto WritePalette(std::uintptr_t module, const GroupMember& member, std::uint32_t index, const Vec3& offset) const -> void;

        // return: Whether the copies were laid out from this group with the palettes of this frame and the settings of the panel.
        auto IsBuilt(std::uintptr_t module, const std::vector<std::uint16_t>& group) const -> bool;

        auto Inject(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags, const std::vector<EntryCandidate>& candidates) -> void;
    };
}