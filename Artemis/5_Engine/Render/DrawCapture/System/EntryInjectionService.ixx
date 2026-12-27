export module Engine.Render.DrawCapture.System:InjectionService;

import :GhostGpuMeter;
import :GhostLod;
import :GhostInstancing;

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Services.Settings.State;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import Blam.Layout.Pose.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoPalette;
}

export namespace Engine::Render::DrawCapture::System
{
    // RE-H1: the ghosts of the theater drawn as objects of the engine (A24 sec. 11 and 12). At the exit of every call of the pass list of objects 0x29A600 it
    // reads the counters of the render entry table, of the visible lists and of the palette cache, and lists the visible entries with the most matrices. While
    // the ghosts are drawn and the pass is one of their passes, it puts every object of every ghost of GhostFrameStore in fake tables of objects of the thread
    // context, has the engine build its render entry itself (0x24A588) once per frame and draws it with the model render 0x298EC0, as the pass list draws its
    // own entries. Each fake object is a copy of the datum of a real object of its render model (its template, taken once from a visible entry of the game, or
    // the datum of that model saved on disk) with the nodes of the ghost. The ghosts never enter the table of the engine, so they are not bound by its
    // capacity. Calls inside a batch drawn apart (between the marks 0x14ED10 and 0x14EF38) are skipped, and the ghost objects outside the view of the camera
    // the pass draws with (s_render_projection) are left out.
    // note: Render thread only for OnPassList (inside the pass list, after its original). ResolveFunctions and Stop run on the game thread while the hook
    // is not installed. The ghosts are drawn with defer 0, so their transparent parts are left out and nothing of theirs is read after the call.
    class EntryInjectionService
    {
    private:
        using Log = Common::Log::System::Log;

        using Vec3 = Common::Math::Type::Vec3;

        using Signature = Engine::Base::Memory::Type::Signature::Signature;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using ObjectHeader = Engine::Render::DrawCapture::Type::ObjectHeader;
        using SavedDatum = Engine::Render::DrawCapture::Type::SavedDatum;
        using WantedBiped = Engine::Render::DrawCapture::Type::WantedBiped;
        using DatumSource = Engine::Render::DrawCapture::Type::DatumSource;
        using GhostObject = Engine::Render::DrawCapture::Type::GhostObject;
        using ActorFrame = Engine::Render::DrawCapture::Type::ActorFrame;
        using ActorStatus = Engine::Render::DrawCapture::Type::ActorStatus;
        using ActorPlacement = Engine::Render::DrawCapture::Type::ActorPlacement;
        using ActorClipRequest = Engine::Render::DrawCapture::Type::ActorClipRequest;
        using PropTally = Engine::Render::DrawCapture::Type::PropTally;
        using PlacePropFunction = Engine::Render::DrawCapture::Type::PlacePropFunction;
        using GhostLook = Engine::Render::DrawCapture::Type::GhostLook;
        using GhostLookRequest = Engine::Render::DrawCapture::Type::GhostLookRequest;
        using GhostGpuTimings = Engine::Render::DrawCapture::Type::GhostGpuTimings;
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;

        using EntryCandidate = Engine::Render::DrawCapture::Type::EntryCandidate;
        using EntryInjectionStatus = Engine::Render::DrawCapture::Type::EntryInjectionStatus;
        using EntryInjectionTimings = Engine::Render::DrawCapture::Type::EntryInjectionTimings;
        using GhostDistances = Engine::Render::DrawCapture::Type::GhostDistances;
        using FarPartLimits = Engine::Render::DrawCapture::Type::FarPartLimits;
        using PreparedSlot = Engine::Render::DrawCapture::Type::PreparedSlot;
        using PreparedSlotKey = Engine::Render::DrawCapture::Type::PreparedSlotKey;
        using InstanceCell = Engine::Render::DrawCapture::Type::InstanceCell;
        using BlockColors = Engine::Render::DrawCapture::Type::BlockColors;
        using BlockColorFormat = Engine::Render::DrawCapture::Type::BlockColorFormat;
        using BlockColorReport = Engine::Render::DrawCapture::Type::BlockColorReport;
        using BlockOwner = Engine::Render::DrawCapture::Type::BlockOwner;
        using PreparedBlock = Engine::Render::DrawCapture::Type::PreparedBlock;
        using PosePart = Blam::Layout::Pose::Type::PosePart;
        using FakePalette = Engine::Render::DrawCapture::Type::FakePalette;
        using GhostFramePlan = Engine::Render::DrawCapture::Type::GhostFramePlan;
        using GhostLodLimits = Engine::Render::DrawCapture::Type::GhostLodLimits;
        using GhostPlanDifference = Engine::Render::DrawCapture::Type::GhostPlanDifference;
        using GhostPrepareReport = Engine::Render::DrawCapture::Type::GhostPrepareReport;
        using GhostPlanSlot = Engine::Render::DrawCapture::Type::GhostPlanSlot;
        using GhostSkinReport = Engine::Render::DrawCapture::Type::GhostSkinReport;
        using GhostSkinSource = Engine::Render::DrawCapture::Type::GhostSkinSource;
        using InstanceMember = Engine::Render::DrawCapture::Type::InstanceMember;
        using EntryTemplate = Engine::Render::DrawCapture::Type::EntryTemplate;
        using LooseObject = Engine::Render::DrawCapture::Type::LooseObject;
        using ReadMemoryFunction = Engine::Render::DrawCapture::Type::ReadMemoryFunction;
        using GhostFrame = Engine::Render::DrawCapture::Type::GhostFrame;
        using GhostPoseOptions = Engine::Render::DrawCapture::Type::GhostPoseOptions;
        using TargetSources = Engine::Render::DrawCapture::Type::TargetSources;
        using TheaterCounts = Engine::Render::DrawCapture::Type::TheaterCounts;
        using TheaterModel = Engine::Render::DrawCapture::Type::TheaterModel;
        using EntryTableReading = Engine::Render::DrawCapture::Type::EntryTableReading;
        using InjectionPass = Engine::Render::DrawCapture::Type::InjectionPass;
        using PassKind = Engine::Render::DrawCapture::Type::PassKind;
        using ModelDrawOptions = Engine::Render::DrawCapture::Type::ModelDrawOptions;
        using ResolveNameFunction = Engine::Render::DrawCapture::Type::ResolveNameFunction;
        using PlayClipFunction = Engine::Render::DrawCapture::Type::PlayClipFunction;
        using RenderModelFunction = Engine::Render::DrawCapture::Type::RenderModelFunction;

