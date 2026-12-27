module;

#include "External/imgui/imgui.h"

module DevTools.Viewer.Hud.System;
import :Recap;
import :RecapBoard;
import :RecapShapes;
import :Canvas;

import Common.Engine.Type;
import Common.Math.Type;
import DevTools.Viewer.Recap.System;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Hud::System::DrawCross;
    using DevTools::Viewer::Hud::System::DrawDashes;
    using DevTools::Viewer::Hud::System::DrawDeath;
    using DevTools::Viewer::Hud::System::DrawFlag;
    using DevTools::Viewer::Hud::System::DrawMarker;
    using DevTools::Viewer::Hud::System::DrawRecapBoard;
    using DevTools::Viewer::Hud::System::DrawRecapTimeline;
    using DevTools::Viewer::Hud::System::DrawRibbon;
    using DevTools::Viewer::Hud::System::ToImColor;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Recap::System::MakeRecapFrame;
    using DevTools::Viewer::Recap::System::PlayAt;
    using DevTools::Viewer::Recap::System::ScoreAt;
    using DevTools::Viewer::Recap::Type::RecapCross;
    using DevTools::Viewer::Recap::Type::RecapDot;
    using DevTools::Viewer::Recap::Type::RecapFlag;
    using DevTools::Viewer::Recap::Type::RecapFrame;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapRoute;
    using DevTools::Viewer::Recap::Type::RecapRoutePoint;
    using DevTools::Viewer::Recap::Type::RecapTrail;
    using DevTools::Viewer::Recap::Type::RibbonPoint;
    using DevTools::Viewer::Recap::Type::TrailPoint;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfRecapTeam;

    using Common::Engine::Type::k_TicksPerSecond;
    using DevTools::Viewer::Recap::Type::k_RecapReferenceHeight;
    using DevTools::Viewer::Style::Type::k_RecapDim;

    // A trail goes back this many seconds of the match per second of it in one of the video, and never more than the most.
    constexpr double k_TrailPerSpeed{ 0.55 };
    constexpr double k_TrailMostSeconds{ 14.0 };

    // The cross of a death is there this many seconds of the video.
    constexpr double k_CrossSeconds{ 0.75 };

    // The opacity and the part of its width of a trail at its end and at the player.
    constexpr float k_TrailEndAlpha{ 0.12f };
    constexpr float k_TrailStartAlpha{ 0.80f };
    constexpr float k_TrailEndWidth{ 0.5f };

    // A route is a faint line, or a dashed one that starts bright when it ended in a capture: bright for a moment, then it fades in about a second of the video.
    constexpr float k_RouteAlpha{ 0.16f };
    constexpr float k_RouteLine{ 3.0f };
    constexpr double k_CaptureAlpha{ 0.30 };
    constexpr double k_CaptureShine{ 0.60 };
    constexpr double k_CaptureShineSeconds{ 0.6 };
    constexpr double k_CaptureFadeSeconds{ 1.1 };
    constexpr float k_FinalCaptureAlpha{ 0.34f };

    // The flag carrier, as a factor of the size of the others.
    constexpr float k_CarrierFactor{ 1.25f };

    // The sizes the marker of a player and a flag are drawn at with a scale of 1, in pixels.
    constexpr float k_MarkerLength{ 22.0f };
    constexpr float k_FlagHeight{ 34.0f };

    // How far along the aim of a player the point is that says where the marker points on the screen (world units), and the least part of the aim along the ground.
    constexpr float k_AimReach{ 2.0f };
    constexpr float k_LeastFlatAim{ 0.05f };
    constexpr float k_LeastPixels{ 0.01f };
}

