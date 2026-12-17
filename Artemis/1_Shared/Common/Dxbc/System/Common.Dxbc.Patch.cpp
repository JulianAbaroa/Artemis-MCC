module Common.Dxbc.System;

import Common.Dxbc.Type;
import std;

namespace
{
    using Common::Dxbc::Type::DxbcChunk;
    using Common::Dxbc::Type::DxbcPatch;
    using Common::Dxbc::Type::DxbcPatchError;
    using Common::Dxbc::Type::DxbcValidation;

    using Common::Dxbc::Type::k_DxbcChunkHeaderBytes;
    using Common::Dxbc::Type::k_DxbcHeaderBytes;

    // Opcodes of Shader Model 4 and 5 (the numbers of the format).
    constexpr std::uint32_t k_OpIadd{ 30 };
    constexpr std::uint32_t k_OpImul{ 38 };
    constexpr std::uint32_t k_OpCustomData{ 53 };
    constexpr std::uint32_t k_OpDclConstantBuffer{ 89 };
    constexpr std::uint32_t k_OpDclInputSgv{ 96 };
    constexpr std::uint32_t k_OpDclOutput{ 101 };
    constexpr std::uint32_t k_OpDclOutputSgv{ 103 };
    constexpr std::uint32_t k_OpDclTemps{ 104 };
    constexpr std::uint32_t k_OpDclIndexableTemp{ 105 };
    constexpr std::uint32_t k_FirstDeclaration{ 88 };
    constexpr std::uint32_t k_LastDeclaration{ 106 };
    constexpr std::uint32_t k_FirstDeclaration11{ 143 };
    constexpr std::uint32_t k_LastDeclaration11{ 165 };
    constexpr std::uint32_t k_OpDclGsInstanceCount{ 206 };

    // Layout of the first token of an instruction.
    constexpr std::uint32_t k_OpcodeMask{ (1u << 11) - 1 };
    constexpr std::uint32_t k_LengthShift{ 24 };
    constexpr std::uint32_t k_LengthMask{ (1u << 7) - 1 };
    constexpr std::uint32_t k_ExtendedBit{ 1u << 31 };
    constexpr std::uint32_t k_DynamicIndexedBit{ 1u << 11 };
    constexpr std::uint32_t k_MaxInstructionTokens{ 127 };

    // Layout of an operand token.
    constexpr std::uint32_t k_ComponentsMask{ 3 };
    constexpr std::uint32_t k_Components4{ 2 };
    constexpr std::uint32_t k_SelectionShift{ 2 };
    constexpr std::uint32_t k_SelectionMask{ 3 };
    constexpr std::uint32_t k_SelectMask{ 0 };
    constexpr std::uint32_t k_SelectSwizzle{ 1 };
    constexpr std::uint32_t k_SelectOne{ 2 };
    constexpr std::uint32_t k_ComponentShift{ 4 };
    constexpr std::uint32_t k_ComponentFieldMask{ (1u << 8) - 1 };
    constexpr std::uint32_t k_TypeShift{ 12 };
    constexpr std::uint32_t k_TypeMask{ 0xFF };
    constexpr std::uint32_t k_DimensionShift{ 20 };
    constexpr std::uint32_t k_DimensionMask{ 3 };
    constexpr std::uint32_t k_RepShift{ 22 };
    constexpr std::uint32_t k_RepStride{ 3 };
    constexpr std::uint32_t k_RepMask{ 7 };

    constexpr std::uint32_t k_TypeTemp{ 0 };
    constexpr std::uint32_t k_TypeInput{ 1 };
    constexpr std::uint32_t k_TypeImmediate32{ 4 };
    constexpr std::uint32_t k_TypeImmediate64{ 5 };
    constexpr std::uint32_t k_TypeConstantBuffer{ 8 };
    constexpr std::uint32_t k_TypeNull{ 13 };

    constexpr std::uint32_t k_RepImmediate32{ 0 };
    constexpr std::uint32_t k_RepRelative{ 2 };
    constexpr std::uint32_t k_RepImmediateRelative{ 3 };

    constexpr std::uint32_t k_Swizzle4x{ 0 };
    constexpr std::uint32_t k_SwizzleReplicate{ 0x55 };
    constexpr std::uint32_t k_MaxNesting{ 2 };

