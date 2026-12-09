module;

#include <d3d11_1.h>

export module Engine.Render.DrawCapture.System:RecipeObjects;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // Reads everything the engine has bound for a draw of the target and keeps a reference to it (shaders, layout, buffers, views, samplers, states), with the
    // ranges of the constant buffers bound with a range, the arguments and the topology. For the buffers that cannot be kept by reference it makes own copies on
    // the GPU at this point of the stream: a constant buffer with a partial write (slot by slot, in OwnVertex and OwnPixel) and the vertex buffers from slot 1 that
    // are DEFAULT (the first k_RecipeVertexCopyBytes from their offset, in VertexCopies). The bytes of the copies are counted in CopyBytes.
    // param context1: The context as ID3D11DeviceContext1 to read the ranges, or null.
    // param draw: The record read for the same draw (the state and hash of each constant buffer).
    // note: Render thread, from the draw hook before the original runs. Predication is off during the copies and put back. Changes no other state.
    auto CaptureRecipeDraw(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const Engine::Render::DrawCapture::Type::DrawArguments& arguments,
        const Engine::Render::DrawCapture::Type::DrawRecord& draw) -> Engine::Render::DrawCapture::Type::RecipeDraw;

    // Reads everything the emission binds, to put it back with RestoreEmissionState.
    auto SaveEmissionState(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1) -> Engine::Render::DrawCapture::Type::EmissionSaved;

    // Binds what was saved: every slot, the shaders the recipe does not use and the predicate. Constant buffers bound with a range are bound with it again.
    auto RestoreEmissionState(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const Engine::Render::DrawCapture::Type::EmissionSaved& saved) -> void;

    // Binds the state of a draw of the recipe except the live slots (the ones of the anchor stay). The constant buffer 12 of the vertex stage is not bound.
    // A shader resource view of the recipe whose resource is one of outputs (the resources of the targets the game has bound, ReadOutputResources) is bound as null,
    // because D3D11 would unbind the target of the game and the restore does not touch the output merger.
    // return: How many views were bound as null for that.
    auto BindRecipeDraw(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const Engine::Render::DrawCapture::Type::RecipeDraw& draw,
        const Engine::Render::DrawCapture::Type::RecipeLive& live, std::span<const std::uint64_t> outputs = {}) -> std::uint32_t;

    // return: The resources behind the render target views and the depth stencil view bound now.
    auto ReadOutputResources(ID3D11DeviceContext* context) -> std::vector<std::uint64_t>;

    // Makes the recipe from a capture: plans it (PlanRecipe), finds for each draw the list of nodes of its palette (the shadow bytes of cb12 matched against the
    // set), makes the own buffers of the constant buffers with a whole write (IMMUTABLE, one per buffer and hash), keeps the references of the slots that are not
    // live and lets go of the rest. A draw that cannot be made is counted with its reason.
    // param device: The device of the game. set: The target and its children, read now with the target quiet. capture: Consumed.
    auto MaterializeRecipe(ID3D11Device* device, const Engine::Render::DrawCapture::Type::TargetSet& set, Engine::Render::DrawCapture::Type::RecipeCapture&& capture)
        -> Engine::Render::DrawCapture::Type::Recipe;
}