namespace DevTools::Viewer::Hud::System
{
    auto RecapService::Draw(const ScenePasses& passes, const std::optional<TheaterFilmTick>& film) const -> void
    {
        if (!passes.DrawScene || !m_SceneService.IsActive() || m_OptionsStore.GetLevel(Layer::Recap) == Level::Off) return;

        const std::shared_ptr<const RecapMatch> match{ m_RecapStore.GetMatch() };
        const std::optional<std::uint32_t> tick{ film ? film->Tick : m_SceneService.GetFrameTick() };
        if (!match || !tick || (film && match->Path != film->MatchFile)) return;

        const Vec2 size{ m_CameraService.GetViewport().Size };
        if (size.X <= 0.0f || size.Y <= 0.0f) return;

        const float scale{ size.Y / k_RecapReferenceHeight };
        const double speed{ film ? film->Speed : 1.0 };
        const bool isFinal{ film ? film->IsOver : *tick >= match->LastTick };
        const float least{ m_OptionsStore.GetScalar(Scalar::RecapTrailSeconds) };
        const double trail{ least > 0.0f ? (std::max)(static_cast<double>(least), (std::min)(speed * k_TrailPerSpeed, k_TrailMostSeconds)) : 0.0 };

        const RecapFrame frame{ MakeRecapFrame(*match, *tick, static_cast<float>(trail * k_TicksPerSecond), static_cast<float>(speed * k_CrossSeconds * k_TicksPerSecond)) };
        ImDrawList& drawList{ *ImGui::GetBackgroundDrawList() };

        const float dim{ m_OptionsStore.GetScalar(Scalar::RecapDim) };
        if (dim > 0.0f) drawList.AddRectFilled(ImVec2{ 0.0f, 0.0f }, ImVec2{ size.X, size.Y }, ToImColor(k_RecapDim, dim));

        // What stays goes under what moves.
        if (m_OptionsStore.IsEnabled(Flag::RecapRoutes))
        {
            for (std::size_t i{ 0 }; i < frame.Routes; ++i)
            {
                const double age{ static_cast<double>(*tick - match->Routes[i].LastTick) / (k_TicksPerSecond * (std::max)(speed, 0.01)) };
                this->DrawRoute(drawList, match->Routes[i], age, isFinal, scale);
            }
        }
        if (m_OptionsStore.IsEnabled(Flag::RecapDeaths))
        {
            for (std::size_t i{ 0 }; i < frame.Deaths; ++i)
            {
                Vec2 pixel{};
                if (m_CameraService.ToScreen(match->Deaths[i].Position, pixel)) DrawDeath(drawList, pixel, ColorOfRecapTeam(match->Deaths[i].Team), scale);
            }
        }

        // The last picture is only what stays, with the scoreboard.
        if (!isFinal) this->DrawMoving(drawList, frame, scale);

        if (m_OptionsStore.IsEnabled(Flag::RecapBoard)) DrawRecapBoard(drawList, size, ScoreAt(*match, *tick), *tick, film ? std::optional{ speed } : std::nullopt, isFinal);
        if (m_OptionsStore.IsEnabled(Flag::RecapTimeline)) DrawRecapTimeline(drawList, size, *match, *tick, isFinal ? nullptr : PlayAt(*match, *tick));
    }

    auto RecapService::DrawMoving(ImDrawList& drawList, const RecapFrame& frame, float scale) const -> void
    {
        const bool isPlayersOn{ m_OptionsStore.IsEnabled(Flag::RecapPlayers) };
        const bool isTrailsOn{ m_OptionsStore.IsEnabled(Flag::RecapTrails) };
        const bool isCarrierOn{ m_OptionsStore.IsEnabled(Flag::RecapCarrier) };

        // note: The layer of the carrier goes over the others. With it off a carrier is one more player.
        for (const bool isCarrier : { false, true })
        {
            for (const RecapTrail& trail : frame.Trails)
            {
                if ((trail.IsCarrier && isCarrierOn) == isCarrier && (isCarrier || isTrailsOn)) this->DrawTrail(drawList, trail, isCarrier, scale);
            }
        }

        if (m_OptionsStore.IsEnabled(Flag::RecapDeaths))
        {
            for (const RecapCross& cross : frame.Crosses)
            {
                Vec2 pixel{};
                if (m_CameraService.ToScreen(cross.Position, pixel)) DrawCross(drawList, pixel, cross.Age, ColorOfRecapTeam(cross.Team), scale);
            }
        }

        for (const bool isCarrier : { false, true })
        {
            for (const RecapDot& dot : frame.Dots)
            {
                if ((dot.Flag && isCarrierOn) == isCarrier && (isCarrier || isPlayersOn)) this->DrawPlayer(drawList, dot, isCarrier, scale);
            }
        }

        if (!m_OptionsStore.IsEnabled(Flag::RecapFlags)) return;

        const float flagScale{ m_OptionsStore.GetScalar(Scalar::RecapFlagSize) / k_FlagHeight * scale };
        for (const RecapFlag& flag : frame.Flags)
        {
            Vec2 pixel{};
            if (m_CameraService.ToScreen(flag.Position, pixel)) DrawFlag(drawList, pixel, flag.IsHome, ColorOfRecapTeam(flag.Owner), flagScale);
        }
    }

