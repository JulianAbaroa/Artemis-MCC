module Common.Json.System;

import Common.Json.Type;
import Common.Text.System;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;

    using Common::Text::System::WideToUtf8;

    // The deepest nesting that is read, so a hostile text cannot exhaust the stack.
    constexpr std::size_t k_MaxDepth{ 32 };
    constexpr std::size_t k_UnitDigits{ 4 };
    constexpr std::string_view k_ByteOrderMark{ "\xEF\xBB\xBF" };

    // Reads one text. Every method gives false when the text is broken there, with the problem set.
    class JsonParser
    {
    public:
        explicit JsonParser(std::string_view text) : m_Text(text) {}

        auto Read() -> JsonReading
        {
            if (m_Text.starts_with(k_ByteOrderMark)) m_At = k_ByteOrderMark.size();

            JsonNode root{};
            if (this->ReadNode(root, 0))
            {
                this->SkipSpace();
                if (m_At == m_Text.size()) return JsonReading{ .Root = std::move(root) };
                this->Fail("text after the end of the value");
            }

            const std::ptrdiff_t line{ 1 + std::ranges::count(m_Text.substr(0, m_At), '\n') };
            return JsonReading{ .Problem = std::format("line {}: {}", line, m_Problem) };
        }

    private:
        std::string_view m_Text{};
        std::size_t m_At{ 0 };
        std::string m_Problem{};

        auto Fail(std::string problem) -> bool
        {
            m_Problem = std::move(problem);
            return false;
        }

        auto SkipSpace() -> void
        {
            m_At = (std::min)(m_Text.find_first_not_of(" \t\r\n", m_At), m_Text.size());
        }

        // Takes a character after any space.
        // return: Whether it was there.
        auto Take(char wanted) -> bool
        {
            this->SkipSpace();
            if (m_At >= m_Text.size() || m_Text[m_At] != wanted) return false;

            ++m_At;
            return true;
        }

        auto TakeWord(std::string_view word) -> bool
        {
            if (!m_Text.substr(m_At).starts_with(word)) return this->Fail(std::format("expected {}", word));

            m_At += word.size();
            return true;
        }

        auto ReadNode(JsonNode& node, std::size_t depth) -> bool
        {
            this->SkipSpace();
            if (m_At >= m_Text.size()) return this->Fail("the text ends too soon");
            if (depth > k_MaxDepth) return this->Fail("nested too deep");

            switch (m_Text[m_At])
            {
            case '{':
                node.Kind = JsonKind::Object;
                return this->ReadItems(node, depth, '}');
            case '[':
                node.Kind = JsonKind::List;
                return this->ReadItems(node, depth, ']');
            case '"':
                node.Kind = JsonKind::Text;
                return this->ReadText(node.Text);
            case 'n': return this->TakeWord("null");
            case 't':
                node.Kind = JsonKind::Bool;
                node.IsTrue = true;
                return this->TakeWord("true");
            case 'f':
                node.Kind = JsonKind::Bool;
                return this->TakeWord("false");
            default: return this->ReadNumber(node);
            }
        }

        auto ReadItems(JsonNode& node, std::size_t depth, char end) -> bool
        {
            ++m_At;
            if (this->Take(end)) return true;

            do
            {
                if (node.Kind == JsonKind::Object)
                {
                    this->SkipSpace();
                    if (m_At >= m_Text.size() || m_Text[m_At] != '"') return this->Fail("expected a name in quotes");

                    std::string name{};
                    if (!this->ReadText(name)) return false;
                    if (std::ranges::contains(node.Names, name)) return this->Fail(std::format("\"{}\" is there twice", name));
                    if (!this->Take(':')) return this->Fail(std::format("expected ':' after \"{}\"", name));
                    node.Names.push_back(std::move(name));
                }
                if (!this->ReadNode(node.Items.emplace_back(), depth + 1)) return false;
            } while (this->Take(','));

            return this->Take(end) || this->Fail(std::format("expected ',' or '{}'", end));
        }

        auto ReadNumber(JsonNode& node) -> bool
        {
            // note: from_chars also takes inf and nan, which are not JSON.
            const char first{ m_Text[m_At] };
            if (first != '-' && (first < '0' || first > '9')) return this->Fail("expected a value");

            const auto [end, error]{ std::from_chars(m_Text.data() + m_At, m_Text.data() + m_Text.size(), node.Number) };
            if (error != std::errc{} || !std::isfinite(node.Number)) return this->Fail("a number that cannot be read");

            node.Kind = JsonKind::Number;
            m_At = static_cast<std::size_t>(end - m_Text.data());
            return true;
        }

        // Reads the four digits of a \u escape.
        auto ReadUnit(char16_t& unit) -> bool
        {
            const std::string_view digits{ m_Text.substr(m_At, k_UnitDigits) };
            std::uint16_t value{ 0 };
            const auto [end, error]{ std::from_chars(digits.data(), digits.data() + digits.size(), value, 16) };
            if (digits.size() != k_UnitDigits || error != std::errc{} || end != digits.data() + digits.size()) return this->Fail("a broken \\u escape");

            m_At += k_UnitDigits;
            unit = static_cast<char16_t>(value);
            return true;
        }

        auto ReadText(std::string& text) -> bool
        {
            ++m_At;
            while (m_At < m_Text.size())
            {
                const char c{ m_Text[m_At++] };
                if (c == '"') return true;
                if (c >= 0 && c < ' ') return this->Fail("a text that does not end in its line");
                if (c != '\\') text += c;
                else if (!this->ReadEscape(text)) return false;
            }

            return this->Fail("a text without its closing quote");
        }

        auto ReadEscape(std::string& text) -> bool
        {
            const char escaped{ m_At < m_Text.size() ? m_Text[m_At++] : '\0' };
            switch (escaped)
            {
            case '"':
            case '\\':
            case '/': text += escaped; return true;
            case 'b': text += '\b'; return true;
            case 'f': text += '\f'; return true;
            case 'n': text += '\n'; return true;
            case 'r': text += '\r'; return true;
            case 't': text += '\t'; return true;
            case 'u': break;
            default: return this->Fail("an escape that is not JSON");
            }

            // A character outside the basic plane is two units, the first one of them a high surrogate.
            std::array<char16_t, 2> units{};
            if (!this->ReadUnit(units[0])) return false;

            const bool isPair{ units[0] >> 10 == 0b110110 };
            if (isPair && (!this->TakeWord("\\u") || !this->ReadUnit(units[1]))) return false;

            text += WideToUtf8(std::span{ units.data(), isPair ? units.size() : 1 });
            return true;
        }
    };
}

namespace Common::Json::System
{
    auto ReadJson(std::string_view text) -> JsonReading
    {
        return JsonParser{ text }.Read();
    }

    auto FindItem(const JsonNode& object, std::string_view name) -> const JsonNode*
    {
        const auto found{ std::ranges::find(object.Names, name) };
        return found != object.Names.end() ? &object.Items[static_cast<std::size_t>(found - object.Names.begin())] : nullptr;
    }
}