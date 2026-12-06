module;

#include <d3d11.h>

export module DevTools.Viewer.Map.System:IconPass;

import Common.Log.System;
import Engine.Render.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Map.Type;
import std;

export namespace DevTools::Viewer::Map::System
{
    // Appends one icon for each agent whose View has an interaction (ICN.1, D412): the icon of its kind (InteractionKindIcon), in bone and filled, next to the entity
    // of its target or over the head of the agent when the target is not in the tick. The same rows and conditions as the label of the Agent interaction block.
    // param rows: The rows of Players (and of the ViewTable) drawn, only agents (VW.17a).
    // param sizePx: The side of the icon in pixels at 1080 of frame height (the scalar Icon size).
    // param alpha: The opacity factor of the block (the focus dims it).
    // note: The anchors are moved by the interpolation offset of the target handle (or of the biped of the agent), like the rest of the overlay.
    auto AppendInteractionIcons(std::vector<DevTools::Viewer::Map::Type::IconInstance>& out, const Bridge::Codec::Tick::Type::Tick& tick,
        const std::vector<std::size_t>& rows, const DevTools::Viewer::Interpolation::Type::FramePoses& poses, float sizePx, float alpha) -> void;

    // Appends every icon of the table in a horizontal row centered k_IconTestRowDistance (3 wu) in front of the camera (the development option Icon test row), each
    // in its color, spaced by Geometry.System::IconTestRowOffset. The shield and the health cycle from empty to full with the time.
    // param seconds: Any monotonic time in seconds, only its phase matters.
    auto AppendIconTestRow(std::vector<DevTools::Viewer::Map::Type::IconInstance>& out, const DevTools::Viewer::Camera::Type::CameraFrame& camera, double seconds,
        float sizePx) -> void;

    // Draws the icons of the Viewer as billboards through the 3D pipeline (D413): flat planes that face the camera, with a fixed size on screen, tested against
    // the depth so a wall hides them. Each icon is a dark outline (translucent lines), its unfilled part (muted, translucent) and its filled part, in that order,
    // so the fill covers the inner half of the outline.
    // note: The pipeline has no alpha per vertex, so the icons are grouped by their opacity factor and each group draws with one alpha per call. The camera
    // changes every frame, so the vertices are rebuilt and uploaded every frame (a few quads).
    // note: While there are instances it logs, at most every 2 seconds, what it got and where it put the first icon (a diagnostic, VW.26b C0).
    class IconPass
    {
    private:
        using Log = Common::Log::System::Log;

        using GpuPipeline = Engine::Render::System::GpuPipeline;

        using CameraFrame = DevTools::Viewer::Camera::Type::CameraFrame;
        using IconGroup = DevTools::Viewer::Map::Type::IconGroup;
        using IconInstance = DevTools::Viewer::Map::Type::IconInstance;

    public:
        explicit IconPass(Log& log) : m_Log(log) {}
        ~IconPass() = default;

        IconPass(const IconPass&) = delete;
        auto operator=(const IconPass&) -> IconPass& = delete;

        // Rebuilds the vertices of the frame from the instances, placed by the camera of the frame.
        // param targetHeight: The height in pixels of the frame, for the size on screen. An icon behind the camera draws nothing.
        auto Upload(ID3D11Device* device, ID3D11DeviceContext* context, std::span<const IconInstance> instances, const CameraFrame& camera,
            std::uint32_t targetHeight) -> void;

        auto Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void;

        auto Release() -> void;

    private:
        Log& m_Log;

        std::vector<IconGroup> m_Groups{};
        std::chrono::steady_clock::time_point m_LastReportAt{};
    };
}