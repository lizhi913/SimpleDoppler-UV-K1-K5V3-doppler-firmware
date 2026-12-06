"""单元测试：PC 端自动定位模块（pctool/app/geo_locate.py）。"""
from __future__ import annotations

import os
import sys
import types
import unittest
from unittest import mock

APP_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "app"))
if APP_DIR not in sys.path:
    sys.path.insert(0, APP_DIR)

import geo_locate


class TestGeoLocate(unittest.TestCase):
    def test_valid_coord(self):
        self.assertTrue(geo_locate._valid_coord(31.2304, 121.4737))
        self.assertTrue(geo_locate._valid_coord("-33.8688", "151.2093"))
        self.assertFalse(geo_locate._valid_coord(0.0, 0.0))
        self.assertFalse(geo_locate._valid_coord(95.0, 120.0))
        self.assertFalse(geo_locate._valid_coord(30.0, -181.0))
        self.assertFalse(geo_locate._valid_coord(float("nan"), 120.0))
        self.assertFalse(geo_locate._valid_coord("abc", 120.0))

    def test_windows_success_skips_ip(self):
        fake_proc = types.SimpleNamespace(
            returncode=0,
            stdout='{"lat":39.9042,"lon":116.4074,"accuracy_m":25.0}\n',
            stderr="",
        )
        with mock.patch.object(sys, "platform", "win32"),              mock.patch("subprocess.run", return_value=fake_proc),              mock.patch.object(geo_locate, "locate_ip") as mock_ip:
            res = geo_locate.locate(allow_ip_fallback=True)
            self.assertIsNotNone(res)
            self.assertEqual(res.source, "windows")
            self.assertAlmostEqual(res.lat, 39.9042, places=4)
            self.assertAlmostEqual(res.lon, 116.4074, places=4)
            self.assertAlmostEqual(res.accuracy_m, 25.0, places=1)
            mock_ip.assert_not_called()

    def test_windows_fail_falls_back_to_ip(self):
        with mock.patch.object(geo_locate, "locate_windows", return_value=None),              mock.patch.object(
                 geo_locate,
                 "_http_get_json",
                 side_effect=[
                     None,  # ipwho.is 失败
                     {"status": "success", "lat": 31.2304, "lon": 121.4737, "city": "Shanghai"},
                 ],
             ):
            res = geo_locate.locate(allow_ip_fallback=True)
            self.assertIsNotNone(res)
            self.assertEqual(res.source, "ip")
            self.assertEqual(res.city, "Shanghai")
            self.assertAlmostEqual(res.lat, 31.2304, places=4)
            self.assertAlmostEqual(res.lon, 121.4737, places=4)

    def test_windows_fail_no_ip_fallback_preserves_existing(self):
        with mock.patch.object(geo_locate, "locate_windows", return_value=None),              mock.patch.object(geo_locate, "locate_ip") as mock_ip:
            res = geo_locate.locate(allow_ip_fallback=False)
            self.assertIsNone(res)
            mock_ip.assert_not_called()

    def test_ipinfo_third_provider_fallback(self):
        with mock.patch.object(
            geo_locate,
            "_http_get_json",
            side_effect=[
                {"success": False},
                {"status": "fail"},
                {"loc": "22.5431,114.0579", "city": "Shenzhen"},
            ],
        ):
            res = geo_locate.locate_ip()
            self.assertIsNotNone(res)
            self.assertEqual(res.source, "ip")
            self.assertEqual(res.city, "Shenzhen")
            self.assertAlmostEqual(res.lat, 22.5431, places=4)
            self.assertAlmostEqual(res.lon, 114.0579, places=4)

    def test_all_failed_returns_none(self):
        with mock.patch.object(geo_locate, "locate_windows", return_value=None),              mock.patch.object(geo_locate, "_http_get_json", return_value=None):
            self.assertIsNone(geo_locate.locate(allow_ip_fallback=True))


if __name__ == "__main__":
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(TestGeoLocate)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    sys.exit(0 if result.wasSuccessful() else 1)