    // System values and component types of the signatures.
    constexpr std::uint32_t k_NameInstanceId{ 8 };
    constexpr std::uint32_t k_ComponentUint32{ 1 };
    constexpr std::uint32_t k_MaskX{ 1 };

    // Program type of a vertex shader in the version token.
    constexpr std::uint32_t k_ProgramTypeShift{ 16 };
    constexpr std::uint32_t k_ProgramVertex{ 1 };

    constexpr std::uint32_t k_MaxConstants{ 4096 };
    constexpr std::uint32_t k_MaxInputRegisters{ 32 };
    constexpr std::uint32_t k_MaxTemps{ 4096 };
    constexpr std::size_t k_SignatureElementBytes{ 24 };
    constexpr std::size_t k_SignatureHeaderBytes{ 8 };
    constexpr std::size_t k_InstanceNameBytes{ 16 };
    constexpr std::uint32_t k_MaxCbOperands{ 3 };
    constexpr std::uint8_t k_SignaturePadding{ 0xAB };
    constexpr std::uint32_t k_VersionTypeMask{ (1u << 16) - 1 };

    constexpr std::array<char, 4> k_FourCcShex{ 'S', 'H', 'E', 'X' };
    constexpr std::array<char, 4> k_FourCcShdr{ 'S', 'H', 'D', 'R' };
    constexpr std::array<char, 4> k_FourCcIsgn{ 'I', 'S', 'G', 'N' };
    constexpr std::array<char, 4> k_FourCcIsg1{ 'I', 'S', 'G', '1' };

    // One operand of an instruction: where its tokens are and how its indices are written.
    struct Operand
    {
        std::size_t Start{ 0 };
        std::size_t End{ 0 };
        std::uint32_t Token{ 0 };
        std::uint32_t Type{ 0 };
        std::uint32_t Dimension{ 0 };
        std::array<std::uint32_t, 3> Rep{};
        std::array<std::size_t, 3> ImmediatePosition{};
        std::array<std::size_t, 3> NestedStart{};
        std::array<std::size_t, 3> NestedEnd{};
    };

    // One instruction: its length, where the operands start and the operands.
    struct Instruction
    {
        std::size_t Start{ 0 };
        std::size_t Length{ 0 };
        std::size_t OperandsStart{ 0 };
        std::vector<Operand> Operands{};
    };

    auto IsDeclaration(std::uint32_t opcode) -> bool
    {
        return opcode == k_OpCustomData || (opcode >= k_FirstDeclaration && opcode <= k_LastDeclaration)
            || (opcode >= k_FirstDeclaration11 && opcode <= k_LastDeclaration11) || opcode == k_OpDclGsInstanceCount;
    }