        using EntryInjectionStore = Engine::Render::DrawCapture::State::EntryInjectionStore;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;
        using GhostLookStore = Engine::Render::DrawCapture::State::GhostLookStore;
        using ActorFrameStore = Engine::Render::DrawCapture::State::ActorFrameStore;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using RenderStore = Engine::Render::State::RenderStore;

    public:
        EntryInjectionService(Log& log, AOBService& aobService, GameCameraService& gameCamera, EntryInjectionStore& store, GhostFrameStore& ghostFrameStore,
            GhostLookStore& lookStore, ActorFrameStore& actorStore, SettingsStore& settingsStore, const RenderStore& renderStore, TargetSources sources) :
            m_Log(log), m_AOBService(aobService), m_GameCamera(gameCamera), m_Store(store), m_GhostFrameStore(ghostFrameStore), m_LookStore(lookStore), m_ActorStore(actorStore), m_SettingsStore(settingsStore),
            m_RenderStore(renderStore), m_Sources(std::move(sources)) {}
        ~EntryInjectionService() = default;

        EntryInjectionService(const EntryInjectionService&) = delete;
        auto operator=(const EntryInjectionService&) -> EntryInjectionService& = delete;

        // Finds the model render by its RVA and logs its first bytes (its prologue is not pinned yet). Called when the engine is created, before the pass
        // list is hooked.
        // return: Whether it was found. Without it the counters still work and no ghost is drawn.
        auto ResolveFunctions() -> bool;

        // Stops drawing the ghosts and forgets the functions, the templates and the fake tables. Called when the engine is unhooked, after the pass list hook is removed.
        auto Stop() -> void;

        // Connects what gives the text of the string ids of the map, for the names of the nodes in the log of the skeleton.
        // param source: Called on the render thread. Without it the log has the numbers.
        // note: Set once, before the pass list is hooked.
        auto SetNodeNameSource(ResolveNameFunction source) -> void;

        // The player of the clips of the actors (AN.2b), called on the render thread for each actor, also one with a pose. Without it an actor with a clip stays at rest.
        // note: Set once, before the pass list is hooked.
        auto SetClipPlayer(PlayClipFunction play) -> void;

        // What knows where each prop of the Animator is (AN.3e), called on the render thread after the actors of the frame are posed. Without it no prop is drawn.
        // note: Set once, before the pass list is hooked.
        auto SetPropPlacer(PlacePropFunction place) -> void;

        // Marks the pass list as hooked or not, for the panel.
        auto SetHooked(bool isHooked) -> void;

        // Reads the counters and, while the ghosts are drawn and the pass is one of their passes, draws them.
        // param pass: The pass of the call (0xB depth, 0 albedo, 2 color, 3 shadow, ...).
        // param flags: The flags of the call, passed on to the model render.
        // param outer: The kind of the pass of the game around the call (the mark of the thread): the ghosts are only drawn in the world passes.
        // note: Never throws. Allocates only the list of candidates of a pass and the fake objects of a frame.
        auto OnPassList(std::uint32_t pass, std::uint32_t flags, PassKind outer) -> void;

        // return: The bytes at the address as hex separated by spaces, for the log.
        static auto FormatCodeBytes(std::uintptr_t address, std::size_t count) -> std::string;

        // return: The change colors of the datum copy of a fake object as hex bytes, for the log (empty when it has none).
        static auto FormatChangeColors(const std::vector<std::uint8_t>& copy) -> std::string;

        // return: The change colors the engine copies from the datum of an object to its block of render state: the second half of its change colors, packed. None for a datum
        // without them or with a block of them that does not fit.
        static auto PackChangeColors(std::span<const std::uint8_t> datum) -> BlockColors;

        // return: The bytes of a render state up to the end of its change colors, or an empty span when they are not all inside the pool.
        // param renderState: The pointer of an entry.
        static auto BoundRenderState(std::span<std::uint8_t> pool, std::uintptr_t renderState) -> std::span<std::uint8_t>;

