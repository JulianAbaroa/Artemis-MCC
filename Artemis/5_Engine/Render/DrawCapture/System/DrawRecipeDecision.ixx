export module Engine.Render.DrawCapture.System:RecipeDecision;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: Why a draw of the target cannot be in the recipe by what it binds: a geometry, hull or domain shader, an instanced draw that is not indexed, or no
    // palette in the vertex constant buffer 12. None when it can (a plain Draw included, P8).
    auto ExcludeRecipeDraw(const Engine::Render::DrawCapture::Type::DrawRecord& draw) -> Engine::Render::DrawCapture::Type::RecipeExclusion;

    // return: Whether a recipe that already holds this many draws keeps one more (k_RecipeMaxDraws).
    auto CanKeepRecipeDraw(std::size_t kept) -> bool;

    // return: Whether a recipe with this many bytes of own copies may add more (k_RecipeMaxCopyBytes).
    auto CanKeepRecipeBytes(std::uint64_t used, std::uint64_t added) -> bool;

    // Plans the recipe from the draws of the target of the capture (frame C minus B, with their Segment) and the analysis of the segments. A shape is emittable
    // when a segment of C with draws of the target has a pair in B (the hidden frame), up to k_RecipeMaxShapes. The class of each slot of a shape is the one of
    // the largest segment of that shape that has draws of the target. A draw in a segment of a shape that is not emittable is counted by shape, the others by
    // ExcludeRecipeDraw and the cap of draws.
    // param records: The draws of the target, in order. Their Segment is the index in the analysis.
    auto PlanRecipe(std::span<const Engine::Render::DrawCapture::Type::DrawRecord> records, const Engine::Render::DrawCapture::Type::SegmentAnalysis& analysis)
        -> Engine::Render::DrawCapture::Type::RecipePlan;

    // return: The slots of the shape that are taken live: the ones whose class is GLOBAL. A slot with no class (nothing bound it in the largest segment) is not live.
    auto MakeRecipeLive(const std::vector<Engine::Render::DrawCapture::Type::SlotClass>& classes) -> Engine::Render::DrawCapture::Type::RecipeLive;

    // return: How many slots are live.
    auto CountLiveSlots(const Engine::Render::DrawCapture::Type::RecipeLive& live) -> std::uint32_t;

    // return: Where a constant buffer slot of the recipe comes from: Live when the slot is live, Palette for the vertex slot k_PaletteSlot, Empty when nothing
    // was bound, Engine for a buffer never written in the capture, Copy for a whole write (hashed) and GpuCopy for a partial one.
    auto ChooseConstantSource(const Engine::Render::DrawCapture::Type::ConstantBufferBinding& binding, bool isLive, bool isPalette)
        -> Engine::Render::DrawCapture::Type::RecipeSource;

    // return: Whether a vertex buffer slot is copied into a buffer of ours: slots from k_RecipeFirstCopiedVertexSlot whose class in the shape is OBJECT.
    auto IsVertexBufferCopied(const Engine::Render::DrawCapture::Type::RecipeShape& shape, std::uint32_t slot) -> bool;

    // Decides what to do at the first draw of an epoch (the targets and viewport bound did not change since the last draw).
    // param shapes: The shapes of the recipe. current: The shape bound now. isNewEpoch: This draw is the first of its epoch. emittedMask: The shapes already
    // emitted in this frame (bit i is shape i).
    // return: Emit with the shape when it is a shape of the recipe that was not emitted in the frame. The other decisions say why not.
    auto DecideEmission(std::span<const Engine::Render::DrawCapture::Type::SegmentShape> shapes, const Engine::Render::DrawCapture::Type::SegmentShape& current,
        bool isNewEpoch, std::uint32_t emittedMask) -> Engine::Render::DrawCapture::Type::EmitChoice;

    // IN.1 C: whether a draw of the recipe may be drawn by instancing (the instancing is on), before its variant of the vertex shader is looked for.
    // param isOldPath: The panel sent this draw to the old path. isVertexShaderLive: The vertex shader slot of the shape is taken live, so the shader of the draw is not
    // the one bound and has no variant. kind: How the original draw was made: only DrawIndexed is repeated as one instanced call.
    // param paletteBytes: The palette of the draw: a whole number of float4 and at most k_InstanceConstants of them. hasBuffer: The buffer of the instances exists.
    // return: None when it may, or why it may not.
    auto DecideInstancing(bool isOldPath, bool isVertexShaderLive, Engine::Render::DrawCapture::Type::DrawKind kind, std::size_t paletteBytes, bool hasBuffer)
        -> Engine::Render::DrawCapture::Type::InstanceFallback;

    // return: How many ghosts go in the next instanced call of a draw whose palette takes stepFloat4s float4: as many as remaining, as many as the 4096 float4 of the
    // buffer allow. 0 when the palette does not fit even once.
    auto ChooseInstanceBatch(std::uint32_t stepFloat4s, std::uint32_t remaining) -> std::uint32_t;

    // return: The average of the frames of the emission, for the panel: emissions, draws, skipped draws, frames with no set, microseconds per frame and per draw.
    auto SummarizeRecipeFrames(const std::vector<Engine::Render::DrawCapture::Type::RecipeFrameCounts>& frames, Engine::Render::DrawCapture::Type::DrawRecipeStatus status)
        -> Engine::Render::DrawCapture::Type::DrawRecipeStatus;

    // return: Whether a recipe view reads the resource of a target or depth view the game has bound (the resource is not 0 and is one of outputs). D3D11 would unbind
    // the target at the bind of the view.
    auto CollidesWithOutput(std::uint64_t resource, std::span<const std::uint64_t> outputs) -> bool;

    // return: The names of the hooks of a mask of k_RecipeHook* bits, separated by commas.
    auto DescribeMissingHooks(std::uint32_t mask) -> std::string;

    auto DescribeRecipeExclusion(Engine::Render::DrawCapture::Type::RecipeExclusion exclusion) -> std::string_view;
    auto DescribeInstanceFallback(Engine::Render::DrawCapture::Type::InstanceFallback reason) -> std::string_view;
    auto DescribeRecipeState(Engine::Render::DrawCapture::Type::RecipeState state) -> std::string_view;
}