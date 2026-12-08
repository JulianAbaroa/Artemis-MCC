export module Blam.Layout.Object.Type:BoneMatrix;

import std;

export namespace Blam::Layout::Object::Type::BoneMatrix
{
#pragma pack(push, 1)
    // One node matrix of an object: the block of the datum at NodeMatricesOffset holds one per node (nodes x 0x34).
    // note: Scale, then the three basis rows of the rotation (forward, left, up), then the translation, in world space.
    struct BoneMatrix
    {
        float Scale{};
        std::array<float, 9> Rotation{};
        std::array<float, 3> Translation{};
    };
    static_assert(sizeof(BoneMatrix) == 0x34, "BoneMatrix size mismatch");
#pragma pack(pop)
}