    auto ReadWord(std::span<const std::byte> bytes, std::size_t offset) -> std::uint32_t
    {
        std::uint32_t value{ 0 };
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    auto AppendWord(std::vector<std::byte>& bytes, std::uint32_t value) -> void
    {
        const auto size{ bytes.size() };
        bytes.resize(size + sizeof(value));
        std::memcpy(bytes.data() + size, &value, sizeof(value));
    }

    auto AppendBytes(std::vector<std::byte>& bytes, std::span<const std::byte> data) -> void
    {
        bytes.insert(bytes.end(), data.begin(), data.end());
    }

    auto SetWord(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) -> void
    {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }

    auto SameFourCc(const std::array<char, 4>& left, const std::array<char, 4>& right) -> bool
    {
        return left == right;
    }

    auto Operand4(std::uint32_t type, std::uint32_t dimension, std::uint32_t selection, std::uint32_t componentField) -> std::uint32_t
    {
        return k_Components4 | (selection << k_SelectionShift) | (componentField << k_ComponentShift) | (type << k_TypeShift) | (dimension << k_DimensionShift);
    }

    // Reads the tokens of one operand (and the operands nested in its relative indices) from pos.
    auto ParseOperand(std::span<const std::uint32_t> tokens, std::size_t pos, std::size_t limit, std::uint32_t depth, Operand& out) -> bool
    {
        if (pos >= limit || limit > tokens.size()) return false;
        out = Operand{};
        out.Start = pos;
        out.Token = tokens[pos];
        ++pos;
        out.Type = (out.Token >> k_TypeShift) & k_TypeMask;
        out.Dimension = (out.Token >> k_DimensionShift) & k_DimensionMask;
        const std::uint32_t components{ out.Token & k_ComponentsMask };
        bool extended{ (out.Token & k_ExtendedBit) != 0 };
        while (extended)
        {
            if (pos >= limit) return false;
            extended = (tokens[pos] & k_ExtendedBit) != 0;
            ++pos;
        }
        if (out.Type == k_TypeImmediate32) pos += components == k_Components4 ? 4 : (components == 1 ? 1 : 0);
        if (out.Type == k_TypeImmediate64) pos += components == k_Components4 ? 8 : (components == 1 ? 2 : 0);
        if (out.Dimension > 2 || pos > limit) return false;

        for (std::uint32_t i{ 0 }; i < out.Dimension; ++i)
        {
            const std::uint32_t rep{ (out.Token >> (k_RepShift + k_RepStride * i)) & k_RepMask };
            out.Rep[i] = rep;
            out.ImmediatePosition[i] = pos;
            if (rep > 4) return false;
            const bool hasImmediate{ rep != k_RepRelative };
            const bool hasNested{ rep >= k_RepRelative };
            if (hasImmediate) pos += (rep == 1 || rep == 4) ? 2 : 1;
            if (pos > limit) return false;
            if (hasNested)
            {
                Operand nested{};
                if (depth >= k_MaxNesting || !ParseOperand(tokens, pos, limit, depth + 1, nested)) return false;
                out.NestedStart[i] = nested.Start;
                out.NestedEnd[i] = nested.End;
                pos = nested.End;
            }
        }
        out.End = pos;
        return true;
    }

    // Reads the instruction at pos: its length, its extended tokens and its operands, which must fill it exactly.
    auto ParseInstruction(std::span<const std::uint32_t> tokens, std::size_t pos, Instruction& out) -> bool
    {
        out = Instruction{};
        out.Start = pos;
        const std::uint32_t first{ tokens[pos] };
        out.Length = (first >> k_LengthShift) & k_LengthMask;
        if (out.Length == 0 || pos + out.Length > tokens.size()) return false;
        const std::size_t end{ pos + out.Length };
        std::size_t cursor{ pos + 1 };
        bool extended{ (first & k_ExtendedBit) != 0 };
        while (extended)
        {
            if (cursor >= end) return false;
            extended = (tokens[cursor] & k_ExtendedBit) != 0;
            ++cursor;
        }
        out.OperandsStart = cursor;
        while (cursor < end)
        {
            Operand operand{};
            if (!ParseOperand(tokens, cursor, end, 0, operand)) return false;
            cursor = operand.End;
            out.Operands.push_back(operand);
        }
        return cursor == end;
    }

    auto IsPaletteOperand(std::span<const std::uint32_t> tokens, const Operand& operand, std::uint32_t slot) -> bool
    {
        return operand.Type == k_TypeConstantBuffer && operand.Dimension == 2 && operand.Rep[0] == k_RepImmediate32 && tokens[operand.ImmediatePosition[0]] == slot;
    }

    // Where the declarations end (the first instruction), or nothing when a declaration runs outside the tokens.
    auto FindDeclarationEnd(std::span<const std::uint32_t> tokens) -> std::optional<std::size_t>
    {
        std::size_t pos{ 2 };
        while (pos < tokens.size())
        {
            const std::uint32_t opcode{ tokens[pos] & k_OpcodeMask };
            if (!IsDeclaration(opcode)) return pos;
            std::size_t length{ (tokens[pos] >> k_LengthShift) & k_LengthMask };
            if (opcode == k_OpCustomData)
            {
                if (pos + 1 >= tokens.size()) return std::nullopt;
                length = tokens[pos + 1];
            }
            if (length == 0 || pos + length > tokens.size()) return std::nullopt;
            pos += length;
        }
        return pos;
    }

    auto FindChunk(const std::vector<DxbcChunk>& chunks, const std::array<char, 4>& fourCc) -> const DxbcChunk*
    {
        for (const auto& chunk : chunks)
        {
            if (SameFourCc(chunk.FourCc, fourCc)) return &chunk;
        }
        return nullptr;
    }

    auto FindShaderChunk(const std::vector<DxbcChunk>& chunks) -> const DxbcChunk*
    {
        const DxbcChunk* chunk{ FindChunk(chunks, k_FourCcShex) };
        return chunk != nullptr ? chunk : FindChunk(chunks, k_FourCcShdr);
    }

    auto ReadTokens(std::span<const std::byte> bytes, const DxbcChunk& chunk) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> tokens(chunk.Size / sizeof(std::uint32_t));
        if (!tokens.empty()) std::memcpy(tokens.data(), bytes.data() + chunk.Offset + k_DxbcChunkHeaderBytes, tokens.size() * sizeof(std::uint32_t));
        return tokens;
    }

