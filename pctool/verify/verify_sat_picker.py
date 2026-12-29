#!/usr/bin/env python3
"""离线验证 PC 端选星。运行 python pctool/verify/verify_sat_picker.py。"""
import json
import os
from pathlib import Path
import sys
import threading
import time
import unittest
from datetime import datetime, timedelta, timezone
from unittest.mock import patch

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
APP_DIR = Path(__file__).resolve().parents[1] / "app"
sys.path.insert(0, str(APP_DIR))

from PySide6.QtCore import Qt
from PySide6.QtTest import QTest
import doppler_tool as tool


class OfflineTool(tool.Tool):
    """只替换外部 I/O。保留真实 Qt 控件、事件和选择逻辑。"""

    def load_cfg(self):
        return dict(lat="", lon="", norad=25544, fav=[25544], freq={})

    def save_cfg(self):
        pass

    def load_group(self, force=False):
        pass

    def reload_ports(self, async_scan=False):
        pass

    def _start_locate(self, manual=False):
        pass


class SatellitePicker(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = tool.QApplication.instance() or tool.QApplication([])
        cls.app.setStyleSheet(tool.DARK_QSS)
        cls.cache = json.loads((APP_DIR / "builtin_tle.json").read_text(encoding="utf-8"))

    def setUp(self):
        self.win = OfflineTool()
        self.addCleanup(self.win.close)
        self.win.show()
        self.win.set_sats(self.catalog(), True)
        self.app.processEvents()

    def catalog(self):
        return tool.merge_cached([], {k: self.cache[k] for k in ("25544", "43017", "27607")})

    def click(self, row=0):
        view = self.win.sat_table
        index = view.model().index(row, 0)
        self.assertTrue(index.isValid())
        view.scrollTo(index)
        self.app.processEvents()
        point = view.visualRect(index).center()
        self.assertEqual(view.indexAt(point).row(), row)
        QTest.mouseClick(view.viewport(), Qt.LeftButton, Qt.NoModifier, point)
        self.app.processEvents()

    def selected(self):
        w = self.win
        return [w._list[i.row()].norad for i in w.sat_table.selectionModel().selectedRows()]

    def test_click_reused_first_row(self):
        w = self.win
        self.click()
        for number in (43017, 27607, 25544):
            w.e_search.setFocus()
            w.e_search.setText(str(number))
            self.click()
            self.assertEqual(w.sat.norad, number)
            self.assertEqual(w.lbl_norad.text(), f"NORAD {number}")
            self.assertEqual(w.lbl_name.text(), w.by_norad[number].name)
            self.assertEqual(self.selected(), [number])

    def test_chinese_alias_and_keyboard_selection(self):
        w = self.win
        w.e_search.setFocus()
        w.e_search.setText("国际空间站")
        self.assertEqual([s.norad for s in w._list], [25544])
        w.e_search.setText("ao 91")
        self.assertEqual([s.norad for s in w._list], [43017])
        QTest.keyClick(w.e_search, Qt.Key_Down)
        self.assertEqual(self.selected(), [43017])
        self.assertEqual(w.sat.norad, 43017)
        QTest.keyClick(w.sat_table, Qt.Key_F, Qt.ControlModifier)
        self.assertTrue(w.e_search.hasFocus())
        self.assertEqual(w.e_search.selectedText(), "ao 91")

    def test_selection_follows_identity_only(self):
        w = self.win
        self.assertEqual(self.selected(), [25544])
        w.e_search.setText("43017")
        self.assertEqual(self.selected(), [])
        self.click()
        w.e_search.clear()
        w.set_sort("name")
        w.toggle_fav()
        w.set_language("en")
        w.set_sats(self.catalog(), True)
        self.assertEqual(self.selected(), [43017])
        self.assertEqual(w.sat.norad, 43017)
        w.e_search.setText("not-a-satellite")
        self.assertEqual(self.selected(), [])
        self.assertEqual(w._list, [])
        self.assertEqual(w.sat.norad, 43017)

    def test_keyboard(self):
        w = self.win
        w.e_search.setFocus()
        QTest.keyClicks(w.e_search, "27607")
        QTest.keyClick(w.e_search, Qt.Key_Return)
        self.assertEqual(w.sat.norad, 27607)
        w.e_search.setFocus()
        QTest.keyClick(w.e_search, Qt.Key_Escape)
        self.assertEqual(w.e_search.text(), "")
        self.assertEqual(self.selected(), [27607])
        w.sat_table.setFocus()
        QTest.keyClick(w.sat_table, Qt.Key_Home)
        self.assertEqual(w.sat.norad, 25544)

    def test_old_calculation_cannot_replace_another_satellite(self):
        w = self.win
        old_gen = w._recalc_gen
        w.checked.add(123)
        w.e_search.setText("43017")
        self.click()
        self.assertFalse(w.checked)
        with patch.object(w, "show_passes") as render:
            w._on_passes_ready(old_gen, [])
            render.assert_not_called()

    def test_tle_refresh_preserves_channel_and_custom_input(self):
        w = self.win
        w.cb_trans.setCurrentIndex(1)
        refreshed = self.catalog()
        # The long catalogue name can change on a fresh download.
        refreshed[0].name = "ISS (ZARYA)"
        w.set_sats(refreshed, True)
        self.assertEqual(w.cb_trans.currentIndex(), 1)
        w.cb_trans.setCurrentIndex(len(w._trs()))
        w.ent_custom_down.setText("437.8123")
        w.ent_custom_up.setText("")
        w.set_sats(self.catalog(), True)
        self.assertEqual(w.ent_custom_down.text(), "437.8123")
        self.assertEqual(w.ent_custom_up.text(), "")
        self.assertTrue(w.frm_custom.isVisible())

    def test_search_does_not_calculate_in_ui_thread(self):
        w = self.win
        w.cfg.update(lat=31.23, lon=121.47)
        w.compute_next(redraw=False)
        threads = []

        def predict(*args, **kwargs):
            threads.append(threading.current_thread())
            return None

        with patch.object(tool.core, "next_pass_fast", side_effect=predict):
            w.e_search.setText("43")
            w.e_search.setText("43017")
            self.assertEqual([s.norad for s in w._list], [43017])
            self.assertFalse(threads)
            deadline = time.monotonic() + 3
            while 43017 not in w.nextp and time.monotonic() < deadline:
                QTest.qWait(10)
            self.assertIn(43017, w.nextp)
            self.assertEqual(len(threads), 1)
            self.assertIsNot(threads[0], threading.main_thread())
            w.set_sort("name")
            self.assertEqual(len(threads), 1)

    def test_unset_frequency_explains_empty_passes(self):
        w = self.win
        w.set_sats(tool.merge_cached([], {"25544": self.cache["25544"], "54216": self.cache["54216"]}), True)
        w.e_lat.setText("31.23")
        w.e_lon.setText("121.47")
        w.e_search.setText("54216")
        self.click()
        self.assertEqual(w.sat.norad, 54216)
        self.assertTrue(w.frm_custom.isVisible())
        self.assertEqual(w.ent_custom_down.text(), "")
        self.assertEqual(w.rows, [])
        self.assertIn("下行", w.pass_empty.text())
        w.set_language("en")
        self.assertIn("downlink", w.pass_empty.text().lower())
        self.assertTrue(w.pass_empty.isVisible())

    def test_no_double_fetch_during_startup(self):
        w = self.win
        seen = []
        finish = threading.Event()
        returned = threading.Event()

        def fetch(*args):
            seen.append(1)
            finish.wait(3)
            returned.set()
            return list(self.cache.values())[:2]

        with (patch.object(w, "_tle_cache", return_value=self.cache),
              patch.object(w, "_tle_for", return_value=None),
              patch.object(tool.core, "fetch_group", side_effect=fetch),
              patch.object(tool, "cache_file_time", return_value=0)):
            try:
                tool.Tool.load_group(w)
                QTest.qWait(200)
                tool.Tool.load_group(w, force=True)
                QTest.qWait(150)
                self.assertGreater(len(w.sats), 3)
                self.assertEqual(len(seen), 1)
            finally:
                finish.set()
                self.assertTrue(returned.wait(2))
                QTest.qWait(100)

    def sample_pass(self):
        w = self.win
        p = tool.core.Pass()
        p.aos = datetime.now(timezone.utc).replace(microsecond=0) + timedelta(hours=1)
        p.tca = p.aos + timedelta(seconds=10)
        p.los = p.aos + timedelta(seconds=20)
        p.samples = [(0, 400, 0, 1500, -5, 20), (10, 0, 45, 640, 0, 65),
                     (20, -400, 0, 1500, 5, 110)]
        p.max_el = 45
        p.step_ms = 10000
        p.norad, p.name = w.sat.norad, w.sat.name
        trans = w.sel_trans()
        p.freq10, p.up10, p.ctcss10 = trans.freq10, trans.up10, trans.ctcss10
        p.trans_name = trans.name
        return p

    def test_write_preview_displays_nominal_mhz(self):
        w = self.win
        w.e_lat.setText("31.23")
        w.e_lon.setText("121.47")
        w.cb_port.setEditText("TEST-OFFLINE")
        p = self.sample_pass()
        w.rows = [p]
        w.checked = {id(p)}
        with (patch.object(tool, "HAVE_SERIAL", True), patch.object(tool, "log_line"),
              patch.object(tool, "Link") as link, patch.object(w, "_writer") as writer,
              patch.object(tool.QMessageBox, "warning"), patch.object(tool.QMessageBox, "critical") as error,
              patch.object(tool.QMessageBox, "question", return_value=tool.QMessageBox.No) as confirm):
            w.write_radio()
            error.assert_not_called()
            writer.assert_not_called()
            link.assert_not_called()
            confirm.assert_called_once()
            self.assertIn(f"{w.sel_trans().down_mhz:.4f} MHz", confirm.call_args.args[2])

    def test_clear_last_checked_pass_while_filtered(self):
        w = self.win
        p = self.sample_pass()
        w._on_passes_ready(w._recalc_gen, [p])
        w._on_pass_cell_click(0, 0)
        w.toggle_only_checked()
        self.assertEqual(w.rows, [p])
        w._on_pass_cell_click(0, 0)
        self.assertEqual(w.rows, [])
        self.assertFalse(w.checked)
        self.assertEqual(w.pass_table.rowCount(), 0)

    def test_keyboard_toggle_and_queue_remain_visible(self):
        w = self.win
        p = self.sample_pass()
        w._on_passes_ready(w._recalc_gen, [p])
        w.pass_table.setFocus()
        QTest.keyClick(w.pass_table, Qt.Key_Space)
        self.assertIn(id(p), w.checked)
        w.queue_add()
        self.assertEqual(w.queue, [p])
        w.e_search.setText("27607")
        self.click()
        self.assertEqual(w.queue, [p])
        self.assertFalse(w.checked)
        self.assertIn("1", w.btn_qadd.text())
        w.queue_clear()
        self.assertFalse(w.queue)
        self.assertNotIn("1", w.btn_qadd.text())

    def test_rapid_selections_compute_only_the_last(self):
        w = self.win
        w.e_lat.setText("31.23")
        w.e_lon.setText("121.47")
        with patch.object(tool.core, "find_passes", return_value=[]) as predict:
            for number in (43017, 27607, 43017, 25544):
                w.select_sat(w.by_norad[number])
            deadline = time.monotonic() + 3
            while w.lbl_status.text() == tool.tr("计算中…") and time.monotonic() < deadline:
                QTest.qWait(20)
            predict.assert_called_once()
            self.assertEqual(predict.call_args.args[0].satnum, 25544)
            self.assertNotEqual(w.lbl_status.text(), tool.tr("计算中…"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