        // return: The change colors of a render state, the four of them whatever the count, as the model render reads them.
        // param renderState: What BoundRenderState gives, not empty.
        static auto ReadBlockColors(std::span<const std::uint8_t> renderState) -> BlockColors;

        // return: Whether the object is drawn by itself and whole: a prop, or a loose object of a film. Two of a model can differ in their parts and materials, and
        // one can be larger than the sphere of a biped.
        static auto IsDrawnAlone(const GhostObject& object) -> bool;

        // return: An object of the table for each of the definitions, in the order they are found: the first that hangs from no other, else the first of all (the
        // turret of a vehicle always hangs from it).
        // param headers: The headers of the objects, k_ObjectHeaderBytes each.
        // param read: Reads the memory of the game.
        static auto FindLooseObjects(std::span<const std::uint8_t> headers, std::span<const std::uint32_t> definitions, const ReadMemoryFunction& read) -> std::vector<LooseObject>;

        // Writes which object the materials of a model ask while it is drawn: none while an object drawn alone is, so nothing is looked up in the table of the game,
        // and then the fake object of its slot again, which the engine had written there itself.
        // param renderState: What BoundRenderState gives, not empty.
        static auto WriteMaterialObject(std::span<std::uint8_t> renderState, std::uint32_t slot, bool isAlone) -> void;

        // Writes the change colors of a render state and their count, and nothing else of it.
        // param renderState: What BoundRenderState gives, not empty.
        static auto WriteBlockColors(std::span<std::uint8_t> renderState, const BlockColors& colors) -> void;

        // return: Whether the colors of an object are written to its block: only with the correction on, the format seen in a block the engine filled, and a block taken before
        // whose colors differ.
        static auto IsBlockCorrected(bool isCorrecting, BlockColorFormat format, bool isNew, const BlockColors& held, const BlockColors& own) -> bool;

        // Makes the engine sample the light of a fake object again as it moves: its physics is not at rest, it has no Havok component (the one of the copied object may be
        // another by now) and it has the velocity k_LightVelocity. The light baked for the place of the copied object is taken out too. In the preparation of an entry only the
        // light reads them, and the motion blur the velocity.
        // note: Nothing is written in a datum too short for them.
        static auto WriteLightMovement(std::span<std::uint8_t> datum) -> void;

        // return: Whether the light a slot has is the one of another object or of another place: the slot was prepared before, with another definition or farther than k_LightJump.
        static auto IsLightStale(const PreparedSlot& before, const PreparedSlotKey& now) -> bool;

        // Makes the engine sample the light of a block at once in the next preparation. Nothing else of the pool is written.
        // param block: The handle of the block, as the map from an object to its render state has it.
        static auto ForgetLight(std::span<std::uint8_t> pool, std::uint32_t elementSize, std::uint32_t block) -> void;

        // return: The cell of the group an object is drawn in: in a film one for each slot, so no object is drawn with the light of another, else the one of its place.
        // param objects: The objects of the frame.
        static auto CellOfSlot(bool isFilm, std::size_t objects, std::size_t slot, const Vec3& root, float cellSize) -> InstanceCell;

        // return: The measured team whose color this is, each channel within k_ChangeColorTolerance, or nullopt.
        static auto TeamOfColor(const std::array<float, 3>& color) -> std::optional<std::uint8_t>;

        // return: Whether an object is of another definition, team or look than the one the change colors of its block were taken from.
        static auto IsOtherOwner(const BlockOwner& owner, const BlockOwner& current) -> bool;

        // return: The pass among the passes of the ghosts, or nullopt for a pass they are never drawn in.
        static auto ToInjectionPass(std::uint32_t pass) -> std::optional<InjectionPass>;

        // return: Whether a call of the pass list inside that pass of the game draws the world: outside every marked pass (the depth, albedo and shadow passes of
        // the view) or inside its opaque color pass. Not the first person pass 0x26DA08 (it draws the arms with their own camera) nor the transparent pass.
        static auto IsWorldPass(PassKind outer) -> bool;

        // return: The options the pass list 0x29A960 builds for an entry with no fade, from the draw flags of the entry (+0x54), the flags of the pass and
        // the pass.
        static auto BuildOptions(std::uint8_t drawFlags, std::uint32_t flags, std::uint32_t pass) -> ModelDrawOptions;

        // Writes -1 over each u32 of a datum that is the handle of a live object: its index has a header in the table with that salt and a datum.
        // param headers: The headers of the table of objects, k_ObjectHeaderBytes each from index 0.
        // return: The offsets in the datum that were written.
        static auto ClearObjectHandles(std::span<std::uint8_t> datum, std::span<const std::uint8_t> headers) -> std::vector<std::size_t>;

        // return: The bytes of the file of the saved datums (k_SavedDatumFile).
        static auto EncodeSavedDatums(std::span<const SavedDatum> saved) -> std::vector<std::uint8_t>;

        // return: The datums of the bytes of the file, or none when the magic or the version is not the one of k_SavedDatumFile or a datum goes past the end.
        static auto DecodeSavedDatums(std::span<const std::uint8_t> bytes) -> std::optional<std::vector<SavedDatum>>;