    // return: The source form of a register operand that is written to select one component (a relative index), written as a swizzle of the same component.
    auto ToSourceTokens(std::span<const std::uint32_t> tokens, const Operand& nested) -> std::optional<std::vector<std::uint32_t>>
    {
        if (nested.Dimension != 1 || nested.Rep[0] != k_RepImmediate32 || (nested.Token & k_ExtendedBit) != 0) return std::nullopt;
        if (nested.Type != k_TypeTemp && nested.Type != k_TypeInput) return std::nullopt;
        std::vector<std::uint32_t> result(tokens.begin() + static_cast<std::ptrdiff_t>(nested.Start), tokens.begin() + static_cast<std::ptrdiff_t>(nested.End));
        const std::uint32_t selection{ (result[0] >> k_SelectionShift) & k_SelectionMask };
        if (selection == k_SelectOne)
        {
            const std::uint32_t component{ (result[0] >> k_ComponentShift) & k_SelectionMask };
            result[0] &= ~((k_SelectionMask << k_SelectionShift) | (k_ComponentFieldMask << k_ComponentShift));
            result[0] |= (k_SelectSwizzle << k_SelectionShift) | ((component * k_SwizzleReplicate) << k_ComponentShift);
        }
        else if (selection != k_SelectSwizzle)
        {
            return std::nullopt;
        }
        return result;
    }

    // One instruction `iadd tTemp.component, source, tTemp.x`.
    auto AppendIadd(std::vector<std::uint32_t>& out, std::uint32_t temp, std::uint32_t component, std::span<const std::uint32_t> source) -> void
    {
        const std::size_t length{ 1 + 2 + source.size() + 2 };
        out.push_back(k_OpIadd | (static_cast<std::uint32_t>(length) << k_LengthShift));
        out.push_back(Operand4(k_TypeTemp, 1, k_SelectMask, 1u << component));
        out.push_back(temp);
        out.insert(out.end(), source.begin(), source.end());
        out.push_back(Operand4(k_TypeTemp, 1, k_SelectSwizzle, k_Swizzle4x));
        out.push_back(temp);
    }

    // The index of the palette: the relative operand `tTemp.component`.
    auto AppendRelativeIndex(std::vector<std::uint32_t>& out, std::uint32_t temp, std::uint32_t component) -> void
    {
        out.push_back(Operand4(k_TypeTemp, 1, k_SelectOne, component));
        out.push_back(temp);
    }

    // Everything the signature needs to say about the new input.
    struct SignaturePatch
    {
        std::vector<std::byte> Data{};
        std::uint32_t Register{ 0 };
    };

