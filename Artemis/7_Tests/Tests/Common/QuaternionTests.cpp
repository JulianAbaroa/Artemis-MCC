#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import std;

// The rotations of Common.Math as quaternions: from and to the basis vectors of a BoneMatrix, and slerp (the theater blends with it).

namespace
{
    using Common::Math::Type::Vec3;

    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::QuaternionBetween;
    using Common::Math::System::QuaternionOfRotation;
    using Common::Math::System::RotationOfQuaternion;
    using Common::Math::System::Slerp;
    using Common::Math::System::Turn;

    using Quaternion = std::array<double, 4>;

    constexpr double k_Near{ 1e-6 };
    constexpr double k_HalfSqrt2{ 0.70710678118654752440 };

    // return: The angle in radians of the rotation from a to b (q and -q are the same rotation).
    auto AngleBetween(const Quaternion& a, const Quaternion& b) -> double
    {
        const double dot{ (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]) + (a[3] * b[3]) };
        return 2.0 * std::acos((std::min)(std::abs(dot), 1.0));
    }

    // return: The unit quaternion of a turn of angle radians about the unit axis.
    auto Turn(double x, double y, double z, double angle) -> Quaternion
    {
        const double sine{ std::sin(angle / 2.0) };
        return { x * sine, y * sine, z * sine, std::cos(angle / 2.0) };
    }

    auto ExpectSameRotation(const Quaternion& actual, const Quaternion& expected) -> void
    {
        EXPECT_NEAR(AngleBetween(actual, expected), 0.0, 1e-5);
    }
}

TEST(QuaternionTests, TheIdentityMatrixIsTheIdentityQuaternion)
{
    const Quaternion quaternion{ QuaternionOfRotation({ 1, 0, 0, 0, 1, 0, 0, 0, 1 }) };

    EXPECT_NEAR(quaternion[0], 0.0, k_Near);
    EXPECT_NEAR(quaternion[1], 0.0, k_Near);
    EXPECT_NEAR(quaternion[2], 0.0, k_Near);
    EXPECT_NEAR(quaternion[3], 1.0, k_Near);
}

TEST(QuaternionTests, AQuarterTurnAboutZTakesXToY)
{
    // The image of x is y and the image of y is -x, one basis vector after the other.
    const Quaternion quaternion{ QuaternionOfRotation({ 0, 1, 0, -1, 0, 0, 0, 0, 1 }) };
    ExpectSameRotation(quaternion, { 0.0, 0.0, k_HalfSqrt2, k_HalfSqrt2 });

    const std::array<float, 9> matrix{ RotationOfQuaternion({ 0.0, 0.0, k_HalfSqrt2, k_HalfSqrt2 }) };
    const std::array<float, 9> expected{ 0, 1, 0, -1, 0, 0, 0, 0, 1 };
    for (std::size_t index{ 0 }; index < matrix.size(); ++index) EXPECT_NEAR(matrix[index], expected[index], k_Near) << index;
}

TEST(QuaternionTests, AMatrixComesBackFromItsQuaternionWithAnyScale)
{
    std::mt19937 random{ 29 };
    std::normal_distribution<double> gauss{ 0.0, 1.0 };
    for (int round{ 0 }; round < 200; ++round)
    {
        Quaternion turn{ gauss(random), gauss(random), gauss(random), gauss(random) };
        const double norm{ std::sqrt((turn[0] * turn[0]) + (turn[1] * turn[1]) + (turn[2] * turn[2]) + (turn[3] * turn[3])) };
        for (double& component : turn) component /= norm;

        std::array<float, 9> scaled{ RotationOfQuaternion(turn) };
        for (float& component : scaled) component *= 3.5f;

        ExpectSameRotation(QuaternionOfRotation(scaled), turn);
    }
}

TEST(QuaternionTests, AMatrixThatIsNotFiniteGivesARotation)
{
    const float nan{ std::numeric_limits<float>::quiet_NaN() };
    const Quaternion quaternion{ QuaternionOfRotation({ nan, nan, nan, 0, 0, 0, 0, 0, 0 }) };

    ExpectSameRotation(quaternion, { 0.0, 0.0, 0.0, 1.0 });
}

