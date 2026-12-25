module DevTools.Viewer.Animator.System;
import :PropPlacing;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::PropPlace;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropCandidate;
    using DevTools::Viewer::Animator::Type::PropMoment;
    using DevTools::Viewer::Animator::Type::PropStretch;
    using DevTools::Viewer::Animator::Type::PropView;
    using DevTools::Viewer::Animator::Type::StretchKind;

    using Common::Math::System::Add;
    using Common::Math::System::Cross;
    using Common::Math::System::Dot;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::QuaternionOfRotation;
    using Common::Math::System::RotationOfQuaternion;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Common::Math::System::Turn;
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::k_DegreesPerRadian;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::Type::k_NoNode;
    using DevTools::Viewer::Animator::Type::k_AimSlack;
    using DevTools::Viewer::Animator::Type::k_MaxStretches;
    using DevTools::Viewer::Animator::Type::k_StretchGap;

    constexpr Vec3 k_Forward{ 1.0f, 0.0f, 0.0f };
    constexpr Vec3 k_Left{ 0.0f, 1.0f, 0.0f };
    constexpr Vec3 k_Up{ 0.0f, 0.0f, 1.0f };

    // Under this length across the floor, the forward of a place is right up or down and its yaw comes from its left.
    constexpr float k_Upright{ 1e-5f };

    // The straight line has no side to tumble over under this length.
    constexpr float k_Straight{ 1e-4f };

    auto RadiansOf(float degrees) -> double
    {
        return static_cast<double>(degrees) / static_cast<double>(k_DegreesPerRadian);
    }

    auto PositionOf(const BoneMatrix& place) -> Vec3
    {
        return Vec3{ place.Translation[0], place.Translation[1], place.Translation[2] };
    }

    auto MakePlace(const std::array<double, 4>& turn, const Vec3& position) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = RotationOfQuaternion(turn), .Translation = { position.X, position.Y, position.Z } };
    }

    // return: Something placed in the frame of a node, in the world.
    auto Compose(const BoneMatrix& node, const BoneMatrix& place) -> BoneMatrix
    {
        const std::array<double, 4> turn{ QuaternionOfRotation(node.Rotation) };
        return MakePlace(MultiplyQuaternions(turn, QuaternionOfRotation(place.Rotation)), Add(PositionOf(node), Scale(Turn(turn, PositionOf(place)), node.Scale)));
    }

    // return: A place of the world in the frame of a node: Compose brings it back.
    auto PlaceIn(const BoneMatrix& node, const BoneMatrix& place) -> BoneMatrix
    {
        const std::array<double, 4> back{ InverseQuaternion(QuaternionOfRotation(node.Rotation)) };
        const float scale{ node.Scale > 0.0f ? 1.0f / node.Scale : 1.0f };
        return MakePlace(MultiplyQuaternions(back, QuaternionOfRotation(place.Rotation)), Scale(Turn(back, Subtract(PositionOf(place), PositionOf(node))), scale));
    }

    // Where the object is at a second, going back through the stretches a place comes from.
    class PropPath
    {
    public:
        PropPath(const Prop& prop, const PropView& view) : m_Prop(prop), m_View(view) {}

        // return: Where the stretch puts the object at a second, nothing when a node is not there. The stretch before the first is the place of the object.
        auto PlaceOf(std::optional<std::size_t> index, double seconds) -> std::optional<BoneMatrix>
        {
            if (!index) return DevTools::Viewer::Animator::System::PlaceAt(m_Prop.Position, m_Prop.Turn);

            const PropStretch& stretch{ m_Prop.Stretches[*index] };
            switch (stretch.Kind)
            {
            case StretchKind::Loose:
                return DevTools::Viewer::Animator::System::PlaceAt(stretch.Position, stretch.Turn);
            case StretchKind::Attached:
            {
                const std::optional<BoneMatrix> node{ m_View.NodeAt ? m_View.NodeAt(stretch.Node, seconds) : std::nullopt };
                if (node) return Compose(*node, DevTools::Viewer::Animator::System::PlaceAt(stretch.Position, stretch.Turn));

                m_MissingNode = stretch.Node;
                return std::nullopt;
            }
            case StretchKind::Flight:
                return this->FlyFrom(this->PlaceBefore(*index), stretch, seconds);
            case StretchKind::Stay:
            case StretchKind::Hidden:
                return this->PlaceBefore(*index);
            }
            return std::nullopt;
        }

        auto GetMissingNode() const -> const std::string&
        {
            return m_MissingNode;
        }

    private:
        const Prop& m_Prop;
        const PropView& m_View;
        std::string m_MissingNode{};

        // return: Where the stretch before one is when that one starts.
        auto PlaceBefore(std::size_t index) -> std::optional<BoneMatrix>
        {
            return this->PlaceOf(index > 0 ? std::optional{ index - 1 } : std::nullopt, m_Prop.Stretches[index].Start);
        }

        auto FlyFrom(const std::optional<BoneMatrix>& from, const PropStretch& stretch, double seconds) const -> std::optional<BoneMatrix>
        {
            if (!from) return std::nullopt;

            const Vec3 start{ PositionOf(*from) };
            const Vec3 end{ stretch.IsToCamera ? m_View.Camera.value_or(start) : stretch.Position };
            const double flown{ std::clamp(seconds - stretch.Start, 0.0, static_cast<double>(stretch.Seconds)) };
            const auto share{ static_cast<float>(stretch.Seconds > 0.0f ? flown / stretch.Seconds : 1.0) };
            const Vec3 way{ Subtract(end, start) };
            const Vec3 across{ Cross(k_Up, way) };
            const Vec3 axis{ Length(across) > k_Straight ? across : k_Left };
            const Vec3 position{ Add(Add(start, Scale(way, share)), Scale(k_Up, stretch.Arc * 4.0f * share * (1.0f - share))) };
            const std::array<double, 4> tumble{ QuaternionAbout(axis, flown * stretch.Spin * 2.0 * std::numbers::pi) };
            return MakePlace(MultiplyQuaternions(tumble, QuaternionOfRotation(from->Rotation)), position);
        }
    };
}