    auto PatchSignature(std::span<const std::byte> bytes, const DxbcChunk& chunk) -> std::optional<SignaturePatch>
    {
        const auto data{ bytes.subspan(chunk.Offset + k_DxbcChunkHeaderBytes, chunk.Size) };
        if (data.size() < k_SignatureHeaderBytes) return std::nullopt;
        const std::uint32_t count{ ReadWord(data, 0) };
        if (ReadWord(data, sizeof(std::uint32_t)) != k_SignatureHeaderBytes) return std::nullopt;
        if (count > k_MaxInputRegisters) return std::nullopt;
        const std::size_t table{ k_SignatureHeaderBytes + k_SignatureElementBytes * count };
        if (table > data.size()) return std::nullopt;

        SignaturePatch patch{};
        constexpr std::size_t registerOffset{ 16 };
        for (std::uint32_t i{ 0 }; i < count; ++i)
        {
            patch.Register = (std::max)(patch.Register, ReadWord(data, k_SignatureHeaderBytes + k_SignatureElementBytes * i + registerOffset) + 1);
        }

        std::vector<std::byte> out{};
        AppendWord(out, count + 1);
        AppendWord(out, k_SignatureHeaderBytes);
        for (std::uint32_t i{ 0 }; i < count; ++i)
        {
            const std::size_t at{ k_SignatureHeaderBytes + k_SignatureElementBytes * i };
            AppendWord(out, ReadWord(data, at) + static_cast<std::uint32_t>(k_SignatureElementBytes));
            AppendBytes(out, data.subspan(at + sizeof(std::uint32_t), k_SignatureElementBytes - sizeof(std::uint32_t)));
        }
        const auto nameOffset{ static_cast<std::uint32_t>(data.size() + k_SignatureElementBytes) };
        AppendWord(out, nameOffset);
        AppendWord(out, 0);
        AppendWord(out, k_NameInstanceId);
        AppendWord(out, k_ComponentUint32);
        AppendWord(out, patch.Register);
        AppendWord(out, k_MaskX | (k_MaskX << 8));
        AppendBytes(out, data.subspan(table));
        constexpr std::string_view name{ "SV_InstanceID" };
        for (const char letter : name) out.push_back(static_cast<std::byte>(letter));
        out.push_back(std::byte{ 0 });
        while ((out.size() % sizeof(std::uint32_t)) != 0 || out.size() < data.size() + k_SignatureElementBytes + k_InstanceNameBytes)
        {
            out.push_back(static_cast<std::byte>(k_SignaturePadding));
        }
        patch.Data = std::move(out);
        return patch;
    }
}

