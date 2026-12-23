"""Check the supported T8 build and deployment assumptions without a board."""

import csv
import json
from pathlib import Path
import tempfile
import unittest

from tools import container_build, device, ota


class BoardTests(unittest.TestCase):
    def test_t8_identity_and_slots(self):
        settings = json.loads((device.ROOT / "tools/toolchain.json").read_text())
        self.assertEqual(settings["target"], "esp32")
        self.assertEqual(settings["board"], "ttgo-t8")
        self.assertEqual(device.BOARD, settings["board"])
        self.assertEqual(device.DEFAULT_BUILD, device.ROOT / "build" / settings["board"])
        with (device.ROOT / "partitions.csv").open(newline="") as source:
            slots = [
                (name, subtype, int(offset, 0), int(size, 0))
                for name, kind, subtype, offset, size, *_ in csv.reader(source, skipinitialspace=True)
                if kind == "app"
            ]
        self.assertEqual(ota.MAX_IMAGE, 0x1E0000)
        self.assertEqual(
            slots,
            [("ota_0", "ota_0", 0x20000, ota.MAX_IMAGE), ("ota_1", "ota_1", 0x200000, ota.MAX_IMAGE)],
        )

    def test_generated_project_and_flash_target_must_match_toolchain(self):
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory)
            for project, chip in (("esp32", "esp32"), ("esp32c3", "esp32"), ("esp32", "esp32c3")):
                with self.subTest(project=project, chip=chip):
                    (build / "project_description.json").write_text(json.dumps({"target": project}))
                    (build / "flasher_args.json").write_text(
                        json.dumps({"extra_esptool_args": {"chip": chip}})
                    )
                    if project == chip:
                        container_build.verify_target(build, "esp32")
                    else:
                        with self.assertRaises(RuntimeError):
                            container_build.verify_target(build, "esp32")
