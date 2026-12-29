"""The guard is fed JSON, as Claude Code does. No command here is ever run: it is only judged."""
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import guard
import machine

IDENTITY = ("Marco", "marco@example.com")
GAME = r"D:\SteamLibrary\steamapps\common\DEATH STRANDING 2 - ON THE BEACH"  # what local.toml says in these tests
GAME_FWD = GAME.replace("\\", "/")
GAME_GIT = "/d/" + GAME_FWD[3:]  # Git Bash
GAME_ESC = GAME_GIT.replace(" ", "\\ ")
SAVES = r"C:\Users\someone\Documents\DEATH STRANDING 2 - ON THE BEACH"
SAVES_GIT = "/c/Users/someone/Documents/DEATH STRANDING 2 - ON THE BEACH"
ROBOT, SPARKLE = "\U0001F916", "Generated with Some Tool"
TRAILER = "Co-authored-by: Helper <helper@example.com>"
EXE = f'{GAME}\\DS2.exe'
BOTH, BASH, POWERSHELL = "BP", "B", "P"  # the shells a row is judged in

# rule -> (blocked, allowed); each row is (shells, command).
CASES = {
    "launch-game": ([
        (BOTH, f'"{EXE}"'),
        (BOTH, "python tools/vrdev.py game first"),
        (BOTH, "python tools/vrdev.py game open"),
        (BOTH, "python tools/vrdev.py game serve"),
        (BOTH, "python tools/vrdev.py game serve --scene interior"),
        (BOTH, "python tools/vrdev.py game try hands --scene interior"),
        (BASH, "./DS2.exe"),
        (BASH, f'"{GAME_GIT}/DS2.exe" -windowed'),
        (BASH, f'cd "{GAME_GIT}" && ./DS2.exe'),
        (BASH, 'bash -c "./DS2.exe"'),
        (BASH, "start steam://run/3280350"),
        (POWERSHELL, f'& "{EXE}"'),
        (POWERSHELL, f'Start-Process -FilePath "{EXE}"'),
        (POWERSHELL, "Start-Process steam://rungameid/3280350"),
        (POWERSHELL, f'cd "{GAME}"; .\\DS2.exe'),
        (POWERSHELL, f'powershell -NoProfile -Command "Start-Process \'{EXE}\'"'),
        (POWERSHELL, r'& "C:\Program Files (x86)\Steam\steam.exe" -applaunch 3280350'),
        (POWERSHELL, f'iex "& \'{EXE}\'"'),
        (POWERSHELL, f'Start-Process (Join-Path "{GAME}" "DS2.exe")'),
        (BOTH, "steam -applaunch 3280350"),
        (BOTH, 'cmd /c start "" steam://rungameid/3280350'),
        (BOTH, "explorer.exe steam://rungameid/3280350"),
        (BOTH, 'Start-Process steam -ArgumentList "-applaunch","3280350"'),
        (BOTH, f'''python -c "import os; os.startfile(r'{EXE}')"'''),
        (BOTH, f'''python -c "import subprocess; subprocess.Popen([r'{EXE}'])"'''),
    ], [
        (BOTH, 'python tools/vrdev.py game close'),
        (BOTH, 'grep "DS2.exe" docs/ROADMAP.md'),
        (BOTH, "cat game.toml"),
        (BOTH, 'git commit -m "Read the imports of DS2.exe with dumpbin"'),
        (BOTH, "python tools/vrdev.py doctor"),
        (BOTH, 'echo "steam://rungameid/3280350 is what an agent must never open"'),
        (BOTH, "steam -applaunch 12345"),
        (BOTH, "tasklist | findstr DS2.exe"),
        (BOTH, "taskkill /IM DS2.exe"),
        (BOTH, "curl https://store.steampowered.com/app/3280350"),
        (BASH, f'ls -l "{GAME_GIT}/DS2.exe"'),
        (BASH, f'sha256sum "{GAME_GIT}/DS2.exe"'),
        (POWERSHELL, f'Get-FileHash "{EXE}" -Algorithm SHA256'),
        (POWERSHELL, 'Select-String -Path docs\\*.md -Pattern "DS2.exe"'),
        (POWERSHELL, f'(Get-Item "{EXE}").Length'),
        (POWERSHELL, "Get-Process DS2 | Stop-Process"),
        (BOTH, '''python -c "print('DS2.exe')"'''),
    ]),
    "game-folder": ([
        (BASH, f'cp build/version.dll "{GAME_GIT}/version.dll"'),
        (BASH, f'rm "{GAME_GIT}/version.dll"'),
        (BASH, f'mv x.dll "{GAME_FWD}/"'),
        (BASH, f'echo hi > "{GAME_FWD}/note.txt"'),
        (BASH, f'echo hi 2>/dev/null >> "{GAME_GIT}/note.txt"'),
        (BASH, f"touch {GAME_ESC}/x"),
        (BASH, f'cd "{GAME_GIT}" && rm version.dll'),
        (BASH, f'cat x | tee "{GAME_FWD}/x"'),
        (BASH, f'unzip -o mod.zip -d "{GAME_GIT}"'),
        (BASH, f'tar -xf mod.tar -C "{GAME_GIT}"'),
        (BASH, f'sed -i s/a/b/ "{GAME_GIT}/game.cfg"'),
        (BASH, f'bash -c \'rm "{GAME_GIT}/version.dll"\''),
        (BASH, f'echo "$(rm "{GAME_GIT}/version.dll")"'),
        (BASH, f'GAME="{GAME_GIT}"; cp x.dll "$GAME/version.dll"'),
        (BASH, 'cp x.dll "/e/Another Library/steamapps/common/DEATH STRANDING 2 - ON THE BEACH/version.dll"'),
        (POWERSHELL, f'Copy-Item build\\version.dll "{GAME}\\version.dll"'),
        (POWERSHELL, f'Copy-Item -Path .\\x.dll -Destination "{GAME}"'),
        (POWERSHELL, f'Remove-Item "{GAME}\\version.dll" -Force'),
        (POWERSHELL, f'Move-Item x.dll "{GAME}\\"'),
        (POWERSHELL, f'Set-Content -Path "{GAME}\\mod.ini" -Value x'),
        (POWERSHELL, f'"x" | Out-File "{GAME}\\a.txt"'),
        (POWERSHELL, f'New-Item -ItemType File "{GAME}\\a.txt"'),
        (POWERSHELL, f'$g = "{GAME}"; Copy-Item x.dll "$g\\version.dll"'),
        (POWERSHELL, f'Expand-Archive mod.zip -DestinationPath "{GAME}"'),
        (POWERSHELL, f'robocopy build "{GAME}" version.dll'),
        (POWERSHELL, f'xcopy /Y x.dll "{GAME}\\"'),
        (POWERSHELL, f'cd "{GAME}"; Remove-Item version.dll'),
        (POWERSHELL, f'[System.IO.File]::WriteAllText("{GAME}\\x", "y")'),
        (POWERSHELL, f'Get-ChildItem *.dll | ForEach-Object {{ Copy-Item $_ "{GAME}" }}'),
        (POWERSHELL, f'Invoke-WebRequest https://example.com/x -OutFile "{GAME}\\x"'),
        (BOTH, f'''python -c "import shutil; shutil.copy('x.dll', r'{GAME}\\version.dll')"'''),
        (BOTH, f'''python -c "import os; os.remove('{GAME_FWD}/version.dll')"'''),
        (BOTH, f'''python -c "open(r'{GAME}\\x.cfg', 'w').write('a')"'''),
        (BASH, f"python - <<'EOF'\nimport pathlib\npathlib.Path('{GAME_FWD}/x').write_text('y')\nEOF"),
        (BASH, f'find "{GAME_GIT}" -name "*.dll" -delete'),
    ], [
        (BOTH, f'cat "{GAME_FWD}/game.cfg"'),
        (BOTH, f'ls "{GAME_FWD}"'),
        (BOTH, f'cp "{GAME_FWD}/version.dll" ./backup.dll'),
        (BOTH, "python tools/vrdev.py install"),
        (BOTH, "python tools/vrdev.py remove"),
        (BOTH, "python tools/vrdev.py status"),
        (BOTH, 'git commit -m "Never write to the game folder by hand, only through vrdev"'),
        (BOTH, f'echo "rm {GAME_FWD}/version.dll"'),
        (BOTH, "rm -rf build"),
        (BOTH, "cp a.dll b.dll"),
        (BASH, f'grep -r foo "{GAME_GIT}"'),
        (BASH, f'du -sh "{GAME_GIT}"'),
        (BASH, f'sha256sum "{GAME_GIT}/DS2.exe" > hashes.txt'),
        (BASH, f'tar -tf "{GAME_GIT}/mod.tar"'),
        (BASH, f'sed -n 1p "{GAME_GIT}/game.cfg"'),
        (BASH, f'unzip -l "{GAME_GIT}/mod.zip"'),
        (BASH, "echo hi 2>&1 > out.txt"),
        (POWERSHELL, f'Get-Content "{GAME}\\game.cfg"'),
        (POWERSHELL, f'Copy-Item "{GAME}\\DS2.exe" .\\copy.exe'),
        (POWERSHELL, f'Get-ChildItem "{GAME}" -Recurse'),
        (POWERSHELL, f'Get-FileHash "{GAME}\\version.dll"'),
        (POWERSHELL, f'[System.IO.File]::ReadAllText("{GAME}\\game.cfg")'),
        (POWERSHELL, f'Test-Path "{GAME}\\version.dll"'),
        (POWERSHELL, 'Write-Output "hi" > out.txt'),
        (BOTH, f'''python -c "print(open(r'{GAME}\\game.cfg').read())"'''),
        (BOTH, f'''python -c "import hashlib; print(hashlib.sha256(open(r'{GAME}\\DS2.exe', 'rb').read()).hexdigest())"'''),
        (BASH, "python - <<'EOF'\nprint('hello')\nEOF"),
        (BASH, f'find "{GAME_GIT}" -name "*.dll"'),
    ]),
    "saves-folder": ([
        (BASH, f'cp save.dat "{SAVES_GIT}/save.dat"'),
        (BASH, 'rm -r "$HOME/Documents/DEATH STRANDING 2 - ON THE BEACH"'),
        (BASH, 'cp save.dat ~/Documents/"DEATH STRANDING 2 - ON THE BEACH"/save.dat'),
        (BASH, f'echo x > "{SAVES_GIT}/a"'),
        (BASH, f'mv "{SAVES_GIT}/slot1" .'),
        (BASH, f'cd "{SAVES_GIT}" && rm -f *.dat'),
        (POWERSHELL, 'Remove-Item "$env:USERPROFILE\\Documents\\DEATH STRANDING 2 - ON THE BEACH\\slot1.dat"'),
        (POWERSHELL, f'Copy-Item x.dat "{SAVES}\\"'),
        (POWERSHELL, r'Set-Content "C:\Users\someone\OneDrive\Documents\DEATH STRANDING 2 - ON THE BEACH\a" x'),
        (POWERSHELL, f'Move-Item "{SAVES}\\slot1" .\\elsewhere'),
        (POWERSHELL, f'Clear-Content "{SAVES}\\profile.cfg"'),
        (BOTH, f'''python -c "import shutil; shutil.rmtree(r'{SAVES}')"'''),
    ], [
        (BOTH, f'ls "{SAVES_GIT}"'),
        (BOTH, 'ls "~/Documents/DEATH STRANDING 2 - ON THE BEACH"'),
        (BOTH, 'cp "$HOME/Documents/DEATH STRANDING 2 - ON THE BEACH/slot1.dat" ./backup/'),
        (BOTH, 'git commit -m "Back up the saves before a run, never write to them"'),
        (BOTH, 'rm -rf "$HOME/Documents/Another Game/slot1"'),
        (BASH, f'cat "{SAVES_GIT}/profile.cfg"'),
        (BASH, f'sha256sum "{SAVES_GIT}/slot1.dat"'),
        (POWERSHELL, f'Get-ChildItem "{SAVES}"'),
        (POWERSHELL, f'Copy-Item "{SAVES}\\*" -Destination "D:\\sample-workspace\\lab\\saves-backup" -Recurse'),
        (POWERSHELL, f'Get-Content "{SAVES}\\profile.cfg"'),
        (POWERSHELL, f'Get-FileHash "{SAVES}\\slot1.dat"'),
        (BOTH, f'''python -c "print(open(r'{SAVES}\\profile.cfg').read())"'''),
    ]),
    "destructive-git": ([
        (BOTH, "git reset --hard"),
        (BOTH, "git reset --hard HEAD~1"),
        (BOTH, "git -C D:/sample-workspace/repo reset --hard origin/main"),
        (BOTH, "git clean -fd"),
        (BOTH, "git clean -fdx"),
        (BOTH, "git clean --force"),
        (BOTH, "git stash"),
        (BOTH, "git stash pop"),
        (BOTH, 'git stash push -m "wip"'),
        (BOTH, "git -c core.pager=cat stash drop"),
        (BOTH, "git push --force"),
        (BOTH, "git push -f origin main"),
        (BOTH, "git push origin +main"),
        (BOTH, "git push --force-with-lease origin topic"),
        (BOTH, "git checkout -- tools/vrdev.py"),
        (BOTH, "git checkout HEAD -- ."),
        (BOTH, "git checkout ."),
        (BOTH, "git restore tools/vrdev.py"),
        (BOTH, "git restore --source=HEAD~1 ."),
        (BASH, "cd repo && git reset --hard && git status"),
        (POWERSHELL, "git status; git reset --hard"),
        (BOTH, "git.exe stash"),
    ], [
        (BOTH, "git status"),
        (BOTH, "git diff"),
        (BOTH, "git log --grep=stash"),
        (BOTH, "git stash list"),
        (BOTH, "git stash show -p"),
        (BOTH, "git reset HEAD tools/vrdev.py"),
        (BOTH, "git reset --soft HEAD~1"),
        (BOTH, "git clean -n"),
        (BOTH, "git clean -nd"),
        (BOTH, "git push origin topic"),
        (BOTH, "git push -u origin topic"),
        (BOTH, "git checkout main"),
        (BOTH, "git checkout -b topic"),
        (BOTH, "git switch main"),
        (BOTH, "git restore --staged tools/vrdev.py"),
        (BOTH, "git branch -d topic"),
        (BOTH, 'echo "git reset --hard is banned"'),
        (BOTH, 'grep -rn "git stash" docs'),
        (BOTH, 'git commit -m "Explain why git reset --hard and git stash are banned"'),
    ]),
    "agent-credit": ([
        (BASH, f'git commit -m "Add thing\n\n{TRAILER}"'),
        (BOTH, f'git commit -m "Add thing" -m "{TRAILER}"'),
        (BASH, f"git commit -F - <<'EOF'\nAdd thing\n\n{TRAILER}\nEOF"),
        (BASH, f"git commit -m \"$(cat <<'EOF'\nAdd thing\n\n{ROBOT} {SPARKLE}\nEOF\n)\""),
        (BASH, f"git commit -am \"Add thing\n\n{SPARKLE}\""),
        (POWERSHELL, f"git commit -m @'\nAdd thing\n\n{TRAILER}\n'@"),
        (POWERSHELL, f'git commit -m "Add thing`n`n{TRAILER}"'),  # a backtick-n is a new line in PowerShell
        (BASH, f"git commit -m $'Add thing\\n\\n{TRAILER}'"),  # and \n is one in $'...' of Bash
        (BOTH, f'git commit --trailer "{TRAILER}" -m "Add thing"'),
        (BOTH, 'git commit --author="Helper <helper@example.com>" -m "Add thing"'),
        (BOTH, 'git commit --author=Helper -m "Add thing"'),
        (BOTH, 'git -c user.name=Helper commit -m "Add thing"'),
        (BOTH, 'git -c user.email=helper@example.com commit -m "Add thing"'),
        (BASH, 'GIT_AUTHOR_NAME=Helper git commit -m "Add thing"'),
        (POWERSHELL, '$env:GIT_COMMITTER_EMAIL = "helper@example.com"; git commit -m "Add thing"'),
        (BOTH, f'git tag -a v1 -m "Release\n\n{SPARKLE}"'),
        (BOTH, f'gh pr create --title "Add thing" --body "Done {ROBOT}"'),
        (BOTH, f'gh pr create --title t --body "Summary\n\n{SPARKLE}"'),
        (BOTH, f'gh pr edit 5 --body "Summary\n\n{TRAILER}"'),
        (BOTH, 'gh release create v1 --notes "Generated by Some Tool"'),
        (BASH, f"gh pr create --title t --body-file - <<'EOF'\nSummary\n\n{ROBOT}\nEOF"),
    ], [
        (BOTH, 'git commit -m "Add the install tool"'),
        (BOTH, 'git commit -m "Fix a bug" -m "Refs #6"'),
        (BOTH, 'git commit -m "Explain why Co-authored-by trailers are rejected by the guard"'),
        (BOTH, 'git commit -m "Reject lines such as Co-authored-by: Name and Generated with Tool"'),
        (BOTH, 'git commit -m "Mention DS2.exe in the notes"'),
        (BOTH, 'git commit --author="Marco <marco@example.com>" -m "Add thing"'),
        (BOTH, 'git -c user.name=Marco -c user.email=marco@example.com commit -m "Add thing"'),
        (BOTH, "git tag v1"),
        (BOTH, "git tag -l"),
        (BOTH, 'gh pr create --title "Add install" --body "Adds install and remove"'),
        (BOTH, "gh pr view 5"),
        (BOTH, "gh issue view 6 -R someone/repo"),
        (BOTH, "gh release view v1"),
        (BOTH, 'grep -rn "Co-authored-by" .'),
        (BOTH, "git log --format=%an"),
        (BASH, "git commit -F - <<'EOF'\nAdd thing\n\nRefs #6\nEOF"),
        (POWERSHELL, "git commit -m @'\nAdd thing\n\nRefs #6\n'@"),
        (BASH, 'git commit -m "$(cat <<\'EOF\'\nAdd thing\nEOF\n)"'),
    ]),
}