namespace Common::Dxbc::System
{
    auto PatchInstancing(std::span<const std::byte> bytes, std::uint32_t slot, std::uint32_t stepFloat4s, bool isOneBone) -> DxbcPatch
    {
        DxbcPatch result{};
        const auto fail = [&result](DxbcPatchError error) -> DxbcPatch
        {
            result.Error = error;
            result.Bytes.clear();
            return std::move(result);
        };

        if (stepFloat4s == 0 || stepFloat4s > k_MaxConstants) return fail(DxbcPatchError::BadStep);
        const auto container{ ReadDxbc(bytes) };
        if (container.Error != Common::Dxbc::Type::DxbcError::None) return fail(DxbcPatchError::NotContainer);
        const auto& chunks{ container.Container.Chunks };
        const DxbcChunk* shader{ FindShaderChunk(chunks) };
        if (shader == nullptr || (shader->Size % sizeof(std::uint32_t)) != 0 || shader->Size < 2 * sizeof(std::uint32_t)) return fail(DxbcPatchError::NoShaderChunk);
        if (FindChunk(chunks, k_FourCcIsg1) != nullptr) return fail(DxbcPatchError::UnsupportedSignature);
        const DxbcChunk* signature{ FindChunk(chunks, k_FourCcIsgn) };
        if (signature == nullptr) return fail(DxbcPatchError::NoInputSignature);

        const auto tokens{ ReadTokens(bytes, *shader) };
        if (((tokens[0] >> k_ProgramTypeShift) & k_VersionTypeMask) != k_ProgramVertex) return fail(DxbcPatchError::NotVertexShader);
        if (tokens[1] != tokens.size()) return fail(DxbcPatchError::MalformedShader);

        const auto declarationEnd{ FindDeclarationEnd(tokens) };
        if (!declarationEnd) return fail(DxbcPatchError::MalformedShader);

        // The declarations: the buffer of the palette, the temporaries and where the new input goes.
        std::optional<std::size_t> bufferAt{};
        std::optional<std::size_t> tempsAt{};
        std::size_t inputAt{ *declarationEnd };
        for (std::size_t pos{ 2 }; pos < *declarationEnd;)
        {
            const std::uint32_t opcode{ tokens[pos] & k_OpcodeMask };
            const std::size_t length{ opcode == k_OpCustomData ? tokens[pos + 1] : ((tokens[pos] >> k_LengthShift) & k_LengthMask) };
            if (opcode == k_OpDclConstantBuffer && length == 4 && tokens[pos + 2] == slot) bufferAt = pos;
            if (opcode == k_OpDclInputSgv && length == 4 && tokens[pos + 3] == k_NameInstanceId) return fail(DxbcPatchError::AlreadyInstanced);
            if (opcode == k_OpDclTemps && length == 2) tempsAt = pos;
            if (opcode >= k_OpDclOutput && opcode <= k_OpDclIndexableTemp && inputAt == *declarationEnd) inputAt = pos;
            pos += length;
        }
        if (!bufferAt) return fail(DxbcPatchError::NoPaletteBuffer);
        const std::uint32_t temp{ tempsAt ? tokens[*tempsAt + 1] : 0 };
        if (temp >= k_MaxTemps) return fail(DxbcPatchError::NoTemps);

        const auto signaturePatch{ PatchSignature(bytes, *signature) };
        if (!signaturePatch) return fail(DxbcPatchError::UnsupportedSignature);
        if (signaturePatch->Register >= k_MaxInputRegisters) return fail(DxbcPatchError::NoRegisterLeft);
        const std::uint32_t instanceRegister{ signaturePatch->Register };

        // The new shader tokens: the version and length, the declarations, the offset of the instance and the instructions.
        std::vector<std::uint32_t> out{};
        out.reserve(tokens.size() + tokens.size() / 4 + 32);
        out.push_back(tokens[0]);
        out.push_back(0);
        for (std::size_t pos{ 2 }; pos < *declarationEnd;)
        {
            const std::uint32_t opcode{ tokens[pos] & k_OpcodeMask };
            const std::size_t length{ opcode == k_OpCustomData ? tokens[pos + 1] : ((tokens[pos] >> k_LengthShift) & k_LengthMask) };
            if (pos == inputAt)
            {
                out.push_back(k_OpDclInputSgv | (4u << k_LengthShift));
                out.push_back(Operand4(k_TypeInput, 1, k_SelectMask, k_MaskX));
                out.push_back(instanceRegister);
                out.push_back(k_NameInstanceId);
            }
            const std::size_t first{ out.size() };
            out.insert(out.end(), tokens.begin() + static_cast<std::ptrdiff_t>(pos), tokens.begin() + static_cast<std::ptrdiff_t>(pos + length));
            if (pos == *bufferAt)
            {
                out[first] |= k_DynamicIndexedBit;
                out[first + 3] = k_MaxConstants;
            }
            if (tempsAt && pos == *tempsAt) out[first + 1] = temp + 1;
            pos += length;
        }
        if (!tempsAt)
        {
            out.push_back(k_OpDclTemps | (2u << k_LengthShift));
            out.push_back(1);
        }
        if (inputAt == *declarationEnd)
        {
            out.push_back(k_OpDclInputSgv | (4u << k_LengthShift));
            out.push_back(Operand4(k_TypeInput, 1, k_SelectMask, k_MaskX));
            out.push_back(instanceRegister);
            out.push_back(k_NameInstanceId);
        }

        // imul null, tTemp.x, vInstance.xxxx, l(step, step, step, step)
        constexpr std::uint32_t instanceLength{ 1 + 1 + 2 + 2 + 5 };
        out.push_back(k_OpImul | (instanceLength << k_LengthShift));
        out.push_back(k_TypeNull << k_TypeShift);
        out.push_back(Operand4(k_TypeTemp, 1, k_SelectMask, k_MaskX));
        out.push_back(temp);
        out.push_back(Operand4(k_TypeInput, 1, k_SelectSwizzle, k_Swizzle4x));
        out.push_back(instanceRegister);
        out.push_back(k_Components4 | (k_TypeImmediate32 << k_TypeShift));
        for (int i{ 0 }; i < 4; ++i) out.push_back(stepFloat4s);
        result.AddedInstructions = 1;

        for (std::size_t pos{ *declarationEnd }; pos < tokens.size();)
        {
            Instruction instruction{};
            if (!ParseInstruction(tokens, pos, instruction)) return fail(DxbcPatchError::MalformedShader);
            std::vector<std::uint32_t> prefix{};
            std::vector<std::uint32_t> body{};
            std::uint32_t relativeUsed{ 0 };
            std::uint32_t patched{ 0 };
            for (const auto& operand : instruction.Operands)
            {
                const auto copyTokens = [&](std::size_t from, std::size_t to)
                { body.insert(body.end(), tokens.begin() + static_cast<std::ptrdiff_t>(from), tokens.begin() + static_cast<std::ptrdiff_t>(to)); };
                if (!IsPaletteOperand(tokens, operand, slot))
                {
                    copyTokens(operand.Start, operand.End);
                    continue;
                }
                const std::uint32_t rep{ operand.Rep[1] };
                if (operand.Dimension != 2 || (rep != k_RepImmediate32 && rep != k_RepRelative && rep != k_RepImmediateRelative)) return fail(DxbcPatchError::UnsupportedIndexing);
                ++patched;
                const std::uint32_t newToken{ (operand.Token & ~(k_RepMask << (k_RepShift + k_RepStride))) | (k_RepImmediateRelative << (k_RepShift + k_RepStride)) };
                body.push_back(newToken);
                copyTokens(operand.Start + 1, operand.ImmediatePosition[1]);
                body.push_back(rep == k_RepRelative ? 0u : tokens[operand.ImmediatePosition[1]]);
                if (rep == k_RepImmediate32 || isOneBone)
                {
                    AppendRelativeIndex(body, temp, 0);
                    continue;
                }
                // A relative index: tTemp.k = register + offset, k = 1, 2 or 3 for the first, second and third.
                if (relativeUsed >= k_MaxCbOperands) return fail(DxbcPatchError::TooManyOperands);
                ++relativeUsed;
                Operand nested{};
                if (!ParseOperand(tokens, operand.NestedStart[1], operand.NestedEnd[1], 0, nested)) return fail(DxbcPatchError::MalformedShader);
                const auto source{ ToSourceTokens(tokens, nested) };
                if (!source) return fail(DxbcPatchError::UnsupportedIndexing);
                AppendIadd(prefix, temp, relativeUsed, *source);
                ++result.AddedInstructions;
                AppendRelativeIndex(body, temp, relativeUsed);
            }
            const std::size_t newLength{ (instruction.OperandsStart - instruction.Start) + body.size() };
            if (newLength > k_MaxInstructionTokens) return fail(DxbcPatchError::InstructionTooLong);
            result.PatchedOperands += patched;
            out.insert(out.end(), prefix.begin(), prefix.end());
            const std::size_t first{ out.size() };
            out.insert(out.end(), tokens.begin() + static_cast<std::ptrdiff_t>(instruction.Start), tokens.begin() + static_cast<std::ptrdiff_t>(instruction.OperandsStart));
            out[first] = (out[first] & ~(k_LengthMask << k_LengthShift)) | (static_cast<std::uint32_t>(newLength) << k_LengthShift);
            out.insert(out.end(), body.begin(), body.end());
            pos += instruction.Length;
        }
        if (result.PatchedOperands == 0) return fail(DxbcPatchError::NoPaletteBuffer);
        out[1] = static_cast<std::uint32_t>(out.size());

        // The container: the header, the table of offsets and the chunks in their order, the new ones in place of the old.
        std::vector<std::byte> shaderBytes(out.size() * sizeof(std::uint32_t));
        std::memcpy(shaderBytes.data(), out.data(), shaderBytes.size());
        const std::size_t count{ chunks.size() };
        std::vector<std::byte> built(k_DxbcHeaderBytes + count * sizeof(std::uint32_t));
        std::memcpy(built.data(), bytes.data(), k_DxbcHeaderBytes);
        for (std::size_t i{ 0 }; i < count; ++i)
        {
            while ((built.size() % sizeof(std::uint32_t)) != 0) built.push_back(std::byte{ 0 });
            SetWord(built, k_DxbcHeaderBytes + i * sizeof(std::uint32_t), static_cast<std::uint32_t>(built.size()));
            const auto& chunk{ chunks[i] };
            std::span<const std::byte> data{ bytes.subspan(chunk.Offset + k_DxbcChunkHeaderBytes, chunk.Size) };
            if (&chunk == shader) data = shaderBytes;
            if (&chunk == signature) data = signaturePatch->Data;
            AppendBytes(built, bytes.subspan(chunk.Offset, sizeof(std::uint32_t)));
            AppendWord(built, static_cast<std::uint32_t>(data.size()));
            AppendBytes(built, data);
        }
        constexpr std::size_t totalSizeOffset{ 24 };
        SetWord(built, totalSizeOffset, static_cast<std::uint32_t>(built.size()));
        const auto checksum{ ComputeDxbcChecksum(built) };
        if (!checksum) return fail(DxbcPatchError::NotContainer);
        constexpr std::size_t checksumOffset{ 4 };
        std::memcpy(built.data() + checksumOffset, checksum->Bytes.data(), checksum->Bytes.size());

        result.Bytes = std::move(built);
        result.InstanceRegister = instanceRegister;
        result.TempRegister = temp;
        return result;
    }

