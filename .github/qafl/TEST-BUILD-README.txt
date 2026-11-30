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
  2. Run Qafl.exe.
  3. Open demo.kdbx from this folder (password: secret), or create a new test database.

Note: Qafl uses its own settings folder (%APPDATA%\Qafl) and can run side by side with official
KeePassXC. On first start it offers to copy your KeePassXC settings. To keep a test build completely
separate, start it with its own settings file:
  Qafl.exe --config "%TEMP%\qafl-test.ini" --localconfig "%TEMP%\qafl-test-local.ini"

Source and license (GPL-2/GPL-3): https://github.com/SHR1F/Qafl
