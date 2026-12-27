module;

#include "External/imgui/imgui.h"

module DevTools.Viewer.Hud.System;
import :RecapBoard;
import :Canvas;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Team.Type;
import DevTools.Gui.Style.Type;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Team::Type::Team;
    using DevTools::Viewer::Hud::System::ToImColor;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapPlay;
    using DevTools::Viewer::Recap::Type::RecapScore;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfRecapTeam;

    using Common::Engine::Type::k_TicksPerSecond;
    using DevTools::Gui::Style::Type::k_BoldFontIndex;
    using DevTools::Viewer::Recap::Type::k_RecapReferenceHeight;
    using DevTools::Viewer::Recap::Type::k_RecapTeams;
    using DevTools::Viewer::Style::Type::k_RecapBorder;
    using DevTools::Viewer::Style::Type::k_RecapDark;
    using DevTools::Viewer::Style::Type::k_RecapGold;
    using DevTools::Viewer::Style::Type::k_RecapPanel;
    using DevTools::Viewer::Style::Type::k_RecapText;
    using DevTools::Viewer::Style::Type::k_RecapTextDim;

    // The height ImGui gives a font of one em: the ascent and the descent of Segoe UI.
    constexpr float k_LinePerEm{ 1.33f };

    // The scoreboard, in its own pixels: k_BoardScale of the ones at 1080. The places are from the middle of its top edge.
    constexpr float k_BoardScale{ 1.34f };
    constexpr float k_BoardTop{ 25.0f };
    constexpr float k_BoardWidth{ 740.0f };
    constexpr float k_BoardHeight{ 92.0f };
    constexpr float k_BoardAlpha{ 0.72f };
    constexpr float k_ScoreX{ 340.0f };
    constexpr float k_ScoreY{ 56.0f };
    constexpr float k_ScoreSize{ 52.0f };
    constexpr float k_NameX{ 270.0f };
    constexpr float k_NameY{ 38.0f };
    constexpr float k_NameSize{ 22.0f };
    constexpr float k_CountY{ 68.0f };
    constexpr float k_CountSize{ 19.0f };
    constexpr float k_ClockY{ 48.0f };
    constexpr float k_ClockSize{ 38.0f };
    constexpr float k_SpeedY{ 78.0f };
    constexpr float k_SpeedSize{ 20.0f };
    constexpr std::array<const char*, k_RecapTeams> k_TeamNames{ "RED", "BLUE" };

    // The bar, in pixels at 1080.
    constexpr float k_BarSide{ 96.0f };
    constexpr float k_BarBottom{ 52.0f };
    constexpr float k_BarLine{ 10.0f };
    constexpr float k_BarMarginX{ 26.0f };
    constexpr float k_BarHeight{ 48.0f };
    constexpr float k_BarAlpha{ 0.62f };
    constexpr float k_BarEmptyAlpha{ 0.22f };
    constexpr float k_BarFullAlpha{ 0.9f };
    constexpr float k_BarCorner{ 18.0f };
    constexpr float k_PlayRadius{ 9.0f };
    constexpr float k_PlayRing{ 2.0f };
    constexpr float k_PlayRingAlpha{ 0.7f };
    constexpr float k_LabelBottom{ 104.0f };
    constexpr float k_LabelSize{ 38.0f };

    constexpr float k_PanelCorner{ 12.0f };
    constexpr float k_PanelLine{ 1.2f };
    constexpr float k_PanelLineAlpha{ 0.28f };

    // Which part of a text is at its place.
    enum class Anchor : std::uint8_t
    {
        Left,
        Center,
        Right
    };

    // return: The bold font, or the normal one on a PC without it.
    auto GetBoldFont() -> ImFont*
    {
        const ImVector<ImFont*>& fonts{ ImGui::GetIO().Fonts->Fonts };
        return fonts.Size > k_BoldFontIndex ? fonts[k_BoldFontIndex] : ImGui::GetFont();
    }

    // Draws a text with its base line at the place.
    // param size: Of an em, in pixels.
    auto DrawWords(ImDrawList& drawList, const std::string& words, float x, float y, float size, const Color& color, Anchor anchor, bool isBold) -> void
    {
        ImFont* font{ isBold ? GetBoldFont() : ImGui::GetFont() };
        const float height{ size * k_LinePerEm };
        const float width{ font->CalcTextSizeA(height, (std::numeric_limits<float>::max)(), 0.0f, words.c_str()).x };

        const float left{ anchor == Anchor::Left ? x : anchor == Anchor::Center ? x - width * 0.5f : x - width };
        drawList.AddText(font, height, ImVec2{ left, y - font->GetFontBaked(height)->Ascent }, ToImColor(color), words.c_str());
    }

    // Draws a dark panel with two of its corners cut.
    auto DrawPanel(ImDrawList& drawList, float x, float y, float width, float height, float alpha, float corner, float scale) -> void
    {
        const float cut{ (std::min)(corner * scale, height * 0.5f) };
        const std::array<ImVec2, 6> points{ ImVec2{ x + cut, y }, ImVec2{ x + width, y }, ImVec2{ x + width, y + height - cut }, ImVec2{ x + width - cut, y + height }, ImVec2{ x, y + height },
            ImVec2{ x, y + cut } };

        drawList.AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), ToImColor(k_RecapPanel, alpha));
        drawList.AddPolyline(points.data(), static_cast<int>(points.size()), ToImColor(k_RecapBorder, k_PanelLineAlpha), ImDrawFlags_Closed, k_PanelLine * scale);
    }
}