TEST(QuaternionTests, SlerpGivesTheEndsAndTurnsAtAConstantRate)
{
    const Quaternion from{ Turn(0.0, 0.0, 1.0, 0.0) };
    const Quaternion to{ Turn(0.0, 0.0, 1.0, 2.0) };

    ExpectSameRotation(Slerp(from, to, 0.0), from);
    ExpectSameRotation(Slerp(from, to, 1.0), to);
    ExpectSameRotation(Slerp(from, to, 0.25), Turn(0.0, 0.0, 1.0, 0.5));
    ExpectSameRotation(Slerp(from, to, 0.5), Turn(0.0, 0.0, 1.0, 1.0));
}

TEST(QuaternionTests, SlerpTakesTheShorterArcWhenTheSignsDiffer)
{
    const Quaternion from{ Turn(1.0, 0.0, 0.0, 0.2) };
    Quaternion to{ Turn(1.0, 0.0, 0.0, 0.6) };
    for (double& component : to) component = -component;

    const Quaternion half{ Slerp(from, to, 0.5) };
    ExpectSameRotation(half, Turn(1.0, 0.0, 0.0, 0.4));
    EXPECT_NEAR(std::sqrt((half[0] * half[0]) + (half[1] * half[1]) + (half[2] * half[2]) + (half[3] * half[3])), 1.0, k_Near);
}

TEST(QuaternionTests, SlerpOfTwoCloseRotationsIsUnitAndBetweenThem)
{
    const Quaternion from{ Turn(0.0, 1.0, 0.0, 0.5) };
    const Quaternion to{ Turn(0.0, 1.0, 0.0, 0.5001) };
    const Quaternion half{ Slerp(from, to, 0.5) };

    ExpectSameRotation(half, Turn(0.0, 1.0, 0.0, 0.50005));
    EXPECT_NEAR(std::sqrt((half[0] * half[0]) + (half[1] * half[1]) + (half[2] * half[2]) + (half[3] * half[3])), 1.0, k_Near);
}

TEST(QuaternionTests, AProductTurnsByTheSecondAndThenByTheFirst)
{
    const std::array<double, 4> aboutX{ QuaternionAbout(Vec3{ 2, 0, 0 }, std::numbers::pi / 2.0) };
    const std::array<double, 4> aboutZ{ QuaternionAbout(Vec3{ 0, 0, 1 }, std::numbers::pi / 2.0) };
    const Vec3 turned{ Turn(MultiplyQuaternions(aboutZ, aboutX), Vec3{ 0, 1, 0 }) };
    EXPECT_NEAR(turned.X, 0.0f, 1e-6f);
    EXPECT_NEAR(turned.Y, 0.0f, 1e-6f);
    EXPECT_NEAR(turned.Z, 1.0f, 1e-6f);

    const Vec3 back{ Turn(MultiplyQuaternions(InverseQuaternion(aboutX), aboutX), Vec3{ 1, 2, 3 }) };
    EXPECT_NEAR(back.Y, 2.0f, 1e-6f);
    EXPECT_NEAR(back.Z, 3.0f, 1e-6f);
}

TEST(QuaternionTests, TheTurnBetweenTwoDirectionsTakesOneToTheOther)
{
    for (const auto& [from, to] : { std::pair{ Vec3{ 1, 0, 0 }, Vec3{ 0, 3, 0 } }, std::pair{ Vec3{ 1, 0, 0 }, Vec3{ -1, 0, 0 } }, std::pair{ Vec3{ 0, 0, 1 }, Vec3{ 0, 0, -1 } },
        std::pair{ Vec3{ 0, 1, 0 }, Vec3{ 0, 1, 0 } } })
    {
        const Vec3 turned{ Turn(QuaternionBetween(from, to), from) };
        EXPECT_NEAR(turned.X, std::clamp(to.X, -1.0f, 1.0f), 1e-6f);
        EXPECT_NEAR(turned.Y, std::clamp(to.Y, -1.0f, 1.0f), 1e-6f);
        EXPECT_NEAR(turned.Z, std::clamp(to.Z, -1.0f, 1.0f), 1e-6f);
    }
    EXPECT_EQ(QuaternionBetween(Vec3{}, Vec3{ 1, 0, 0 }), (std::array<double, 4>{ 0.0, 0.0, 0.0, 1.0 }));
}