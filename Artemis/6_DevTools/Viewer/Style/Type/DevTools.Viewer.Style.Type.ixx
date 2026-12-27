export module DevTools.Viewer.Style.Type;

import Common.Team.Type;

export namespace DevTools::Viewer::Style::Type
{
    // RGB color with float channels from 0 to 1.
    struct Color
    {
        float R{}, G{}, B{};
    };

    inline constexpr float k_TranslucentAlpha{ 0.35f };

    inline constexpr Color k_Selected{ 1.0f, 1.0f, 1.0f };

    // Semantic groups are pastel so they never compete with the saturated team colors.
    inline constexpr Color k_Map{ 0.557f, 0.788f, 0.910f };
    inline constexpr Color k_MapCollision{ 0.557f, 0.788f, 0.910f };
    inline constexpr Color k_MapCollisionTwoSided{ 0.690f, 0.600f, 0.930f };
    inline constexpr Color k_MapCollisionInvisible{ 0.980f, 0.690f, 0.400f };
    inline constexpr Color k_Collidable{ 0.620f, 0.847f, 0.651f };
    inline constexpr Color k_Affordance{ 0.949f, 0.663f, 0.784f };
    inline constexpr Color k_Health{ 0.945f, 0.863f, 0.541f };
    inline constexpr Color k_Fixture{ 0.765f, 0.710f, 0.918f };

    inline constexpr Color k_TeamRed{ 0.878f, 0.118f, 0.118f };
    inline constexpr Color k_TeamBlue{ 0.118f, 0.361f, 0.910f };
    inline constexpr Color k_TeamGreen{ 0.071f, 0.710f, 0.165f };
    inline constexpr Color k_TeamOrange{ 1.000f, 0.541f, 0.000f };
    inline constexpr Color k_TeamPurple{ 0.608f, 0.180f, 0.878f };
    inline constexpr Color k_TeamGold{ 0.941f, 0.769f, 0.000f };
    inline constexpr Color k_TeamBrown{ 0.541f, 0.353f, 0.169f };
    inline constexpr Color k_TeamPink{ 1.000f, 0.310f, 0.627f };
    inline constexpr Color k_TeamNeutral{ 0.500f, 0.500f, 0.500f };

    // The match recap (BOT6): muted teams, the gold of the plays, the dark around what is drawn, the panels with their edge, the words, and the grey the picture
    // of the game is mixed with so it goes back.
    inline constexpr Color k_RecapRed{ 0.86f, 0.30f, 0.26f };
    inline constexpr Color k_RecapBlue{ 0.36f, 0.62f, 0.90f };
    inline constexpr Color k_RecapGold{ 0.93f, 0.80f, 0.46f };
    inline constexpr Color k_RecapDark{ 0.03f, 0.04f, 0.06f };
    inline constexpr Color k_RecapPanel{ 0.045f, 0.06f, 0.085f };
    inline constexpr Color k_RecapBorder{ 0.75f, 0.83f, 0.92f };
    inline constexpr Color k_RecapText{ 0.85f, 0.87f, 0.90f };
    inline constexpr Color k_RecapTextDim{ 0.75f, 0.78f, 0.82f };
    inline constexpr Color k_RecapDim{ 0.12f, 0.12f, 0.12f };

    inline constexpr Color k_AimModelTarget{ 0.3f, 1.0f, 0.3f };
    inline constexpr Color k_AimHeadshotTarget{ 1.0f, 0.85f, 0.2f };
    inline constexpr Color k_AimCollRegion{ 0.2f, 0.6f, 1.0f };
    inline constexpr Color k_AimObjectCenter{ 0.6f, 0.6f, 0.6f };

    // The blocks of the View layer (DA0403): the color says WHICH block it is and the shape says whether a ray hit. None is near the red and blue of the
    // teams (k_ViewEnemy, k_ViewAlly, ColorOfTeam). Initial values, to tune in game. Linear RGB before the scene color scale.
    inline constexpr Color k_ViewNavigation{ 0.10f, 0.85f, 0.65f };
    inline constexpr Color k_ViewSight{ 1.00f, 0.65f, 0.15f };
    inline constexpr Color k_ViewAimHit{ 1.00f, 0.35f, 0.65f };
    inline constexpr Color k_ViewProbes{ 0.55f, 0.45f, 1.00f };

    // Opacity (0 to 1) and line width (a factor of the line width of the Viewer) of what each block draws. Initial values, to tune in game.
    inline constexpr float k_NavigationRayAlpha{ 0.35f };
    inline constexpr float k_NavigationRayWidth{ 0.5f };
    inline constexpr float k_ProbeRayWidth{ 0.5f };
    inline constexpr float k_NavigationFillAlpha{ 0.18f };
    inline constexpr float k_SightFillNearAlpha{ 0.30f };
    inline constexpr float k_SightFillFarAlpha{ 0.04f };
    inline constexpr float k_SightEdgeAlpha{ 0.50f };
    inline constexpr float k_AimLineWidth{ 0.6f };
    inline constexpr float k_ProbeRayAlpha{ 0.35f };
    inline constexpr float k_ProbeMissAlpha{ 0.35f };
    inline constexpr float k_ProbeBarWidth{ 2.0f };

    // The factor of opacity of the blocks of the View that are not in focus, while another one is (ViewFocus).
    inline constexpr float k_ViewDimFactor{ 0.25f };