namespace DevTools::Viewer::Animator::System
{
    auto PlaceAt(const Vec3& position, const Vec3& turn) -> BoneMatrix
    {
        const std::array<double, 4> rolled{ QuaternionAbout(k_Forward, RadiansOf(turn.X)) };
        const std::array<double, 4> pitched{ MultiplyQuaternions(QuaternionAbout(k_Left, RadiansOf(turn.Y)), rolled) };
        return MakePlace(MultiplyQuaternions(QuaternionAbout(k_Up, RadiansOf(turn.Z)), pitched), position);
    }

    auto DegreesOf(const BoneMatrix& place) -> Vec3
    {
        const std::array<float, 9>& axes{ place.Rotation };
        const float level{ std::hypot(axes[0], axes[1]) };
        const float pitch{ std::atan2(-axes[2], level) };
        // note: Straight up or down the roll and the yaw are the same turn, and it is all given to the yaw.
        const float roll{ level > k_Upright ? std::atan2(axes[5], axes[8]) : 0.0f };
        const float yaw{ level > k_Upright ? std::atan2(axes[1], axes[0]) : std::atan2(-axes[3], axes[4]) };
        return Scale(Vec3{ roll, pitch, yaw }, k_DegreesPerRadian);
    }

    auto StretchAt(const Prop& prop, double seconds) -> std::optional<std::size_t>
    {
        const auto next{ std::ranges::upper_bound(prop.Stretches, seconds, {}, [](const PropStretch& stretch) { return static_cast<double>(stretch.Start); }) };
        if (next == prop.Stretches.begin()) return std::nullopt;

        return static_cast<std::size_t>(next - prop.Stretches.begin()) - 1;
    }

