# FastRevers
<sub>v2.6.0-stable · v2.6.3-beta</sub>

<img src="docs/fastrevers-tablo.gif" width="200" alt="FastRevers">

**English** · [Русский](#русский) · Website: [fastrevers.com](https://fastrevers.com)

<a id="english"></a>

**FastRevers™** is a lightweight keyboard layout switcher for Windows, macOS and Linux, a Punto Switcher alternative. It pairs English with Russian, Ukrainian or Hebrew (EN/RU, EN/UK, EN/HE). One small app: on Windows an installer without administrator rights or a portable zip, on macOS download, unzip, run.

> **LiteSwitcher is now FastRevers.** Since version 2.2 the app is called FastRevers (it was LS up to 2.1 and LiteSwitcher in 2.1), and this repository moved here from github.com/U-Said/LiteSwitcher; old links lead here. FastRevers takes over the settings, exceptions and autostart of the earlier version by itself.
> **Beware:** LiteSwitcher.exe files in other GitHub repositories have nothing to do with this app, and VirusTotal detects them as a trojan. Do not download or run them.

![FastRevers: fix examples and the menu](docs/demo-en.png)

Typed `ghbdtn` when you meant «привет»? FastRevers notices it when you press Space, retypes the word and switches the layout. If it misses one, fix it yourself with a double `Shift`. No dictionaries. It never sends what you type. It goes online only to check for updates, if you allow it.

**Like FastRevers? [Support the project with a donation](https://app.lava.top/4179967925)** ([details](#support-the-project))

## Download
<sub>v2.6.0-stable · [all versions](https://github.com/U-Said/FastRevers/releases)</sub>

| System | File |
|---|---|
| **Windows 10/11**, installer (x64) | [FastRevers-Setup.exe](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Setup.exe) |
| **Windows 11 on ARM**, installer | [FastRevers-Setup-arm64.exe](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Setup-arm64.exe) |
| **Windows 10/11** on Intel or AMD (x64), portable | [FastRevers-Windows.zip](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Windows.zip) |
| **Windows 11 on ARM**: Snapdragon (Surface Pro 11/12 etc.), portable | [FastRevers-Windows-arm64.zip](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Windows-arm64.zip) |
| **macOS 11+**, Apple Silicon and Intel | [FastRevers-macOS.zip](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-macOS.zip) |
| **Linux** x64 (most distributions, glibc and musl; X11 and Wayland) | [FastRevers-Linux-x64.tar.gz](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Linux-x64.tar.gz) |
| **Linux** ARM64 | [FastRevers-Linux-arm64.tar.gz](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Linux-arm64.tar.gz) |

**v2.6.3-beta** has the newest fixes and is less tested ([what is new](https://github.com/U-Said/FastRevers/releases/tag/v2.6.3)): [Windows installer x64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Setup.exe), [Windows installer ARM](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Setup-arm64.exe), [Windows portable x64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Windows.zip), [Windows portable ARM](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Windows-arm64.zip), [macOS](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-macOS.zip), [Linux x64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Linux-x64.tar.gz), [Linux ARM64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Linux-arm64.tar.gz).

Nothing else to install: no AutoHotkey, no Hammerspoon, no libraries.

**Official builds are published only on [fastrevers.com](https://fastrevers.com) and on this repository's [Releases](https://github.com/U-Said/FastRevers/releases) page; the files are the same.** Do not download FastRevers from other sites or other repositories. The SHA-256 checksums of every release are in `SHA256SUMS.txt` next to the archives. To check an archive on Windows: `Get-FileHash FastRevers-Windows.zip` in PowerShell; on a Mac: `shasum -a 256 FastRevers-macOS.zip`.

[Privacy](PRIVACY.md#privacy-policy) · [Code signing policy](CODE_SIGNING.md) · [Security](SECURITY.md#security-policy) · [Uninstall](#uninstall)

## At a glance

![FastRevers at a glance: getting started, keys, good to know](docs/billboard-en.png)

## Windows (English)

**Installer or portable: the same program.** `FastRevers-Setup.exe` installs it for you only, with no administrator rights: into `%LOCALAPPDATA%\Programs\FastRevers`, with a Start menu shortcut, an entry in **Settings → Apps** and, if ticked (on by default), start with Windows. If another copy of FastRevers is running, the installer closes it and takes over its settings and exceptions. The installed and the portable versions update themselves the same way. For a silent install: `FastRevers-Setup.exe --quiet` (start with Windows stays as it was).

**Portable version:**

1. Unzip the archive for your CPU into a folder that is not synced to the cloud, for example `%LOCALAPPDATA%\Programs\FastRevers` (paste this path into the File Explorer address bar), and run `FastRevers.exe`. If Windows says “Windows protected your PC”, click **More info → Run anyway**: the app is not signed with a paid certificate.
2. The FastRevers icon appears next to the clock. To start it automatically, tick **Start with Windows** in its menu.
3. Settings (`FastRevers.ini`) and exceptions (`exceptions.txt`) are kept next to `FastRevers.exe`, or in `%APPDATA%\FastRevers` if that folder is read-only. No admin rights needed.

**Usage.** Space fixes a word typed in the wrong layout. `Pause` or a double `Shift` converts the last word (press again to undo). `Shift+Pause`, or a double `Shift` with no fresh word, converts the selected text; the clipboard is restored afterwards. Undoing a wrong auto-fix adds the word to `exceptions.txt`. The tray menu: auto-switching, double Shift, start with Windows, “Settings…”, exceptions, update options, “Privacy…”, “[Support the project…](https://app.lava.top/4179967925)”, exit.

**Settings.** One window for everything: “Settings…” in the tray menu. Your own shortcuts for fixing the last word (`Pause`), the selection (`Shift+Pause`), changing the case of the selection (`Alt+Pause`) and transliterating it; switching the layout with `Caps Lock` (capitals then with `Shift+Caps Lock`) or the right `Ctrl`; `Backspace` right after an auto-fix undoes it; fixing TWo CApitals at the start of a word; a sound on every fix.

**Updates.** With “Check for updates” on, FastRevers tells you about a new version, and “Update” installs it in one click. Tick “Install updates automatically” (off by default) to have it installed by itself after a minute without keyboard or mouse input.

**Coming from LiteSwitcher or LS?** Put `FastRevers.exe` into the folder with `LiteSwitcher.exe` (or `LS.exe`) and run it. FastRevers closes the old version, takes over its settings, exceptions and autostart if it was on (if it was turned off in Settings, it stays off), and tells you so. You can delete the old file afterwards.

**Coming from the AutoHotkey version?** Put `FastRevers.exe` into the folder with `LS.ahk`: your exceptions are kept. FastRevers does not touch the old script or its autostart itself: if LS.ahk is still running or still in Startup, it tells you how to close and remove it. Turn on FastRevers's own autostart in its menu.

## macOS (English)

> The macOS version is built and passes automated checks on a Mac (layouts, word detection), but has not been tried by hand on a real Mac yet. If something misbehaves, please open an [issue](https://github.com/U-Said/FastRevers/issues).

1. Unzip `FastRevers-macOS.zip` and drag **FastRevers.app** to **Applications**.
2. Open FastRevers. It is not notarized, so macOS blocks the first launch: open **System Settings → Privacy & Security** and click **Open Anyway** at the bottom (on macOS 14 and older: right-click FastRevers.app → **Open**).
3. Allow FastRevers in **Privacy & Security → Accessibility**. A few seconds later its icon in the menu bar turns solid and FastRevers is working.
4. You need two input sources: an English one (**ABC** or **U.S.**) and **Russian**, **Russian – PC**, **Ukrainian – PC** or **Hebrew**.
5. To start FastRevers automatically, tick **Open at login** in its menu.

After an update macOS may stop trusting FastRevers: remove it from **Accessibility** with “−” and enable it again.

**Coming from LiteSwitcher or LS?** Drag FastRevers.app to Applications and open it: it closes the old version and takes over its settings, exceptions and login item if it was on. Then move LiteSwitcher.app (or LS.app) to the Trash, remove it from **Accessibility** with “−” and enable FastRevers there.

**Usage.** Space or Return fixes a word typed in the wrong layout. A double `Shift` converts the last word (press again to undo), or the selected text when there is no fresh word. Undoing a wrong auto-fix adds the word to `~/Library/Application Support/FastRevers/exceptions.txt`. **Settings…** in the menu opens a window with everything: `Delete` right after an auto-fix undoes it, fixing TWo CApitals, a sound on every fix, the right `⌘` switches the layout. The menu also has “Install updates automatically” (off by default).

**Coming from the Hammerspoon version?** Remove `require("LS")` from `~/.hammerspoon/init.lua` and choose **Reload Config**. Learned exceptions are moved over automatically.

## Linux (English)

One archive for most distributions (glibc and musl, x64 and ARM64) and desktop: GNOME, KDE Plasma, Cinnamon, Xfce, MATE, LXQt, Budgie, Sway, Hyprland, i3 and others, on X11 and Wayland.

```
tar -xzf FastRevers-Linux-x64.tar.gz
sh FastRevers-Linux-x64/install.sh
```

The installer asks for the administrator password: it installs the system service `fastreversd` with administrator rights (root) (systemd, OpenRC or runit), which reads the keyboard and starts with the computer, and the FastRevers icon, which starts at login. The service keeps only the keys of the current word in memory and never writes them to disk; only words whose fix you undo are saved, in `~/.config/fastrevers/exceptions.txt`. Nothing you type is sent.

**Usage.** Space fixes a word typed in the wrong layout; a double `Shift` or `Pause` converts the last word (again: back). The icon menu: auto-switching, double Shift, `Backspace` undoes a fix, fixing TWo CApitals, exceptions, updates (“Install updates automatically” is off by default). Converting selected text is not available on Linux, and password fields are not recognised; details in `README.txt` in the archive.

**Typing through RustDesk.** On X11, set the keyboard mode of RustDesk to **Map** (the keyboard icon in the session toolbar). In the other modes RustDesk itself switches the layout of the remote computer while you type, and FastRevers cannot fix words reliably. On Windows, FastRevers 2.6.3-beta and later does nothing in a RustDesk window: words are fixed by FastRevers on the remote computer, so install it there.

## Browser extension

The same FastRevers inside the browser: for Chrome, Edge, Opera, Yandex Browser, Brave and Firefox. Useful where the app cannot be installed: on Linux, a Chromebook or a work computer. It judges words exactly like the app: every build checks that its decisions match the app's detector.

> The extension is being prepared for the browser stores. Until then you can build it from source (`node tools/extension/build.mjs`) and load it by hand: in Chrome, `chrome://extensions` → **Developer mode** → **Load unpacked** → the `build/extension/chrome` folder; in Firefox, `about:debugging` → **This Firefox** → **Load Temporary Add-on** → `build/extension/firefox/manifest.json`.

- **Usage.** As with the app: Space fixes a word, `Pause` or a double `Shift` converts the last word (right after an automatic fix it undoes the fix and remembers the word as an exception), `Shift+Pause` or **Fix the layout of the selection** in the right-click menu converts the selected text. The extension's popup: auto-switching, double Shift, “Don't fix on _site name_”, exceptions, “Privacy”, “[Support the project](https://app.lava.top/4179967925)”.
- **The extension cannot switch the system layout**: browsers do not allow it. After a fix, switch it yourself (`Win+Space`, `Control+Space` on a Mac, your system's shortcut on Linux). Until you do, the extension keeps fixing the next words too, one-letter ones included.
- **Where it works.** In ordinary input fields, text areas and editable areas of web pages. Not in password, e-mail and number fields, web terminals built on xterm.js, the address bar, the browser's own pages or extension stores. In editors that keep text their own way (Google Docs, for example) there is no automatic fix: the extension replaces a word only when it sees exactly that word before the caret.
- **No clipboard**: the extension reads the selected text straight from the field. Settings and exceptions stay in this browser on this computer. There is no network code. Details: [PRIVACY.md](PRIVACY.md#browser-extension).
- **Together with the app.** On a computer with the FastRevers app you do not need the extension. If both are installed, a word fixed by the app is left alone by the extension.

## Notes

- Languages: English with Russian, Ukrainian or Hebrew. With several of these layouts installed, English is paired with the one you used last. Hebrew has no capital letters and Shift in the Hebrew layout types Latin capitals, so a word typed with Shift is not auto-fixed there; because Hebrew is written without vowels, FastRevers fixes a Hebrew word typed in the English layout more cautiously, and misses some short words (fix them with a double `Shift`).
- There is no dictionary: each word is judged by the spelling rules of English and of Russian, Ukrainian or Hebrew and by lists of common words, so misses and false positives are possible.
- Auto-switching is off in terminals. Exclude other apps with an `@app_name` line in the exceptions file.
- macOS hides keystrokes in password fields from FastRevers. On Windows FastRevers skips classic password boxes; it cannot detect password fields in browsers, but a word is only fixed after Space, and passwords rarely contain spaces.
- Updates: at first start FastRevers asks whether to check for new versions. If you agree, every 12 hours it reads the latest version number from fastrevers.com (nothing about you is sent). When a new version is out, “Update” in the menu downloads it from fastrevers.com (from GitHub if that fails), checks its SHA-256 and restarts FastRevers. Installed with winget, Scoop or Homebrew, it shows the update command instead; the Microsoft Store version is updated by the Store. “Check for updates” and “Check now” are in the menu. Details: [PRIVACY.md](PRIVACY.md#checking-for-a-new-version).
- Keystrokes are kept in memory only, for the current word. On disk FastRevers writes only its own data: settings (`FastRevers.ini` on Windows, the app's preferences on a Mac), the exceptions file `exceptions.txt`, where words whose fix you undid are added as plain text, and the start-at-login entry if you turn it on. It never sends what you type. It goes online only to check for updates, if you allow it, and a browser opens only from “Privacy…” and “[Support the project…](https://app.lava.top/4179967925)”. To convert selected text FastRevers copies it via the clipboard, like Ctrl+C, and then restores the previous contents. If Windows clipboard history (Win+V) or its sync is on, the copied fragment may be saved there (on a Mac, in clipboard managers); the converted text is marked so that it is not. Details: [PRIVACY.md](PRIVACY.md#privacy-policy).

## Uninstall

**Windows, installed version:** **Settings → Apps → FastRevers → Uninstall**. Tick “Also delete settings and exceptions” if you do not need them; otherwise they stay in `%LOCALAPPDATA%\Programs\FastRevers`. Silent: `"%LOCALAPPDATA%\Programs\FastRevers\FastRevers.exe" --uninstall --quiet` (keeps settings and exceptions).

**Windows, portable version**

1. Untick **Start with Windows** in the icon's menu and choose **Exit**.
2. Delete the folder with `FastRevers.exe`; `FastRevers.ini` and `exceptions.txt` are there too.
3. If there is a `%APPDATA%\FastRevers` folder, delete it as well.
4. If you already deleted the app with autostart on, remove it in **Settings → Apps → Startup** or with the commands below. A “not found” message means the entry is already gone.

```
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v FastRevers /f
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run" /v FastRevers /f
```

**macOS**

1. Untick **Open at login** in the FastRevers menu and choose **Quit FastRevers**.
2. Move FastRevers.app to the Trash.
3. Delete `~/Library/Application Support/FastRevers` and, if it is still there, `~/Library/LaunchAgents/io.github.u-said.ls.plist`.
4. Delete the settings with `defaults delete io.github.u-said.ls` in Terminal.
5. Remove FastRevers from **Privacy & Security → Accessibility** with “−”, or run `tccutil reset Accessibility io.github.u-said.ls`.

**Linux**

`sudo sh /opt/fastrevers/uninstall.sh` removes the app, the service, the autostart entry, the update log and cache. Your settings in `~/.config/fastrevers` stay; delete the folder if you do not need them.

## Support the project

FastRevers is free, ad-free and open source. If it is useful to you, you can say thanks with a donation:
**[https://app.lava.top/4179967925](https://app.lava.top/4179967925)** → the «Отправить донат» (Send a donation) button. The menu item “[Support the project…](https://app.lava.top/4179967925)” opens the same page.

- You choose the amount, currency and payment method on the [lava.top page](https://app.lava.top/4179967925); what is available depends on your country and bank.
- The payment is accepted by the lava.top platform (LAVALANE LTD, Cyprus) under its terms: [https://lava.top/docs/terms](https://lava.top/docs/terms) (the English version prevails).
- The donation is voluntary, unlocks nothing in the app and is non-refundable.

## Building

- **Windows** (Visual Studio 2022 with C++): `cmake -S . -B build -A x64` (or `-A ARM64`), then `cmake --build build --config Release`.
- **macOS** (Xcode Command Line Tools): `bash macos/build.sh`.
- **Browser extension** (Node.js 22+, no packages): `node tools/extension/build.mjs` builds `build/extension/` and the zip packages for the stores. Checks: `node tools/extension/test-core.mjs build\Release\coretest.exe` (the JavaScript port must decide like the C core) and `node tools/extension/e2e.mjs` (typing in real Chrome and Firefox with throw-away profiles).
- The detector is shared by both apps: `core/ls_core.c`; the browser extension carries a line-by-line JavaScript port of it (`extension/core.js`) and takes the word lists from `ls_core.c` at build time. The old script versions are in `legacy/`.

## Code signing policy

**Current releases are not signed yet.** We are applying to the SignPath Foundation program for open-source projects. Once the project is accepted, Windows releases will use: free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org).

- **Committers, reviewers and approvers:** [U-Said](https://github.com/U-Said).
- **Privacy:** This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it. See the [privacy policy](PRIVACY.md#privacy-policy).
- **How releases are built and approved:** [CODE_SIGNING.md](CODE_SIGNING.md).

## Trademarks

Punto Switcher is a product of Yandex, Caramba Switcher belongs to its respective owner; all names are the property of their owners. FastRevers is not affiliated with them.

## License

[MIT](LICENSE). Copyright (c) 2026 U-Said.

The “Tablo FR” icon (`art/`) was made for this project with the help of ChatGPT; the small 16–40 px sizes are drawn by `tools/draw_small_icons.ps1`. The letter font `art/tablo/source/FastRevers-Display-Bold.ttf` is derived from Noto Sans Bold and stays under the [SIL Open Font License 1.1](art/tablo/source/FONT-LICENSE.txt). / Значок «табло FR» (`art/`) сделан для проекта с помощью ChatGPT, мелкие размеры 16–40 px нарисованы `tools/draw_small_icons.ps1`. Шрифт букв — производный от Noto Sans Bold, под лицензией SIL OFL 1.1.

---

## Русский

[English](#english) · Сайт: [fastrevers.com](https://fastrevers.com)

**FastRevers™** — лёгкий переключатель раскладки для Windows, macOS и Linux, альтернатива Punto Switcher. Работает с парами «английская — русская», «английская — украинская» и «английская — иврит». Одна маленькая программа: в Windows — установщик без прав администратора или портативный zip, в macOS — скачали, распаковали, запустили.

> **LiteSwitcher теперь FastRevers.** С версии 2.2 программа называется FastRevers (до 2.1 — LS, в 2.1 — LiteSwitcher), а репозиторий переехал сюда с адреса github.com/U-Said/LiteSwitcher; старые ссылки ведут сюда же. Настройки, исключения и автозапуск прежней версии FastRevers переносит сам.
> **Осторожно:** файлы LiteSwitcher.exe из других репозиториев GitHub к этой программе отношения не имеют, VirusTotal определяет их как троян. Не скачивайте и не запускайте их.

![FastRevers: примеры исправления и меню в трее](docs/demo.png)

Набрали `ghbdtn` вместо «привет» — FastRevers заметит это по пробелу, перепечатает слово и переключит раскладку. Если не заметил, исправьте вручную двойным `Shift`. Без словарей. Набранный текст никуда не отправляется; в сеть программа выходит только за проверкой обновлений, если вы это разрешили.

**Нравится FastRevers? [Поддержите проект донатом](https://app.lava.top/4179967925)** ([подробнее](#поддержать-проект))

## Скачать
<sub>v2.6.0-stable · [все версии](https://github.com/U-Said/FastRevers/releases)</sub>

| Система | Файл |
|---|---|
| **Windows 10/11**, установщик (x64) | [FastRevers-Setup.exe](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Setup.exe) |
| **Windows 11 на ARM**, установщик | [FastRevers-Setup-arm64.exe](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Setup-arm64.exe) |
| **Windows 10/11** на Intel или AMD (x64), портативная | [FastRevers-Windows.zip](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Windows.zip) |
| **Windows 11 на ARM**: Snapdragon (Surface Pro 11/12 и др.), портативная | [FastRevers-Windows-arm64.zip](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Windows-arm64.zip) |
| **macOS 11+**, Apple Silicon и Intel | [FastRevers-macOS.zip](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-macOS.zip) |
| **Linux** x64 (большинство дистрибутивов, glibc и musl; X11 и Wayland) | [FastRevers-Linux-x64.tar.gz](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Linux-x64.tar.gz) |
| **Linux** ARM64 | [FastRevers-Linux-arm64.tar.gz](https://github.com/U-Said/FastRevers/releases/latest/download/FastRevers-Linux-arm64.tar.gz) |

**v2.6.3-beta**: последние исправления, проверена меньше ([что нового](https://github.com/U-Said/FastRevers/releases/tag/v2.6.3)): [установщик Windows x64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Setup.exe), [установщик Windows ARM](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Setup-arm64.exe), [портативная Windows x64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Windows.zip), [портативная Windows ARM](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Windows-arm64.zip), [macOS](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-macOS.zip), [Linux x64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Linux-x64.tar.gz), [Linux ARM64](https://github.com/U-Said/FastRevers/releases/download/v2.6.3/FastRevers-Linux-arm64.tar.gz).

Ничего дополнительно ставить не нужно: ни AutoHotkey, ни Hammerspoon, ни библиотек.

**Официальные сборки — только на [fastrevers.com](https://fastrevers.com) и на странице [Releases](https://github.com/U-Said/FastRevers/releases) этого репозитория; файлы одинаковые.** Не скачивайте FastRevers с других сайтов и из чужих репозиториев. Контрольные суммы SHA-256 каждого выпуска лежат в файле `SHA256SUMS.txt` рядом с архивами. Проверить архив в Windows: `Get-FileHash FastRevers-Windows.zip` в PowerShell, на Mac: `shasum -a 256 FastRevers-macOS.zip`.

[Конфиденциальность](PRIVACY.md) · [Политика подписи кода](CODE_SIGNING.md) · [Безопасность](SECURITY.md) · [Удаление](#удаление)

## Коротко

![FastRevers коротко: как начать, клавиши, что важно знать](docs/billboard.png)

## Windows

**Установщик или портативная — одна и та же программа.** `FastRevers-Setup.exe` ставит её только для вас, без прав администратора: в `%LOCALAPPDATA%\Programs\FastRevers`, с ярлыком в «Пуске», записью в **Параметры → Приложения** и, если отмечено (по умолчанию да), автозапуском. Если уже запущена другая копия FastRevers, установщик закроет её и перенесёт её настройки и исключения. Установленная и портативная версии обновляются одинаково. Тихая установка: `FastRevers-Setup.exe --quiet` (автозапуск остаётся таким, каким был).

### Запуск портативной версии

1. Скачайте архив для своего процессора и распакуйте в папку, которая не синхронизируется с облаком, например `%LOCALAPPDATA%\Programs\FastRevers` (вставьте этот путь в адресную строку Проводника).
2. Запустите `FastRevers.exe`. Если Windows покажет «Система Windows защитила ваш компьютер», нажмите **Подробнее → Выполнить в любом случае**: программа не подписана платным сертификатом.
3. У часов появится значок FastRevers. Чтобы программа запускалась сама, включите в меню значка **Запускать вместе с Windows**.

Настройки (`FastRevers.ini`) и исключения (`exceptions.txt`) лежат рядом с `FastRevers.exe`, так что папку можно переносить целиком. Если в эту папку нельзя писать, они хранятся в `%APPDATA%\FastRevers`. Права администратора не нужны.

**Обновление.** Значок FastRevers → **Выход**, замените `FastRevers.exe` новым и запустите.

**Переход с LiteSwitcher или LS.** Положите `FastRevers.exe` в папку, где лежит `LiteSwitcher.exe` (или `LS.exe`), и запустите. FastRevers сам закроет старую версию и заберёт её настройки, исключения и автозапуск, если он был включён (выключенный в «Параметрах» останется выключенным), и сообщит об этом. После этого старый файл можно удалить.

**Переход с версии на AutoHotkey.** Положите `FastRevers.exe` в ту же папку, где был `LS.ahk`: исключения подхватятся. Старый скрипт и его автозапуск FastRevers сам не трогает: если LS.ahk ещё запущен или остался в автозагрузке, программа подскажет, как его закрыть и убрать. Автозапуск FastRevers включите в его меню.

### Как пользоваться

- **Автоисправление.** Набрали слово не в той раскладке и нажали пробел — слово заменяется, раскладка переключается (`ghbdtn` → `привет`, `руддщ` → `hello`).
- **Вручную.** `Pause` или двойной `Shift` исправляет последнее слово; повторное нажатие возвращает обратно.
- **Выделенный текст.** `Shift+Pause`, либо двойной `Shift`, когда только что набранного слова нет. Буфер обмена потом возвращается как был.
- **Обучение.** Отмените ошибочную автозамену двойным `Shift` — слово попадёт в `exceptions.txt` и больше не будет исправляться.
- **Настройки.** Всё в одном окне: «Настройки…» в меню значка. Свои сочетания для исправления последнего слова (`Pause`), выделенного (`Shift+Pause`), смены регистра выделенного (`Alt+Pause`) и транслитерации; переключение раскладки клавишей `Caps Lock` (заглавные тогда — `Shift+Caps Lock`) или правым `Ctrl`; `Backspace` сразу после автоисправления отменяет его; исправление ДВух ЗАглавных в начале слова; звук при исправлении.
- **Обновления.** Если включено «Проверять обновления», FastRevers сообщит о новой версии, а «Обновить» поставит её в одно нажатие. Галочка «Устанавливать обновления автоматически» (по умолчанию снята) ставит новую версию сама — после минуты без клавиатуры и мыши.
- **Меню в трее.** Автопереключение, двойной Shift, автозапуск с Windows, «Настройки…», исключения, обновления, «Конфиденциальность…», «[Поддержать проект…](https://app.lava.top/4179967925)», выход.

## macOS

> Версия для macOS собирается и проходит автоматические проверки на Mac (раскладки, распознавание слов), но вживую на Mac ещё не испытана. Если что-то работает не так — напишите в [Issues](https://github.com/U-Said/FastRevers/issues).

### Запуск

1. Скачайте `FastRevers-macOS.zip`, распакуйте и перетащите **FastRevers.app** в папку **Программы**.
2. Откройте FastRevers. Приложение не заверено Apple, поэтому при первом запуске macOS его остановит. Откройте **Системные настройки → Конфиденциальность и безопасность** и внизу нажмите **Всё равно открыть**. В macOS 14 и старше можно проще: правый щелчок по FastRevers.app → **Открыть**.
3. Разрешите FastRevers управлять компьютером: **Конфиденциальность и безопасность → Универсальный доступ** → включите FastRevers. Через пару секунд значок в строке меню станет ярким — можно печатать.
4. Проверьте, что в системе есть две раскладки: английская (**ABC** или **США**) и **Русская**, **Русская — ПК**, **Украинская — ПК** или **Иврит**.
5. Чтобы FastRevers запускался сам, включите в его меню **Запускать при входе в систему**.

После обновления macOS может перестать считать FastRevers доверенным. Тогда удалите его из **Универсального доступа** кнопкой «−» и включите снова.

**Переход с LiteSwitcher или LS.** Перетащите FastRevers.app в «Программы» и откройте: он сам закроет старую версию и заберёт её настройки, исключения и запуск при входе, если он был включён. Затем удалите LiteSwitcher.app (или LS.app) в Корзину, а её строку в **Универсальном доступе** — кнопкой «−», и включите там FastRevers.

**Переход с версии для Hammerspoon.** Уберите строку `require("LS")` из `~/.hammerspoon/init.lua` и выберите в Hammerspoon **Reload Config**. Выученные исключения перенесутся сами.

### Как пользоваться

- **Автоисправление.** Набрали слово не в той раскладке и нажали пробел или Return — слово заменяется, раскладка переключается.
- **Вручную.** Двойной `Shift` исправляет последнее слово; повторное нажатие возвращает обратно.
- **Выделенный текст.** Двойной `Shift`, когда только что набранного слова нет.
- **Обучение.** Отмените ошибочную автозамену двойным `Shift` — слово попадёт в исключения (`~/Library/Application Support/FastRevers/exceptions.txt`).
- **Меню в строке меню.** Автопереключение, двойной Shift, запуск при входе, исключения, «Конфиденциальность…», «[Поддержать проект…](https://app.lava.top/4179967925)», выход. Язык меню — как у системы.

## Linux

Один архив для большинства дистрибутивов (glibc и musl, x64 и ARM64) и рабочего стола: GNOME, KDE Plasma, Cinnamon, Xfce, MATE, LXQt, Budgie, Sway, Hyprland, i3 и других, в X11 и Wayland.

```
tar -xzf FastRevers-Linux-x64.tar.gz
sh FastRevers-Linux-x64/install.sh
```

Установщик спросит пароль администратора: он ставит системную службу `fastreversd` с правами администратора (root) (systemd, OpenRC или runit), которая читает клавиатуру и запускается вместе с компьютером, и значок FastRevers, который запускается при входе. Служба держит в памяти только клавиши текущего слова и на диск их не записывает; сохраняются только слова, исправление которых вы отменили, — в `~/.config/fastrevers/exceptions.txt`. Набранный текст никуда не отправляется.

**Как пользоваться.** Пробел исправляет слово в неверной раскладке; двойной `Shift` или `Pause` исправляет последнее слово (ещё раз — вернуть). Меню значка: автопереключение, двойной Shift, отмена исправления клавишей `Backspace`, исправление ДВух ЗАглавных, исключения, обновления (галочка «Устанавливать обновления автоматически» по умолчанию снята). Исправления выделенного текста в Linux нет, поля паролей не распознаются; подробности — в `README.txt` в архиве.

**Если печатаете через RustDesk.** В X11 выберите в RustDesk режим клавиатуры **Map** (значок клавиатуры на панели сеанса). В других режимах RustDesk сам переключает раскладку удалённого компьютера, пока вы печатаете, и FastRevers не может надёжно исправлять слова. В Windows FastRevers, начиная с 2.6.3-beta, не вмешивается в окно RustDesk: слова исправляет FastRevers на удалённом компьютере, поэтому установите его там.

## Расширение для браузеров

Тот же FastRevers, но внутри браузера: для Chrome, Edge, Opera, Яндекс Браузера, Brave и Firefox. Пригодится там, где программу поставить нельзя: на Linux, Chromebook или рабочем компьютере. Распознаёт слова так же, как программа: код проверяется на совпадение решений с её ядром при каждой сборке.

> Расширение готовится к публикации в магазинах браузеров. До этого его можно собрать из исходников (`node tools/extension/build.mjs`) и загрузить вручную: в Chrome — `chrome://extensions` → **Режим разработчика** → **Загрузить распакованное** → папка `build/extension/chrome`; в Firefox — `about:debugging` → **Этот Firefox** → **Загрузить временное дополнение** → `build/extension/firefox/manifest.json`.

- **Как пользоваться.** Так же, как программой: пробел исправляет слово, `Pause` или двойной `Shift` — последнее слово (сразу после автоисправления — отменяет его и запоминает слово в исключениях), `Shift+Pause` или пункт **Исправить раскладку выделенного** в меню правой кнопки — выделенный текст. В окне расширения: автопереключение, двойной Shift, «Не исправлять на _имя сайта_», исключения, «Конфиденциальность», «[Поддержать проект](https://app.lava.top/4179967925)».
- **Раскладку системы расширение не переключает** — браузер этого не позволяет. После исправления переключите её сами (`Win+Пробел`, на Mac — `Control+Пробел`, на Linux — сочетание вашей системы). Пока вы этого не сделали, расширение исправляет и следующие слова, в том числе однобуквенные («в», «и»).
- **Где работает.** В обычных полях ввода, многострочных полях и редактируемых областях сайтов. Не работает в полях паролей, почты и чисел, в веб-терминалах на основе xterm.js, в адресной строке, на служебных страницах браузера и в магазинах расширений. В редакторах со своим устройством текста (например, Google Docs) автоисправление не срабатывает: расширение заменяет слово, только если точно видит его перед курсором.
- **Буфер обмена не используется**: выделенный текст расширение берёт прямо из поля. Настройки и исключения хранятся только в этом браузере на этом компьютере. Сетевого кода нет. Подробно — в [PRIVACY.md](PRIVACY.md#расширение-для-браузеров).
- **Вместе с программой.** На компьютере с программой FastRevers расширение не нужно. Если стоят оба, слово, исправленное программой, расширение повторно не трогает.

## Особенности

- Языки: английский с русским, украинским или ивритом. Если в системе несколько таких раскладок, парой к английской будет та, которой пользовались последней. В иврите нет заглавных букв, а `Shift` в раскладке иврита печатает латинские заглавные, поэтому слово, набранное с `Shift`, там не исправляется автоматически. Иврит пишется без гласных, поэтому слово на иврите, набранное в английской раскладке, FastRevers исправляет осторожнее и пропускает часть коротких слов (их исправит двойной `Shift`).
- Словаря нет: слово оценивается по правилам английского и русского, украинского или иврита и по спискам частых слов, поэтому возможны пропуски и ложные срабатывания.
- В терминалах автопереключение выключено. Другие программы можно исключить строкой `@имя_программы` в файле исключений.
- В полях паролей macOS сама скрывает нажатия от FastRevers. В Windows FastRevers не трогает классические поля паролей; поле пароля в браузере он не распознаёт, но слово исправляется только после пробела, а в паролях пробелов обычно нет.
- Обновления: при первом запуске FastRevers спрашивает, проверять ли новые версии. Если согласиться, раз в 12 часов он узнаёт на fastrevers.com номер последней версии (никаких данных о вас не отправляется). Когда вышла новая версия, пункт меню «Обновить» скачивает её с fastrevers.com (не вышло — с GitHub), сверяет SHA-256 и перезапускает FastRevers. Если программа установлена через winget, Scoop или Homebrew, он показывает команду обновления; версию из Microsoft Store обновляет Store. Пункты «Проверять обновления» и «Проверить сейчас» — в меню. Подробно — в [PRIVACY.md](PRIVACY.md#проверка-новой-версии).
- Нажатия хранятся только в памяти и только для текущего слова. На диск FastRevers записывает только своё: настройки (в Windows — `FastRevers.ini`, на Mac — настройки программы в системе), файл исключений `exceptions.txt`, куда обычным текстом попадают слова, для которых вы отменили исправление, и запись автозапуска, если он включён. Набранный текст никуда не отправляется. В сеть программа выходит только за проверкой обновлений, если вы это разрешили, а браузер открывается только пунктами «Конфиденциальность…» и «[Поддержать проект…](https://app.lava.top/4179967925)». Чтобы исправить выделенный текст, FastRevers копирует его через буфер обмена, как Ctrl+C, а потом возвращает прежнее содержимое. Если в Windows включён журнал буфера обмена (Win+V) или его синхронизация, скопированный фрагмент может туда попасть (на Mac — в менеджеры буфера обмена). Исправленный текст FastRevers помечает, чтобы он туда не попадал. Подробно — в [PRIVACY.md](PRIVACY.md).

## Удаление

**Windows, установленная версия:** **Параметры → Приложения → FastRevers → Удалить**. Отметьте «Удалить также настройки и исключения», если они не нужны; иначе они останутся в `%LOCALAPPDATA%\Programs\FastRevers`. Без окон: `"%LOCALAPPDATA%\Programs\FastRevers\FastRevers.exe" --uninstall --quiet` (настройки и исключения остаются).

**Windows, портативная версия**

1. В меню значка снимите **Запускать вместе с Windows** и выберите **Выход**.
2. Удалите папку с `FastRevers.exe` — там же лежат `FastRevers.ini` и `exceptions.txt`.
3. Если есть папка `%APPDATA%\FastRevers`, удалите и её.
4. Если программу уже удалили, не выключив автозапуск, уберите его в **Параметры → Приложения → Автозагрузка** или командами ниже. Сообщение, что раздел или параметр не найден, значит, что записи уже нет.

```
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v FastRevers /f
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run" /v FastRevers /f
```

**macOS**

1. В меню FastRevers снимите **Запускать при входе в систему** и выберите **Выйти из FastRevers**.
2. Перетащите FastRevers.app в Корзину.
3. Удалите папку `~/Library/Application Support/FastRevers` и, если остался, файл `~/Library/LaunchAgents/io.github.u-said.ls.plist`.
4. Удалите настройки командой `defaults delete io.github.u-said.ls` в Терминале.
5. Уберите FastRevers из **Конфиденциальность и безопасность → Универсальный доступ** кнопкой «−» или командой `tccutil reset Accessibility io.github.u-said.ls`.

**Linux**

`sudo sh /opt/fastrevers/uninstall.sh` удаляет программу, службу, автозапуск, журнал и кэш обновлений. Настройки в `~/.config/fastrevers` остаются; удалите папку, если они не нужны.

## Поддержать проект

FastRevers бесплатный, без рекламы и с открытым кодом. Если программа вам пригодилась, можно сказать спасибо донатом:
**[https://app.lava.top/4179967925](https://app.lava.top/4179967925)** → кнопка «Отправить донат». Эту же страницу открывает пункт меню «[Поддержать проект…](https://app.lava.top/4179967925)».

- Сумму, валюту и способ оплаты вы выбираете на [странице lava.top](https://app.lava.top/4179967925); что доступно, зависит от страны и банка.
- Платёж принимает платформа lava.top (LAVALANE LTD, Кипр) по своим условиям: [https://lava.top/docs/terms](https://lava.top/docs/terms) (юридическую силу имеет английская версия).
- Донат добровольный, ничего не открывает в программе и не возвращается.

## Сборка из исходников

- **Windows** (Visual Studio 2022 с C++): `cmake -S . -B build -A x64` (или `-A ARM64`), затем `cmake --build build --config Release`. Проверки: `build\Release\FastRevers.exe --selftest report.txt` и `tools\e2e_windows.ps1`.
- **macOS** (Xcode Command Line Tools): `bash macos/build.sh`, проверка: `build/macos/FastRevers.app/Contents/MacOS/FastRevers --selftest`.
- **Расширение для браузеров** (Node.js 22+, без пакетов): `node tools/extension/build.mjs` собирает `build/extension/` и zip-архивы для магазинов. Проверки: `node tools/extension/test-core.mjs build\Release\coretest.exe` (решения JavaScript-версии сверяются с ядром на C) и `node tools/extension/e2e.mjs` (набор текста в настоящих Chrome и Firefox с временными профилями).
- Логика распознавания общая для обеих систем: `core/ls_core.c`; расширение для браузеров — её построчный перенос на JavaScript (`extension/core.js`), списки слов берутся из `ls_core.c` при сборке. Прежние версии-скрипты лежат в `legacy/`.

## Политика подписи кода (Code signing policy)

**Нынешние выпуски пока не подписаны.** Мы подаём заявку в программу SignPath Foundation для открытых проектов. Если её одобрят, выпуски для Windows будут подписаны так: бесплатную подпись предоставляет [SignPath.io](https://about.signpath.io), сертификат — [SignPath Foundation](https://signpath.org).

- **Изменения вносит и проверяет, подпись утверждает:** [U-Said](https://github.com/U-Said).
- **Конфиденциальность:** программа ничего не передаёт по сети, пока об этом не попросит пользователь или тот, кто её устанавливает. Подробно — в [политике конфиденциальности](PRIVACY.md).
- **Как собираются и утверждаются выпуски:** [CODE_SIGNING.md](CODE_SIGNING.md).

## Названия

Punto Switcher — продукт компании «Яндекс», Caramba Switcher — продукт своего правообладателя; названия принадлежат их владельцам. FastRevers с ними не связан.
