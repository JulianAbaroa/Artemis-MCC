export module Tests.Support.Pose;

import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import std;

// What the tests of the pose format, its bench and the theater share (DA0429): rotations built from a quaternion, the angle between two of them,
// objects that move from frame to frame, and a file turned into the first version of the format.

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Layout::Pose::Type::PoseBlockHeader;
    using Blam::Layout::Pose::Type::PoseBlockHeaderV1;
    using Blam::Layout::Pose::Type::PoseBlockInfoV1;
    using Blam::Layout::Pose::Type::PoseFileHeader;
    using Blam::Layout::Pose::Type::PoseFooter;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::k_PoseEndMarker;
}

export namespace Tests::Support::Pose
{
    // return: The rotation of the unit quaternion (x, y, z, w) with the layout of a BoneMatrix: the three basis vectors, one after the other.
    auto RotationOf(double x, double y, double z, double w) -> std::array<float, 9>
    {
        const double norm{ std::sqrt((x * x) + (y * y) + (z * z) + (w * w)) };
        x /= norm;
        y /= norm;
        z /= norm;
        w /= norm;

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

    // return: The unit quaternion (x, y, z, w) of a rotation with the layout of a BoneMatrix, with w not negative.
    // note: The rows are made unit first. An independent copy of the formula of the codec, so a test does not trust the code it checks.
    auto QuaternionOf(const std::array<float, 9>& matrix) -> std::array<double, 4>
    {
        std::array<std::array<double, 3>, 3> basis{};
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            const double length{ std::sqrt(std::pow(matrix[axis * 3], 2) + std::pow(matrix[(axis * 3) + 1], 2) + std::pow(matrix[(axis * 3) + 2], 2)) };
            for (std::size_t row{ 0 }; row < 3; ++row) basis[axis][row] = length > 0.0 ? matrix[(axis * 3) + row] / length : (row == axis ? 1.0 : 0.0);
        }

        const auto r{ [&](std::size_t row, std::size_t column) { return basis[column][row]; } };
        std::array<double, 4> q{};
        const double trace{ r(0, 0) + r(1, 1) + r(2, 2) };
        if (trace > 0.0)
        {
            const double s{ std::sqrt(trace + 1.0) * 2.0 };
            q = { (r(2, 1) - r(1, 2)) / s, (r(0, 2) - r(2, 0)) / s, (r(1, 0) - r(0, 1)) / s, 0.25 * s };
        }
        else if (r(0, 0) > r(1, 1) && r(0, 0) > r(2, 2))
        {
            const double s{ std::sqrt(1.0 + r(0, 0) - r(1, 1) - r(2, 2)) * 2.0 };
            q = { 0.25 * s, (r(0, 1) + r(1, 0)) / s, (r(0, 2) + r(2, 0)) / s, (r(2, 1) - r(1, 2)) / s };
        }
        else if (r(1, 1) > r(2, 2))
        {
            const double s{ std::sqrt(1.0 + r(1, 1) - r(0, 0) - r(2, 2)) * 2.0 };
            q = { (r(0, 1) + r(1, 0)) / s, 0.25 * s, (r(1, 2) + r(2, 1)) / s, (r(0, 2) - r(2, 0)) / s };
        }
        else
        {
            const double s{ std::sqrt(1.0 + r(2, 2) - r(0, 0) - r(1, 1)) * 2.0 };
            q = { (r(0, 2) + r(2, 0)) / s, (r(1, 2) + r(2, 1)) / s, 0.25 * s, (r(1, 0) - r(0, 1)) / s };
        }

        const double norm{ std::sqrt((q[0] * q[0]) + (q[1] * q[1]) + (q[2] * q[2]) + (q[3] * q[3])) };
        const double sign{ q[3] < 0.0 ? -1.0 : 1.0 };
        for (double& component : q) component = component / norm * sign;
        return q;
    }

    // return: A uniformly random rotation.
    auto RandomRotation(std::mt19937& random) -> std::array<float, 9>
    {
        std::normal_distribution<double> gauss{ 0.0, 1.0 };
        return RotationOf(gauss(random), gauss(random), gauss(random), gauss(random));
    }

    // return: The angle in radians of the rotation that takes a to b, accurate near 0 (it uses the sine and the cosine, not the arc cosine alone).
    auto AngleBetween(const std::array<float, 9>& a, const std::array<float, 9>& b) -> double
    {
        std::array<std::array<double, 3>, 3> m{};
        for (std::size_t i{ 0 }; i < 3; ++i)
        {
            for (std::size_t j{ 0 }; j < 3; ++j)
            {
                for (std::size_t k{ 0 }; k < 3; ++k) m[i][j] += static_cast<double>(a[(i * 3) + k]) * static_cast<double>(b[(j * 3) + k]);
            }
        }

        const double sine{ std::sqrt(std::pow(m[2][1] - m[1][2], 2) + std::pow(m[0][2] - m[2][0], 2) + std::pow(m[1][0] - m[0][1], 2)) };
        return std::atan2(sine, m[0][0] + m[1][1] + m[2][2] - 1.0);
    }

