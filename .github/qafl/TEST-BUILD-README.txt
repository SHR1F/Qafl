QAFL TEST BUILD - NOT FOR REAL PASSWORDS
=========================================

This is an automatic test build of Qafl, an unofficial, work-in-progress UI redesign
of KeePassXC. It was built by GitHub Actions from the commit named in the file name.

  * Do NOT use it with your real password database.
  * It is unsigned and may change or break at any time.
  * It is not KeePassXC and is not supported by the KeePassXC team.
    For real use, get official KeePassXC from https://keepassxc.org

How to try it:
  1. Unzip this folder anywhere.
  2. Run KeePassXC.exe.
  3. Open demo.kdbx from this folder (password: secret), or create a new test database.

Note: until the Phase 5 rename, this build still uses KeePassXC's settings folder
(%APPDATA%\KeePassXC). If you also use official KeePassXC on this PC, start the test build with
its own settings file instead:
  KeePassXC.exe --config "%TEMP%\qafl-test.ini" --localconfig "%TEMP%\qafl-test-local.ini"

Source and license (GPL-2/GPL-3): https://github.com/SHR1F/Qafl
