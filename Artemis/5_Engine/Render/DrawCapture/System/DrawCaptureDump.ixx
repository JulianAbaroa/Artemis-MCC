export module Engine.Render.DrawCapture.System:Dump;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: The text of the capture file: the summary (draws of each frame, by pass, the differences, the cost of reading each frame), the source nodes, the
    // segments with their pair in frame B, the class of every slot in the segments with draws of the target, the buffers the target binds with their writes, the
    // compact list of the draws of frame C with the difference marked, the descriptions of the state objects, buffers, resources and samplers, and the dump of the
    // draws of the difference with the class of each slot, the shadow bytes of their constant buffers of class OBJECT or DRAW and their staged buffers in hex.
    auto BuildCaptureText(const Engine::Render::DrawCapture::Type::DrawCaptureResult& result) -> std::string;
}