    auto NodeOf(const std::array<float, 9>& rotation, float x, float y, float z, float scale = 1.0f) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = scale, .Rotation = rotation, .Translation = { x, y, z } };
    }

    // return: An object with nodeCount nodes around a root at (x, y, z) with a random rotation each, the root first.
    auto MakeObject(std::uint32_t handle, std::size_t nodeCount, std::mt19937& random, float x, float y, float z) -> PoseObject
    {
        std::uniform_real_distribution<float> spread{ -1.5f, 1.5f };
        PoseObject object{ .Handle = handle, .Role = PoseRole::Biped, .Team = 1, .DefinitionIndex = 0xE0000000u + handle };
        for (std::size_t node{ 0 }; node < nodeCount; ++node)
        {
            const bool isRoot{ node == 0 };
            object.Nodes.push_back(NodeOf(RandomRotation(random), isRoot ? x : x + spread(random), isRoot ? y : y + spread(random),
                isRoot ? z : z + spread(random)));
        }

        object.Appearance = PoseAppearance{ .Colors = { 1, 2, 3, 4 }, .Regions = { 9, 8, 7 } };
        return object;
    }

    // return: Whether two frames hold the same objects, in the same order, with the same fields, nodes and appearance (bit by bit).
    auto IsSameFrame(const PoseFrame& a, const PoseFrame& b) -> bool
    {
        if (a.MatchId != b.MatchId || a.GameTick != b.GameTick || a.MapId != b.MapId || a.Objects.size() != b.Objects.size()) return false;

        for (std::size_t index{ 0 }; index < a.Objects.size(); ++index)
        {
            const PoseObject& x{ a.Objects[index] };
            const PoseObject& y{ b.Objects[index] };
            if (x.Handle != y.Handle || x.OwnerPlayer != y.OwnerPlayer || x.ParentHandle != y.ParentHandle || x.Role != y.Role || x.Part != y.Part || x.Team != y.Team ||
                x.DefinitionIndex != y.DefinitionIndex || x.Appearance != y.Appearance || x.Nodes.size() != y.Nodes.size()) return false;

            if (!x.Nodes.empty() && std::memcmp(x.Nodes.data(), y.Nodes.data(), x.Nodes.size() * sizeof(BoneMatrix)) != 0) return false;
        }
        return true;
    }

    // Moves every node of the object a little: translation by (dx, dy, dz) and the rotation by a small turn about z.
    auto Step(PoseObject& object, float dx, float dy, float dz, double turn) -> void
    {
        for (BoneMatrix& node : object.Nodes)
        {
            node.Translation[0] += dx;
            node.Translation[1] += dy;
            node.Translation[2] += dz;

            // Turn about z: the three basis vectors (rows) rotate in the xy plane.
            const float cosine{ static_cast<float>(std::cos(turn)) };
            const float sine{ static_cast<float>(std::sin(turn)) };
            for (std::size_t row{ 0 }; row < 3; ++row)
            {
                const float rx{ node.Rotation[row * 3] };
                const float ry{ node.Rotation[(row * 3) + 1] };
                node.Rotation[row * 3] = (cosine * rx) - (sine * ry);
                node.Rotation[(row * 3) + 1] = (sine * rx) + (cosine * ry);
            }
        }
    }

    // return: The file as a version 1 writer wrote it: the same compressed blocks with the 48 byte headers and the 40 byte index, no map variant.
    // note: The blocks are copied byte for byte, so it serves any test that needs a file of the first version.
    auto ToVersion1(const std::string& v2, const PoseWriterState& written, bool isFooter) -> std::string
    {
        PoseFileHeader header{};
        std::memcpy(&header, v2.data(), sizeof(header));
        header.Version = 1;

        std::string out(reinterpret_cast<const char*>(&header), sizeof(header));
        std::vector<PoseBlockInfoV1> index{};
        for (const auto& block : written.Blocks)
        {
            PoseBlockHeader modern{};
            std::memcpy(&modern, v2.data() + block.Offset, sizeof(modern));

            PoseBlockHeaderV1 old{ .Marker = modern.Marker };
            old.Info = PoseBlockInfoV1{ .Offset = out.size(), .CompressedBytes = block.CompressedBytes, .RawBytes = block.RawBytes, .FrameCount = block.FrameCount,
                .MatchId = block.MatchId, .MapId = block.MapId, .FirstTick = block.FirstTick, .LastTick = block.LastTick };
            index.push_back(old.Info);
            out.append(reinterpret_cast<const char*>(&old), sizeof(old));
            out.append(v2, block.Offset + sizeof(modern), block.CompressedBytes);
        }

        if (!isFooter) return out;

        const PoseFooter footer{ .Marker = k_PoseEndMarker, .BlockCount = static_cast<std::uint32_t>(index.size()), .IndexOffset = out.size(),
            .FrameCount = written.FrameCount };
        out.append(reinterpret_cast<const char*>(index.data()), index.size() * sizeof(PoseBlockInfoV1));
        out.append(reinterpret_cast<const char*>(&footer), sizeof(footer));
        return out;
    }
}