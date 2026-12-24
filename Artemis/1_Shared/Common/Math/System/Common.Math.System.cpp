module Common.Math.System;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Pose;
    using Common::Math::Type::PoseSource;
    using Common::Math::Type::RenderPose;
    using Common::Math::Type::TwoBones;
    using Common::Math::Type::Vec3;
    using Common::Math::Type::Vec4;

    using Common::Math::Type::k_WorldUp;

    // Added to the shortest reach of two bones, so the end is never on the root.
    constexpr float k_ShortestReach{ 1.0e-5f };

    constexpr Vec3 k_WorldX{ 1.0f, 0.0f, 0.0f };
    constexpr float k_ParallelEpsilon{ 1e-4f };

    // A vector or a quaternion shorter than this cannot be normalized.
    constexpr double k_DegenerateLength{ 1e-12 };

    // Cosine of the angle under which slerp blends in a line: the sine of a smaller angle is too small to divide by.
    constexpr double k_SlerpLinearCosine{ 0.9995 };

    // Two directions this close to opposite (radians) have a cross product too small to be an axis.
    constexpr double k_OppositeAngle{ 1e-3 };

    auto IsFinitePose(const Pose& pose) -> bool
    {
        return Common::Math::System::IsFinite(pose.Position) && Common::Math::System::IsFinite(pose.Forward) &&
            Common::Math::System::IsFinite(pose.Up);
    }

    // Rows of the rotation of a pose: forward, left and up. Left is up x forward, as the engine places its objects (Z up).
    auto AxesOf(const Pose& pose) -> std::array<Vec3, 3>
    {
        return { pose.Forward, Common::Math::System::Cross(pose.Up, pose.Forward), pose.Up };
    }
}

namespace Common::Math::System
{
    auto Add(const Vec3& a, const Vec3& b) -> Vec3
    {
        return { a.X + b.X, a.Y + b.Y, a.Z + b.Z };
    }

    auto Subtract(const Vec3& a, const Vec3& b) -> Vec3
    {
        return { a.X - b.X, a.Y - b.Y, a.Z - b.Z };
    }

    auto Scale(const Vec3& v, float scalar) -> Vec3
    {
        return { v.X * scalar, v.Y * scalar, v.Z * scalar };
    }

    auto Rotate(const Vec4& quaternion, const Vec3& v) -> Vec3
    {
        const Vec3 q{ quaternion.X, quaternion.Y, quaternion.Z };
        const Vec3 t{ Scale(Cross(q, v), 2.0f) };
        return Add(Add(v, Scale(t, quaternion.W)), Cross(q, t));
    }

    auto QuaternionOfRotation(const std::array<float, 9>& rotation) -> std::array<double, 4>
    {
        // basis[axis] is the image of the local axis (a row of the matrix), unit length.
        std::array<std::array<double, 3>, 3> basis{};
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            std::array<double, 3> vector{ rotation[axis * 3], rotation[(axis * 3) + 1], rotation[(axis * 3) + 2] };
            const double length{ std::sqrt((vector[0] * vector[0]) + (vector[1] * vector[1]) + (vector[2] * vector[2])) };
            if (!std::isfinite(length) || length < k_DegenerateLength)
            {
                vector = { 0.0, 0.0, 0.0 };
                vector[axis] = 1.0;
            }
            else
            {
                for (double& component : vector) component /= length;
            }
            basis[axis] = vector;
        }

        // The matrix R has the basis vectors as columns: R(row, column) = basis[column][row].
        const auto r{ [&](std::size_t row, std::size_t column) { return basis[column][row]; } };
        const double trace{ r(0, 0) + r(1, 1) + r(2, 2) };
        double w{};
        double x{};
        double y{};
        double z{};

        if (trace > 0.0)
        {
            const double s{ std::sqrt(trace + 1.0) * 2.0 };
            w = 0.25 * s;
            x = (r(2, 1) - r(1, 2)) / s;
            y = (r(0, 2) - r(2, 0)) / s;
            z = (r(1, 0) - r(0, 1)) / s;
        }
        else if (r(0, 0) > r(1, 1) && r(0, 0) > r(2, 2))
        {
            const double s{ std::sqrt(1.0 + r(0, 0) - r(1, 1) - r(2, 2)) * 2.0 };
            w = (r(2, 1) - r(1, 2)) / s;
            x = 0.25 * s;
            y = (r(0, 1) + r(1, 0)) / s;
            z = (r(0, 2) + r(2, 0)) / s;
        }
        else if (r(1, 1) > r(2, 2))
        {
            const double s{ std::sqrt(1.0 + r(1, 1) - r(0, 0) - r(2, 2)) * 2.0 };
            w = (r(0, 2) - r(2, 0)) / s;
            x = (r(0, 1) + r(1, 0)) / s;
            y = 0.25 * s;
            z = (r(1, 2) + r(2, 1)) / s;
        }
        else
        {
            const double s{ std::sqrt(1.0 + r(2, 2) - r(0, 0) - r(1, 1)) * 2.0 };
            w = (r(1, 0) - r(0, 1)) / s;
            x = (r(0, 2) + r(2, 0)) / s;
            y = (r(1, 2) + r(2, 1)) / s;
            z = 0.25 * s;
        }

