#include <gtest/gtest.h>

import DevTools.Viewer.Camera.System;
import std;

// When the Viewer asks the engine for its own camera (DA0399).

namespace
{
    using DevTools::Viewer::Camera::System::DecideOwnCamera;
}

TEST(DecideOwnCameraTests, AnActiveViewerInFreeModeAsksForIt)
{
    EXPECT_TRUE(DecideOwnCamera(true, true));
}

TEST(DecideOwnCameraTests, GameModeGivesTheCameraBackToTheGame)
{
    EXPECT_FALSE(DecideOwnCamera(true, false));
}

TEST(DecideOwnCameraTests, AnInactiveViewerNeverAsksForIt)
{
    EXPECT_FALSE(DecideOwnCamera(false, true));
    EXPECT_FALSE(DecideOwnCamera(false, false));
}