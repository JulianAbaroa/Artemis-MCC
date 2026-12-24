#include <gtest/gtest.h>

import Common.Json.Type;
import Common.Json.System;
import std;

// The JSON reader of Common (AN.2): values of every kind, escapes, and the problem and line of a broken text.

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonReading;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
}

TEST(JsonTests, ReadsEveryKindOfValue)
{
    const JsonReading reading{ ReadJson(R"( { "a": [1, -2.5e1, true, false, null], "b": {"c": "x"}, "d": [], "e": {} } )") };
    ASSERT_TRUE(reading.Root) << reading.Problem;

    const auto* const list{ FindItem(*reading.Root, "a") };
    ASSERT_NE(list, nullptr);
    ASSERT_EQ(list->Items.size(), 5u);
    EXPECT_EQ(list->Items[0].Number, 1.0);
    EXPECT_EQ(list->Items[1].Number, -25.0);
    EXPECT_TRUE(list->Items[2].IsTrue);
    EXPECT_EQ(list->Items[3].Kind, JsonKind::Bool);
    EXPECT_FALSE(list->Items[3].IsTrue);
    EXPECT_EQ(list->Items[4].Kind, JsonKind::Null);

    const auto* const object{ FindItem(*reading.Root, "b") };
    ASSERT_NE(object, nullptr);
    ASSERT_NE(FindItem(*object, "c"), nullptr);
    EXPECT_EQ(FindItem(*object, "c")->Text, "x");
    EXPECT_EQ(FindItem(*object, "z"), nullptr);
    EXPECT_EQ(FindItem(*list, "a"), nullptr);
}

TEST(JsonTests, ReadsTheEscapes)
{
    const JsonReading reading{ ReadJson(R"("\"\\\/\n\t\u00e9\ud83d\ude00")") };
    ASSERT_TRUE(reading.Root) << reading.Problem;
    EXPECT_EQ(reading.Root->Text, "\"\\/\n\t\xC3\xA9\xF0\x9F\x98\x80");
}

TEST(JsonTests, SkipsAByteOrderMark)
{
    EXPECT_TRUE(ReadJson("\xEF\xBB\xBF[1]").Root);
}

TEST(JsonTests, ABrokenTextGivesItsProblemAndNothingElse)
{
    for (const std::string_view text : { "", "{", "[1,]", "[1 2]", "{\"a\" 1}", "{a:1}", "\"x", "\"\\q\"", "\"\\u12\"", "nul", "inf", "-", "[1] 2", "1e999",
        "{\"a\":1,\"a\":2}" })
    {
        const JsonReading reading{ ReadJson(text) };
        EXPECT_FALSE(reading.Root) << text;
        EXPECT_TRUE(reading.Problem.starts_with("line 1: ")) << text << " -> " << reading.Problem;
    }

    EXPECT_TRUE(ReadJson("{\n  \"a\": 1,\n  \"b\" 2\n}").Problem.starts_with("line 3: "));
    EXPECT_FALSE(ReadJson(std::string(1000, '[')).Root);
}