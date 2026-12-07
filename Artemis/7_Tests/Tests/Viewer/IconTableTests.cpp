#include <gtest/gtest.h>

import Blam.Runtime.Interaction.Type;
import DevTools.Viewer.Format.System;
import DevTools.Viewer.Geometry.Type;
import std;

// The generated table of the icons of the Viewer (ICN.1, D412): what GenerateIcons.py writes from Data/Icons.

namespace
{
    using Blam::Runtime::Interaction::Type::Alive::InteractionKind;
    using DevTools::Viewer::Format::System::InteractionFormater;
    using DevTools::Viewer::Geometry::Type::Icon;
    using DevTools::Viewer::Geometry::Type::IconId;
    using DevTools::Viewer::Geometry::Type::IconOf;
    using DevTools::Viewer::Geometry::Type::k_IconCount;

    auto Cross(const Icon& icon, std::uint16_t a, std::uint16_t b, std::uint16_t c) -> float
    {
        const auto& va = icon.Vertices[a];
        const auto& vb = icon.Vertices[b];
        const auto& vc = icon.Vertices[c];
        return (vb.X - va.X) * (vc.Y - va.Y) - (vb.Y - va.Y) * (vc.X - va.X);
    }
}

TEST(IconTableTests, HasTheNineIcons)
{
    EXPECT_EQ(k_IconCount, 11u);
    EXPECT_EQ(static_cast<std::size_t>(IconId::TakeHealthStation) + 1, k_IconCount);
}

TEST(IconTableTests, TheGrenadeIsOneDiamond)
{
    EXPECT_EQ(IconOf(IconId::Grenade).Contours.size(), 1u);
    EXPECT_EQ(IconOf(IconId::Grenade).Vertices.size(), 4u);
    EXPECT_EQ(IconOf(IconId::Grenade).Indices.size(), 6u);
}

TEST(IconTableTests, EveryIconHasTrianglesAndContours)
{
    for (std::size_t i = 0; i < k_IconCount; ++i)
    {
        const Icon& icon = IconOf(static_cast<IconId>(i));
        EXPECT_GE(icon.Vertices.size(), 3u) << i;
        EXPECT_GT(icon.Indices.size(), 0u) << i;
        EXPECT_EQ(icon.Indices.size() % 3, 0u) << i;
        EXPECT_GT(icon.Contours.size(), 0u) << i;
    }
}

TEST(IconTableTests, EveryVertexIsInTheUnitSquareOfTheIcon)
{
    for (std::size_t i = 0; i < k_IconCount; ++i)
    {
        for (const auto& vertex : IconOf(static_cast<IconId>(i)).Vertices)
        {
            EXPECT_GE(vertex.X, -0.5f) << i;
            EXPECT_LE(vertex.X, 0.5f) << i;
            EXPECT_GE(vertex.Y, -0.5f) << i;
            EXPECT_LE(vertex.Y, 0.5f) << i;
        }
    }
}

TEST(IconTableTests, IndicesPointInsideTheVerticesAndEveryTriangleIsCounterClockwise)
{
    for (std::size_t i = 0; i < k_IconCount; ++i)
    {
        const Icon& icon = IconOf(static_cast<IconId>(i));
        for (std::size_t t = 0; t + 2 < icon.Indices.size(); t += 3)
        {
            const auto a = icon.Indices[t];
            const auto b = icon.Indices[t + 1];
            const auto c = icon.Indices[t + 2];
            ASSERT_LT(a, icon.Vertices.size()) << i;
            ASSERT_LT(b, icon.Vertices.size()) << i;
            ASSERT_LT(c, icon.Vertices.size()) << i;
            EXPECT_GT(Cross(icon, a, b, c), 0.0f) << i << " triangle " << t / 3;
        }
    }
}

TEST(IconTableTests, ContoursPartitionTheVerticesInOrder)
{
    for (std::size_t i = 0; i < k_IconCount; ++i)
    {
        const Icon& icon = IconOf(static_cast<IconId>(i));
        std::size_t next = 0;
        for (const auto& contour : icon.Contours)
        {
            EXPECT_EQ(contour.First, next) << i;
            EXPECT_GE(contour.Count, 3u) << i;
            next += contour.Count;
        }
        EXPECT_EQ(next, icon.Vertices.size()) << i;
    }
}

TEST(IconTableTests, TheStationIconHasAHoleContourAndTheShieldHasTwoSolidOnes)
{
    EXPECT_EQ(IconOf(IconId::TakeHealthStation).Contours.size(), 2u);
    EXPECT_EQ(IconOf(IconId::Shield).Contours.size(), 2u);
    EXPECT_EQ(IconOf(IconId::Health).Contours.size(), 1u);
}

// The one table of kind to icon (ICN.1, D412).

TEST(IconTableTests, EveryInteractionKindButNoneHasAnIcon)
{
    for (const InteractionKind kind : { InteractionKind::GrabWeapon, InteractionKind::GrabArmorAbility, InteractionKind::TakeHealthStation,
        InteractionKind::EnterVehicle, InteractionKind::Hijack, InteractionKind::GrabObjective })
    {
        EXPECT_TRUE(InteractionFormater::InteractionKindIcon(kind).has_value()) << InteractionFormater::InteractionKindToString(kind);
    }

    EXPECT_FALSE(InteractionFormater::InteractionKindIcon(InteractionKind::None).has_value());
    EXPECT_FALSE(InteractionFormater::InteractionKindIcon(static_cast<InteractionKind>(0x7F)).has_value());
}

TEST(IconTableTests, EachKindHasItsOwnIcon)
{
    EXPECT_EQ(InteractionFormater::InteractionKindIcon(InteractionKind::GrabWeapon), IconId::GrabWeapon);
    EXPECT_EQ(InteractionFormater::InteractionKindIcon(InteractionKind::GrabArmorAbility), IconId::GrabArmorAbility);
    EXPECT_EQ(InteractionFormater::InteractionKindIcon(InteractionKind::TakeHealthStation), IconId::TakeHealthStation);
    EXPECT_EQ(InteractionFormater::InteractionKindIcon(InteractionKind::EnterVehicle), IconId::EnterVehicle);
    EXPECT_EQ(InteractionFormater::InteractionKindIcon(InteractionKind::Hijack), IconId::Hijack);
    EXPECT_EQ(InteractionFormater::InteractionKindIcon(InteractionKind::GrabObjective), IconId::GrabObjective);

    std::set<IconId> seen{};
    for (const InteractionKind kind : { InteractionKind::GrabWeapon, InteractionKind::GrabArmorAbility, InteractionKind::TakeHealthStation,
        InteractionKind::EnterVehicle, InteractionKind::Hijack, InteractionKind::GrabObjective })
    {
        seen.insert(*InteractionFormater::InteractionKindIcon(kind));
    }
    EXPECT_EQ(seen.size(), 6u);
}