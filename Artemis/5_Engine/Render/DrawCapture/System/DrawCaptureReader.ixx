module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:Reader;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: The signature of the draw: the shaders, the input layout, the first vertex buffer and the index buffer bound now, with the arguments.
    // note: Render thread only, from the draw hook before the original runs. It only calls the Get methods of the context and releases every reference.
    auto ReadDrawSignature(ID3D11DeviceContext* context, const Engine::Render::DrawCapture::Type::DrawArguments& arguments)
        -> Engine::Render::DrawCapture::Type::DrawSignature;

    // Reads everything bound at the draw: signature, shaders, vertex and index buffers, constant buffers and shader resources of the vertex and pixel stages,
    // render targets, depth stencil and the three state objects, and adds the description of each state object to the states once per pointer.
    // note: Same rules as ReadDrawSignature.
    auto ReadDrawState(ID3D11DeviceContext* context, const Engine::Render::DrawCapture::Type::DrawArguments& arguments, std::int32_t pass,
        Engine::Render::DrawCapture::Type::DrawRecord& record, Engine::Render::DrawCapture::Type::StateDescriptions& states) -> void;

    // return: The format (the one of the texture when the view has none) and size of the texture of a render target view, the same the reader gives a draw. Zero
    // for a null view.
    auto ReadTargetShape(ID3D11RenderTargetView* view) -> Engine::Render::DrawCapture::Type::TargetShape;

    // return: The format and size of the texture of a depth stencil view, the same the reader gives a draw. Zero for a null view.
    auto ReadDepthShape(ID3D11DepthStencilView* view) -> Engine::Render::DrawCapture::Type::TargetShape;

    // Copies the constant buffers of both stages (up to k_StagedConstantBytes each) and the buffer shader resources of the vertex stage (up to
    // k_StagedResourceBytes each) bound now to the staged list of the record, through a staging buffer. A buffer whose bytes are the same as the last copy the
    // ledger kept of it is marked as a repeat of that copy and keeps no bytes.
    // note: Waits for the GPU to reach the copies. Predication is turned off meanwhile and put back. Changes no other state of the pipeline. A buffer that
    // cannot be copied is left out.
    auto StageDrawBuffers(ID3D11DeviceContext* context, Engine::Render::DrawCapture::Type::DrawRecord& record, Engine::Render::DrawCapture::Type::StagingLedger& ledger)
        -> void;
}