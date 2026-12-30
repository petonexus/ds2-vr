# Game progress and test data

[Documentation](README.md) · [Player backups](#before-the-first-vr-session) · [For contributors](#for-contributors) · [Developer backups](#developer-backups)

**DS2 VR Player uses your regular game saves.** Closing the launcher or removing the mod leaves your current progress in place. Neither action restores a backup.

## Before the first VR session

1. Close the game, check the Steam account and wait for Steam Cloud to finish syncing.
2. Open your current Windows **Documents** folder, even if you have moved it. Copy the entire `DEATH STRANDING 2 - ON THE BEACH` folder to a separate location. Keep that copy.
3. Before starting a new game, confirm that the backup contains the expected progress for your profile. A copy of account metadata alone cannot recover a playthrough.

| Action | What gets backed up |
| --- | --- |
| Install or launch through Player | Player copies and verifies the local files for all profiles before installing the mod and before each launch. Look in `%LOCALAPPDATA%\ds2vr\backups`. A folder ending in `.partial` is incomplete. |
| Launch directly from Steam, including after a manual install | Steam bypasses the Player backup step. Make your own copy before each launch, even if Player installed the mod. |

Player cannot confirm which account will play or whether Steam Cloud has finished syncing. On a first launch there may be only metadata or no files to copy. On a shared PC, one profile can have progress while another has none.

**If expected progress is missing or a backup fails, stop before starting a new game.** Check the account, sync status, save location and backup contents. Reopen Player if you moved Documents. Follow the [removal guide](https://github.com/petonexus/ds2-vr-releases#remove-or-update) to remove the mod without overwriting saves.

## For contributors

Use synthetic files for automated checks. The [Player backup cases](../tests/loader/player_backups.inl) cover missing progress, multiple profiles and a moved Documents folder. The [developer backup tests](../tools/tests/test_saves.py) cover verification and restoration.

Keep game data, backups, scenes and diagnostic ZIPs private and outside the repository. Never attach them to an issue. Before an authorized game trial, confirm that the session uses an isolated copy and the intended profile and save location. Stop if you cannot confirm isolation.

## Developer backups

The [developer commands](../tools/commands/saves.py) use a separate backup store in `<lab_dir>\saves`. In your private `local.toml` at the repository root, set `lab_dir` to a folder outside the checkout. See the [configuration example](../local.example.toml). Player backups do not appear in `saves list`.

**Check the source path first.** Player asks Windows for the current Documents folder. The developer backup command reads `game.save_dir` from [game.toml](../game.toml), which defaults to `~/Documents/DEATH STRANDING 2 - ON THE BEACH`. If Documents has moved, those paths can differ. Confirm the intended folder before relying on the backup.

Close the game and wait for Steam to sync. The process check cannot detect a sync in progress. Run one command at a time from the repository root.

```powershell
python tools/vrdev.py saves backup
python tools/vrdev.py saves list
python tools/vrdev.py saves verify
```

`verify` checks the latest backup by default. Use `python tools/vrdev.py saves verify NAME` to check a specific entry from `saves list`. Verification compares stored file sizes and hashes against the manifest. Both verification and restore reject empty file lists, missing parent folders, duplicate paths and conflicting sizes for the same stored file. You still need to check that you chose the right profile and date.

## Restoring into a separate folder

A [restore](../tools/saves.py) makes the destination match the backup. It can replace files and move extra files aside. Choose a new, empty location outside the game, Steam library, backup store and normal save folder. Replace `NAME` and the example destination below with your own values.

```powershell
python tools/vrdev.py saves restore NAME 'C:\VR-builds\restore-preview' --dry-run
```

The preview lists proposed changes without writing them. Check the destination in your command. If you see replacements or files to set aside, the destination is not empty. Choose another location and preview again. Remove `--dry-run` only when ready to write the copy. Keep the original backup until you have verified the result.

When you restore, the command prints a fresh plan and backs up existing files. It reads the safety backup back from disk, compares the destination with the plan and checks for a running game again. A new file cannot replace a file that arrived during the copy. For replacements, the command checks the previous file again before writing over it.

These checks add disk reads and cannot lock out another writer. An interruption can leave a partially restored folder. If the folder changed, wait for sync to finish and preview again using the original backup name. The safety backup may now be the newest entry.

The command rejects a parent of the configured save folder and any path inside it, even with `--to-game`. That flag applies only to the exact save folder. A restore there can replace progress for every profile.