        // return: The datums of a file of them, none without the file, or nothing when it does not read (another version or cut).
        static auto ReadDatumFile(const std::filesystem::path& file) -> std::optional<std::vector<SavedDatum>>;

        // return: The nodes of the render model of each datum saved in the Artemis folder, the ones of the loose objects too. A file that does not read has none.
        // note: Any thread. It reads the disk: a user action, never every frame.
        static auto ReadSavedNodeCounts(const std::filesystem::path& storage) -> std::vector<std::uint32_t>;

        // return: The palette index of the shared slot for a palette index of a ghost object, taken out of the cache from the offset base: the slot plus the
        // offset of the palette past the base. k_NoPalette for k_NoPalette or a palette before the base.
        static auto RebasePalette(std::uint32_t index, std::uint32_t base, std::uint32_t slot) -> std::uint32_t;

        // return: The times of a window per frame: each sum over its count of frames (Frames is kept). All 0 for a window with no frame.
        static auto AverageTimings(const EntryInjectionTimings& sum) -> EntryInjectionTimings;

        // return: The distance of an object to the camera as the size it has on the screen sees it (GL1, DA0437): the distance times referenceFocal over m11,
        // so a zoom that doubles M11 halves it. 0 when m11 is not positive (no camera read), so nothing is far.
        static auto EffectiveDistance(float distance, float m11, float referenceFocal) -> float;

        // return: Whether an object of the part is drawn at the effective distance: always for Unknown (the biped, the ride, the flags), else when the
        // distance does not pass the limit of its part.
        static auto IsPartDrawn(PosePart part, float effectiveDistance, const FarPartLimits& limits) -> bool;

        // return: Whether a ghost is far (GL2, DA0438): its root (the one of its biped) is at an effective distance from the camera past the threshold. Never when the
        // M11 of the camera is not positive.
        static auto IsGhostFar(const std::array<float, 3>& root, const GameCamera& camera, float threshold) -> bool;

        // return: Whether a far ghost is prepared in the frame: its index plus the frame is even, so each frame prepares half of the far ghosts and not all of them
        // in the same frame.
        static auto IsGhostTurn(std::size_t ghostIndex, std::uint32_t frame) -> bool;

        // return: Whether the slot of an object may be drawn with the entry and the palette of the frame before (GL2, DA0438): halving is on, the ghost is far and it is not its turn, the slot was prepared in the frame right before (never two frames in a row without preparing) and for the same
        // definition and team, with its root less than k_ReuseMaxMove from the root of that preparation.
        // param key: The key of the object that is now in the slot.
        // param kept: What the slot was last prepared for.
        static auto CanReuseSlot(const PreparedSlotKey& key, const PreparedSlot& kept, std::uint32_t frame, bool isHalving, bool isFar,
            bool isTurn) -> bool;

        // return: The nearest, the median (the upper one of an even count) and the farthest of the distances, and their count. All zero when empty.
        static auto SummarizeDistances(std::vector<float> distances) -> GhostDistances;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        GameCameraService& m_GameCamera;
        EntryInjectionStore& m_Store;
        GhostFrameStore& m_GhostFrameStore;
        GhostLookStore& m_LookStore;
        ActorFrameStore& m_ActorStore;
        SettingsStore& m_SettingsStore;
        const RenderStore& m_RenderStore;
        TargetSources m_Sources;
        ResolveNameFunction m_ResolveNodeName{};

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

        // The outer depth of the marks of the entry table (the lowest seen).
        std::optional<std::int32_t> m_OuterMarkDepth{};

        // When the frame in progress started, the sums of the window of times in progress, when it started, and the averages of the last window.
        std::optional<std::chrono::steady_clock::time_point> m_FrameStart{};
        EntryInjectionTimings m_TimingSum{};
        std::optional<std::chrono::steady_clock::time_point> m_TimingWindowStart{};
        EntryInjectionTimings m_Averages{};

        // The GPU of the ghosts while their times are logged (GR0 R0), and the settings of the ghosts last written to the log.
        GhostGpuMeter m_GpuMeter{};
        std::string m_LoggedSettings{};

        // The simplified meshes the far ghost objects are drawn with (GR0, own LOD).
        GhostLod m_GhostLod{};

        // The groups of ghost objects drawn as one (R2a) and the objects of the group being drawn.
        GhostInstancing m_GhostInstancing{};
        std::vector<InstanceMember> m_InstanceMembers{};

        // The list of the frame (GR3 B0): the first pass of a frame that draws ghosts decides the camera, the visible objects, their level, their groups and the order
        // of the groups, and every pass of the frame draws that list.
        GhostFramePlan m_FramePlan{};
        std::optional<GameCamera> m_PlanCamera{};
        std::optional<GameCamera> m_PlanLodCamera{};


        // GR6 A: what the checks of the palettes built from the nodes found in this window, by definition.
        std::map<std::uint32_t, GhostSkinReport> m_SkinReports{};