    auto ValidateDxbc(std::span<const std::byte> bytes) -> DxbcValidation
    {
        const auto container{ ReadDxbc(bytes) };
        if (container.Error != Common::Dxbc::Type::DxbcError::None) return DxbcValidation::BadContainer;
        if (container.Container.TotalSize != bytes.size()) return DxbcValidation::SizeMismatch;
        const auto checksum{ ComputeDxbcChecksum(bytes) };
        if (!checksum || !(*checksum == container.Container.Checksum)) return DxbcValidation::BadChecksum;
        const DxbcChunk* shader{ FindShaderChunk(container.Container.Chunks) };
        if (shader == nullptr || (shader->Size % sizeof(std::uint32_t)) != 0 || shader->Size < 2 * sizeof(std::uint32_t)) return DxbcValidation::NoShaderChunk;
        const auto tokens{ ReadTokens(bytes, *shader) };
        if (tokens[1] != tokens.size()) return DxbcValidation::BadShaderLength;
        const auto declarationEnd{ FindDeclarationEnd(tokens) };
        if (!declarationEnd) return DxbcValidation::BadTokens;
        for (std::size_t pos{ *declarationEnd }; pos < tokens.size();)
        {
            Instruction instruction{};
            if (!ParseInstruction(tokens, pos, instruction)) return DxbcValidation::BadTokens;
            pos += instruction.Length;
        }
        return DxbcValidation::Valid;
    }

