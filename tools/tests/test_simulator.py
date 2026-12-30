import json
import os
import stat
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import simulator


class Simulator(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        # Hosted Windows runners can expose the same temp folder as RUNNER~1 and runneradmin.
        self.lab = Path(folder.name).resolve()
        self.patch = self.lab / "xr-sim.patch"
        self.patch.write_bytes(b"one")

    def built(self):
        """A finished build, without building."""
        folder = simulator.home(self.lab, self.patch)
        dll = simulator.runtime_dll(folder)
        dll.parent.mkdir(parents=True)
        dll.write_bytes(b"runtime")
        (folder / "ready.json").write_text(json.dumps({"dll": simulator.sha256(dll)}), encoding="utf-8")
        self.library(folder, dll)
        return folder

    def library(self, folder, path):
        simulator.manifest(folder).write_text(json.dumps({
            "file_format_version": "1.0.0", "runtime": {"name": "xr-sim", "library_path": str(path)}
        }), encoding="utf-8")

    def test_a_finished_build_is_ready(self):
        self.assertTrue(simulator.is_ready(self.built()))

    @unittest.skipUnless(os.name == "nt", "Windows path lengths")
    def test_cleaning_a_simulator_case_reaches_the_deep_shader_cache(self):
        folder = self.lab / "simulator/live_first"
        sibling = self.lab / "simulator/live_owner/keep.txt"
        sibling.parent.mkdir(parents=True)
        sibling.write_bytes(b"keep")
        cache = folder / "lab/shaders/kept" / ("a" * 64 + "-621.47") / "01798611678423753200/D3DSCache/d06a1fe38010ee2"
        leaf = cache / ("a" * 124 + ".dxcache-wal")
        self.assertGreater(len(str(leaf)), 260)
        self.assertEqual(leaf.relative_to(self.lab).parts[:2], ("simulator", "live_first"))
        name = str(leaf)
        file = Path("\\\\?\\UNC\\" + name[2:] if name.startswith("\\\\") else "\\\\?\\" + name)
        file.parent.mkdir(parents=True)
        file.write_bytes(b"shader log")
        self.addCleanup(file.unlink, missing_ok=True)
        simulator.remove(folder)
        self.assertFalse(file.exists())
        self.assertFalse(folder.exists())
        simulator.remove(folder)
        self.assertEqual(sibling.read_bytes(), b"keep")

    def test_cleaning_a_simulator_case_still_removes_read_only_files(self):
        folder = self.lab / "simulator/live_first"
        folder.mkdir(parents=True)
        file = folder / "read-only"
        file.write_bytes(b"object")
        file.chmod(stat.S_IREAD)
        simulator.remove(folder)
        self.assertFalse(folder.exists())

    @unittest.skipUnless(os.name == "nt", "Windows extended paths")
    def test_extended_paths_preserve_the_share_and_are_idempotent(self):
        for ordinary, extended in ((r"C:\lab\case", r"\\?\C:\lab\case"),
                                   (r"\\server\share\case", r"\\?\UNC\server\share\case")):
            with self.subTest(path=ordinary):
                self.assertEqual(simulator.extended_path(ordinary), Path(extended))
                self.assertEqual(simulator.extended_path(extended), Path(extended))

    @unittest.skipUnless(os.name == "nt", "Windows junctions")
    def test_cleaning_a_case_does_not_follow_a_junction_to_its_neighbor(self):
        import _winapi
        folder = self.lab / "simulator/live_first"
        neighbor = self.lab / "simulator/live_owner"
        folder.mkdir(parents=True)
        neighbor.mkdir()
        (neighbor / "keep").write_bytes(b"safe")
        link = folder / "other"
        _winapi.CreateJunction(str(neighbor), str(link))
        self.assertTrue(link.is_junction())
        simulator.remove(folder)
        self.assertFalse(folder.exists())
        self.assertEqual((neighbor / "keep").read_bytes(), b"safe")

    def test_an_interrupted_build_is_not_ready(self):
        folder = self.built()
        (folder / "ready.json").unlink()
        self.assertFalse(simulator.is_ready(folder))

    def test_a_replaced_dll_is_not_ready(self):
        folder = self.built()
        simulator.runtime_dll(folder).write_bytes(b"another")
        self.assertFalse(simulator.is_ready(folder))

    def test_a_manifest_for_another_dll_is_not_ready(self):
        folder = self.built()
        for library in (self.lab / "other.dll", "xrsim.dll", "build/bin/other.dll"):
            with self.subTest(library=library):
                self.library(folder, library)
                self.assertFalse(simulator.is_ready(folder))

    def test_prepare_repairs_a_moved_manifest_without_rebuilding(self):
        folder = self.built()
        moved = folder.rename(self.lab / "relocated")
        step = Mock()
        with patch.object(simulator, "home", return_value=moved):
            self.assertEqual(simulator.prepare(self.lab, {}, {}, step), moved)
        step.assert_not_called()
        library = json.loads(simulator.manifest(moved).read_text(encoding="utf-8"))["runtime"]["library_path"]
        self.assertEqual(Path(library), simulator.runtime_dll(moved))
        self.assertTrue(simulator.is_ready(moved))

    def test_missing_or_corrupt_manifest_is_restored_from_a_valid_build(self):
        folder = self.built()
        step = Mock()
        for broken in (None, "half a file", "[]", '{"file_format_version":"1.0.0","runtime":{"library_path":null}}'):
            with self.subTest(broken=broken):
                manifest = simulator.manifest(folder)
                if broken is None:
                    manifest.unlink()
                else:
                    manifest.write_text(broken, encoding="utf-8")
                self.assertFalse(simulator.is_ready(folder))
                with patch.object(simulator, "home", return_value=folder):
                    simulator.prepare(self.lab, {}, {}, step)
                self.assertTrue(simulator.is_ready(folder))
        step.assert_not_called()

    def test_relative_library_path_is_resolved_from_the_manifest(self):
        folder = self.built()
        self.library(folder, "build/bin/xrsim.dll")
        self.assertTrue(simulator.is_ready(folder))
        step = Mock()
        with patch.object(simulator, "home", return_value=folder):
            simulator.prepare(self.lab, {}, {}, step)
        step.assert_not_called()
        library = json.loads(simulator.manifest(folder).read_text(encoding="utf-8"))["runtime"]["library_path"]
        self.assertEqual(Path(library), simulator.runtime_dll(folder))

    def test_a_new_patch_gets_its_own_build(self):
        before = simulator.home(self.lab, self.patch)
        self.patch.write_bytes(b"two")
        self.assertNotEqual(simulator.home(self.lab, self.patch), before)

    def test_only_the_child_process_is_told_about_the_simulator(self):
        base = {"PATH": "x"}
        env = simulator.environment(self.lab, self.lab / "run", base, layers=[])
        self.assertEqual(env["XR_RUNTIME_JSON"], str(self.lab / "xr-sim.json"))
        self.assertEqual(env["XRSIM_DIR"], str(self.lab / "run"))
        self.assertEqual(base, {"PATH": "x"})

    def test_runtime_path_does_not_depend_on_the_child_working_directory(self):
        env = simulator.environment(Path("runtime"), Path("run"), {}, layers=[])
        self.assertEqual(Path(env["XR_RUNTIME_JSON"]), Path.cwd() / "runtime/xr-sim.json")

    def test_layers_of_other_software_stay_out(self):
        layer, broken = self.lab / "layer.json", self.lab / "broken.json"
        layer.write_text(json.dumps({"api_layer": {"name": "x", "disable_environment": "DISABLE_X"}}), encoding="utf-8")
        broken.write_text("{", encoding="utf-8")
        env = simulator.environment(self.lab, self.lab / "run", {}, layers=[broken, layer, self.lab / "missing.json"])
        self.assertEqual(env["DISABLE_X"], "1")

    def test_an_administrator_would_get_another_runtime(self):
        ours = str(simulator.manifest(self.lab))
        self.assertTrue(simulator.is_ignored(self.lab, elevated=True, machine_runtime="C:/headset.json"))
        self.assertFalse(simulator.is_ignored(self.lab, elevated=True, machine_runtime=ours))
        self.assertFalse(simulator.is_ignored(self.lab, elevated=False, machine_runtime="C:/headset.json"))


if __name__ == "__main__":
    unittest.main()