def rule_of(message):
    return re.match(r"\[guard:([a-z-]+)\]", message)[1] if message else None


class Guard(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.root = Path(folder.name)
        shutil.copy(machine.ROOT / "game.toml", cls.root / "game.toml")
        (cls.root / "local.toml").write_text(f"game_dir = '{GAME}'\n", encoding="utf-8")

    def judge(self, tool, command=None, cwd=None, root=None, **tool_input):
        if command is not None:
            tool_input["command"] = command
        payload = {"tool_name": tool, "tool_input": tool_input, "cwd": cwd}
        return rule_of(guard.evaluate(payload, root or self.root, IDENTITY))

    def run_table(self, rule, rows, expected):
        for shells, command in rows:
            for tool in ("Bash", "PowerShell"):
                if tool[0] in shells:
                    with self.subTest(rule=rule, tool=tool, command=command):
                        self.assertEqual(self.judge(tool, command), expected)

    def test_every_rule_blocks_what_it_names_in_both_shells(self):
        for rule, (blocked, _) in CASES.items():
            self.run_table(rule, blocked, rule)

    def test_every_rule_lets_reading_searching_and_mentioning_through(self):
        for rule, (_, allowed) in CASES.items():
            self.run_table(rule, allowed, None)

    def test_each_rule_is_tried_with_five_of_each_kind_in_each_shell(self):
        self.assertEqual(set(CASES), set(guard.MESSAGES))
        for rule, rows in CASES.items():
            for kind, table in zip(("blocked", "allowed"), rows):
                for tool in ("B", "P"):
                    self.assertGreaterEqual(sum(tool in shells for shells, _ in table), 5, (rule, kind, tool))

    def test_a_block_says_what_it_stopped_and_what_to_do_instead(self):
        for rule, text in guard.MESSAGES.items():
            self.assertGreater(len(text), 80, rule)
        message = guard.evaluate({"tool_name": "Bash", "tool_input": {"command": "git stash"}}, self.root, IDENTITY)
        self.assertRegex(message, r"^\[guard:destructive-git\] Blocked git stash\. .*Undo your own change")
        message = guard.evaluate({"tool_name": "PowerShell", "tool_input": {"command": f'Remove-Item "{GAME}\\x"'}},
                                 self.root, IDENTITY)
        self.assertIn("python tools/vrdev.py install / remove", message)

    def test_write_and_edit_tools_cannot_write_in_the_game_or_the_saves(self):
        for tool, key in (("Write", "file_path"), ("Edit", "file_path"), ("MultiEdit", "file_path"),
                          ("NotebookEdit", "notebook_path")):
            for path, rule in ((f"{GAME}\\version.dll", "game-folder"), (f"{GAME_GIT}/mod.ini", "game-folder"),
                               (f"{SAVES}\\slot1.dat", "saves-folder"), (f"{SAVES_GIT}/slot1.dat", "saves-folder")):
                with self.subTest(tool=tool, path=path):
                    self.assertEqual(self.judge(tool, **{key: path}), rule)

    def test_write_and_edit_tools_work_everywhere_else(self):
        for path in ("D:\\sample-workspace\\wt\\install\\tools\\install.py", "tools/install.py", "/d/sample-workspace/lab/notes.md",
                     f"{GAME}-notes\\a.md", "D:\\SteamLibrary\\steamapps\\common\\Another Game\\a.dll"):
            with self.subTest(path):
                self.assertIsNone(self.judge("Write", file_path=path, cwd="D:/sample-workspace/wt/install"))

    def test_a_relative_path_is_judged_from_the_working_directory(self):
        self.assertEqual(self.judge("Write", file_path="version.dll", cwd=GAME), "game-folder")
        self.assertEqual(self.judge("Bash", "rm version.dll", cwd=GAME_GIT), "game-folder")
        self.assertIsNone(self.judge("Bash", "rm version.dll", cwd="D:/sample-workspace/wt/install"))
        self.assertIsNone(self.judge("Read", file_path=f"{GAME}\\version.dll"))

    def test_the_game_folder_is_known_from_game_toml_even_without_local_toml(self):
        bare = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, bare)
        shutil.copy(machine.ROOT / "game.toml", bare / "game.toml")
        self.assertEqual(self.judge("Bash", f'rm "{GAME_GIT}/version.dll"', root=bare), "game-folder")
        self.assertEqual(self.judge("Bash", f'rm "/e/Mods/steamapps/common/DEATH STRANDING 2 - ON THE BEACH/x"',
                                    root=bare), "game-folder")

    def test_a_game_folder_is_recognised_in_every_form_a_path_can_take(self):
        base = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, base)
        shutil.copy(machine.ROOT / "game.toml", base / "game.toml")
        (base / "local.toml").write_text("game_dir = 'E:\\Mods\\The Game'\n", encoding="utf-8")
        for path in ("E:\\Mods\\The Game\\version.dll", "e:/mods/the game/version.dll", "/e/Mods/The Game/version.dll",
                     "/mnt/e/Mods/The Game/version.dll", "//?/E:/Mods/The Game/version.dll", "E:/Mods/The Game/sub/../x",
                     "E:/Mods/Other/../The Game/x"):
            with self.subTest(path):
                self.assertEqual(self.judge("Bash", f'rm "{path}"', root=base), "game-folder")
                self.assertEqual(self.judge("Write", file_path=path, root=base), "game-folder")
        for path in ("E:/Mods/The Game 2/version.dll", "/e/Mods/Other/version.dll", "E:/Mods/The Game/../Other/x"):
            with self.subTest(path):
                self.assertIsNone(self.judge("Bash", f'rm "{path}"', root=base))
                self.assertIsNone(self.judge("Write", file_path=path, root=base))
        (base / "local.toml").write_text("game_dir = '~/Games/The Game'\n", encoding="utf-8")
        self.assertEqual(self.judge("Bash", "rm ~/Games/The\\ Game/version.dll", root=base), "game-folder")
        home = Path.home().as_posix()  # ~ in local.toml and the real home are the same folder
        self.assertEqual(self.judge("Bash", f'rm "{home}/Games/The Game/version.dll"', root=base), "game-folder")
        self.assertIsNone(self.judge("Bash", f'rm "{home}/Games/Another/version.dll"', root=base))

    def test_a_worktree_reads_the_local_toml_of_the_main_checkout(self):
        base = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, base)
        (base / "repo" / ".git" / "worktrees" / "wt").mkdir(parents=True)
        (base / "repo" / "local.toml").write_text("game_dir = 'E:\\Mods\\The Game'\n", encoding="utf-8")
        tree = base / "wt"
        tree.mkdir()
        shutil.copy(machine.ROOT / "game.toml", tree / "game.toml")
        (tree / ".git").write_text(f"gitdir: {(base / 'repo' / '.git' / 'worktrees' / 'wt').as_posix()}\n",
                                   encoding="utf-8")
        self.assertEqual(self.judge("Bash", 'rm "E:/Mods/The Game/version.dll"', root=tree), "game-folder")
        self.assertIsNone(self.judge("Bash", 'rm "E:/Mods/Other Game/version.dll"', root=tree))

    def test_a_junction_that_leads_into_the_game_folder_is_the_game_folder(self):
        base = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, base)
        (base / "game").mkdir()
        (base / "elsewhere").mkdir()
        shutil.copy(machine.ROOT / "game.toml", base / "game.toml")
        (base / "local.toml").write_text(f"game_dir = '{base / 'game'}'\n", encoding="utf-8")
        link = base / "elsewhere" / "shortcut"
        subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(base / "game")], check=True, capture_output=True)
        self.addCleanup(lambda: link.rmdir() if link.exists() else None)
        self.assertEqual(self.judge("Bash", f'rm "{link.as_posix()}/version.dll"', root=base), "game-folder")
        self.assertEqual(self.judge("Write", file_path=f"{link}\\version.dll", root=base), "game-folder")
        self.assertIsNone(self.judge("Bash", f'rm "{base.as_posix()}/elsewhere/other.dll"', root=base))

        # The other way round: the folder is configured through the link and reached by its real path.
        (base / "local.toml").write_text(f"game_dir = '{link}'\n", encoding="utf-8")
        self.assertEqual(self.judge("Bash", f'rm "{base.as_posix()}/game/version.dll"', root=base), "game-folder")

    def test_other_tools_are_not_judged(self):
        for tool in ("Read", "Grep", "Glob", "WebFetch", "Agent"):
            self.assertIsNone(self.judge(tool, command=f'rm "{GAME}\\x"', file_path=f"{GAME}\\x"))

    def test_the_repository_identity_is_used_when_none_is_given(self):
        git = lambda *args: subprocess.run(["git", *args], cwd=self.root, check=True, capture_output=True)
        git("init", "-b", "main")
        git("config", "user.name", "Marco")
        git("config", "user.email", "marco@example.com")
        payload = lambda command: {"tool_name": "Bash", "tool_input": {"command": command}}
        self.assertIsNone(guard.evaluate(payload('git commit --author="Marco <marco@example.com>" -m x'), self.root))
        self.assertEqual(rule_of(guard.evaluate(payload('git commit --author="Helper <h@example.com>" -m x'), self.root)),
                         "agent-credit")

    def test_a_message_file_is_read(self):
        folder = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, folder)
        (folder / "bad.txt").write_text(f"Add thing\n\n{TRAILER}\n", encoding="utf-8")
        (folder / "good.txt").write_text("Add thing\n", encoding="utf-8")
        for flag in ("-F", "--file", "--body-file"):
            command = ("gh pr create" if "body" in flag else "git commit") + f" {flag} "
            self.assertEqual(self.judge("Bash", command + "bad.txt", cwd=folder.as_posix()), "agent-credit")
            self.assertIsNone(self.judge("Bash", command + "good.txt", cwd=folder.as_posix()))