    auto DescribeDxbcValidation(DxbcValidation validation) -> std::string_view
    {
        switch (validation)
        {
        case DxbcValidation::Valid: return "valid";
        case DxbcValidation::BadContainer: return "container not readable";
        case DxbcValidation::SizeMismatch: return "total size does not match the bytes";
        case DxbcValidation::BadChecksum: return "checksum does not match";
        case DxbcValidation::NoShaderChunk: return "no shader chunk";
        case DxbcValidation::BadShaderLength: return "shader length token does not match the chunk";
        case DxbcValidation::BadTokens: return "instruction tokens are inconsistent";
        }
        return "unknown";
    }

    auto DescribeDxbcPatchError(DxbcPatchError error) -> std::string_view
    {
        switch (error)
        {
        case DxbcPatchError::None: return "none";
        case DxbcPatchError::BadStep: return "step out of range";
        case DxbcPatchError::NotContainer: return "not a container";
        case DxbcPatchError::NoShaderChunk: return "no shader chunk";
        case DxbcPatchError::NotVertexShader: return "not a vertex shader";
        case DxbcPatchError::NoInputSignature: return "no input signature";
        case DxbcPatchError::UnsupportedSignature: return "signature format not supported";
        case DxbcPatchError::AlreadyInstanced: return "already reads SV_InstanceID";
        case DxbcPatchError::NoPaletteBuffer: return "no constant buffer at the slot";
        case DxbcPatchError::NoTemps: return "no temporaries declared";
        case DxbcPatchError::MalformedShader: return "malformed shader tokens";
        case DxbcPatchError::UnsupportedIndexing: return "index of the palette not supported";
        case DxbcPatchError::TooManyOperands: return "too many palette operands in one instruction";
        case DxbcPatchError::InstructionTooLong: return "instruction too long";
        case DxbcPatchError::NoRegisterLeft: return "no input register left";
        }
        return "unknown";
    }
}