        std::array<double, 4> quaternion{ x, y, z, w };
        const double norm{ std::sqrt((x * x) + (y * y) + (z * z) + (w * w)) };
        if (!std::isfinite(norm) || norm < k_DegenerateLength) return { 0.0, 0.0, 0.0, 1.0 };

        for (double& component : quaternion) component /= norm;
        return quaternion;
    }

    auto RotationOfQuaternion(const std::array<double, 4>& quaternion) -> std::array<float, 9>
    {
        const double x{ quaternion[0] };
        const double y{ quaternion[1] };
        const double z{ quaternion[2] };
        const double w{ quaternion[3] };

        // R(row, column), and the matrix keeps the columns (the basis vectors) one after the other.
        const std::array<std::array<double, 3>, 3> r{ {
            { 1.0 - (2.0 * ((y * y) + (z * z))), 2.0 * ((x * y) - (z * w)), 2.0 * ((x * z) + (y * w)) },
            { 2.0 * ((x * y) + (z * w)), 1.0 - (2.0 * ((x * x) + (z * z))), 2.0 * ((y * z) - (x * w)) },
            { 2.0 * ((x * z) - (y * w)), 2.0 * ((y * z) + (x * w)), 1.0 - (2.0 * ((x * x) + (y * y))) } } };

        std::array<float, 9> matrix{};
        for (std::size_t column{ 0 }; column < 3; ++column)
        {
            for (std::size_t row{ 0 }; row < 3; ++row) matrix[(column * 3) + row] = static_cast<float>(r[row][column]);
        }

        return matrix;
    }

    auto Slerp(const std::array<double, 4>& a, const std::array<double, 4>& b, double fraction) -> std::array<double, 4>
    {
        // q and -q are the same rotation: going to whichever of the two is closer takes the shorter arc.
        double dot{ (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]) + (a[3] * b[3]) };
        const double sign{ dot < 0.0 ? -1.0 : 1.0 };
        dot *= sign;

        double weightA{ 1.0 - fraction };
        double weightB{ fraction };
        if (dot < k_SlerpLinearCosine)
        {
            const double angle{ std::acos((std::min)(dot, 1.0)) };
            const double sine{ std::sin(angle) };
            weightA = std::sin((1.0 - fraction) * angle) / sine;
            weightB = std::sin(fraction * angle) / sine;
        }

        std::array<double, 4> blended{};
        for (std::size_t index{ 0 }; index < 4; ++index) blended[index] = (weightA * a[index]) + (weightB * sign * b[index]);

        const double norm{ std::sqrt((blended[0] * blended[0]) + (blended[1] * blended[1]) + (blended[2] * blended[2]) + (blended[3] * blended[3])) };
        if (!std::isfinite(norm) || norm < k_DegenerateLength) return a;

        for (double& component : blended) component /= norm;
        return blended;
    }

    auto MultiplyQuaternions(const std::array<double, 4>& a, const std::array<double, 4>& b) -> std::array<double, 4>
    {
        return { (a[3] * b[0]) + (a[0] * b[3]) + (a[1] * b[2]) - (a[2] * b[1]),
            (a[3] * b[1]) - (a[0] * b[2]) + (a[1] * b[3]) + (a[2] * b[0]),
            (a[3] * b[2]) + (a[0] * b[1]) - (a[1] * b[0]) + (a[2] * b[3]),
            (a[3] * b[3]) - (a[0] * b[0]) - (a[1] * b[1]) - (a[2] * b[2]) };
    }

    auto InverseQuaternion(const std::array<double, 4>& quaternion) -> std::array<double, 4>
    {
        return { -quaternion[0], -quaternion[1], -quaternion[2], quaternion[3] };
    }

    auto QuaternionAbout(const Vec3& axis, double radians) -> std::array<double, 4>
    {
        const double x{ axis.X };
        const double y{ axis.Y };
        const double z{ axis.Z };
        const double length{ std::sqrt((x * x) + (y * y) + (z * z)) };
        if (!std::isfinite(length) || length < k_DegenerateLength) return { 0.0, 0.0, 0.0, 1.0 };

        const double sine{ std::sin(radians / 2.0) / length };
        return { x * sine, y * sine, z * sine, std::cos(radians / 2.0) };
    }

    auto Turn(const std::array<double, 4>& quaternion, const Vec3& v) -> Vec3
    {
        const std::array<double, 4> turned{ MultiplyQuaternions(MultiplyQuaternions(quaternion, { v.X, v.Y, v.Z, 0.0 }), InverseQuaternion(quaternion)) };
        return { static_cast<float>(turned[0]), static_cast<float>(turned[1]), static_cast<float>(turned[2]) };
    }

    auto QuaternionBetween(const Vec3& a, const Vec3& b) -> std::array<double, 4>
    {
        const Vec3 axis{ Cross(a, b) };
        const double angle{ std::atan2(static_cast<double>(Length(axis)), static_cast<double>(Dot(a, b))) };
        if (angle < std::numbers::pi - k_OppositeAngle) return QuaternionAbout(axis, angle);

        const Vec3 across{ Cross(a, k_WorldUp) };
        return QuaternionAbout(Dot(across, across) > k_ParallelEpsilon * Dot(a, a) ? across : Cross(a, k_WorldX), angle);
    }

    auto AngleAbout(const std::array<double, 4>& quaternion, const Vec3& axis) -> double
    {
        const double along{ (quaternion[0] * axis.X) + (quaternion[1] * axis.Y) + (quaternion[2] * axis.Z) };
        // note: A quaternion and its opposite are the same turn, so the one with a positive last part gives the short way around.
        return quaternion[3] < 0.0 ? 2.0 * std::atan2(-along, -quaternion[3]) : 2.0 * std::atan2(along, quaternion[3]);
    }

    auto SolveTwoBones(const Vec3& root, const Vec3& target, const Vec3& pole, float upper, float lower, float maxStretch, const Vec3& fallback) -> TwoBones
    {
        const Vec3 way{ Normalize(Subtract(target, root), Normalize(pole)) };
        const float shortest{ std::abs(upper - lower) + k_ShortestReach };
        const float distance{ std::clamp(Distance(target, root), shortest, (std::max)((upper + lower) * maxStretch, shortest + k_ShortestReach)) };
        const float along{ ((upper * upper) - (lower * lower) + (distance * distance)) / (2.0f * distance) };
        const float out{ std::sqrt((std::max)((upper * upper) - (along * along), 0.0f)) };

        // note: A side along the way would change the length of the bones, so the first one with a part across it is taken.
        Vec3 side{};
        for (const Vec3& asked : { pole, fallback, k_WorldUp, k_WorldX })
        {
            side = Normalize(Subtract(asked, Scale(way, Dot(asked, way))), Vec3{});
            if (Length(side) > 0.0f) break;
        }
        return TwoBones{ .Middle = Add(Add(root, Scale(way, along)), Scale(side, out)), .End = Add(root, Scale(way, distance)) };
    }

    auto Dot(const Vec3& a, const Vec3& b) -> float
    {
        return a.X * b.X + a.Y * b.Y + a.Z * b.Z;
    }

    auto Cross(const Vec3& a, const Vec3& b) -> Vec3
    {
        return {
            a.Y * b.Z - a.Z * b.Y,
            a.Z * b.X - a.X * b.Z,
            a.X * b.Y - a.Y * b.X
        };
    }

    auto Length(const Vec3& v) -> float
    {
        return std::sqrt(Dot(v, v));
    }

    auto IsFinite(const Vec3& v) -> bool
    {
        return std::isfinite(v.X) && std::isfinite(v.Y) && std::isfinite(v.Z);
    }

    auto Distance(const Vec3& a, const Vec3& b) -> float
    {
        return Length(Subtract(a, b));
    }

    auto TransformPoint3x4(const Vec3& point, const float* matrix) -> Vec3
    {
        return {
            point.X * matrix[0] + point.Y * matrix[3] + point.Z * matrix[6] + matrix[9],
            point.X * matrix[1] + point.Y * matrix[4] + point.Z * matrix[7] + matrix[10],
            point.X * matrix[2] + point.Y * matrix[5] + point.Z * matrix[8] + matrix[11] };
    }

    auto Normalize(const Vec3& v, const Vec3& fallback) -> Vec3
    {
        const float length = Length(v);
        if (length < 1e-6f) return fallback;

        return Scale(v, 1.0f / length);
    }

    auto BuildFrame(const Vec3& forwardIn, Vec3& outForward, Vec3& outRight,
        Vec3& outUp, const Vec3& normalizeFallback) -> void
    {
        outForward = Normalize(forwardIn, normalizeFallback);

        Vec3 right = Cross(outForward, k_WorldUp);

        if (Dot(right, right) < k_ParallelEpsilon)
        {
            right = Cross(outForward, k_WorldX);
        }

        outRight = Normalize(right, normalizeFallback);
        outUp = Cross(outRight, outForward);
    }

    auto BlendPose(const Pose& a, const Pose& b, float t) -> Pose
    {
        Pose result{};
        result.Position = Add(a.Position, Scale(Subtract(b.Position, a.Position), t));

        const Vec3 forward{ Add(a.Forward, Scale(Subtract(b.Forward, a.Forward), t)) };
        const Vec3 up{ Add(a.Up, Scale(Subtract(b.Up, a.Up), t)) };

        // note: The blend of two unit vectors is not a unit vector, and the two blended axes are no longer at right angles.
        result.Forward = Normalize(forward, a.Forward);
        result.Up = Normalize(Subtract(up, Scale(result.Forward, Dot(up, result.Forward))), a.Up);
        return result;
    }

    auto ResolveRenderPose(const Pose& previous, const std::optional<Pose>& newer, const std::optional<Pose>& older,
        float fraction, float snapDistance) -> RenderPose
    {
        const RenderPose unchanged{ .Value = previous, .Source = PoseSource::None };

        if (!std::isfinite(fraction) || fraction < 0.0f || fraction > 1.0f || !IsFinitePose(previous)) return unchanged;

        if (newer)
        {
            if (!IsFinitePose(*newer) || Distance(previous.Position, newer->Position) > snapDistance) return unchanged;
            return RenderPose{ .Value = BlendPose(previous, *newer, fraction), .Source = PoseSource::Exact };
        }

        if (older)
        {
            if (!IsFinitePose(*older) || Distance(older->Position, previous.Position) > snapDistance) return unchanged;
            return RenderPose{ .Value = BlendPose(*older, previous, 1.0f + fraction), .Source = PoseSource::Extrapolated };
        }

        return unchanged;
    }

    auto MovePose3x4(const Pose& from, const Pose& to) -> std::array<float, 12>
    {
        const std::array<Vec3, 3> source{ AxesOf(from) };
        const std::array<Vec3, 3> target{ AxesOf(to) };

        const auto component = [](const Vec3& v, std::size_t index) -> float
        {
            return index == 0 ? v.X : index == 1 ? v.Y : v.Z;
        };

        std::array<float, 12> matrix{};

        // note: A point has the coordinates c(i) along the axes of 'from' and goes to the same c(i) along the axes of 'to': row j is the sum over i of source(i)[j] * target(i).
        for (std::size_t row{ 0 }; row < 3; ++row)
        {
            for (std::size_t column{ 0 }; column < 3; ++column)
            {
                float sum{ 0.0f };
                for (std::size_t axis{ 0 }; axis < 3; ++axis) sum += component(source[axis], row) * component(target[axis], column);
                matrix[row * 3 + column] = sum;
            }
        }

        // note: The translation is still zero here, so this is the position of 'from' turned by the matrix.
        const Vec3 moved{ TransformPoint3x4(from.Position, matrix.data()) };
        matrix[9] = to.Position.X - moved.X;
        matrix[10] = to.Position.Y - moved.Y;
        matrix[11] = to.Position.Z - moved.Z;
        return matrix;
    }

    auto MoveRowMajor3x4(const std::array<float, 12>& rowMajor, const std::array<float, 12>& move) -> std::array<float, 12>
    {
        std::array<float, 12> result{};

        // note: Output c of 'move' is the sum over i of input(i) * move[i * 3 + c] plus move[9 + c]. Input(i) is row i of 'rowMajor'.
        for (std::size_t c{ 0 }; c < 3; ++c)
        {
            for (std::size_t k{ 0 }; k < 4; ++k)
            {
                float sum{ 0.0f };
                for (std::size_t i{ 0 }; i < 3; ++i) sum += move[i * 3 + c] * rowMajor[i * 4 + k];
                result[c * 4 + k] = sum;
            }

            result[c * 4 + 3] += move[9 + c];
        }

        return result;
    }
}