        // The theater: the templates (by pointer, the models point at them), what each definition of a ghost object resolved to, the last frame of ghosts, what
        // it was counted from and what the count found.
        std::vector<std::unique_ptr<EntryTemplate>> m_Templates{};
        std::unordered_map<std::uint32_t, TheaterModel> m_TheaterModels{};
        // What the last look at the table of objects found (CaptureLooseTemplates) and its frame.
        std::vector<LooseObject> m_LooseObjects{};
        std::optional<std::uint32_t> m_LooseLookFrame{};
        // GR0 R3: the frame is shared with the store, not copied (an empty one until the first arrives).
        std::shared_ptr<const GhostFrame> m_GhostFrame{ std::make_shared<const GhostFrame>() };
        // The frame of the source that is drawn (m_GhostFrame is a posed copy of it while an actor has a pose).
        std::shared_ptr<const GhostFrame> m_SourceGhostFrame{ std::make_shared<const GhostFrame>() };
        // AN.1: the last frame of the theater and the last one of the actors, the ghosts made of the actors with the actor of each one, and the version of the
        // frame they were made of. m_SourceGhostFrame is one of the two, or m_HiddenGhosts (none) while the ghosts of the theater are hidden.
        std::shared_ptr<const GhostFrame> m_TheaterFrame{ m_SourceGhostFrame };
        std::shared_ptr<const ActorFrame> m_ActorFrame{ std::make_shared<const ActorFrame>() };
        std::shared_ptr<const GhostFrame> m_ActorGhosts{ m_SourceGhostFrame };
        std::shared_ptr<const GhostFrame> m_HiddenGhosts{};
        std::vector<ActorPlacement> m_PlacedActors{};
        // AN.2b: the player of the clips, and what it is told: the match, the frame of the poses and when the last one was.
        PlayClipFunction m_PlayClip{};
        // AN.3e: what places the props, and the frames each definition was drawn in as one.
        PlacePropFunction m_PlaceProp{};
        std::unordered_map<std::uint32_t, PropTally> m_PropTallies{};
        std::uint32_t m_ClipMatch{ 0 };
        std::uint64_t m_ClipFrame{ 0 };
        std::optional<std::chrono::steady_clock::time_point> m_LastClipTime{};
        ActorStatus m_ActorStatus{};
        std::uint64_t m_BuiltActorVersion{ 0 };
        // The frame of the game the datums of the actors were last looked for, and which drawings were on at the last pass: turning one off forgets a fault.
        std::uint32_t m_ActorCheckFrame{ 0 };
        bool m_IsTheaterDrawing{ false };
        bool m_IsActorDrawing{ false };
        // What the poses of the actors did, and the frame of the game an animated pose was last made for with the start of its time.
        std::string m_PoseNote{};
        std::uint32_t m_PosedFrame{ 0 };
        std::optional<std::chrono::steady_clock::time_point> m_PoseClockStart{};
        std::uint64_t m_BuiltGhostVersion{ 0 };
        std::size_t m_BuiltTemplates{ 0 };
        TheaterCounts m_TheaterCounts{};

        // return: The address of the function at the rva, or 0 with an ERROR.
        auto FindFunction(const char* name, const Signature& prologue, std::uint32_t rva) -> std::uintptr_t;

        auto ReadTables(std::uintptr_t module) const -> EntryTableReading;

        // Publishes the status of the frame that ended and starts the one of the frame number.
        auto StartFrame(std::uint32_t frame) -> void;

        // Adds the times of the frame that ended to the window, and when the window is over, averages it for the panel and the log.
        auto AddTimings(std::chrono::steady_clock::time_point now) -> void;

        // Writes the times of the last window to the log: the settings of the ghosts when they changed since the last time, the CPU line and the GPU line.
        // note: Everything a measurement needs is in these lines, so nothing has to be noted by hand (GR0 R0). Tools/read_timings.py reads them.
        auto LogTimings() -> void;

        // Writes the draws of the ghosts drawn with each level of the own LOD since the last window, and one line per mesh made since then (its triangles and
        // the ones of each level, or why it was not simplified).
        auto LogGhostLod() -> void;

        // Writes what the instanced ghosts did since the last window (groups, instanced draws, draws drawn alone and why) and one line per definition checked.
        auto LogGhostInstancing() -> void;

        // Writes one line per definition checked in this window: its matrices that matched a node, the errors of the palette rebuilt from the nodes against the one
        // of the engine and whether its layout is valid.
        auto LogGhostSkins() -> void;

        // return: What the layout of a definition says of its ambiguous matrices, as " (...)" for the line of the log, or empty.
        static auto FormatAmbiguity(const GhostSkinReport& report) -> std::string;

        // Arms the palette layout of each definition from the first object of a group of the frame that the engine prepared, and refines the ones whose matrices
        // equal several nodes with each new pose (at most k_SkinArmsPerFrame objects of a definition in a frame). With the timings logged it also compares the
        // palette rebuilt from the nodes with the one the engine made (at most k_SkinChecksPerDefinition objects of a definition in a window).
        auto ArmSkins() -> void;

        // Writes, per definition, what became of its objects in the preparation of the frames of the window, and clears it.
        auto LogGhostPrepare() -> void;

        // Writes what the blocks of render state of the ghosts held in the window (BlockColorReport), and clears it.
        auto LogBlockColors() -> void;

        // Writes what the list of the frame decided before the engine preparation would change with the camera read after it, once per window.
        auto LogPlanDifference() -> void;