    auto PlaceProp(const Prop& prop, const PropView& view) -> PropPlace
    {
        const std::optional<std::size_t> index{ StretchAt(prop, view.Seconds) };
        if (index)
        {
            const PropStretch& stretch{ prop.Stretches[*index] };
            const bool isArrived{ stretch.Kind == StretchKind::Flight && view.Seconds - stretch.Start >= stretch.Seconds };
            if (stretch.Kind == StretchKind::Hidden || (stretch.IsGone && isArrived)) return PropPlace{};
        }

        PropPath path{ prop, view };
        PropPlace found{ .Place = path.PlaceOf(index, view.Seconds) };
        if (!found.Place) found.Problem = std::format("the actor it goes with is not drawn, or has no node '{}'", path.GetMissingNode());
        return found;
    }

    auto GrabAt(const PropMoment& moment, std::string_view node) -> std::optional<PropStretch>
    {
        const std::int16_t index{ moment.Body ? FindNode(*moment.Body, node) : k_NoNode };
        if (!moment.Place || index == k_NoNode || static_cast<std::size_t>(index) >= moment.Nodes.size()) return std::nullopt;

        const BoneMatrix offset{ PlaceIn(moment.Nodes[static_cast<std::size_t>(index)], *moment.Place) };
        return PropStretch{ .Start = static_cast<float>(moment.Clock.Seconds), .Kind = StretchKind::Attached, .Node = std::string{ node }, .Position = PositionOf(offset),
            .Turn = DegreesOf(offset) };
    }

    auto PutInNode(const PropMoment& moment, std::string_view node) -> std::optional<PropStretch>
    {
        if (!moment.Body || FindNode(*moment.Body, node) == k_NoNode) return std::nullopt;

        return PropStretch{ .Start = static_cast<float>(moment.Clock.Seconds), .Kind = StretchKind::Attached, .Node = std::string{ node } };
    }

    auto PutStretch(Prop& prop, PropStretch stretch) -> bool
    {
        const auto same{ std::ranges::find_if(prop.Stretches, [&stretch](const PropStretch& kept) { return std::abs(kept.Start - stretch.Start) < k_StretchGap; }) };
        if (same != prop.Stretches.end())
        {
            stretch.Start = same->Start;
            *same = std::move(stretch);
            return true;
        }
        if (prop.Stretches.size() >= k_MaxStretches) return false;

        const auto next{ std::ranges::upper_bound(prop.Stretches, stretch.Start, {}, &PropStretch::Start) };
        prop.Stretches.insert(next, std::move(stretch));
        return true;
    }

    auto ChooseProp(std::span<const PropCandidate> candidates, const Vec3& origin, const Vec3& direction, float reach, std::uint32_t hit) -> std::uint32_t
    {
        // note: A model comes first, for the marks of the map (a spawn point) are objects that are not seen.
        const auto isBetter = [](const PropCandidate& candidate, const PropCandidate* best)
        {
            if (best == nullptr) return true;
            return candidate.HasModel != best->HasModel ? candidate.HasModel : candidate.Radius < best->Radius;
        };

        const PropCandidate* crossed{ nullptr };
        const PropCandidate* behind{ nullptr };
        const PropCandidate* nearest{ nullptr };
        float slack{ k_AimSlack };
        for (const PropCandidate& candidate : candidates)
        {
            const Vec3 way{ Subtract(candidate.Center, origin) };
            const float along{ Dot(way, direction) };
            if (along <= 0.0f || along - candidate.Radius > reach) continue;

            const float miss{ Length(Subtract(way, Scale(direction, along))) };
            if (miss <= candidate.Radius)
            {
                const PropCandidate*& best{ along <= reach ? crossed : behind };
                if (isBetter(candidate, best)) best = &candidate;
            }
            else if (candidate.HasModel && (miss - candidate.Radius) / along < slack)
            {
                slack = (miss - candidate.Radius) / along;
                nearest = &candidate;
            }
        }

        if (crossed != nullptr) return crossed->Handle;
        if (hit != k_NoHandle && std::ranges::contains(candidates, hit, &PropCandidate::Handle)) return hit;
        if (behind != nullptr) return behind->Handle;
        return nearest != nullptr ? nearest->Handle : k_NoHandle;
    }
}