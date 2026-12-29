# Security and privacy

Use the [Player release page](https://github.com/petonexus/ds2-vr-releases/releases) linked by the project. Match your game build to the release notes and check any published file hash before installing.

The Alpha 2 executable and DLL are unsigned. Compare the named Player ZIP with the complete SHA-256 in the release notes. If it differs, your system blocks it or a different `version.dll` is already in the game folder, stop. Keep your system protections enabled and leave unknown files untouched.

The mod uses [regular game saves](docs/SAVES.md). If progress is missing, close the game without starting a new save. Check your account, cloud sync and backups before trying again.

## Reporting a sensitive issue

If the repository offers **Security → Report a vulnerability**, use that private channel. Otherwise contact the maintainer privately through a support link on the [maintainer profile](https://github.com/petonexus). Include the affected version and a short description. If a private contact is unavailable, ask for one without disclosing technical details publicly.

Please keep credentials, session tokens, game files, saves, full logs, crash dumps, videos, personal paths and account identifiers out of public issues. Do not attach a complete support archive to a public report. Review any excerpt you share.

Detailed recording is optional. It can retain movement data on your PC until you delete the recordings. The Player creates a local ZIP and does not upload it. Check the files and your desktop sync settings before sharing anything. The public issue template only needs a short description and the steps to reproduce the problem.

## Reviewing a change

Read proposed changes to the loader, install and removal paths, backup logic and build scripts before running them. Use isolated fixtures for tests. Keep your own game installation, regular saves and local configuration separate from incoming patches.