    // The View of the watched player (F4.4): what each other player is to it, and what it does not know.
    inline constexpr Color k_ViewEnemy{ 1.00f, 0.20f, 0.20f };
    inline constexpr Color k_ViewAlly{ 0.25f, 0.50f, 1.00f };
    inline constexpr Color k_ViewAllyDim{ 0.15f, 0.28f, 0.55f };
    inline constexpr Color k_ViewNone{ 1.00f, 0.90f, 0.20f };
    inline constexpr Color k_ViewHidden{ 0.45f, 0.45f, 0.45f };
    inline constexpr Color k_ViewRadar{ 0.30f, 0.90f, 0.90f };
    inline constexpr Color k_ViewSound{ 1.00f, 0.60f, 0.15f };
    // The Agent interaction block of the Perception layer (DA0410): a warm white, far from the red and blue of the teams and from the other blocks.
    inline constexpr Color k_ViewInteraction{ 0.95f, 0.92f, 0.80f };

    // The icons of the Viewer (ICN.1, DA0412). The colors are the ones of the style of the videos.
    // The color of the AI of the episode (ESTILO). It changes with each episode, so it is one constant to edit.
    inline constexpr Color k_IconAi{ 0.608f, 0.906f, 1.000f };
    inline constexpr Color k_IconHealth{ 0.435f, 0.816f, 0.541f };
    // Bone: the kind of an interaction and the neutral icons.
    inline constexpr Color k_IconNeutral{ 0.933f, 0.945f, 0.953f };
    // Muted: the part of an icon that is not filled, drawn at k_IconEmptyAlpha.
    inline constexpr Color k_IconEmpty{ 0.561f, 0.608f, 0.639f };
    inline constexpr float k_IconEmptyAlpha{ 0.35f };
    // The grenades under the shield and health icons: the frags in bone and the plasmas in muted (to tune in game).
    inline constexpr Color k_IconGrenadeFrag{ 0.933f, 0.945f, 0.953f };
    inline constexpr Color k_IconGrenadePlasma{ 0.561f, 0.608f, 0.639f };
    // The dark outline every icon has so it reads over a light sky and at a small size. The width is a factor of the line width (3 px at 1080 by default,
    // so 0.67 is about 2 px). Both to tune in game.
    inline constexpr Color k_IconOutline{ 0.0f, 0.0f, 0.0f };
    inline constexpr float k_IconOutlineAlpha{ 0.75f };
    inline constexpr float k_IconOutlineWidth{ 0.67f };

    inline constexpr Color k_LimitKill{ 0.90f, 0.30f, 0.30f };
    inline constexpr Color k_LimitSoftKill{ 0.95f, 0.55f, 0.20f };
    inline constexpr Color k_LimitSafe{ 0.40f, 0.85f, 0.50f };
    inline constexpr Color k_CeilingAcceleration{ 0.35f, 0.75f, 0.95f };
    inline constexpr Color k_CeilingSoftKill{ 0.95f, 0.85f, 0.25f };
    inline constexpr Color k_CeilingSlipSurface{ 0.75f, 0.45f, 0.90f };

    inline constexpr Color k_InteractionObject{ 0.95f, 0.78f, 0.24f };
    inline constexpr Color k_InteractionMelee{ 1.00f, 0.40f, 0.20f };
    inline constexpr Color k_InteractionAim{ 0.40f, 0.80f, 1.00f };

    inline constexpr Color k_VitalityHigh{ 0.45f, 0.85f, 0.50f };
    inline constexpr Color k_VitalityMid{ 0.84f, 0.70f, 0.36f };
    inline constexpr Color k_VitalityLow{ 0.90f, 0.45f, 0.30f };
    inline constexpr Color k_VitalityShield{ 0.35f, 0.65f, 1.00f };

    // param fraction: Vitality from 0 to 1. Values outside are clamped.
    // return: Low to mid to high color blended along the fraction.
    constexpr auto ColorOfVitality(float fraction) -> Color
    {
        const float t = fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);

        const Color& from = t < 0.5f ? k_VitalityLow : k_VitalityMid;
        const Color& to = t < 0.5f ? k_VitalityMid : k_VitalityHigh;
        const float u = t < 0.5f ? t * 2.0f : (t - 0.5f) * 2.0f;

        return Color{
            from.R + (to.R - from.R) * u,
            from.G + (to.G - from.G) * u,
            from.B + (to.B - from.B) * u };
    }

    // return: The color of the team. Neutral grey for neutral or unlisted teams.
    constexpr auto ColorOfTeam(Common::Team::Type::Team team) -> Color
    {
        using Team = Common::Team::Type::Team;

        switch (team)
        {
        case Team::Red:     return k_TeamRed;
        case Team::Blue:    return k_TeamBlue;
        case Team::Green:   return k_TeamGreen;
        case Team::Orange:  return k_TeamOrange;
        case Team::Purple:  return k_TeamPurple;
        case Team::Gold:    return k_TeamGold;
        case Team::Brown:   return k_TeamBrown;
        case Team::Pink:    return k_TeamPink;
        case Team::Neutral:
        default:            return k_TeamNeutral;
        }
    }

    // return: The color of the team in the match recap.
    constexpr auto ColorOfRecapTeam(Common::Team::Type::Team team) -> Color
    {
        if (team == Common::Team::Type::Team::Red) return k_RecapRed;
        if (team == Common::Team::Type::Team::Blue) return k_RecapBlue;
        return ColorOfTeam(team);
    }
}