        // return: The settings of the ghosts that change their times, as one line of text.
        auto FormatSettings() const -> std::string;

        // return: Whether the call runs on the thread of Present, the one that owns the immediate context the GPU meter uses.
        auto IsRenderThread() const -> bool;


        // return: The visible entries with a palette among the used ones, the most matrices first (all of them, the panel keeps k_MaxEntryCandidates).
        auto ScanCandidates(std::uintptr_t module, std::uint16_t used) const -> std::vector<EntryCandidate>;

        // GR9a: writes the vertex format dump (the parts the instanced ghosts read) to a text file of the captures folder and says where in the log.
        auto WriteVertexDump() -> void;

        // Writes every used entry to the log (index, model, regions, visible, flags, palettes, place), for the RE of what a spartan is made of.
        auto LogEntries(std::uintptr_t module, const EntryTableReading& reading, std::int32_t markDepth) const -> void;

        // return: The distance in wu from the point to the position of the camera.
        static auto DistanceToCamera(const std::array<float, 3>& point, const GameCamera& camera) -> float;

        // return: Whether the ghost object is left out of the frame for being far (GL1): its root is farther from the camera than the limit of its part.
        static auto IsFarPartDropped(const GhostObject& object, const GameCamera& camera, const FarPartLimits& limits) -> bool;

        // return: Whether a sphere of the radius at the point is not entirely outside the view of the camera (behind it, or past a side of the
        // projection, the off-center terms left out, which are 0 for a full screen view).
        static auto IsInView(const GameCamera& camera, const Vec3& point, float radius) -> bool;

        // Counts the ghosts, takes the templates they need and draws them as objects of the engine.
        auto Inject(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags, const std::vector<EntryCandidate>& candidates) -> void;

        // Forgets the templates and what the definitions resolved to.
        auto ResetTheater() -> void;

        // return: What the definition of a ghost object resolved to, resolved now the first time: definition -> model (hlmt) -> render model (mode) and the
        // layout of the mode, its template when there is one (Ready).
        auto ResolveTheaterModel(std::uint32_t definition) -> TheaterModel&;

        // Takes a template of each visible entry whose model a ghost needs and has none yet: the datum of its object, when it copies.
        auto CaptureTemplates(std::uintptr_t module, const std::vector<EntryCandidate>& candidates) -> void;

        // Takes a template for the models of the loose objects of a film that have no datum, from the table of objects of the game, seen or not. Every
        // k_LooseLookFrames frames, and nothing without such a model.
        auto CaptureLooseTemplates() -> void;

        // Takes a template of the model of the biped the store asks for from its own datum, k_LooseLookFrames frames after it was asked for, so a biped that has just
        // been made is whole. A model that has one is left as it is.
        auto CaptureWantedBiped() -> void;

        // Keeps a template, gives it to the models that wait for one and saves its datum.
        auto AddTemplate(std::unique_ptr<EntryTemplate> entryTemplate) -> void;

        // Takes the newest frame of ghosts and, when it or the templates changed, counts its objects: the ones with no render model, the ones with no template
        // and the models still without one.
        auto CountGhosts() -> void;

        // POSE.1: a copy of the ghosts of the actors with the pose or the clip of each one (m_PlacedActors) written into its nodes, and the skeleton of the first one written to
        // the log when asked. The rig of each definition is found once.
        // return: The posed copy, which keeps the version of the source.
        // param seconds: The time of an animated pose.
        // param step: The seconds since the last call, for the clips.
        auto PoseActors(double seconds, double step, bool isLoggingSkeleton) -> std::shared_ptr<const GhostFrame>;

        // AN.3e: puts each prop where it is now, or leaves it without nodes with the reason in the status of the actors.
        // param posed: The ghosts of the actors, then the ones of the props in the order of the last frame.
        // param actors: The actors that are drawn, already posed.
        auto PlaceProps(GhostFrame& posed, std::span<const ActorClipRequest> actors) -> void;

        // Makes the ghosts of the last frame of actors: each one stands in the rest pose of its model, at its place.
        // note: The definition of an actor is the one its look was copied from when that is the same model in this map, else the last one the local player
        // had as a Spartan. The props come after the actors, without nodes until PlaceProps.
        auto BuildActorGhosts() -> void;

        // The ghosts as objects of the engine (Diseno A24): every object of every ghost put in fake tables of objects so the engine builds its render entry
        // itself (0x24A588) once per frame, then drawn with the model render. Faults of the engine inside the call are caught and stop the ghosts until they
        // are turned off and on again.
        auto CopyDatum(std::uint32_t handle, ObjectHeader& header, bool& isCleaned) const -> std::vector<std::uint8_t>;
        auto BuildFakeTables(std::uintptr_t context) -> bool;
        auto BuildFakeObject(std::uint32_t slot, const GhostObject& ghost) -> bool;
        auto PrepareFakeObjects(std::uintptr_t module) -> void;

        // GR6 B: the list of the frame, decided before the engine prepares anything. Every object that is eligible (isEligible, by slot) is listed as having a palette
        // and an entry, which SettleFrame corrects once it is known.
        // return: The objects the camera does not see.
        auto DecideSlots(const std::optional<GameCamera>& viewCamera, const std::optional<GameCamera>& lodCamera, const GhostLodLimits& limits, float cellSize,
            std::span<const std::uint8_t> isEligible, std::vector<GhostPlanSlot>& out) const -> std::uint32_t;
        auto PlanFrame(const std::optional<GameCamera>& camera, std::span<const std::uint8_t> isEligible) -> void;

