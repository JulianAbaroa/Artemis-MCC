module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:TargetSet;

import Engine.Base.Puppet.Type;
import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // Reads the target and its children into the set: their matrices in the mirror (against the render context given, or the last Sample of the probe when it is
    // null), their models (read the first time and again every k_ModeRetryFrames frames while they do not read) and their skins. Shared by the clone and the recipe.
    // note: Count and IsSkinned are set. Nothing is read without the ReadMatrices of the sources.
    auto RefreshTargetSet(Engine::Render::DrawCapture::Type::TargetSet& set, const Engine::Render::DrawCapture::Type::TargetSources& sources, std::uint32_t source,
        const Engine::Base::Puppet::Type::RenderContextView* context) -> void;

    // Forgets the objects of the set (the models read are kept).
    auto ClearTargetSet(Engine::Render::DrawCapture::Type::TargetSet& set) -> void;

    // Puts the set aside and leaves an empty one to be read again. RestoreTargetSet brings the one put aside back.
    auto StashTargetSet(Engine::Render::DrawCapture::Type::TargetSet& set) -> void;
    auto RestoreTargetSet(Engine::Render::DrawCapture::Type::TargetSet& set) -> void;
}