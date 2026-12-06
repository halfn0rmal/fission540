#include "fission/core/Json.h"

#include <catch2/catch_test_macros.hpp>

using fission::core::Json;
using fission::core::JsonError;

TEST_CASE("JSON round trip keeps values and order", "[core][json]") {
    Json root = Json::object();
    root["name"] = "Bracket \"A\"\n\ttab";
    root["count"] = 3;
    root["pi"] = 3.141592653589793;
    root["tiny"] = 1e-300;
    root["flag"] = false;
    root["nothing"] = Json();
    Json list = Json::array();
    list.push(1.5);
    list.push("x");
    list.push(Json::object());
    root["list"] = list;

    const Json back = Json::parse(root.dump());
    CHECK(back.at("name").string() == "Bracket \"A\"\n\ttab");
    CHECK(back.at("count").integer() == 3);
    CHECK(back.at("pi").number() == 3.141592653589793); // exact: shortest round-trip form
    CHECK(back.at("tiny").number() == 1e-300);
    CHECK_FALSE(back.at("flag").boolean());
    CHECK(back.at("nothing").isNull());
    CHECK(back.at("list").items().size() == 3);
    CHECK(back.keys() == std::vector<std::string>{"name", "count", "pi", "tiny", "flag", "nothing", "list"});
    CHECK(Json::parse(root.dump(0)).dump() == root.dump());
}

TEST_CASE("JSON parses escapes and rejects bad input", "[core][json]") {
    CHECK(Json::parse(R"("café 😀")").string() == "caf\xC3\xA9 \xF0\x9F\x98\x80");
    CHECK(Json::parse(" [ 1 , -2.5e3 ] ").items()[1].number() == -2500.0);
    CHECK_THROWS_AS(Json::parse("{\"a\": }"), JsonError);
    CHECK_THROWS_AS(Json::parse("[1, 2"), JsonError);
    CHECK_THROWS_AS(Json::parse("tru"), JsonError);
    CHECK_THROWS_AS(Json::parse("{} x"), JsonError);
    CHECK_THROWS_AS(Json::parse("1").string(), JsonError);
    CHECK_THROWS_AS(Json::object().at("missing"), JsonError);
}