    auto RecapService::DrawRoute(ImDrawList& drawList, const RecapRoute& route, double age, bool isFinal, float scale) const -> void
    {
        const Color color{ ColorOfRecapTeam(route.Team) };
        const double shine{ k_CaptureShine * std::exp(-(std::max)(0.0, age - k_CaptureShineSeconds) / k_CaptureFadeSeconds) };
        const float alpha{ isFinal ? k_FinalCaptureAlpha : static_cast<float>(k_CaptureAlpha + shine) };

        std::vector<RibbonPoint> points{};
        const auto flush = [&]() -> void
        {
            if (!route.CaptureTick) DrawRibbon(drawList, points, k_RouteLine * scale, ToImColor(color, k_RouteAlpha));
            else
            {
                std::vector<Vec2> line{};
                for (const RibbonPoint& point : points) line.push_back(point.Position);
                DrawDashes(drawList, line, color, alpha, scale);
            }
            points.clear();
        };

        for (const RecapRoutePoint& point : route.Points)
        {
            RibbonPoint projected{ .Strength = 1.0f };
            const bool isVisible{ m_CameraService.ToScreen(point.Position, projected.Position) };
            if (!isVisible || !point.IsJoined) flush();
            if (isVisible) points.push_back(projected);
        }
        flush();
    }

    auto RecapService::DrawTrail(ImDrawList& drawList, const RecapTrail& trail, bool isCarrier, float scale) const -> void
    {
        const float width{ m_OptionsStore.GetScalar(isCarrier ? Scalar::RecapCarrierWidth : Scalar::RecapTrailWidth) * scale };
        const float alpha{ m_OptionsStore.GetScalar(isCarrier ? Scalar::RecapCarrierOpacity : Scalar::RecapTrailOpacity) };
        const ImU32 color{ ToImColor(ColorOfRecapTeam(trail.Team), alpha) };

        std::vector<RibbonPoint> points{};
        points.reserve(trail.Points.size());

        for (const TrailPoint& point : trail.Points)
        {
            RibbonPoint projected{ .Strength = std::lerp(k_TrailEndAlpha, k_TrailStartAlpha, point.Strength), .Width = std::lerp(k_TrailEndWidth, 1.0f, point.Strength) };
            if (m_CameraService.ToScreen(point.Position, projected.Position))
            {
                points.push_back(projected);
                continue;
            }

            DrawRibbon(drawList, points, width, color);
            points.clear();
        }

        DrawRibbon(drawList, points, width, color);
    }

    auto RecapService::DrawPlayer(ImDrawList& drawList, const RecapDot& dot, bool isCarrier, float scale) const -> void
    {
        Vec2 pixel{};
        if (!m_CameraService.ToScreen(dot.Position, pixel)) return;

        // Up the picture when it is not known where it looks.
        Vec2 direction{ 0.0f, -1.0f };
        const float flat{ std::hypot(dot.Aim.X, dot.Aim.Y) };
        if (flat > k_LeastFlatAim)
        {
            const Vec3 ahead{ dot.Position.X + dot.Aim.X / flat * k_AimReach, dot.Position.Y + dot.Aim.Y / flat * k_AimReach, dot.Position.Z };
            Vec2 tip{};
            if (m_CameraService.ToScreen(ahead, tip))
            {
                const float length{ std::hypot(tip.X - pixel.X, tip.Y - pixel.Y) };
                if (length > k_LeastPixels) direction = Vec2{ (tip.X - pixel.X) / length, (tip.Y - pixel.Y) / length };
            }
        }

        const float alpha{ m_OptionsStore.GetScalar(isCarrier ? Scalar::RecapCarrierOpacity : Scalar::RecapPlayersOpacity) };
        const float size{ m_OptionsStore.GetScalar(Scalar::RecapPlayerSize) / k_MarkerLength * scale * (isCarrier ? k_CarrierFactor : 1.0f) };
        DrawMarker(drawList, pixel, direction, dot.IsVehicle, ColorOfRecapTeam(dot.Team), alpha, size);
    }
}