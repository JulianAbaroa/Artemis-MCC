export module Common.Json.Type;

import std;

export namespace Common::Json::Type
{
    enum class JsonKind : std::uint8_t
    {
        Null,
        Bool,
        Number,
        Text,
        List,
        Object
    };

    // A value of a JSON text.
    struct JsonNode
    {
        JsonKind Kind{ JsonKind::Null };
        bool IsTrue{ false };
        double Number{ 0.0 };
        std::string Text{};

        // The values of a list or of an object.
        std::vector<JsonNode> Items{};

        // The name of each value of an object, in the order of the text.
        std::vector<std::string> Names{};
    };

    struct JsonReading
    {
        // Nothing when the text is broken.
        std::optional<JsonNode> Root{};

        // What is wrong and in which line.
        std::string Problem{};
    };
}