        // Builds the palette of every object of the groups that are prepared from nodes (all but the first object of each) from its nodes, in threads when there are
        // many. A group whose first object has no entry or a palette that does not fit the layout is prepared by the engine whole: its objects are given back in
        // demoted.
        // GR9b G: with the build on the GPU on (and ready), a member whose palette can be built there is only noted (m_SkinSources) and its palette is left without bytes.
        auto BuildNodePalettes(std::vector<std::uint32_t>& demoted) -> void;

        // GR9b G: builds on the CPU the palette of an object noted to be built on the GPU when something needs its bytes (it is drawn on its own, or a draw builds its rows on
        // the CPU). Nothing for another object or one built already.
        auto EnsureSkinnedPalette(std::uint32_t slot) -> void;

        // Takes what became of each object (entry, palette, built from nodes) to the list of the frame and compares the decision with the camera read now (once per
        // window with the timings logged).
        auto SettleFrame(std::span<const std::uint8_t> isEligible) -> void;

        // Keeps the kind of object of each slot of the frame, and counts, with the timings logged, the slots with a block that pass to another kind. Without the timings logged
        // the report of the window is emptied, so the next one starts clean.
        auto CountSlotChanges(std::span<const GhostObject* const> objects) -> void;

        // Compares the change colors of the block of each object the engine built in this frame with the ones of its datum, and writes them to the block when they differ and the
        // correction is on. Called after SettleFrame, before anything is drawn.
        // note: The new blocks say whether the format is the expected one, and nothing is written until they do. The old ones are only read with the correction on or the
        // timings logged. The blocks are memory of the ghosts, which the engine reads only inside the calls made on this thread (the preparation and the model render).
        auto SettleBlockColors(std::span<const PreparedBlock> prepared) -> void;

        auto DrawFakeObjects(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags) -> void;
        auto ResetFakeObject() -> void;

        // The ghosts share one slot of the palette cache. TakePalette copies what the entry preparation of the slot reserved
        // in the cache since the offset before and gives it back to the cache, and keeps the copy of an earlier frame when the engine reused it. ReservePalette
        // reserves bytes of the cache for the frame as 0x25093C does, leaving k_PaletteHeadroom to the engine.
        // return: Whether the palettes of the entry are kept, and the index of the reserved bytes or k_NoPalette.
        auto TakePalette(std::uintptr_t module, std::uint32_t slot, std::int32_t before, const std::uint8_t* entry) -> bool;
        auto ReservePalette(std::uintptr_t module, std::uint32_t bytes) const -> std::uint32_t;

        // The datums kept on disk (k_SavedDatumFile), by mode tag. They are read once, the first time a ghost is built as an object. Each new datum copy of a
        // template is added and the file written again. A ghost whose model has no template takes the saved datum of its mode when the counts of the layout match.
        // The ones of the loose objects of a film are apart, by definition (k_LooseDatumFile), so a film never takes the place of
        // the ones a training is drawn with. A ghost of a training takes one of them only when its mode has none.
        auto LoadSavedDatums() -> void;
        auto SaveDatum(const EntryTemplate& entryTemplate) -> void;
        // Writes the files that changed, once for all the datums of a look.
        auto WriteSavedDatums() -> void;
        // Writes one file whole, or leaves the one there was.
        auto WriteDatumFile(std::string_view name, const std::unordered_map<std::uint32_t, SavedDatum>& datums) -> bool;
        // The engine faulted with a loose object: its definition is not drawn again in this match, and the datums of it are forgotten, so another one is taken the next
        // (but for a body, whose datums the players share).
        auto BlockLoose(const GhostObject& object) -> void;
        // return: Whether the engine faulted with a loose object of that definition. The biped of a player is never blocked: it takes another datum.
        auto IsBlocked(const GhostObject& object) const -> bool;
        // param held: Keeps the look while the source is used.
        // note: A prop never uses a saved one, and a loose object only one of its own definition. They are kept by the number of a tag, which is another model in another map, and only the many nodes of a biped tell.
        auto FindDatum(const GhostObject& object, std::shared_ptr<const GhostLook>& held) const -> DatumSource;
        // return: The datum made for a loose object of a film of a definition with no other (MakePlainDatum): a grenade or a shot, which nobody throws in the match of the
        // theater, or the remains of a vehicle. None when its model or its appearance did not read, or while there is no object to take the common fields from.
        // note: It stays for the match, is not saved, and the one of a real object takes its place when there is one.
        auto FindPlain(const GhostObject& object) -> DatumSource;
        // The engine faulted with a datum of FindPlain: its definition waits for a real one.
        auto DropPlain(const GhostObject& object) -> void;

        // AN.1, the looks with a name (k_LookFolder): read once, at the first frame. The request of the panel is taken at the start of a frame, ghosts or not, and
        // the biped is found by its handle, so it works in first person too, when the game draws no entry of it.
        // note: It only reads the memory of the game. A file cut or of another version is left out with a WARNING.
        auto LoadLooks() -> void;
        auto SettleLooks() -> void;

