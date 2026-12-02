#include <unity.h>

#include <cstring>
#include <fstream>
#include <sstream>

#include "config/site_parser.h"

void setUp() {}
void tearDown() {}

static const uint8_t kKey[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};

static std::string fixture() {
  std::ifstream f("test/fixtures/site.json");
  TEST_ASSERT_TRUE_MESSAGE(f.good(), "cannot open test/fixtures/site.json");
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static cfg::ParseError parseStr(const std::string& s, cfg::SiteInfo& out) {
  std::istringstream in(s);
  return cfg::parseSite(in, out);
}

static std::string oneDevice(int traits, const char* outputType) {
  std::string t = outputType ? std::string("\"") + outputType + "\"" : "null";
  return std::string(R"({"plejdMesh":{"cryptoKey":"00112233-4455-6677-8899-aabbccddeeff"},)"
                     R"("outputAddress":{"A":{"0":5}},)"
                     R"("outputSettings":[{"deviceId":"A","output":0,"deviceParseId":"o1"}],)"
                     R"("devices":[{"objectId":"o1","deviceId":"A","title":"X","traits":)") +
         std::to_string(traits) + R"(,"outputType":)" + t + R"(,"roomId":"r"}],)"
         R"("plejdDevices":[{"deviceId":"A","isFellowshipFollower":false}],)"
         R"("rooms":[{"roomId":"r","title":"R"}]})";
}

static void checkFixture(const cfg::SiteInfo& s) {
  TEST_ASSERT_EQUAL(2, s.count);
  TEST_ASSERT_EQUAL(11, s.outputs[0].address);
  TEST_ASSERT_TRUE(s.outputs[0].dimmable);
  TEST_ASSERT_EQUAL_STRING("Kök tak", s.outputs[0].name);
  TEST_ASSERT_EQUAL(12, s.outputs[1].address);
  TEST_ASSERT_FALSE(s.outputs[1].dimmable);
  TEST_ASSERT_EQUAL_STRING("Uttag", s.outputs[1].name);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(kKey, s.key, 16);
}

void test_parse_site_fixture_stream() {
  std::ifstream f("test/fixtures/site.json");
  TEST_ASSERT_TRUE(f.good());
  cfg::SiteInfo s;
  TEST_ASSERT_TRUE(cfg::parseSite(f, s) == cfg::ParseError::None);
  checkFixture(s);
}

void test_parse_site_response_wrapper() {
  std::istringstream in(std::string("{\"result\":[") + fixture() + "],\"extra\":{\"big\":[1,2,3]}}");
  cfg::SiteInfo s;
  TEST_ASSERT_TRUE(cfg::parseSiteResponse(in, s) == cfg::ParseError::None);
  checkFixture(s);

  std::istringstream empty("{\"result\":[]}");
  TEST_ASSERT_TRUE(cfg::parseSiteResponse(empty, s) == cfg::ParseError::NoKey);
}

void test_parse_site_missing_fields() {
  cfg::SiteInfo s;
  // outputType null falls back to traits.
  TEST_ASSERT_TRUE(parseStr(oneDevice(3, nullptr), s) == cfg::ParseError::None);
  TEST_ASSERT_TRUE(s.outputs[0].dimmable);
  TEST_ASSERT_TRUE(parseStr(oneDevice(1, nullptr), s) == cfg::ParseError::None);
  TEST_ASSERT_FALSE(s.outputs[0].dimmable);
  TEST_ASSERT_TRUE(parseStr(oneDevice(0x10, nullptr), s) == cfg::ParseError::NoOutputs);
  TEST_ASSERT_TRUE(parseStr(oneDevice(0x21, nullptr), s) == cfg::ParseError::NoOutputs);
  TEST_ASSERT_TRUE(parseStr(oneDevice(0, nullptr), s) == cfg::ParseError::NoOutputs);
  TEST_ASSERT_TRUE(parseStr(oneDevice(3, "COVERABLE"), s) == cfg::ParseError::NoOutputs);
  TEST_ASSERT_TRUE(parseStr(oneDevice(1, "LIGHT"), s) == cfg::ParseError::None);
  TEST_ASSERT_FALSE(s.outputs[0].dimmable);
  TEST_ASSERT_TRUE(parseStr(oneDevice(3, "RELAY"), s) == cfg::ParseError::None);
  TEST_ASSERT_FALSE(s.outputs[0].dimmable);

  // Missing outputSettings / devices / plejdDevices -> outputs skipped.
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"00112233-4455-6677-8899-aabbccddeeff"},)"
                            R"("outputAddress":{"A":{"0":5}}})", s) == cfg::ParseError::NoOutputs);
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"00112233-4455-6677-8899-aabbccddeeff"},)"
                            R"("outputAddress":{"A":{"0":5}},)"
                            R"("outputSettings":[{"deviceId":"A","output":0,"deviceParseId":"zz"}],)"
                            R"("devices":[]})", s) == cfg::ParseError::NoOutputs);

  // One good + one with missing device: good one survives.
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"00112233-4455-6677-8899-aabbccddeeff"},)"
                            R"("outputAddress":{"A":{"0":5,"1":6}},)"
                            R"("outputSettings":[{"deviceId":"A","output":0,"deviceParseId":"o1"},)"
                            R"({"deviceId":"A","output":1}],)"
                            R"("devices":[{"objectId":"o1","title":"X","traits":1}]})", s) ==
                    cfg::ParseError::None);
  TEST_ASSERT_EQUAL(1, s.count);
  TEST_ASSERT_EQUAL(5, s.outputs[0].address);

  // Key problems.
  TEST_ASSERT_TRUE(parseStr(R"({"outputAddress":{}})", s) == cfg::ParseError::NoKey);
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"0011"}})", s) == cfg::ParseError::NoKey);
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"zz112233-4455-6677-8899-aabbccddeeff"}})", s) ==
                   cfg::ParseError::NoKey);
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"00112233-4455-6677-8899-aabbccddeeff"}})", s) ==
                   cfg::ParseError::NoOutputs);

  // Invalid JSON.
  TEST_ASSERT_TRUE(parseStr("{not json", s) == cfg::ParseError::BadJson);
  TEST_ASSERT_TRUE(parseStr("", s) == cfg::ParseError::BadJson);
}

