"""What goes into the players' zip, and what may not."""
import hashlib
import os
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import player_package as package

ROOT = Path(__file__).resolve().parents[2]


class PlayerPackage(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.deps, self.dll = self.root / "deps", self.root / "version.dll"
        for name, file, text in (("openxr-sdk-1.1.65", "LICENSE", "Apache text"), ("imgui-1.93.1", "LICENSE.txt", "ImGui text"),
                                 ("safetyhook-0.7.0", "Zydis.c", "/****\n  Original Author : Florian Bernd\n\n * Permission is\n * granted SOFTWARE.\n\n****/\ncode")):
            (self.deps / name).mkdir(parents=True)
            (self.deps / name / file).write_text(text, encoding="utf-8")
        self.dll.write_bytes(b"the players' DLL")
        self.launcher = self.root / "DS2 VR Player.exe"
        self.launcher.write_bytes(b"embedded resource: " + self.dll.read_bytes())

    def test_the_zip_has_the_dll_its_licences_and_a_read_me_that_names_them(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        self.assertEqual(set(files), {"Manual/version.dll", "DS2 VR Player.exe", "LICENSE.txt", "THIRD_PARTY.md", "NOTICES.txt", "LEIA-ME.txt", "README.txt"})
        package.write(self.root / "a.zip", files)
        with zipfile.ZipFile(self.root / "a.zip") as made:
            self.assertEqual({name: made.read(name) for name in made.namelist()}, {"DS2-VR/" + key: value for key, value in files.items()})
            self.assertNotIn("DS2-VR/version.dll", made.namelist())
            self.assertFalse(any(name.endswith((".py", ".pdb", ".dmp")) for name in made.namelist()))
        for name in ("LEIA-ME.txt", "README.txt"):
            text = files[name].decode("utf-8-sig")
            for said in ("1.2.3", "abc1234", hashlib.sha256(b"the players' DLL").hexdigest(), "DS2 VR Player.exe", "Manual", "version.dll", "GPL-3.0", "NOTICES.txt", hashlib.sha256(self.launcher.read_bytes()).hexdigest()):
                self.assertIn(said, text)
            self.assertNotRegex(text, r"\{\w+\}", "every blank is filled in")
            self.assertLessEqual(max(map(len, text.splitlines())), 115)

    def test_no_local_symbol_paths_in_either_binary(self):
        # CodeView stores a 16-byte id and a 4-byte age before the zero-terminated PDB name.
        tag = b"RSDS" + bytes(range(20))
        def program(path):
            return b"MZ" + tag + path + b"\0"

        self.dll.write_bytes(program(b"version.pdb"))
        self.launcher.write_bytes(program(b"DS2 VR Player.pdb") + self.dll.read_bytes())
        package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for path in (b"C:\\build\\private\\version.pdb", b"//server/share/Player.PDB", b"../local/version.pdb"):
            for embedded in (True, False):
                with self.subTest(path=path, embedded=embedded):
                    self.dll.write_bytes(program(path if embedded else b"version.pdb"))
                    self.launcher.write_bytes(program(b"DS2 VR Player.pdb" if embedded else path) + self.dll.read_bytes())
                    with self.assertRaisesRegex(machine.Failed, "PDB"):
                        package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")

    def test_the_download_and_both_guides_identify_the_same_release(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        name = package.archive_name("abc1234")
        self.assertRegex(name, r"^DS2-VR-R[0-9]+-abc1234\.zip$")
        page = (ROOT / "tools/player/player.html").read_text(encoding="utf-8")
        for guide in ("LEIA-ME.txt", "README.txt"):
            title, channel = files[guide].decode("utf-8-sig").splitlines()[:2]
            alpha = channel.split(" · ", 1)[0]
            self.assertEqual(alpha, "Alpha 3.1")
            self.assertEqual(package.RELEASE, "R48")
            self.assertIn(f"<strong>{package.RELEASE} · {alpha}</strong>", page)
            self.assertEqual([part.strip() for part in title.split("|")], ["DS2 VR", name.split("-")[2], "abc1234"])

    def test_local_guides_explain_when_similar_hand_poses_do_different_things(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, note, title, terms in (
            ("README.txt", "Open Controls in Player", "BALANCE AND CARGO",
             ("without squeezing", "both straps", "crystals", "standing still", "cargo list", "right Grip",
              "Settings → Comfort → Arm reach for balance", "Measure", "Default", "60%", "50%", "45 cm")),
            ("LEIA-ME.txt", "Abra Controles no Player", "EQUILÍBRIO E CARGA",
             ("sem apertar", "duas alças", "cristais", "parado", "lista de carga", "Grip direito",
              "Ajustes → Conforto → Braços e equilíbrio", "Medir", "Padrão", "60%", "50%", "45 cm")),
        ):
            guide = files[name].decode("utf-8-sig").replace("\r\n", "\n")
            self.assertIn(note, guide.split("\n\n", 2)[1])
            self.assertIn(f"\n{title}\n", guide)
            section = " ".join(guide.split(f"\n{title}\n", 1)[1].split("\n\n", 1)[0].split())
            for term in terms:
                self.assertIn(term, section)

    def test_player_recognizes_the_upgrade_paths_described_in_the_guides(self):
        builds = (ROOT / "tools/player/previous_builds.h").read_text(encoding="utf-8")
        self.assertIn('{"R48 Alpha 3.1 (1de5609)", 12133888, '
                      '"deacd13e91c5cec46dd0c6ab2e43f50d268475fd82d87ce9643cea863d99708f"}', builds)
        for commit in ("ee74ae8", "35e6e73", "e9c15dd", "4ba4ac5", "a565ff7",
                       "d513745", "4d1b8f7", "67583c4", "1cfdf72", "36355c6", "2a88867", "9d2d83c", "e7e9974", "1de5609"):
            self.assertIn(f"({commit})", builds)
            for guide in ("README.txt", "LEIA-ME.txt"):
                self.assertIn(commit, (ROOT / "docs/player" / guide).read_text(encoding="utf-8"))

    def test_upgrading_from_alpha_24_explains_how_to_keep_compatibility_off(self):
        page = (ROOT / "tools/player/player.html").read_text(encoding="utf-8")
        hint = page.split('id="controller-help"', 1)[1].split("</div>", 1)[0]
        for name, title, option, path, action, save, previous in (
            ("README.txt", "UPDATING", "VR Controller Compatibility", "Home → Headset and controllers",
             "uncheck", "Save settings", "off in Alpha 2.4"),
            ("LEIA-ME.txt", "ATUALIZAÇÃO", "Compatibilidade dos controles VR", "Início → Visor e controles",
             "desmarque", "Salvar ajustes", "desligada na Alpha 2.4"),
        ):
            self.assertIn(previous, hint)
            text = (ROOT / "docs/player" / name).read_text(encoding="utf-8")
            update = text.split(f"\n{title}\n", 1)[1].split("\n\n", 1)[0]
            for term in ("4ba4ac5", option, path, action, save):
                self.assertIn(term, update)
                update = update.split(term, 1)[1]

    def test_downgrade_protects_the_alpha_3_profile_before_the_old_player_can_save(self):
        for name, heading, steps in (
            ("README.txt", "RETURNING TO ALPHA 2.4", ("fit.json", "remove Alpha 3", "Alpha 2.4 Player",
                                                       "Install", "arm measurements", "aim damping", "lean steering", "compatibility off")),
            ("LEIA-ME.txt", "VOLTAR À ALPHA 2.4", ("fit.json", "Remova a Alpha 3", "Player da Alpha 2.4",
                                                   "Instalar", "medida dos braços", "inércia da mira", "inclinação na prancha", "controles desligada")),
        ):
            text = (ROOT / "docs/player" / name).read_text(encoding="utf-8")
            self.assertIn(f"\n{heading}\n", text)
            section = " ".join(text.split(f"\n{heading}\n", 1)[1].split("\n\n", 1)[0].split())
            for step in steps:
                self.assertIn(step, section)
                section = section.split(step, 1)[1]

    def test_guides_distinguish_pistol_reload_and_optional_stereo_in_the_room(self):
        for name, reload_title, weapons, room_title, setting, flat in (
            ("README.txt", "MANUAL RELOAD", ("rifle", "bolt", "pistol"), "PRIVATE ROOM",
             "Settings → Comfort → First person in the room", "stays flat"),
            ("LEIA-ME.txt", "RECARGA MANUAL", ("fuzil", "ferrolho", "pistola"), "QUARTO PRIVADO",
             "Ajustes → Conforto → Quarto em primeira pessoa", "tela plana"),
        ):
            text = (ROOT / "docs/player" / name).read_text(encoding="utf-8")
            reload_text = text.split(f"\n{reload_title}\n", 1)[1].split("\n\n", 1)[0]
            room = text.split(f"\n{room_title}\n", 1)[1].split("\n\n", 1)[0]
            for term in weapons:
                self.assertIn(term, reload_text)
            self.assertIn(setting, room)
            self.assertIn(flat, room)

    def test_ladder_modes_in_both_player_guides(self):
        for guide, terms in (
            ("README.txt", ("Settings → Experimental → Ladder placement", "Immersive (default)", "Stabilized", "Head aiming")),
            ("LEIA-ME.txt", ("Ajustes → Experimental → Posicionar escada", "Imersivo (padrão)", "Estabilizado", "Com a cabeça")),
        ):
            text = (ROOT / "docs/player" / guide).read_text(encoding="utf-8")
            for term in terms:
                self.assertIn(term, text)

    def test_return_from_the_external_layer_includes_saving_the_choice_before_restarting(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, steps in (("LEIA-ME.txt", ("saia do OFXR", "Em Imagem", "Native Framegen", "salve os ajustes", "reabra o jogo")),
                            ("README.txt", ("exit OFXR", "Under Picture", "Native Framegen", "save your settings", "restart the game"))):
            text = files[name].decode("utf-8-sig").replace("\r\n", "\n").rsplit("Disable", 1)[1].split("\n\n", 1)[0]
            for step in steps:
                self.assertIn(step, text)
                text = text.split(step, 1)[1]

    def test_alpha_guides_cover_the_same_limits_and_menu_gesture_before_installing(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, start, hints in (
            ("README.txt", "WITH THE LAUNCHER", ("choice text", "left ear", "left stick", "back up", "English")),
            ("LEIA-ME.txt", "COM O LAUNCHER", ("texto das escolhas", "orelha esquerda", "analógico esquerdo", "cópia", "inglês")),
        ):
            first = files[name].decode("utf-8-sig").split(start)[0]
            for phrase in ("Alpha 3.1", "D-pad", "RTX 4080 SUPER", "Quest 3", "RTX 5070", "90 Hz", *hints):
                self.assertIn(phrase, first)

    def test_terminal_map_and_heading_match_the_player_controls(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, directions in (
            ("LEIA-ME.txt", ("analógico esquerdo", "prévia do mapa", "mapa interativo", "direcional", "Grip esquerdo",
                             "Visor completo no veículo", "transportador flutuante", "toque em X", "Prancha e veículos")),
            ("README.txt", ("left stick", "map preview", "interactive map", "D-pad", "left Grip",
                            "Full vehicle visor", "floating carrier", "tap X", "Board and vehicles")),
        ):
            guide = files[name].decode("utf-8-sig")
            for direction in directions:
                self.assertIn(direction, guide)

    def test_reading_a_choice_precedes_sending_a_direction_in_both_guides(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, heading, steps, obsolete in (
            ("README.txt", "READING A CHOICE", ("centered", "ear", "without Grip", "flat picture",
                                                   "read the options", "move the stick", "lower your hand"), "cannot restore missing text"),
            ("LEIA-ME.txt", "COMO LER UMA ESCOLHA", ("centralizado", "orelha", "sem apertar o Grip", "imagem plana",
                                                      "ler as opções", "mova o analógico", "abaixe a mão"), "não recupera textos cortados"),
        ):
            text = files[name].decode("utf-8-sig").replace("\r\n", "\n")
            self.assertNotIn(obsolete, text)
            self.assertIn(heading, text)
            section = " ".join(text.split(heading, 1)[1].split("\n\n", 1)[0].split())
            for step in steps:
                self.assertIn(step, section)
                section = section.split(step, 1)[1]

    def test_player_explains_one_sample_in_the_counter_and_both_guides(self):
        page = (ROOT / "tools/player/player.html").read_text(encoding="utf-8")
        help_text = page.split('id="fps-guide"', 1)[1].split("</details>", 1)[0]
        for name, title, example, rate, rounded in (
            ("README.txt", "FPS WHILE PLAYING", "30 | 80 of 90", "per second", "rounded"),
            ("LEIA-ME.txt", "FPS DURANTE O JOGO", "30 | 80 de 90", "por segundo", "arredondadas"),
        ):
            guide = (ROOT / "docs/player" / name).read_text(encoding="utf-8")
            section = guide.split(f"\n{title}\n", 1)[1].split("\n\n", 1)[0]
            peak = ("Peak", "five readings", "125 ms") if name == "README.txt" else ("Pico", "cinco leituras", "125 ms")
            for term in (example, rate, rounded, *peak):
                self.assertIn(term, help_text)
                self.assertIn(term, section)

    def test_player_guides_follow_the_headset_panel(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, expected, stale in (
            ("LEIA-ME.txt", ("Ajustes → Centralizar", "Centralizado", "Conforto → Altura da câmera",
                             "Ajustes → Relatório → Marcar problema agora", "Ajustes → Desempenho → Mostrar FPS em VR",
                             "Imagem → Mostrar FPS em VR", "Não some Originais e Gerados", "Enviados", "Gerados mostra --",
                             "Guia → Tutorial da roda", "Pular", "Repetir", "Ajustes → Conforto → Tutorial",
                             "analógico direito", "voltar ao centro", "Grip direito ou Y", "Grip esquerdo e toque em Y",
                             "Cordas e escadas com as mãos", "Duas mãos nas bordas",
                             "Próxima sessão vale uma vez", "sessão atual", "até 200 MB"), "abra Básico"),
            ("README.txt", ("Settings → Recenter", "Recentered", "Comfort → Camera height",
                            "Settings → Report → Mark problem now", "Settings → Frame stats → Show FPS in VR",
                            "Picture → Show FPS in VR", "Do not add Original and Generated", "Submitted", "Generated shows --",
                            "Guide → Wheel tutorial", "Skip", "Replay", "Settings → Comfort → Tutorial",
                            "right stick", "return to center", "right Grip or Y", "left Grip and tap Y",
                            "Ropes and ladders by hand", "Two hands on ledges",
                            "Next session applies once", "current session", "up to 200 MB"), "open Basic"),
        ):
            guide = files[name].decode("utf-8-sig")
            for path in expected:
                self.assertIn(path, guide)
            self.assertNotIn(stale, guide)

    def test_rejects_launcher_with_a_different_embedded_proxy(self):
        self.launcher.write_bytes(b"an older program")
        with self.assertRaisesRegex(machine.Failed, "exact DLL"):
            package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")

    def test_repeatable_and_does_not_clobber_an_existing_zip(self):
        target = self.root / "example.zip"
        files = {"Manual/version.dll": b"stand-in"}
        package.write(target, files)
        saved = target.read_bytes()
        package.write(target, files)
        with self.assertRaisesRegex(machine.Failed, "replace"):
            package.write(target, {"wrong": b"different"})
        self.assertEqual(target.read_bytes(), saved)
        self.assertFalse(list(self.root.glob("*.partial")))

    def test_the_new_player_can_remove_a_verified_earlier_build(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, section, terms in (
            ("README.txt", "UPDATING", ("new Player", "Previous version", "Remove", "Install", "SHA-256", "Another DLL")),
            ("LEIA-ME.txt", "ATUALIZAÇÃO", ("novo Player", "Versão anterior", "Remover", "Instalar", "SHA-256", "Outra DLL")),
        ):
            text = files[name].decode("utf-8-sig").replace("\r\n", "\n").split("\n" + section + "\n")[1].split("\n\n")[0]
            for term in terms:
                self.assertIn(term, text)
                text = text.split(term, 1)[1]

    def test_switching_to_development_preserves_the_player_profile(self):
        files = package.contents(ROOT, self.deps, self.dll, self.launcher, "1.2.3", "abc1234")
        for name, action in (("LEIA-ME.txt", "Remover"), ("README.txt", "Remove")):
            text = files[name].decode("utf-8-sig")
            self.assertTrue(any("Dev" in line and action in line and "Player" in line for line in text.splitlines()))

    def test_every_library_inside_brings_its_licence(self):
        said = package.notices(ROOT, self.deps)
        for text in ("Apache text", "ImGui text", "Florian Bernd\n\nPermission is\ngranted SOFTWARE.", "Copyright (c) 2026 nick10180", "SIL OPEN FONT LICENSE"):
            self.assertIn(text, said)
        for credit in ("SafetyHook", "Boost Software License - Version 1.0", "Zycore-C", "Joel Hoener", "Mappa"):
            self.assertIn(credit, said)
        self.assertIn((ROOT / "docs/licences/safetyhook-bsl.txt").read_text(encoding="utf-8").strip(), said)
        self.assertNotIn("code", said.split("Zydis")[1].split("FS25VR")[0])
        libraries = (ROOT / "cmake/dependencies.cmake").read_text(encoding="utf-8")
        for name in package.DEPENDENCIES:
            self.assertIn(name, libraries, "the version that the build takes")

    def test_a_licence_that_moved_stops_the_package(self):
        (self.deps / "safetyhook-0.7.0/Zydis.c").write_text("nothing", encoding="utf-8")
        with self.assertRaisesRegex(machine.Failed, "no licence text"):
            package.notices(ROOT, self.deps)

    def test_stale_launcher_is_checked_independently_of_the_dll(self):
        made = self.launcher.stat().st_mtime
        for name in ("player/files.cpp", "player/previous_builds.h", "player/player.js", "player/player.html", "player/player.css", "player/icon.py",
                     "player/assets.rc.in", "player/names.h.in", "player/CMakeLists.txt", "launcher/page.html", "launcher/page.css"):
            with self.subTest(asset=name):
                asset = self.root / "tools" / name
                asset.parent.mkdir(parents=True, exist_ok=True)
                asset.write_text("updated")
                os.utime(asset, (made + 3, made + 3))
                self.assertIsNone(package.stale(self.dll, self.root))
                self.assertEqual(package.stale_launcher(self.launcher, self.root), asset)
                os.utime(asset, (made - 3, made - 3))
                self.assertIsNone(package.stale_launcher(self.launcher, self.root))

    def test_a_dll_older_than_its_sources_is_found(self):
        source = self.root / "src/a/b.cpp"
        source.parent.mkdir(parents=True)
        for name in (source, self.root / "CMakeLists.txt", self.root / "game.toml"):
            name.write_text("x")
            os.utime(name, (1000, 1000))
        os.utime(self.dll, (2000, 2000))
        self.assertIsNone(package.stale(self.dll, self.root))
        os.utime(source, (3000, 3000))
        self.assertEqual(package.stale(self.dll, self.root), source)


if __name__ == "__main__":
    unittest.main()
