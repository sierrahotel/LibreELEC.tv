"""Probe logic tests; Kodi API doubles do not substitute for an RPi run."""
import copy
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs

spec = importlib.util.spec_from_file_location("probe", Path(__file__).with_name("kodi-warmup-probe.py"))
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


class ProbeTests(unittest.TestCase):
    def run_probe(self, *, token="private-token", advanced=True, broker=True, track=True,
                  failure=False, manifest=None, empty=False, fail_foreground=False):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            xml = root / "advancedsettings.xml"
            xml.write_text("<advancedsettings><network><brokerwarmup>" + str(advanced).lower() +
                           "</brokerwarmup></network></advancedsettings>")
            config = dict(manifest=manifest or probe.MANIFEST, route="regional", proxy="http://jacinda.lan:8101",
                          delay=10, run_id="test", output=str(root / "report.json"))
            file = root / "config.json"
            file.write_text(json.dumps(config))
            records, calls, logs = [], [], []
            class File:
                def __init__(self, url):
                    calls.append(url)
                    self.warm = "broker-warmup" in parse_qs(url.split("|", 1)[1])
                    self.read = False
                    if failure:
                        raise RuntimeError("foreign exception https://x/?token=private-token")
                    if fail_foreground and not self.warm:
                        raise RuntimeError("foreground open failed")
                    if track:
                        records.append(dict(event="attached" if self.warm else "promoted", connection="one"))
                def readBytes(self, count):
                    raise AssertionError("Do not use Python readBytes: it clamps unknown length to zero")
                def close(self):
                    pass
            kodi = types.SimpleNamespace(LOGINFO=1, log=lambda text, level: logs.append(text),
                                         getInfoLabel=lambda field: "21.3", Monitor=lambda: types.SimpleNamespace(
                                             waitForAbort=lambda seconds: False))
            addon = types.SimpleNamespace(getAddonInfo=lambda key: "21.5.26.19", getSettingString=lambda key:
                token if key.endswith("token") else "http://jacinda.lan:8099")
            def native_copy(url, destination):
                File(url)  # The native copy still opens through the VFS.
                if track and not empty:
                    records.append(dict(event="completed", connection="one"))
                Path(destination).write_bytes(b"" if empty else b'<MPD xmlns="urn:mpeg:dash:schema:mpd:2011"/>')
                return True
            vfs = types.SimpleNamespace(File=File, copy=native_copy, translatePath=lambda path: str(xml))
            def snapshot(endpoint):
                return dict(warmup=dict(events=copy.deepcopy(records)) if broker else dict(enabled=False),
                            regional_enabled=True)
            with patch.dict(sys.modules, xbmc=kodi, xbmcaddon=types.SimpleNamespace(Addon=lambda id: addon), xbmcvfs=vfs), \
                    patch.object(probe, "snapshot", snapshot):
                probe.run_kodi(str(file))
            return json.loads((root / "report.json").read_text()), calls, logs

    def test_observed_handoff_is_pass_and_trailing_space_is_removed(self):
        report, calls, logs = self.run_probe(manifest=probe.MANIFEST + " ")
        self.assertTrue(report["result"].startswith("PASS:"))
        self.assertEqual(report["foreground_method"], "native_vfs_copy")
        self.assertTrue(report["native_copy_success"])
        self.assertGreater(report["manifest_bytes"], 0)
        self.assertTrue(report["trimmed_manifest_whitespace"])
        self.assertEqual(len(calls), 2)
        self.assertTrue(all(url.split("|", 1)[0] == probe.MANIFEST for url in calls))
        self.assertNotIn("private-token", json.dumps(report) + str(logs))

    def test_foreground_success_without_events_is_not_pass(self):
        report, calls, logs = self.run_probe(track=False)
        self.assertTrue(report["result"].startswith("UNVERIFIED:"))
        self.assertEqual(len(calls), 2)

    def test_missing_settings_and_disabled_broker_stop_before_tuning(self):
        for args, message in ((dict(token=""), "endpoint and token"),
                              (dict(advanced=False), "advancedsettings.xml"),
                              (dict(broker=False), "BROKER_WARMUP_ENABLED")):
            with self.subTest(args=args):
                report, calls, logs = self.run_probe(**args)
                self.assertEqual(report["result"], "FAIL")
                self.assertIn(message, report["error"])
                self.assertFalse(calls)

    def test_foreign_error_does_not_leak_url_or_token(self):
        report, calls, logs = self.run_probe(failure=True)
        self.assertEqual(report["result"], "FAIL")
        self.assertEqual(report["stopped_at"], "preparing")
        self.assertNotIn("private-token", json.dumps(report) + str(logs))

    def test_empty_foreground_retains_broker_evidence_before_xml_parse(self):
        report, calls, logs = self.run_probe(empty=True)
        self.assertEqual(report["result"], "FAIL")
        self.assertIn("zero bytes", report["error"])
        self.assertIn("after_foreground", report)
        self.assertEqual(report["evidence"]["new_prepared_connections"], 1)
        self.assertEqual(report["evidence"]["verified_connections"], 0)
        self.assertIn("promoted", [event["event"] for event in report["evidence"]["events"]])

    def test_foreground_exception_still_captures_final_broker_state(self):
        report, calls, logs = self.run_probe(fail_foreground=True)
        self.assertEqual(report["result"], "FAIL")
        self.assertIn("after_failure", report)
        self.assertEqual(report["evidence"]["new_prepared_connections"], 1)

    def test_launcher_dispatches_into_kodi_and_waits_for_matching_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = str(Path(tmp) / "result.json")
            def dispatch(argv, **kwargs):
                self.assertIn("--action=RunScript(", argv[1])
                config_file = argv[1][len("--action=RunScript("):-1].split(",", 1)[1]
                config = json.loads(Path(config_file).read_text())
                self.assertEqual(config["proxy"], "http://jacinda.lan:8101")
                probe.write_report(output, dict(run_id=config["run_id"], finished=True,
                                               result="PASS: simulated", stage="finished"))
                return types.SimpleNamespace(returncode=0)
            with patch.object(sys, "argv", ["probe", "--output", output]), \
                    patch("shutil.which", return_value="/usr/bin/kodi-send"), \
                    patch.object(probe.subprocess, "run", dispatch):
                self.assertEqual(probe.main(), 0)


if __name__ == "__main__":
    unittest.main()
