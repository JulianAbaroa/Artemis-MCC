module;

#include "External/imgui/imgui.h"

export module DevTools.Viewer.Hud.System:Recap;

import DevTools.Viewer.Camera.System;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Options.State;
import DevTools.Viewer.Scene.System;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Recap.State;
import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Hud::System
{
    // Draws the recap of a whole match over the frame of the game (BOT6): the players and their trails, the flags and the ways they were taken, the deaths, the
    // scoreboard and the bar of the match, over the picture dimmed. In 2D and over everything, so a roof hides nobody. The camera is the
    // one of the frame, whatever it is, and the tick is the one of the film in the theater, or the one the game drew.
    // note: Thread of Present, after the scene point of the frame. The caller gives the gate of the labels.
    class RecapService
    {
    private:
        using CameraService = DevTools::Viewer::Camera::System::CameraService;
        using ScenePasses = DevTools::Viewer::Options::Type::ScenePasses;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;
        using SceneService = DevTools::Viewer::Scene::System::SceneService;
        using RecapDot = DevTools::Viewer::Recap::Type::RecapDot;
        using RecapFrame = DevTools::Viewer::Recap::Type::RecapFrame;
        using RecapRoute = DevTools::Viewer::Recap::Type::RecapRoute;
        using RecapTrail = DevTools::Viewer::Recap::Type::RecapTrail;
        using RecapStore = DevTools::Viewer::Recap::State::RecapStore;
        using TheaterFilmTick = DevTools::Viewer::Theater::Type::TheaterFilmTick;

    public:
        RecapService(const RecapStore& recapStore, const SceneService& sceneService, const CameraService& cameraService, const OptionsStore& optionsStore) :
            m_RecapStore(recapStore), m_SceneService(sceneService), m_CameraService(cameraService), m_OptionsStore(optionsStore) {}
        ~RecapService() = default;

        RecapService(const RecapService&) = delete;
        auto operator=(const RecapService&) -> RecapService& = delete;

        // Draws the recap at the tick of the frame. Nothing without a match, or when the tick of the game is not known.
        // param film: The film the theater plays, whose tick is then the one of the recap. Without it the tick is the one of the game, also with the runs of a
        // training in the theater: a training has no match to draw. A match of another file than the film is not drawn over it.
        auto Draw(const ScenePasses& passes, const std::optional<TheaterFilmTick>& film) const -> void;

    private:
        const RecapStore& m_RecapStore;
        const SceneService& m_SceneService;
        const CameraService& m_CameraService;
        const OptionsStore& m_OptionsStore;

        // param scale: Pixels of the frame per pixel at 1080 of height, here and below.
        // Draws the trails, the crosses, the players and the flags.
        auto DrawMoving(ImDrawList& drawList, const RecapFrame& frame, float scale) const -> void;
        // param age: Seconds of the video since the route ended.
        // param isFinal: It is the last picture, where no capture shines.
        auto DrawRoute(ImDrawList& drawList, const RecapRoute& route, double age, bool isFinal, float scale) const -> void;
        auto DrawTrail(ImDrawList& drawList, const RecapTrail& trail, bool isCarrier, float scale) const -> void;
        auto DrawPlayer(ImDrawList& drawList, const RecapDot& dot, bool isCarrier, float scale) const -> void;
    };
}