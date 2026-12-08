export module Engine.Render.DrawCapture.System:Dump;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: The text of the capture file: the summary (draws of each frame, by pass, the differences), the source nodes, the compact list of the draws of
    // frame C with the difference marked, the descriptions of the state objects and the dump of the draws of the difference with their staged buffers in hex.
    auto BuildCaptureText(const Engine::Render::DrawCapture::Type::DrawCaptureResult& result) -> std::string;
}