void test_failed_parse_leaves_out_untouched() {
  cfg::SiteInfo s;
  TEST_ASSERT_TRUE(parseStr(fixture(), s) == cfg::ParseError::None);
  TEST_ASSERT_TRUE(parseStr(R"({"plejdMesh":{"cryptoKey":"00112233-4455-6677-8899-aabbccddeeff"}})", s) ==
                   cfg::ParseError::NoOutputs);
  TEST_ASSERT_EQUAL(2, s.count);
}

void test_duplicate_names_get_room_suffix() {
  std::string j = fixture();
  size_t p = j.find("\"title\": \"Uttag\"");
  TEST_ASSERT_TRUE(p != std::string::npos);
  j.replace(p, strlen("\"title\": \"Uttag\""), "\"title\": \"Kök tak\"");
  p = j.find("\"objectId\": \"obj-relay\"");
  size_t r = j.find("room-kok", p);
  j.replace(r, 8, "room-vardag");
  cfg::SiteInfo s;
  TEST_ASSERT_TRUE(parseStr(j, s) == cfg::ParseError::None);
  TEST_ASSERT_EQUAL(2, s.count);
  TEST_ASSERT_EQUAL_STRING("Kök tak Kök", s.outputs[0].name);
  TEST_ASSERT_EQUAL_STRING("Kök tak Vardagsrum", s.outputs[1].name);
}

void test_copy_utf8_truncated() {
  char d[8];
  cfg::copyUtf8Truncated("abc", d, 7);
  TEST_ASSERT_EQUAL_STRING("abc", d);
  cfg::copyUtf8Truncated("ab\xC3\xA5", d, 3);  // å would straddle
  TEST_ASSERT_EQUAL_STRING("ab", d);
  cfg::copyUtf8Truncated("ab\xC3\xA5", d, 4);
  TEST_ASSERT_EQUAL_STRING("ab\xC3\xA5", d);
  cfg::copyUtf8Truncated("\xC3\xA5", d, 1);
  TEST_ASSERT_EQUAL_STRING("", d);
}

void test_caps_at_64_outputs() {
  std::string addr = "{", sets = "[", devs = "[";
  for (int i = 0; i < 70; i++) {
    std::string id = "D" + std::to_string(i);
    addr += (i ? "," : "") + std::string("\"") + id + "\":{\"0\":" + std::to_string(i) + "}";
    sets += (i ? "," : "") + std::string("{\"deviceId\":\"") + id + "\",\"output\":0,\"deviceParseId\":\"o" + id + "\"}";
    devs += (i ? "," : "") + std::string("{\"objectId\":\"o") + id + "\",\"title\":\"L" + id + "\",\"traits\":1}";
  }
  std::string j = "{\"plejdMesh\":{\"cryptoKey\":\"00112233-4455-6677-8899-aabbccddeeff\"},\"outputAddress\":" +
                  addr + "},\"outputSettings\":" + sets + "],\"devices\":" + devs + "]}";
  cfg::SiteInfo s;
  TEST_ASSERT_TRUE(parseStr(j, s) == cfg::ParseError::None);
  TEST_ASSERT_EQUAL(64, s.count);
  TEST_ASSERT_EQUAL(63, s.outputs[63].address);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_parse_site_fixture_stream);
  RUN_TEST(test_parse_site_response_wrapper);
  RUN_TEST(test_parse_site_missing_fields);
  RUN_TEST(test_failed_parse_leaves_out_untouched);
  RUN_TEST(test_duplicate_names_get_room_suffix);
  RUN_TEST(test_copy_utf8_truncated);
  RUN_TEST(test_caps_at_64_outputs);
  return UNITY_END();
}
