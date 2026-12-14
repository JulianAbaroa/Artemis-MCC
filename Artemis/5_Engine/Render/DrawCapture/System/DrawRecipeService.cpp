module;

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :RecipeService;
import :RecipeDecision;
import :RecipeObjects;
import :CloneDecision;
import :PaletteMap;
import :Reader;
import :TargetSet;
import :TheaterGhosts;

import Common.Engine.Type;
import Common.Time.System;
import Common.Math.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Time::System::LocalNow;

    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Render::DrawCapture::Type::CloneCalls;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::EmitChoice;
    using Engine::Render::DrawCapture::Type::EmitDecision;
    using Engine::Render::DrawCapture::Type::EmissionSaved;
    using Engine::Render::DrawCapture::Type::GhostPlacement;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::InstanceVariant;
    using Engine::Render::DrawCapture::Type::WorldClothShader;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::PlainDrawNote;
    using Engine::Render::DrawCapture::Type::Recipe;
    using Engine::Render::DrawCapture::Type::RecipeAddition;
    using Engine::Render::DrawCapture::Type::RecipeCapture;
    using Engine::Render::DrawCapture::Type::RecipeDraw;
    using Engine::Render::DrawCapture::Type::RecipeExclusion;
    using Engine::Render::DrawCapture::Type::RecipeFrameCounts;
    using Engine::Render::DrawCapture::Type::RecipeShapeData;
    using Engine::Render::DrawCapture::Type::MakeDrawSwitchKey;
    using Engine::Render::DrawCapture::Type::RecipeDrawStatus;
    using Engine::Render::DrawCapture::Type::RecipeShapeStatus;
    using Engine::Render::DrawCapture::Type::RecipeState;
    using Engine::Render::DrawCapture::Type::SegmentShape;
    using Engine::Render::DrawCapture::Type::ShaderDump;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetShape;
    using Engine::Render::DrawCapture::Type::ViewportBinding;

    using Engine::Render::DrawCapture::Type::k_CloneWindowFrames;
    using Engine::Render::DrawCapture::Type::k_InstanceBufferBytes;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBytes;
    using Engine::Render::DrawCapture::Type::k_MaxTeamConstantBytes;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxBookShapes;
    using Engine::Render::DrawCapture::Type::k_TargetSlots;
    using Engine::Render::DrawCapture::Type::k_TeamColorSlot;

    // Folder inside the Artemis folder of LOCALAPPDATA and prefix of the file name of the dump of the shaders (the folder of the draw capture).
    constexpr std::string_view k_ShaderDumpFolder{ "Captures" };
    constexpr std::string_view k_ShaderDumpPrefix{ "IN1_" };
    constexpr std::size_t k_Float4Bytes{ 16 };

    auto Now() -> std::int64_t
    {
        LARGE_INTEGER ticks{};
        QueryPerformanceCounter(&ticks);
        return ticks.QuadPart;
    }

    // return: Ticks of the performance counter per second.
    auto Frequency() -> double
    {
        static const double s_Frequency{ [] {
            LARGE_INTEGER frequency{};
            QueryPerformanceFrequency(&frequency);
            return static_cast<double>(frequency.QuadPart);
        }() };
        return s_Frequency;
    }

    // Saves what the emission binds when it is made and puts it back when the scope ends, also when the emission fails half way.
    class EmissionScope
    {
    public:
        EmissionScope(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1) : m_Context(context), m_Context1(context1),
            m_Saved(Engine::Render::DrawCapture::System::SaveEmissionState(context, context1)) {}

        ~EmissionScope()
        {
            Engine::Render::DrawCapture::System::RestoreEmissionState(m_Context, m_Context1, m_Saved);
        }

        EmissionScope(const EmissionScope&) = delete;
        auto operator=(const EmissionScope&) -> EmissionScope& = delete;

    private:
        ID3D11DeviceContext* m_Context{ nullptr };
        ID3D11DeviceContext1* m_Context1{ nullptr };
        EmissionSaved m_Saved{};
    };

    // return: The object of the set a draw of the recipe belongs to, by handle, or null when it is not in the set or has no skins.
    auto FindOwner(const std::vector<SetObject>& objects, std::size_t count, std::uint32_t handle) -> const SetObject*
    {
        for (std::size_t i{ 0 }; i < count && i < objects.size(); ++i)
        {
            if (objects[i].Handle == handle && objects[i].IsSkinned && objects[i].Mode != nullptr) return &objects[i];
        }

        return nullptr;
    }

    auto ToShapeStatus(const RecipeShapeData& data, std::uint32_t emissions, std::uint32_t index, const Engine::Render::DrawCapture::Type::RecipeSwitches& switches,
        const Engine::Render::DrawCapture::State::ShaderBytecodeStore& shaders) -> RecipeShapeStatus
    {
        RecipeShapeStatus status{ .Pass = data.Shape.Pass, .IsEnabled = !switches.ShapesOff.contains(index), .Draws = static_cast<std::uint32_t>(data.Draws.size()),
            .LiveSlots = data.LiveSlots, .CopiedSlots = data.CopiedSlots, .Emissions = emissions };
        for (std::size_t i{ 0 }; i < data.Draws.size(); ++i)
        {
            const RecipeDraw& draw{ data.Draws[i] };
            status.List.push_back(RecipeDrawStatus{ .VertexShader = reinterpret_cast<std::uint64_t>(draw.VertexShader.Get()),
                .PixelShader = reinterpret_cast<std::uint64_t>(draw.PixelShader.Get()), .Blend = reinterpret_cast<std::uint64_t>(draw.Blend.Get()), .Count = draw.Arguments.Count,
                .IsEnabled = !switches.DrawsOff.contains(MakeDrawSwitchKey(index, static_cast<std::uint32_t>(i))), .HasBytecode = shaders.Contains(draw.VertexShader.Get()),
                .IsOldPath = switches.OldPath.contains(MakeDrawSwitchKey(index, static_cast<std::uint32_t>(i))) });
        }

        for (const TargetShape& target : data.Shape.Targets)
        {
            if (target.Format == 0) continue;

            status.TargetFormat = target.Format;
            status.Width = target.Width;
            status.Height = target.Height;
            break;
        }

        status.DepthFormat = data.Shape.Depth.Format;
        if (status.Width == 0)
        {
            status.Width = data.Shape.Depth.Width;
            status.Height = data.Shape.Depth.Height;
        }

        return status;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto DrawRecipeService::IsOwnCall(ID3D11DeviceContext* context) const -> bool
    {
        if (m_IsStopped.load(std::memory_order_acquire) || m_DrawCaptureStore.IsOverlay()) return false;
        return context == m_RenderStore.GetContext() && GetCurrentThreadId() == m_RenderStore.GetPresentThread();
    }

    auto DrawRecipeService::OnSetRenderTargets(ID3D11DeviceContext* context, UINT numViews, ID3D11RenderTargetView* const* renderTargetViews,
        ID3D11DepthStencilView* depthStencilView) noexcept -> void
    {
        if (!this->IsOwnCall(context)) return;

        // note: "Keep" is only for the version with unordered access views: the targets stay, nothing changed for the draws.
        if (numViews == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) return;

        for (std::size_t i{ 0 }; i < k_TargetSlots; ++i)
        {
            m_BoundViews[i] = renderTargetViews != nullptr && i < numViews ? renderTargetViews[i] : nullptr;
            m_Bound.Targets[i] = reinterpret_cast<std::uint64_t>(m_BoundViews[i].Get());
        }

        m_BoundDepth = depthStencilView;
        m_Bound.Depth = reinterpret_cast<std::uint64_t>(m_BoundDepth.Get());
        ++m_Bound.Epoch;
    }

    auto DrawRecipeService::OnSetViewports(ID3D11DeviceContext* context, UINT numViewports, const D3D11_VIEWPORT* viewports) noexcept -> void
    {
        if (!this->IsOwnCall(context)) return;

        m_Bound.ViewportCount = numViewports;
        m_Bound.Viewport = numViewports > 0 && viewports != nullptr ? ViewportBinding{ .X = viewports[0].TopLeftX, .Y = viewports[0].TopLeftY, .Width = viewports[0].Width,
            .Height = viewports[0].Height, .MinDepth = viewports[0].MinDepth, .MaxDepth = viewports[0].MaxDepth } : ViewportBinding{};
        ++m_Bound.Epoch;
    }

    auto DrawRecipeService::ReadBoundShape() -> SegmentShape
    {
        SegmentShape shape{ .Viewport = m_Bound.Viewport, .Pass = m_DrawCaptureStore.GetPass() };
        for (std::size_t i{ 0 }; i < k_TargetSlots; ++i)
        {
            const std::uint64_t key{ m_Bound.Targets[i] };
            if (key == 0) continue;

            auto found{ m_TargetShapes.find(key) };
            if (found == m_TargetShapes.end()) found = m_TargetShapes.emplace(key, ReadTargetShape(reinterpret_cast<ID3D11RenderTargetView*>(key))).first;
            shape.Targets[i] = found->second;
        }

        if (m_Bound.Depth != 0)
        {
            auto found{ m_DepthShapes.find(m_Bound.Depth) };
            if (found == m_DepthShapes.end()) found = m_DepthShapes.emplace(m_Bound.Depth, ReadDepthShape(reinterpret_cast<ID3D11DepthStencilView*>(m_Bound.Depth))).first;
            shape.Depth = found->second;
        }

        return shape;
    }

    auto DrawRecipeService::ReadBoundState(ID3D11DeviceContext* context) -> void
    {
        this->DropBoundViews();

        ID3D11RenderTargetView* targets[k_TargetSlots]{};
        context->OMGetRenderTargets(static_cast<UINT>(k_TargetSlots), targets, m_BoundDepth.GetAddressOf());
        for (std::size_t i{ 0 }; i < k_TargetSlots; ++i)
        {
            m_BoundViews[i].Attach(targets[i]);
            m_Bound.Targets[i] = reinterpret_cast<std::uint64_t>(targets[i]);
        }

        m_Bound.Depth = reinterpret_cast<std::uint64_t>(m_BoundDepth.Get());

        UINT count{ 1 };
        D3D11_VIEWPORT viewport{};
        context->RSGetViewports(&count, &viewport);
        m_Bound.ViewportCount = count;
        if (count > 0)
        {
            m_Bound.Viewport = ViewportBinding{ .X = viewport.TopLeftX, .Y = viewport.TopLeftY, .Width = viewport.Width, .Height = viewport.Height,
                .MinDepth = viewport.MinDepth, .MaxDepth = viewport.MaxDepth };
        }

        m_Bound.Epoch = 1;
    }

    auto DrawRecipeService::OnBeforeDraw(ID3D11DeviceContext* context, const CloneCalls& calls) noexcept -> void
    {
        if (!this->IsOwnCall(context) || m_State != RecipeState::Emitting) return;

        try
        {
            // A new epoch also starts when the pass mark changes with the same targets: the anchor of a shape is its first draw of that pass.
            const std::int32_t pass{ m_DrawCaptureStore.GetPass() };
            if (m_Bound.Epoch == m_SeenEpoch && pass == m_SeenPass) return;
            m_SeenEpoch = m_Bound.Epoch;
            m_SeenPass = pass;

            const SegmentShape current{ this->ReadBoundShape() };
            const EmitChoice choice{ DecideEmission(m_ShapeList, current, true, m_EmittedMask) };
            if (choice.Decision != EmitDecision::Emit) return;

            // P6: a recipe with an added object (a flag) can hold the same segment twice: each one is emitted here, in order.
            for (const std::size_t shape : FindShapesToEmit(m_ShapeList, current, m_EmittedMask))
            {
                if (shape < 32) m_EmittedMask |= 1u << shape;
                this->Emit(context, calls, shape);
            }
        }
        catch (...)
        {
            this->Fail("Emitting a recipe failed.");
        }
    }

    auto DrawRecipeService::ReadTargetLate() -> void
    {
        if (m_IsLateDone) return;
        m_IsLateDone = true;

        if (!m_Recipe || !m_Sources.ReadContext || !m_Sources.ReadMatricesIn) return;

        // The set of Present is put aside: the late read fills the set again and, if it gets nothing, the set of Present comes back.
        StashTargetSet(m_Set);

        const RenderContextView context{ m_Sources.ReadContext() };
        if (context.IsRead) RefreshTargetSet(m_Set, m_Sources, m_Recipe->Target, &context);
        if (m_Set.Count == 0) RestoreTargetSet(m_Set);
    }

    auto DrawRecipeService::Emit(ID3D11DeviceContext* context, const CloneCalls& calls, std::size_t shape) -> void
    {
        if (!m_Recipe || shape >= m_Recipe->Shapes.size()) return;

        const RecipeShapeData& data{ m_Recipe->Shapes[shape] };
        if (m_Switches.ShapesOff.contains(static_cast<std::uint32_t>(shape))) return;
        if (calls.Map == nullptr || calls.Unmap == nullptr || calls.DrawIndexed == nullptr || calls.DrawIndexedInstanced == nullptr || m_PaletteBuffer == nullptr)
        {
            this->Fail("The recipe has no buffer or no original method to call.");
            return;
        }

        const std::int64_t start{ Now() };

        // P6: the ghosts of the theater do not need the target, only the owners kept in the recipe and a frame with ghosts.
        if (m_IsTheater)
        {
            if (m_GhostFrame.Ghosts.empty())
            {
                m_Counts.SkippedDraws += static_cast<std::uint32_t>(data.Draws.size());
                return;
            }
        }
        else
        {
            this->ReadTargetLate();
            if (m_Set.Count == 0)
            {
                ++m_Counts.NoSet;
                m_Counts.SkippedDraws += static_cast<std::uint32_t>(data.Draws.size());
                return;
            }
        }

        ++m_Counts.Emissions;
        ++m_ShapeEmissions[shape];

        const std::uint32_t wanted{ m_IsTheater ? static_cast<std::uint32_t>(m_GhostFrame.Ghosts.size()) : ClampCloneCount(m_DrawRecipeStore.GetCount()) };
        const Vec3 step{ m_DrawRecipeStore.GetOffset() };
        const GhostPlacement placement{ m_DrawRecipeStore.GetPlacement() };
        m_Counts.Ghosts = wanted;
        if (m_IsTheater) m_Counts.TheaterGhosts = wanted;

        // The views of the recipe that read a target the game has bound are bound as null: D3D11 would unbind the target, and the restore does not touch the output.
        const std::vector<std::uint64_t> outputs{ ReadOutputResources(context) };
        bool isFailed{ false };
        const bool isInstanced{ m_DrawRecipeStore.IsInstanced() };

        // The buffer of the instances is made the first time the instancing is on: when it cannot be made the draws go the old way (NoBuffer).
        if (isInstanced && m_InstanceBuffer == nullptr && !m_IsInstanceBufferFailed)
        {
            ID3D11Device* device{ m_RenderStore.GetDevice() };
            const D3D11_BUFFER_DESC desc{ .ByteWidth = k_InstanceBufferBytes, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE };
            if (device == nullptr || FAILED(device->CreateBuffer(&desc, nullptr, m_InstanceBuffer.GetAddressOf())))
            {
                m_IsInstanceBufferFailed = true;
                m_Log.Message("[DrawRecipeService] ERROR: The buffer of the instances could not be created: the ghosts are drawn one by one.");
            }
        }

        // P6, team color: the buffer the recolored pixel cb0 of a ghost goes in, made the first time the theater draws. Without it every ghost keeps the color of
        // the target.
        if (m_IsTheater && m_TeamBuffer == nullptr && !m_IsTeamBufferFailed)
        {
            ID3D11Device* device{ m_RenderStore.GetDevice() };
            const D3D11_BUFFER_DESC desc{ .ByteWidth = static_cast<UINT>(k_MaxTeamConstantBytes), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE };
            if (device == nullptr || FAILED(device->CreateBuffer(&desc, nullptr, m_TeamBuffer.GetAddressOf())))
            {
                m_IsTeamBufferFailed = true;
                m_Log.Message("[DrawRecipeService] ERROR: The buffer of the team colors could not be created: the ghosts keep the color of the target.");
            }
        }

        {
            EmissionScope scope{ context, m_Context1.Get() };

            // The ghosts are drawn with no predication and with no geometry, hull or domain shader, as the recipe has none.
            context->SetPredication(nullptr, FALSE);
            context->GSSetShader(nullptr, nullptr, 0);
            context->HSSetShader(nullptr, nullptr, 0);
            context->DSSetShader(nullptr, nullptr, 0);

            // The GPU timing of the emission is taken with the predication off and before the state is put back.
            m_GpuTimer.BeginEmission(context);

            std::uint32_t drawIndex{ 0 };
            for (const RecipeDraw& draw : data.Draws)
            {
                const std::uint64_t switchKey{ MakeDrawSwitchKey(static_cast<std::uint32_t>(shape), drawIndex++) };
                if (m_Switches.DrawsOff.contains(switchKey)) continue;

                // The model of the object the draw belongs to: the live one of the set, or for the theater the copy kept in the recipe.
                const SetObject* owner{ nullptr };
                std::optional<std::size_t> theaterOwner{};
                const PaletteList* list{ nullptr };
                if (m_IsTheater)
                {
                    theaterOwner = FindRecipeOwner(m_Recipe->Owners, draw.ObjectHandle);
                    if (theaterOwner.has_value() && draw.List >= 0 && static_cast<std::size_t>(draw.List) < m_Recipe->Owners[*theaterOwner].Mode.Lists.size())
                    {
                        list = &m_Recipe->Owners[*theaterOwner].Mode.Lists[static_cast<std::size_t>(draw.List)];
                    }
                }
                else
                {
                    owner = FindOwner(m_Set.Objects, m_Set.Count, draw.ObjectHandle);
                    if (owner != nullptr && draw.List >= 0 && static_cast<std::size_t>(draw.List) < owner->Mode->Lists.size())
                    {
                        list = &owner->Mode->Lists[static_cast<std::size_t>(draw.List)];
                    }
                }

                if (list == nullptr)
                {
                    if (draw.Arguments.Kind == DrawKind::Draw && !m_IsPlainListLogged)
                    {
                        m_IsPlainListLogged = true;
                        m_Log.Message("[DrawRecipeService] WARNING: A plain draw of the recipe (list {}) has no list of nodes in its owner ({}): it is not drawn.", draw.List,
                            theaterOwner.has_value() || owner != nullptr ? "owner found" : "no owner");
                    }

                    ++m_Counts.SkippedDraws;
                    continue;
                }

                std::uint32_t allowed{ CountAllowedClones(m_Counts.Draws, wanted) };

                // P6: only the ghosts that have an object of the definition of the draw are drawn (a ghost without the weapon of the recipe has no weapon).
                if (m_IsTheater)
                {
                    // note: In the order by team, so the ghosts of one team are next to each other and a batch of instances has one color.
                    m_GhostList.clear();
                    for (const std::uint32_t ghost : m_GhostOrder)
                    {
                        if (FindGhostSkins(m_GhostSkins, ghost, *theaterOwner) != nullptr) m_GhostList.push_back(ghost);
                    }

                    m_Counts.TheaterMissing += wanted - static_cast<std::uint32_t>(m_GhostList.size());
                    allowed = (std::min)(allowed, static_cast<std::uint32_t>(m_GhostList.size()));
                }

                if (allowed == 0 || draw.Palette.empty() || draw.Palette.size() > m_Scratch.size())
                {
                    ++m_Counts.SkippedDraws;
                    continue;
                }

                // P8 (2026-12-13): a cloth whose vertices are in world space is drawn with our cloth shader, which moves them by the palette from the flag at
                // capture to the flag of each ghost. Without it (logged once per shader) it is drawn as captured, where the flag was.
                ID3D11VertexShader* worldShader{ nullptr };
                if (draw.WorldPlace.has_value())
                {
                    const WorldClothShader world{ m_WorldCloth.Get(m_RenderStore.GetDevice(), m_ShaderBytecodeStore, draw.VertexShader.Get()) };
                    worldShader = world.Shader;
                    if (world.IsNew)
                    {
                        if (worldShader != nullptr) m_Log.Message("[DrawRecipeService] INFO: The cloth of {} vertices is drawn with our cloth shader, moved with the flag of each ghost.", draw.Arguments.Count);
                        else m_Log.Message("[DrawRecipeService] WARNING: The cloth of {} vertices stays where it was captured: {}.", draw.Arguments.Count, world.Detail);
                    }
                }

                const SkinMatrix* attachment{ worldShader != nullptr ? &*draw.WorldPlace : (draw.Attachment.has_value() ? &*draw.Attachment : nullptr) };

                // The palette of the ghost number ghost (from 0) of this draw, written in the scratch: a copy of the target moved by the offset, or the recorded
                // pose of a ghost of the theater where it was.
                const auto buildPalette{ [&](std::uint32_t ghost) -> bool
                {
                    const std::span<std::byte> output{ m_Scratch.data(), draw.Palette.size() };
                    bool isBuilt{ false };
                    if (theaterOwner.has_value())
                    {
                        const std::vector<SkinMatrix>* skins{ FindGhostSkins(m_GhostSkins, m_GhostList[ghost], *theaterOwner) };
                        isBuilt = skins != nullptr && BuildMirrorPalette(*skins, *list, Vec3{}, std::span<const std::byte>{ draw.Palette }, output);
                    }
                    else isBuilt = BuildMirrorPalette(owner->Skins, *list, GhostOffset(step, ghost + 1, wanted, placement), std::span<const std::byte>{ draw.Palette }, output);

                    // P8 (flag cloth): a part pinned to node 0 takes the skin of node 0 times its own place.
                    return isBuilt && (attachment == nullptr || AttachPalette(output, *attachment));
                } };

                m_Counts.SrvHazards += BindRecipeDraw(context, m_Context1.Get(), draw, data.Live, outputs);
                if (worldShader != nullptr) context->VSSetShader(worldShader, nullptr, 0);
                const auto& arguments{ draw.Arguments };

                // P6, team color: before the ghost number ghost (from 0) of this draw, its pixel cb0 is a copy in the color of its team when that is not the
                // color of the target, else the one of the recipe. The buffer is written again only when the team changes.
                const bool isTeamDraw{ m_IsTheater && draw.TeamSlots != 0 && m_TeamBuffer != nullptr && draw.TeamConstants.size() <= k_MaxTeamConstantBytes };
                std::uint8_t boundTeam{ k_NoTeam };
                const auto bindTeam{ [&](std::uint32_t ghost, std::uint32_t count) -> bool
                {
                    const std::uint8_t team{ FindGhostTeam(m_GhostSkins, m_GhostList[ghost], *theaterOwner) };
                    if (!NeedsTeamColor(draw.TeamSlots, draw.TeamOfConstants, team))
                    {
                        if (boundTeam != k_NoTeam) context->PSSetConstantBuffers(k_TeamColorSlot, 1, draw.PixelConstants[k_TeamColorSlot].GetAddressOf());
                        boundTeam = k_NoTeam;
                        return true;
                    }

                    if (team != boundTeam)
                    {
                        D3D11_MAPPED_SUBRESOURCE mapped{};
                        if (FAILED(calls.Map(context, m_TeamBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == nullptr) return false;

                        const bool isPatched{ PatchTeamColor(std::span<const std::byte>{ draw.TeamConstants }, draw.TeamSlots, team,
                            std::span<std::byte>{ static_cast<std::byte*>(mapped.pData), k_MaxTeamConstantBytes }) };
                        calls.Unmap(context, m_TeamBuffer.Get(), 0);
                        if (!isPatched) return false;

                        ID3D11Buffer* teamBuffer{ m_TeamBuffer.Get() };
                        context->PSSetConstantBuffers(k_TeamColorSlot, 1, &teamBuffer);
                        boundTeam = team;
                    }

                    m_Counts.TeamColored += count;
                    return true;
                } };

                // IN.1 C: with the instancing on, the draw goes by batches of ghosts when its variant of the vertex shader exists. Whatever is missing sends the draw
                // to the old path (a call per ghost) and is counted by reason. Nothing here is fatal.
                const std::uint32_t paletteStep{ static_cast<std::uint32_t>(draw.Palette.size() / k_Float4Bytes) };
                ID3D11VertexShader* variantShader{ nullptr };
                if (isInstanced)
                {
                    InstanceFallback reason{ DecideInstancing(m_Switches.OldPath.contains(switchKey), data.Live.IsVertexShader, arguments.Kind, draw.Palette.size(), m_InstanceBuffer != nullptr) };
                    if (reason == InstanceFallback::None)
                    {
                        const InstanceVariant variant{ m_Variants.Get(m_RenderStore.GetDevice(), m_ShaderBytecodeStore, draw.VertexShader.Get(), paletteStep) };
                        reason = variant.Reason;
                        variantShader = variant.Shader;
                        if (variant.IsNew && reason != InstanceFallback::None)
                        {
                            const auto shader{ reinterpret_cast<std::uintptr_t>(draw.VertexShader.Get()) };
                            if (reason == InstanceFallback::DeviceRefused)
                            {
                                m_Log.Message("[DrawRecipeService] ERROR: Vertex shader {:#x} with a palette of {} float4 has no instanced variant ({}). Its draws go one ghost at a time.",
                                    shader, paletteStep, variant.Detail);
                            }
                            else
                            {
                                m_Log.Message("[DrawRecipeService] WARNING: Vertex shader {:#x} with a palette of {} float4 has no instanced variant ({}). Its draws go one ghost at a time.",
                                    shader, paletteStep, variant.Detail);
                            }
                        }
                    }

                    if (reason != InstanceFallback::None) ++m_Counts.Fallbacks[static_cast<std::size_t>(reason)];
                }

                if (variantShader != nullptr)
                {
                    std::uint32_t done{ 0 };
                    while (done < allowed && !isFailed)
                    {
                        std::uint32_t batch{ ChooseInstanceBatch(paletteStep, allowed - done) };
                        if (isTeamDraw)
                        {
                            const std::size_t run{ CountTeamRun(m_GhostSkins, *theaterOwner, std::span<const std::uint32_t>{ m_GhostList }.first(allowed), done) };
                            batch = (std::min)(batch, static_cast<std::uint32_t>(run));
                        }

                        D3D11_MAPPED_SUBRESOURCE mapped{};
                        if (batch == 0 || (isTeamDraw && !bindTeam(done, batch)) ||
                            FAILED(calls.Map(context, m_InstanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == nullptr)
                        {
                            isFailed = true;
                            break;
                        }

                        bool isBuilt{ true };
                        for (std::uint32_t slot{ 0 }; slot < batch && isBuilt; ++slot)
                        {
                            isBuilt = buildPalette(done + slot);
                            if (isBuilt) std::memcpy(static_cast<std::byte*>(mapped.pData) + static_cast<std::size_t>(slot) * draw.Palette.size(), m_Scratch.data(), draw.Palette.size());
                        }

                        calls.Unmap(context, m_InstanceBuffer.Get(), 0);
                        if (!isBuilt)
                        {
                            isFailed = true;
                            break;
                        }

                        ID3D11Buffer* instances{ m_InstanceBuffer.Get() };
                        context->VSSetShader(variantShader, nullptr, 0);
                        context->VSSetConstantBuffers(k_PaletteSlot, 1, &instances);
                        calls.DrawIndexedInstanced(context, arguments.Count, batch, arguments.Start, arguments.BaseVertex, 0);
                        ++m_Counts.DrawCalls;
                        ++m_Counts.InstancedBatches;
                        m_Counts.InstancedGhostDraws += batch;
                        m_Counts.Draws += batch;
                        done += batch;
                    }

                    // The next draw expects its own shader (the variant is only for the batches): put it back.
                    context->VSSetShader(draw.VertexShader.Get(), nullptr, 0);
                }
                else
                {
                    for (std::uint32_t index{ 0 }; index < allowed; ++index)
                    {
                        D3D11_MAPPED_SUBRESOURCE mapped{};
                        if ((isTeamDraw && !bindTeam(index, 1)) || !buildPalette(index) ||
                            FAILED(calls.Map(context, m_PaletteBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == nullptr)
                        {
                            isFailed = true;
                            break;
                        }

                        std::memcpy(mapped.pData, m_Scratch.data(), draw.Palette.size());
                        calls.Unmap(context, m_PaletteBuffer.Get(), 0);

                        ID3D11Buffer* palette{ m_PaletteBuffer.Get() };
                        context->VSSetConstantBuffers(k_PaletteSlot, 1, &palette);

                        if (arguments.Kind == DrawKind::DrawIndexed) calls.DrawIndexed(context, arguments.Count, arguments.Start, arguments.BaseVertex);
                        else if (arguments.Kind == DrawKind::Draw)
                        {
                            // P8: without the original Draw (its hook not installed) the cloth is left out and the rest is drawn.
                            if (calls.Draw != nullptr) calls.Draw(context, arguments.Count, arguments.Start);
                            if (!m_IsPlainEmissionLogged)
                            {
                                m_IsPlainEmissionLogged = true;
                                m_Log.Message("[DrawRecipeService] INFO: First emission of a plain draw: {} vertices from {} in shape {}, {} ghosts, original Draw {}, attached {}.",
                                    arguments.Count, arguments.Start, shape, allowed, calls.Draw != nullptr ? "found" : "MISSING", draw.Attachment.has_value());
                            }
                        }
                        else calls.DrawIndexedInstanced(context, arguments.Count, arguments.InstanceCount, arguments.Start, arguments.BaseVertex, arguments.StartInstance);
                        ++m_Counts.Draws;
                        ++m_Counts.DrawCalls;
                        ++m_Counts.OldPathGhostDraws;
                    }
                }

                // The next draw expects its own vertex shader: put the one of the cloth back.
                if (worldShader != nullptr) context->VSSetShader(draw.VertexShader.Get(), nullptr, 0);

                // The next draw of the shape binds its own cb0, but the recipe one goes back anyway so nothing of a ghost stays bound.
                if (boundTeam != k_NoTeam) context->PSSetConstantBuffers(k_TeamColorSlot, 1, draw.PixelConstants[k_TeamColorSlot].GetAddressOf());
                if (isFailed) break;
            }

            m_GpuTimer.EndEmission(context);
        }

        m_EmitTicks += Now() - start;
        if (isFailed) this->Fail("Building or mapping the palette of a ghost failed.");
    }

    auto DrawRecipeService::WriteShaderDump() -> void
    {
        ShaderDump dump{ m_Recipe ? CollectRecipeShaders(*m_Recipe) : ShaderDump{} };
        if (!m_Recipe) dump.Note = "there is no recipe: press Capture recipe first";
        dump.Counts = m_ShaderBytecodeStore.GetCounts();

        const ShaderCompiler compiler{};
        dump.IsCompilerLoaded = compiler.IsLoaded();
        for (auto& entry : dump.Entries)
        {
            if (entry.Shader == 0) continue;

            const std::optional<std::vector<std::byte>> bytecode{ m_ShaderBytecodeStore.Find(reinterpret_cast<const void*>(entry.Shader)) };
            if (!bytecode) continue;

            DescribeShaderBytecode(entry, *bytecode);
            entry.Text = compiler.Describe(*bytecode);
        }

        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            m_Log.Message("[DrawRecipeService] ERROR: There is no Artemis folder in LOCALAPPDATA, the shader dump is not written.");
            return;
        }

        const std::filesystem::path folder{ std::filesystem::path(storage) / k_ShaderDumpFolder };
        std::error_code error{};
        std::filesystem::create_directories(folder, error);

        const std::filesystem::path file{ folder / std::format("{}{:%Y%m%d_%H%M%S}.txt", k_ShaderDumpPrefix, LocalNow()) };
        std::ofstream stream{ file, std::ios::binary | std::ios::trunc };
        const std::string text{ FormatShaderDump(dump) };
        if (!error && stream && stream.write(text.data(), static_cast<std::streamsize>(text.size())))
        {
            m_ShaderDumpPath = file.string();
            m_Log.Message("[DrawRecipeService] INFO: Shader dump of {} vertex shaders of the recipe. File: {}.", dump.Entries.size(), m_ShaderDumpPath);
        }
        else
        {
            m_Log.Message("[DrawRecipeService] ERROR: The shader dump file {} could not be written.", file.string());
        }
    }

    auto DrawRecipeService::BuildRecipe(RecipeCapture&& capture) -> void
    {
        ID3D11Device* device{ m_RenderStore.GetDevice() };
        if (device == nullptr)
        {
            m_Log.Message("[DrawRecipeService] ERROR: There is no device to make the recipe with.");
            return;
        }

        // P6: an object to add (a flag, a weapon, a vehicle) needs a recipe to add it to.
        const bool isAddition{ capture.IsAddition };
        if (isAddition && !m_Recipe.has_value())
        {
            m_Note = "nothing to add the object to: capture the recipe of a bot first";
            m_Log.Message("[DrawRecipeService] WARNING: An object to add was captured with no recipe to add it to.");
            return;
        }

        // The target is still, so the set read now is the one the palettes of the capture were written from.
        RefreshTargetSet(m_Set, m_Sources, capture.Target, nullptr);

        Recipe made{ MaterializeRecipe(device, m_Set, std::move(capture)) };
        made.Owners = MakeRecipeOwners(std::span<const SetObject>{ m_Set.Objects.data(), (std::min)(m_Set.Count, m_Set.Objects.size()) });

        // P8: what became of each plain Draw of the capture (the flag cloth), one line each, so a test tells where the cloth is lost.
        for (const PlainDrawNote& note : made.PlainDraws)
        {
            if (note.Exclusion != RecipeExclusion::None)
            {
                const std::string_view reason{ DescribeRecipeExclusion(note.Exclusion) };
                m_Log.Message("[DrawRecipeService] INFO: Plain draw of {} vertices from {} (pass {}) left out: {}.", note.Count, note.Start, note.Pass, reason);
                continue;
            }

            m_Log.Message("[DrawRecipeService] INFO: Plain draw of {} vertices from {} (pass {}) kept in shape {}: attached {} ({:.3f} wu from node 0), vertex slots copied "
                "at capture {:#x}, live vertex buffers {:#x}, live input layout {}, live vertex shader {}, live pixel shader {}, world space {}.", note.Count, note.Start, note.Pass,
                note.Shape, note.IsAttached, note.Distance, note.StreamedVertexSlots, note.LiveVertexBuffers, note.IsLayoutLive, note.IsVertexShaderLive, note.IsPixelShaderLive,
                note.IsWorldPlaced);
        }
        m_IsPlainEmissionLogged = false;
        m_IsPlainListLogged = false;

        if (isAddition)
        {
            this->AddObjectToRecipe(std::move(made));
            return;
        }

        // A recipe with no draw (the target is not drawn: the player looked at in first person) is refused and the one we had is kept.
        std::size_t total{ 0 };
        for (const RecipeShapeData& data : made.Shapes) total += data.Draws.size();
        if (total == 0)
        {
            m_Note = "empty recipe: target not drawn (first person?), the previous recipe is kept";
            m_Log.Message("[DrawRecipeService] WARNING: The recipe has no draws ({} shapes, {} objects in the set): the target was not drawn. {}.", made.Shapes.size(), m_Set.Count,
                m_Recipe.has_value() ? "The previous recipe is kept" : "There is no recipe");
            return;
        }

        m_Note.clear();
        m_Recipe = std::move(made);
        m_Variants.Clear();
        m_WorldCloth.Clear();
        m_DrawRecipeStore.ClearSwitches();
        m_ShapeList.clear();
        for (const RecipeShapeData& data : m_Recipe->Shapes) m_ShapeList.push_back(data.Shape);

        m_ShapeEmissions.assign(m_ShapeList.size(), 0);
        m_Window.clear();
        m_WindowNext = 0;

        std::size_t draws{ 0 };
        for (const RecipeShapeData& data : m_Recipe->Shapes) draws += data.Draws.size();

        // The skins of the theater were made for the owners of the recipe that goes: the next frame makes them again.
        m_GhostVersion = 0;
        m_GhostSkins = {};

        m_Log.Message("[DrawRecipeService] INFO: Recipe made: {} shapes, {} draws, {} bytes of copies, {} objects in the set, {} owners.", m_Recipe->Shapes.size(), draws,
            m_Recipe->CopyBytes, m_Set.Count, m_Recipe->Owners.size());
    }

    auto DrawRecipeService::AddObjectToRecipe(Recipe&& made) -> void
    {
        std::size_t total{ 0 };
        for (const RecipeShapeData& data : made.Shapes) total += data.Draws.size();
        if (total == 0)
        {
            m_Note = "the object added was not drawn (out of view?): nothing was added";
            m_Log.Message("[DrawRecipeService] WARNING: The capture of the object to add has no draws ({} shapes, {} objects in the set): nothing was added to the recipe.",
                made.Shapes.size(), m_Set.Count);
            return;
        }

        // note: The shapes there are keep their indices, so the switches of the panel and the emissions counted still name the same shapes.
        const RecipeAddition added{ Engine::Render::DrawCapture::System::AddToRecipe(*m_Recipe, std::move(made)) };
        if (added.IsFull)
        {
            m_Note = std::format("the recipe is full ({} shapes): the object was not added", m_Recipe->Shapes.size());
            m_Log.Message("[DrawRecipeService] WARNING: The object to add does not fit in the recipe ({} shapes, at most {}): nothing was added.", m_Recipe->Shapes.size(),
                k_RecipeMaxBookShapes);
            return;
        }

        m_Note.clear();
        m_ShapeList.clear();
        for (const RecipeShapeData& data : m_Recipe->Shapes) m_ShapeList.push_back(data.Shape);

        m_ShapeEmissions.resize(m_ShapeList.size(), 0);

        // The owners changed: the next frame makes the skins of the theater again.
        m_GhostVersion = 0;
        m_GhostSkins = {};

        m_Log.Message("[DrawRecipeService] INFO: Object added to the recipe: {} draws, {} new classes, {} classes it had already, now {} shapes and {} owners.", added.Draws,
            added.Owners, added.KnownOwners, m_Recipe->Shapes.size(), m_Recipe->Owners.size());
    }

    auto DrawRecipeService::RefreshGhosts() -> void
    {
        m_IsTheater = m_GhostFrameStore.IsActive() && m_Recipe.has_value();
        if (!m_IsTheater)
        {
            if (m_GhostVersion != 0) this->DropGhosts();
            return;
        }

        // RE-H1: the render entries draw the ghosts. The recipe stays in the theater with no ghost, so it draws neither the ghosts nor its copies.
        if (m_GhostFrameStore.IsDrawnByEntries())
        {
            if (m_GhostVersion != 0 || !m_GhostFrame.Ghosts.empty()) this->DropGhosts();
            m_IsTheater = true;
            return;
        }

        if (!m_GhostFrameStore.CopyIfNewer(m_GhostVersion, m_GhostFrame)) return;

        m_GhostVersion = m_GhostFrame.Version;
        BuildGhostSkins(m_GhostFrame.Ghosts, m_Recipe->Owners, m_GhostSkins);
        OrderGhostsByTeam(m_GhostFrame.Ghosts, m_GhostOrder);
    }

    auto DrawRecipeService::DropGhosts() -> void
    {
        m_IsTheater = false;
        m_GhostFrame = {};
        m_GhostVersion = 0;
        m_GhostSkins = {};
        m_GhostList.clear();
        m_GhostOrder.clear();
    }

    auto DrawRecipeService::UpdateHide() -> void
    {
        const bool isWanted{ m_State == RecipeState::Emitting && m_DrawRecipeStore.IsHideTarget() && m_Recipe.has_value() };
        if (isWanted && !m_IsHideAsked)
        {
            m_HideHandle.store(m_Recipe->Target);
            m_PuppetRequestStore.SetHideRequest(ObjectHide{ .Handle = m_Recipe->Target, .IsHidden = true });
            m_IsHideAsked = true;
        }
        else if (!isWanted && m_IsHideAsked)
        {
            this->ReleaseOwnHide();
        }
    }

    auto DrawRecipeService::ReleaseOwnHide() -> void
    {
        if (!m_IsHideAsked.exchange(false)) return;

        // note: A hide that is not the one this service asked for (the capture's, or another handle) stays.
        ObjectHide request{ m_PuppetRequestStore.GetHideRequest() };
        if (!request.IsHidden || request.Handle != m_HideHandle.load()) return;

        request.IsHidden = false;
        m_PuppetRequestStore.SetHideRequest(request);
    }

    auto DrawRecipeService::DropBoundViews() -> void
    {
        for (auto& view : m_BoundViews) view.Reset();
        m_BoundDepth.Reset();
        m_Bound = BoundTargets{};
    }

    auto DrawRecipeService::DropRecipe() -> void
    {
        m_Recipe.reset();
        m_ShapeList.clear();
        m_ShapeEmissions.clear();
        m_TargetShapes.clear();
        m_DepthShapes.clear();
        m_Variants.Clear();
        m_WorldCloth.Clear();
        m_GpuTimer.Release();
        this->DropBoundViews();
        this->DropGhosts();
    }

    auto DrawRecipeService::CloseFrame() -> void
    {
        m_Counts.Microseconds = static_cast<double>(m_EmitTicks) * 1.0e6 / Frequency();

        if (m_Window.size() < k_CloneWindowFrames)
        {
            m_Window.push_back(m_Counts);
        }
        else
        {
            m_Window[m_WindowNext] = m_Counts;
            m_WindowNext = (m_WindowNext + 1) % k_CloneWindowFrames;
        }

        m_Counts = RecipeFrameCounts{};
        m_EmitTicks = 0;
    }

    auto DrawRecipeService::Publish() -> void
    {
        DrawRecipeStatus status{ .State = m_State, .HasRecipe = m_Recipe.has_value() };
        if (m_Recipe)
        {
            status.CopyBytes = m_Recipe->CopyBytes;
            status.Excluded = m_Recipe->Excluded;
            status.Owners = static_cast<std::uint32_t>(m_Recipe->Owners.size());
            for (const auto& owner : m_Recipe->Owners) status.OwnersWithoutTag += owner.DefinitionTag == 0 ? 1u : 0u;
            status.OwnerTags = ListOwnerTags(m_Recipe->Owners);
            for (const auto& shape : m_Recipe->Shapes)
            {
                for (const auto& draw : shape.Draws) status.TeamColorDraws += draw.TeamSlots != 0 ? 1u : 0u;
            }

            for (const auto& excluded : m_Recipe->OutOfShape) status.OutOfShapeDraws += excluded.Draws;

            for (std::size_t i{ 0 }; i < m_Recipe->Shapes.size(); ++i)
            {
                status.Shapes.push_back(ToShapeStatus(m_Recipe->Shapes[i], i < m_ShapeEmissions.size() ? m_ShapeEmissions[i] : 0, static_cast<std::uint32_t>(i), m_Switches,
                    m_ShaderBytecodeStore));
                status.Draws += status.Shapes.back().Draws;
                for (const auto& item : status.Shapes.back().List) status.DrawsWithBytecode += item.HasBytecode ? 1u : 0u;
            }
        }

        status = SummarizeRecipeFrames(m_Window, std::move(status));
        status.Gpu = m_GpuTimer.GetStatus(status.GhostsPerFrame);
        status.Shaders = m_ShaderBytecodeStore.GetCounts();
        status.ShaderDumpPath = m_ShaderDumpPath;
        status.IsInstanced = m_DrawRecipeStore.IsInstanced();
        status.VariantsMade = m_Variants.GetMade();
        status.VariantsRefused = m_Variants.GetRefused();
        status.Note = m_Note;
        status.IsTargetHidden = m_IsHideAsked.load();
        status.MissingHooks = m_DrawRecipeStore.GetMissingHooks();
        status.IsTheater = m_IsTheater;
        m_DrawRecipeStore.PublishStatus(status);
    }

    auto DrawRecipeService::Fail(std::string_view what) noexcept -> void
    {
        const bool isFirst{ m_State != RecipeState::Failed };
        m_State = RecipeState::Failed;
        m_IsFailed = true;
        m_DrawRecipeStore.SetEmitting(false);

        if (!isFirst) return;
        try
        {
            m_Log.Message("[DrawRecipeService] ERROR: {} The emission is turned off.", what);
        }
        catch (...)
        {
        }
    }

    auto DrawRecipeService::Reset() -> void
    {
        m_DrawRecipeStore.PublishStatus(DrawRecipeStatus{});
        m_Recipe.reset();
        m_ShapeList.clear();
        m_ShapeEmissions.clear();
        ClearTargetSet(m_Set);
        m_Set.Modes.clear();
        m_PaletteBuffer.Reset();
        m_InstanceBuffer.Reset();
        m_TeamBuffer.Reset();
        m_Variants.Clear();
        m_WorldCloth.Clear();
        m_Context1.Reset();
        m_GpuTimer.Release();
        m_TargetShapes.clear();
        m_DepthShapes.clear();
        this->DropBoundViews();
        m_Counts = RecipeFrameCounts{};
        m_EmitTicks = 0;
        m_Window.clear();
        m_WindowNext = 0;
        m_EmittedMask = 0;
        m_State = RecipeState::Off;
        m_IsActive = false;
        m_IsFailed = false;
        m_IsInstanceBufferFailed = false;
        m_IsTeamBufferFailed = false;
        m_IsLateDone = false;
        m_Note.clear();
        m_Switches = {};
        m_SwitchVersion = (std::numeric_limits<std::uint64_t>::max)();
        this->DropGhosts();
    }

    auto DrawRecipeService::Release() -> void
    {
        m_Recipe.reset();
        m_ShapeList.clear();
        m_PaletteBuffer.Reset();
        m_InstanceBuffer.Reset();
        m_TeamBuffer.Reset();
        m_Variants.Clear();
        m_WorldCloth.Clear();
        m_Context1.Reset();
        m_GpuTimer.Release();
        this->DropBoundViews();
        ClearTargetSet(m_Set);
        this->DropGhosts();
        m_Context = nullptr;
    }

    auto DrawRecipeService::OnPresent() noexcept -> void
    {
        try
        {
            this->Advance();
        }
        catch (...)
        {
            this->Fail("The frame boundary failed.");
        }
    }

    auto DrawRecipeService::Advance() -> void
    {
        if (m_IsResetPending.exchange(false, std::memory_order_acq_rel))
        {
            // The hide the emission asked for is let go before the recipe (and its target) is forgotten.
            m_State = RecipeState::Off;
            this->UpdateHide();
            this->Reset();
        }
        else if (m_IsForgetPending.exchange(false, std::memory_order_acq_rel))
        {
            m_State = RecipeState::Off;
            this->UpdateHide();
            this->DropRecipe();
        }

        if (m_IsStopped.load(std::memory_order_acquire))
        {
            m_State = RecipeState::Off;
            m_IsActive = false;
            this->UpdateHide();
            return;
        }

        // The buffer and the interface belong to the device and the context they were made for.
        if (ID3D11DeviceContext* current{ m_RenderStore.GetContext() }; current != m_Context)
        {
            // The recipe holds objects of the device it was made on and the views are the ones bound in that context: both go.
            m_State = RecipeState::Off;
            this->UpdateHide();
            this->DropRecipe();
            m_Context1.Reset();
            m_PaletteBuffer.Reset();
            m_Context = current;
        }

        if (std::optional<RecipeCapture> capture{ m_DrawCaptureStore.TakeRecipeCapture() }; capture.has_value())
        {
            this->BuildRecipe(std::move(*capture));
        }

        if (m_DrawRecipeStore.TakeShaderDumpRequest()) this->WriteShaderDump();

        bool isEnabled{ m_DrawRecipeStore.IsEmitting() };

        // Without the three hooks that follow the targets the emission would run on bindings it did not see.
        if (isEnabled)
        {
            if (const std::uint32_t missing{ m_DrawRecipeStore.GetMissingHooks() }; missing != 0)
            {
                this->Fail(std::format("The hooks that follow the render targets are not installed ({}).", DescribeMissingHooks(missing)));
                isEnabled = false;
            }
        }

        if (m_IsActive) this->CloseFrame();

        if (!isEnabled) m_State = m_IsFailed ? RecipeState::Failed : RecipeState::Off;
        else if (m_DrawCaptureStore.IsRunning()) m_State = RecipeState::Capturing;
        else if (!m_Recipe || m_ShapeList.empty()) m_State = RecipeState::NoRecipe;
        else m_State = RecipeState::Emitting;

        if (isEnabled && !m_IsActive)
        {
            m_IsFailed = false;
            m_Window.clear();
            m_WindowNext = 0;
            m_Counts = RecipeFrameCounts{};
            m_EmitTicks = 0;
            if (m_Context != nullptr) this->ReadBoundState(m_Context);
        }

        m_IsActive = isEnabled;
        if (!isEnabled) this->DropBoundViews();

        // The timestamps of the frame that ends and the start of the next one, only while the emission runs.
        m_GpuTimer.OnFrameBoundary(m_RenderStore.GetDevice(), m_Context, m_State == RecipeState::Emitting);

        // Each frame starts with no shape emitted, every view read again and the first draw as a new epoch.
        m_TargetShapes.clear();
        m_DepthShapes.clear();
        m_EmittedMask = 0;
        if (const std::uint64_t version{ m_DrawRecipeStore.GetSwitchVersion() }; version != m_SwitchVersion)
        {
            m_Switches = m_DrawRecipeStore.GetSwitches();
            m_SwitchVersion = version;
        }

        m_SeenEpoch = (std::numeric_limits<std::uint64_t>::max)();
        m_IsLateDone = false;

        if (m_State == RecipeState::Emitting)
        {
            if (m_Context1 == nullptr && m_Context != nullptr) m_Context->QueryInterface(IID_PPV_ARGS(m_Context1.ReleaseAndGetAddressOf()));

            if (m_PaletteBuffer == nullptr)
            {
                ID3D11Device* device{ m_RenderStore.GetDevice() };
                const D3D11_BUFFER_DESC desc{ .ByteWidth = k_MaxPaletteBytes, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                    .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE };
                if (device == nullptr || FAILED(device->CreateBuffer(&desc, nullptr, m_PaletteBuffer.GetAddressOf()))) this->Fail("The palette buffer could not be created.");
                m_Scratch.assign(k_MaxPaletteBytes, std::byte{ 0 });
            }

            // note: The set read here is the one of Present. The first emission of the frame replaces it (ReadTargetLate), and keeps this one if it fails.
            if (m_State == RecipeState::Emitting) RefreshTargetSet(m_Set, m_Sources, m_Recipe->Target, nullptr);
        }

        // P6: the ghosts of the theater for the frame that starts, made only while the recipe is emitted.
        if (m_State == RecipeState::Emitting) this->RefreshGhosts();
        else if (m_GhostVersion != 0 || m_IsTheater) this->DropGhosts();

        this->UpdateHide();
        if (isEnabled || m_Recipe.has_value() || m_State != RecipeState::Off || !m_Note.empty() || !m_ShaderDumpPath.empty()) this->Publish();
    }

    auto DrawRecipeService::Stop() -> void
    {
        m_IsStopped.store(true, std::memory_order_release);
        m_IsResetPending.store(true, std::memory_order_release);
        m_DrawRecipeStore.SetEmitting(false);

        // note: The render thread may not run again, so the hide is let go from here too, but only the one this service asked for.
        this->ReleaseOwnHide();
    }

    auto DrawRecipeService::Resume() -> void
    {
        m_IsStopped.store(false, std::memory_order_release);
    }

    auto DrawRecipeService::RequestForget() -> void
    {
        m_IsForgetPending.store(true, std::memory_order_release);
    }
}