        // return: What the panel says of the request.
        auto SaveLook(const GhostLookRequest& request) -> std::string;

        std::atomic<std::uintptr_t> m_PrepareEntry{ 0 };
        const std::uint32_t* m_TlsIndex{ nullptr };
        std::vector<std::uint8_t> m_FakeHeaderArray{};
        std::vector<std::uint8_t> m_FakeHeaders{};
        std::vector<std::uint32_t> m_FakeHeaderBits{};
        std::vector<std::uint8_t> m_FakePoolArray{};
        std::vector<std::uint8_t> m_FakePool{};
        std::vector<std::uint32_t> m_FakePoolBits{};
        std::vector<std::uint32_t> m_FakePoolMap{};
        // By slot, the object the change colors of its block were taken from, the last object that was in it, and whether its block had the colors of another one when it was last prepared.
        std::vector<BlockOwner> m_BlockOwners{};
        // Whether the light of the block of each slot is the one of another object or place, until ForgetLight, and the ones forgotten in this frame.
        std::vector<std::uint8_t> m_IsLightStale{};
        std::uint32_t m_LightResets{ 0 };
        std::vector<BlockOwner> m_SlotKinds{};
        std::vector<std::uint8_t> m_IsWrongColor{};
        BlockColorFormat m_BlockColorFormat{ BlockColorFormat::Unknown };
        BlockColorReport m_ColorReport{};
        std::vector<std::vector<std::uint8_t>> m_FakeDatums{};
        std::vector<FakePalette> m_FakePalettes{};
        // The index of the slot of the palette cache the ghosts of the frame share.
        std::uint32_t m_SharedPalette{ k_NoPalette };
        std::vector<std::uint8_t> m_FakeEntries{};
        // The entries of the frame before (swapped with m_FakeEntries each frame), what each slot was last prepared for, and for each object of the frame
        // whether its ghost is far and its turn (GL2).
        std::vector<std::uint8_t> m_PreviousEntries{};
        std::vector<PreparedSlot> m_PreparedSlots{};
        std::vector<std::uint8_t> m_SlotHalfRate{};
        std::vector<Vec3> m_FakeRoots{};
        // The definition and the team of the object of each slot, for the groups of the instanced ghosts.
        std::vector<std::uint32_t> m_FakeTags{};
        // The ghost object of each slot, for the checks of the palettes and the palettes built from nodes, and the frame it points into: held until the
        // objects are prepared again, so a newer frame taken by a later pass of the same frame does not give the old one back to the store while it is read.
        std::vector<const GhostObject*> m_FakeObjects{};
        std::shared_ptr<const GhostFrame> m_FakeObjectFrame{};
        std::vector<std::uint8_t> m_FakeTeams{};
        std::vector<std::uint32_t> m_FakeLooks{};
        // GR6 B: the objects whose palette was built from their nodes in this frame (they have no entry), and the work of building them.
        std::vector<std::uint8_t> m_NodeBuilt{};
        // GR9b G: by slot, the objects of the frame whose palette is built from their nodes on the GPU (no layout for the others).
        std::vector<GhostSkinSource> m_SkinSources{};
        // GR6 B fix: the objects the engine prepared in this frame and kept a palette of (a refused, hidden or waiting one keeps the palette of an earlier frame).
        std::vector<std::uint8_t> m_IsKept{};
        // GR6 B fix 2: the objects the engine saw as not visible in this frame.
        std::vector<std::uint8_t> m_IsHidden{};
        std::map<std::uint32_t, GhostPrepareReport> m_PrepareReports{};
        // The decision of the list compared with a later camera, summed in the window (see LogPlanDifference).
        GhostPlanDifference m_PlanDifference{};
        bool m_IsPlanCompared{ false };

        std::uint32_t m_FakeEntryFrame{ 0 };
        bool m_IsFakeObjectFaulted{ false };
        bool m_IsFakeObjectLogged{ false };
        std::unordered_map<std::uint32_t, SavedDatum> m_SavedDatums{};
        // By definition, the ones of the loose objects.
        std::unordered_map<std::uint32_t, SavedDatum> m_LooseDatums{};
        // By definition, the ones made (FindPlain), none when it cannot be made or the engine faulted with it. And the objects of the frame that have one.
        std::unordered_map<std::uint32_t, std::optional<SavedDatum>> m_PlainDatums{};
        std::vector<std::uint8_t> m_IsPlain{};
        bool m_IsSavedDatumsLoaded{ false };
        bool m_IsSavedChanged{ false };
        bool m_IsLooseChanged{ false };
        std::set<std::uint32_t> m_BlockedLoose{};
        bool m_IsLooksLoaded{ false };
        // The looks a ghost asked for that were not there, said once each.
        std::set<std::uint32_t> m_MissingLooks{};
        std::uint32_t m_SavedDatumUses{ 0 };
        std::uint32_t m_PlainDatumUses{ 0 };
        // The biped asked for, since which frame it waits, and whether its model has a template.
        WantedBiped m_Wanted{};
        std::uint32_t m_WantedFrame{ 0 };
        bool m_IsWantedReady{ false };
    };
}