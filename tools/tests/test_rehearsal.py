"""No network, production signing material or installation."""
import json
from unittest import TestCase
from unittest.mock import patch

from tools.ci import rehearsal
from tools.tests import test_deployment as fixtures
from pgs_pack import archive, members
from pgs_pkg import formats


class Rehearsal(TestCase):
    def setUp(self):
        device = self.device = fixtures.Deployment()
        self.addCleanup(device.doCleanups)
        device.setUp()
        device.official_fixture()
        anchor = patch.object(rehearsal, "official", return_value=device.source)
        anchor.start()
        self.addCleanup(anchor.stop)
        self.key = device.work / "preview.key"
        formats.openssl("genpkey", "-algorithm", "Ed25519", "-out", self.key)
        self.public = formats.openssl("pkey", "-in", self.key, "-pubout").decode()
        self.preview = device.work / "preview"
        self.preview.mkdir()

    def compare(self, label="1.1.0", extra=b"", runtime=None):
        d = self.device
        d.package(label, extra)
        folder = d.work / "clock"
        info = formats.load(folder / "info.json")
        lib = runtime or d.lib
        asset = archive(self.preview / "clock.pgsapp", members(folder, info), "",
                        offline=dict(info=info, source="preview", library=lib, key=self.key))
        index = dict(format=formats.FORMAT, target=formats.TARGET, source="preview", revision=2,
                     apps=[dict(manifest=info, asset=asset)], libraries=[lib])
        formats.sign(index, self.key)
        (self.preview / "index.json").write_text(json.dumps(index))
        return rehearsal.compare(d.work, self.preview, self.public)

    def test_different_identity_same_payload(self):
        self.assertEqual(self.compare(), [])

    def test_new_version(self):
        self.assertEqual(self.compare("1.2.0", b"changed"), ["clock: 1.1.0 -> 1.2.0"])

    def test_same_version_different_binary(self):
        with self.assertRaisesRegex(ValueError, "bump app version"):
            self.compare(extra=b"changed")

    def test_downgrade(self):
        with self.assertRaisesRegex(ValueError, "regression"):
            self.compare("1.0.9")

    def test_reused_runtime_name(self):
        lib = self.device.lib
        with self.assertRaisesRegex(ValueError, "bump core version"):
            self.compare("1.2.0", runtime=dict(lib, asset=dict(lib["asset"], sha256="0"*64)))

    def test_previous_index_is_verified(self):
        self.device.index.write_text(self.device.index.read_text().replace('"revision": 1', '"revision": 3'))
        with self.assertRaisesRegex(ValueError, "OpenSSL"):
            self.compare()

    def test_previous_package_must_match_the_index(self):
        (self.device.work / "clock.pgsapp").write_bytes(b"corrupt")
        with self.assertRaisesRegex(ValueError, "invalid package file"):
            self.compare()
