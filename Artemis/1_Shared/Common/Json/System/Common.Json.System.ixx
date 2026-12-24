export module Common.Json.System;

import Common.Json.Type;
import std;

export namespace Common::Json::System
{
    // Reads one JSON text (UTF-8, a byte order mark is skipped).
    // return: Its value, or the problem with its line. Never half a value. A name twice in the same object is a problem too.
    auto ReadJson(std::string_view text) -> Common::Json::Type::JsonReading;

    // return: The value of an object with a name, or null when the node is not an object or has no such name.
    auto FindItem(const Common::Json::Type::JsonNode& object, std::string_view name) -> const Common::Json::Type::JsonNode*;
}