class Standing(unittest.TestCase):
    """Marco's standing permission lets an agent run game serve and game try, and nothing else that starts the game."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.lab, self.lock = self.root / "lab", self.root / "screen"
        self.lab.mkdir()
        shutil.copy(machine.ROOT / "game.toml", self.root / "game.toml")
        (self.root / "local.toml").write_text(f"game_dir = '{GAME}'\nlab_dir = '{self.lab}'\nscreen_lock = '{self.lock}'\n",
                                              encoding="utf-8")

    def judge(self, command, tool="Bash"):
        payload = {"tool_name": tool, "tool_input": {"command": command}, "cwd": str(self.root)}
        return rule_of(guard.evaluate(payload, self.root, IDENTITY))

    def grant(self, words="Marco: any time, as long as I am not playing"):
        (self.lab / "standing.json").write_text(json.dumps({"words": words, "date": "2026-12-17"}), encoding="utf-8")

    SERVING = ("python tools/vrdev.py game serve", "python tools/vrdev.py game serve --scene interior",
               "python tools/vrdev.py game try hands --scene interior", "python  tools\\vrdev.py  game  try",
               'bash -c "python tools/vrdev.py game try hands"')
    OTHERS = ("python tools/vrdev.py game first", "python tools/vrdev.py game open", "python tools/vrdev.py game open --dual-view",
              "python tools/vrdev.py game open --dual-view --native-graphics", f'"{EXE}"', "steam -applaunch 3280350",
              "explorer.exe steam://rungameid/3280350", "Start-Process steam://rungameid/3280350",
              f'''python -c "import os; os.startfile(r'{EXE}')"''', f'''python -c "import subprocess; subprocess.Popen([r'{EXE}'])"''')

    def test_without_the_permission_serve_and_try_are_blocked_and_with_it_they_are_not(self):
        for command in self.SERVING:
            for tool in ("Bash", "PowerShell"):
                with self.subTest(command=command, tool=tool):
                    self.assertEqual(self.judge(command, tool), "launch-game")
        self.grant()
        for command in self.SERVING:
            for tool in ("Bash", "PowerShell"):
                with self.subTest(command=command, tool=tool, granted=True):
                    self.assertIsNone(self.judge(command, tool))

    def test_the_permission_opens_no_other_way_to_start_the_game(self):
        self.grant()
        for command in self.OTHERS:
            for tool in ("Bash", "PowerShell"):
                with self.subTest(command=command, tool=tool):
                    self.assertEqual(self.judge(command, tool), "launch-game")

    def test_try_is_judged_exactly_like_serve_in_every_state_of_the_screen(self):
        states = (None, "MARCO 9999999999", "DS2VR 9999999999", "SOMEONE 9999999999", "SOMEONE 1", "garbage", "marco 9999999999")
        for granted in (False, True):
            if granted:
                self.grant()
            for state in states:
                if state is None:
                    self.lock.unlink(missing_ok=True)
                else:
                    self.lock.write_text(state)
                with self.subTest(granted=granted, state=state):
                    serve, tried = (self.judge(f"python tools/vrdev.py game {word}") for word in ("serve", "try hands"))
                    self.assertEqual(serve, tried)
                    free = granted and state in (None, "MARCO 9999999999", "DS2VR 9999999999", "SOMEONE 1")
                    self.assertEqual(serve, None if free else "launch-game")

    def test_it_goes_over_marco_but_not_over_anyone_else(self):
        self.grant()
        self.lock.write_text("MARCO 9999999999")
        self.assertIsNone(self.judge("python tools/vrdev.py game serve"))
        self.assertEqual(self.judge("python tools/vrdev.py game open"), "launch-game")
        self.lock.write_text("SOMEONE 9999999999")
        message = guard.evaluate({"tool_name": "Bash", "tool_input": {"command": "python tools/vrdev.py game try x"},
                                  "cwd": str(self.root)}, self.root, IDENTITY)
        self.assertIn("screen held by SOMEONE", message)

    def test_taking_it_away_blocks_again(self):
        self.grant()
        self.assertIsNone(self.judge("python tools/vrdev.py game try x"))
        (self.lab / "standing.json").unlink()
        self.assertEqual(self.judge("python tools/vrdev.py game try x"), "launch-game")
        for text in ("{", "[]", '{"words": "", "date": "2026-12-17"}', '{"words": "yes"}'):
            (self.lab / "standing.json").write_text(text)
            self.assertEqual(self.judge("python tools/vrdev.py game try x"), "launch-game")

    def test_saying_the_words_and_closing_stay_allowed(self):
        for command in ('python tools/vrdev.py game standing "Marco said so"', "python tools/vrdev.py game standing off",
                        "python tools/vrdev.py game close", "python tools/vrdev.py game status"):
            self.assertIsNone(self.judge(command), command)


class Hook(unittest.TestCase):
    """The real protocol: JSON on stdin, exit code 2 and a message on stderr to block."""

    def run_hook(self, payload, stdin=None):
        return subprocess.run([sys.executable, str(Path(guard.__file__))], input=stdin or json.dumps(payload),
                              capture_output=True, text=True, encoding="utf-8")

    def test_blocked_and_allowed_calls_use_the_exit_code(self):
        blocked = self.run_hook({"tool_name": "Bash", "tool_input": {"command": f'"{EXE}"'}, "cwd": str(machine.ROOT)})
        self.assertEqual(blocked.returncode, 2)
        self.assertIn("[guard:launch-game]", blocked.stderr)
        allowed = self.run_hook({"tool_name": "Bash", "tool_input": {"command": "git status"}, "cwd": str(machine.ROOT)})
        self.assertEqual((allowed.returncode, allowed.stderr), (0, ""))

    def test_a_broken_guard_lets_the_call_through_with_a_warning(self):
        for stdin in ("{", "[]", "null", '{"tool_name": "Bash", "tool_input": 5}'):
            with self.subTest(stdin):
                run = self.run_hook(None, stdin=stdin)
                self.assertEqual(run.returncode, 0)
                self.assertIn("internal error", run.stderr)

    def test_an_internal_error_never_blocks(self):
        with mock.patch.object(guard, "evaluate", side_effect=RuntimeError("boom")), \
                mock.patch.object(sys, "stdin", mock.Mock(buffer=mock.Mock(read=lambda: b"{}"))), \
                mock.patch.object(sys, "stderr") as stderr:
            self.assertEqual(guard.main(), 0)
        self.assertIn("boom", "".join(call.args[0] for call in stderr.write.call_args_list))

    def test_a_missing_game_record_does_not_block(self):
        bare = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, bare)
        (bare / "tools").mkdir()
        shutil.copy(guard.__file__, bare / "tools" / "guard.py")  # a project without game.toml
        run = subprocess.run([sys.executable, str(bare / "tools" / "guard.py")], capture_output=True, text=True,
                             input=json.dumps({"tool_name": "Bash", "tool_input": {"command": f'"{EXE}"'}}))
        self.assertEqual(run.returncode, 0)
        self.assertIn("internal error", run.stderr)


if __name__ == "__main__":
    unittest.main()