namespace DevTools::Viewer::Hud::System
{
    auto DrawRecapBoard(ImDrawList& drawList, const Vec2& size, const RecapScore& score, std::uint32_t tick, const std::optional<double>& speed, bool isFinal) -> void
    {
        const float pixel{ size.Y / k_RecapReferenceHeight };
        const float scale{ pixel * k_BoardScale };
        const float middle{ size.X * 0.5f };
        const float top{ k_BoardTop * pixel };

        DrawPanel(drawList, middle - k_BoardWidth * 0.5f * scale, top, k_BoardWidth * scale, k_BoardHeight * scale, k_BoardAlpha, k_PanelCorner, scale);

        for (std::size_t team{ 0 }; team < k_RecapTeams; ++team)
        {
            const float side{ team == 0 ? -1.0f : 1.0f };
            const Anchor anchor{ team == 0 ? Anchor::Left : Anchor::Right };
            const Color color{ ColorOfRecapTeam(static_cast<Team>(team)) };

            DrawWords(drawList, std::to_string(score.Points[team]), middle + side * k_ScoreX * scale, top + k_ScoreY * scale, k_ScoreSize * scale, color, anchor, true);
            DrawWords(drawList, k_TeamNames[team], middle + side * k_NameX * scale, top + k_NameY * scale, k_NameSize * scale, color, anchor, true);
            DrawWords(drawList, std::format("{} kills   {} deaths", score.Kills[team], score.Deaths[team]), middle + side * k_NameX * scale, top + k_CountY * scale, k_CountSize * scale,
                k_RecapText, anchor, false);
        }

        const auto seconds{ static_cast<std::uint32_t>(static_cast<float>(tick) / k_TicksPerSecond) };
        DrawWords(drawList, std::format("{}:{:02}", seconds / 60, seconds % 60), middle, top + k_ClockY * scale, k_ClockSize * scale, Color{ 1.0f, 1.0f, 1.0f }, Anchor::Center, true);

        std::string under{};
        if (isFinal) under = "FINAL";
        else if (speed) under = *speed < 1.0 ? std::format("x{:.1f}", *speed) : std::format("x{:.0f}", *speed);
        if (!under.empty()) DrawWords(drawList, under, middle, top + k_SpeedY * scale, k_SpeedSize * scale, k_RecapTextDim, Anchor::Center, false);
    }

    auto DrawRecapTimeline(ImDrawList& drawList, const Vec2& size, const RecapMatch& match, std::uint32_t tick, const RecapPlay* play) -> void
    {
        if (match.LastTick <= match.FirstTick) return;

        const float scale{ size.Y / k_RecapReferenceHeight };
        const float left{ k_BarSide * scale };
        const float width{ size.X - left * 2.0f };
        const float middle{ size.Y - k_BarBottom * scale };
        const float half{ k_BarLine * 0.5f * scale };

        const auto placeOf = [&match, left, width](std::uint32_t at) -> float
        {
            const float part{ (static_cast<float>(at) - static_cast<float>(match.FirstTick)) / static_cast<float>(match.LastTick - match.FirstTick) };
            return left + width * std::clamp(part, 0.0f, 1.0f);
        };

        DrawPanel(drawList, left - k_BarMarginX * scale, middle - k_BarHeight * 0.5f * scale, width + k_BarMarginX * 2.0f * scale, k_BarHeight * scale, k_BarAlpha, k_BarCorner, scale);
        drawList.AddRectFilled(ImVec2{ left - half, middle - half }, ImVec2{ left + width + half, middle + half }, ToImColor(Color{ 1.0f, 1.0f, 1.0f }, k_BarEmptyAlpha), half);
        drawList.AddRectFilled(ImVec2{ left - half, middle - half }, ImVec2{ placeOf(tick) + half, middle + half }, ToImColor(Color{ 1.0f, 1.0f, 1.0f }, k_BarFullAlpha), half);

        for (const RecapPlay& each : match.Plays)
        {
            const ImVec2 center{ placeOf(each.FirstTick + (each.LastTick - each.FirstTick) / 2), middle };
            drawList.AddCircleFilled(center, (k_PlayRadius + k_PlayRing) * scale, ToImColor(k_RecapDark, k_PlayRingAlpha));
            drawList.AddCircleFilled(center, k_PlayRadius * scale, ToImColor(k_RecapGold));
        }

        if (play == nullptr) return;

        std::string label{ play->Label };
        std::ranges::transform(label, label.begin(), [](char letter) { return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter; });
        DrawWords(drawList, label, size.X * 0.5f, size.Y - k_LabelBottom * scale, k_LabelSize * scale, k_RecapGold, Anchor::Center, true);
    }
}