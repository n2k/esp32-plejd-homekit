import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import fetch_plejd as fp  # noqa: E402


def load_site():
    with open(os.path.join(HERE, "fixtures", "site.json"), encoding="utf-8") as f:
        return json.load(f)


def single_device_site(traits, output_type):
    return {
        "outputAddress": {"A": {"0": 5}},
        "outputSettings": [{"deviceId": "A", "output": 0, "deviceParseId": "o1"}],
        "devices": [{"objectId": "o1", "deviceId": "A", "title": "X",
                     "traits": traits, "outputType": output_type, "roomId": "r"}],
        "plejdDevices": [{"deviceId": "A", "isFellowshipFollower": False}],
        "rooms": [{"roomId": "r", "title": "R"}],
    }


class BuildOutputsTest(unittest.TestCase):
    def test_build_outputs_light_and_relay(self):
        self.assertEqual(
            fp.build_outputs(load_site()),
            [{"name": "Kök tak", "address": 11, "dimmable": True},
             {"name": "Uttag", "address": 12, "dimmable": False}],
        )

    def test_traits_fallback(self):
        self.assertEqual(
            fp.build_outputs(single_device_site(0x1 | 0x2, None)),
            [{"name": "X", "address": 5, "dimmable": True}])
        self.assertEqual(
            fp.build_outputs(single_device_site(0x1, None)),
            [{"name": "X", "address": 5, "dimmable": False}])

    def test_skips_cover_and_climate_traits(self):
        self.assertEqual(fp.build_outputs(single_device_site(0x10, None)), [])
        self.assertEqual(fp.build_outputs(single_device_site(0x20 | 0x1, None)), [])

    def test_duplicate_names_get_room(self):
        site = load_site()
        site["devices"][1]["title"] = "Kök tak"
        site["devices"][1]["roomId"] = "room-vardag"
        names = [o["name"] for o in fp.build_outputs(site)]
        self.assertEqual(names, ["Kök tak (Kök)", "Kök tak (Vardagsrum)"])


class CStringTest(unittest.TestCase):
    def test_c_string_escaping(self):
        self.assertEqual(fp.c_string('a"b\\c'), '"a\\"b\\\\c"')
        self.assertEqual(fp.c_string("Kök"), '"Kök"')
        self.assertEqual(fp.c_string("a\nb"), '"a\\nb"')


class RenderConfigTest(unittest.TestCase):
    def cfg(self, code="466-37-726"):
        return {"ssid": "net", "wifi_password": "pw", "setup_code": code,
                "oled": True, "crypto_key": "00112233-4455-6677-8899-aabbccddeeff",
                "outputs": fp.build_outputs(load_site())}

    def test_render_config_key_bytes(self):
        out = fp.render_config(self.cfg())
        self.assertIn("{0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,"
                      "0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff}", out)
        self.assertIn('#define HOMEKIT_SETUP_CODE "46637726"', out)
        self.assertIn("#define HAS_OLED 1", out)
        self.assertIn('{"Kök tak", 11, true}', out)
        self.assertIn("PLEJD_OUTPUT_COUNT = 2", out)

    def test_invalid_setup_codes(self):
        for bad in ("12345678", "87654321", "00000000", "11111111", "1234567", "abcdefgh"):
            with self.assertRaises(ValueError):
                fp.render_config(self.cfg(bad))

    def test_generated_code_valid(self):
        for _ in range(50):
            fp.normalize_setup_code(fp.generate_setup_code())


if __name__ == "__main__":
    unittest.main()
