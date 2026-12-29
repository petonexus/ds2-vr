# Game progress and test data

**Playing through DS2 VR Player uses the game's regular saves.** Your progress stays with your game and Steam account. Closing the launcher or uninstalling the mod does not restore a backup. The Player launcher backs up local profiles during installation and before launching. It cannot confirm which account will play or check Steam Cloud. Wait for the game and Steam synchronization to finish before making your own copy. A manual installation requires you to manage backups yourself.

## Before the first VR session

1. Close the game, confirm the Steam account and wait for cloud sync. Copy the entire `Documents\DEATH STRANDING 2 - ON THE BEACH` folder to a separate location. Use your actual Windows Documents folder if it has been moved.
2. Keep the original copy. The Player also verifies a local backup under `%LOCALAPPDATA%\ds2vr\backups` before installing or starting the game through the Player. A folder ending in `.partial` is incomplete. A backup containing only metadata cannot restore progress.
3. Launching directly from Steam bypasses the Player backup step. Before starting a new game, check that the expected progress is available, especially on a shared PC.

If a profile looks empty or the Player reports a backup error, stop and confirm the account, sync state, actual save location and backup contents. Do not overwrite a current save to remove the mod. Keep the whole backup directory and any diagnostic ZIP private. See the [Player guide](https://github.com/petonexus/ds2-vr-releases#remove-or-update) for removal.

## For contributors

Keep game data, scenes and backups outside this repository. Use synthetic files for automated checks. For a supervised game trial, use an isolated copy and confirm that the selected profile and save location are the intended ones before starting. Stop if you cannot confirm isolation. Never attach saves to an issue.

## Developer backups

The developer commands below use `lab_dir` in a private `local.toml`. They manage separate development backups. See the [configuration example](../local.example.toml). Close the game first. The process check cannot tell whether Steam is syncing.

```powershell
python tools/vrdev.py saves backup
python tools/vrdev.py saves list
python tools/vrdev.py saves verify
```

Verification reads the stored files and compares their hashes with the backup manifest. Check the backup name, date and contents before relying on it.

## Restoring into a separate folder

Restoring replaces the contents of the destination. Use a new, empty directory outside your game, Steam library and normal save location. Start with a preview. Replace `NAME` and the example path below with your own values.

```powershell
python tools/vrdev.py saves restore NAME 'C:\VR-builds\restore-preview' --dry-run
```

Check the displayed destination and every proposed change. Remove `--dry-run` only when you intend to write those changes. Keep the original backup until you have verified the copy. Experimental scenes and session data stay in your external workspace.
