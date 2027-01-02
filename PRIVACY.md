# Конфиденциальность FastRevers

**Русский** · [English](#privacy-policy)

Редакция от 30 декабря 2026 г., для FastRevers 2.6 (Windows, macOS, Linux) и расширения FastRevers для браузеров 1.0 (раздел [«Расширение для браузеров»](#расширение-для-браузеров)). До версии 2.2 программа называлась LiteSwitcher, до 2.1 — LS. Прежние редакции — в истории этого файла в git.

## Кто отвечает

FastRevers — бесплатная программа с открытым кодом (лицензия MIT). Автор — [U-Said](https://github.com/U-Said). Вопросы о конфиденциальности задавайте в [Issues](https://github.com/U-Said/FastRevers/issues). Issues видны всем, поэтому не присылайте туда личные данные. Об уязвимостях сообщайте приватно, как написано в [SECURITY.md](SECURITY.md).

## Что программа обрабатывает на вашем устройстве

- **Нажатия клавиш текущего слова.** FastRevers держит их только в памяти, не больше 100 клавиш, чтобы понять, в той ли раскладке набрано слово. Слово забывается при Enter, Tab, стрелках, клике мышью, переключении окна и сочетаниях клавиш (Ctrl, Alt, Win; на Mac — Cmd). На диск нажатия не записываются.
- **В Linux нажатия читает системная служба.** Служба `fastreversd` работает с правами администратора (root) и запускается вместе с компьютером. Только так программа одинаково работает в X11 и Wayland. Служба получает нажатия всех клавиатур компьютера во всех программах, в том числе в полях паролей: отличить их в Linux нельзя (см. «Поля паролей»). Нажатия она не перехватывает и не задерживает. Она видит и нажатия мыши и тачпада — только чтобы забыть текущее слово. Как и на других системах, служба держит в памяти только клавиши текущего слова и не записывает их ни на диск, ни в журналы. Исправление она печатает через свою виртуальную клавиатуру (`/dev/uinput`). Если в этот момент клавиша на настоящей клавиатуре ещё удерживается, служба сначала отпускает её, записывая в устройство этой клавиатуры только событие «клавиша отпущена». Служба помогает только пользователю, который сейчас за экраном. Его помощнику в сеансе она передаёт слово, исправление которого вы отменили, чтобы записать его в исключения, и, если клавиша, нажатая через такое виртуальное устройство (XTest), ещё удерживается, — её код, чтобы помощник её отпустил (см. ниже). Других нажатий она ему не передаёт. В сеть служба выходит только для установки обновления (см. «Проверка новой версии»). Помощник `fastrevers` работает от вашего имени: он узнаёт и переключает раскладку средствами рабочего стола и показывает значок с меню. В X11 помощник также получает коды клавиш и щелчки виртуальных устройств ввода без файла устройства (XTest): их используют программы удалённого доступа (например, RustDesk, VNC), экранные клавиатуры и другие программы, которые вводят за вас. Служба через `/dev/input` их не видит. Помощник передаёт службе только коды клавиш и щелчков по локальному сокету `/run/fastrevers.sock`, как и клавиатура, и нигде не хранит их; события настоящих клавиатур он отбрасывает. В Wayland это не нужно: там такой ввод идёт через `/dev/uinput`, и служба его уже видит.
- **Выделенный текст, когда вы исправляете его, меняете регистр или транслитерируете (Windows и Mac).** Для этого FastRevers копирует его через буфер обмена, как Ctrl+C (на Mac — Cmd+C), а потом возвращает прежнее содержимое буфера. Выделение копирует в буфер программа, в которой вы работаете. Поэтому, если в Windows включён журнал буфера обмена (Win+V) или его синхронизация, скопированный фрагмент может туда попасть; на Mac — в менеджеры буфера обмена и Universal Clipboard. Исправленный текст FastRevers помечает, чтобы он туда не попадал. В Linux исправления выделенного текста нет.
- **Вставка в окне настроек.** Если вы вставляете слово в поле «Новое слово» (Ctrl+V, на Mac — Cmd+V), FastRevers берёт из буфера обмена не больше 200 знаков текста. В файл исключений они попадают только после нажатия «Добавить» или Enter.
- **Имя активной программы** (в Windows — имя процесса, на Mac — идентификатор приложения). Оно нужно только для сверки со списком исключений и для того, чтобы не трогать терминалы. Не сохраняется. В Linux — класс окна, и только в X11, Sway и Hyprland; в GNOME и KDE под Wayland программа на переднем плане неизвестна.

## Что записывается на диск и где

- **Настройки.** В Windows — файл `FastRevers.ini`, на Mac — настройки программы в системе (`defaults`, домен `io.github.u-said.ls`). В Windows в `FastRevers.ini` хранятся и выбранные вами сочетания клавиш и параметры (разделы `[Keys]`, `[Options]`). В Linux — файл `~/.config/fastrevers/settings.ini` с теми же галочками и временем последней проверки обновлений.
- **Исключения** — файл `exceptions.txt`. Сюда обычным текстом попадают слова, исправление которых вы отменили, и строки, которые вы добавили сами. Если включена отмена исправления клавишей Backspace, отменённое так слово тоже попадает в этот файл. В нём могут оказаться имена и другие слова, которые вы набирали.
- **Где лежат эти файлы.** В Windows — рядом с `FastRevers.exe`, а если туда нельзя писать — в `%APPDATA%\FastRevers`. В установленной версии (`FastRevers-Setup.exe`) — тоже рядом с программой, в `%LOCALAPPDATA%\Programs\FastRevers`. При установке FastRevers копирует туда `FastRevers.ini` и `exceptions.txt` той копии, которая была запущена или стояла в автозапуске, если в новой папке своих ещё нет. Старые файлы остаются на месте; удалите их сами, если они не нужны. В версии из Microsoft Store — в папке данных пакета (`%LOCALAPPDATA%\Packages\<пакет>\LocalState`). На Mac — в `~/Library/Application Support/FastRevers`. Если папка синхронизируется с облаком (OneDrive, iCloud Drive и т. п.), эти файлы попадут в облако той службы. Поэтому программу лучше держать в несинхронизируемой папке, например `%LOCALAPPDATA%\Programs\FastRevers`. В Linux — `~/.config/fastrevers`. Временный файл `version.json.tmp` удаляется сразу после проверки.
- **Установленная версия в Windows** также создаёт ярлык в меню «Пуск» (`%APPDATA%\Microsoft\Windows\Start Menu\Programs\FastRevers.lnk`) и запись в «Параметры → Приложения» (раздел `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\FastRevers`: название, версия, издатель, папка, размер, ссылки на fastrevers.com и GitHub). Ваших данных в них нет.
- **Файлы системы в Linux.** Установщик кладёт программу в `/opt/fastrevers` и создаёт:
  - запись службы (`/etc/systemd/system/fastrevers.service`, или в `/etc/init.d`, или в `/etc/sv`);
  - `/etc/modules-load.d/fastrevers.conf` (модуль виртуальной клавиатуры);
  - автозапуск значка `/etc/xdg/autostart/fastrevers.desktop`;
  - значки в `/usr/share/icons/hicolor`.

  Журнал обновлений `/var/log/fastrevers-update.log` содержит только номера версий и итог установки, без набранного текста. Загрузка обновления лежит в `/var/cache/fastrevers` и удаляется после установки.
- **Автозапуск.** Только если вы его включили в меню или оставили галочку «Запускать вместе с Windows» в окне установки (она включена по умолчанию), или он перенесён с прежней версии (LiteSwitcher или LS), где был включён. Тихая установка (`--quiet`, так ставит winget) оставляет автозапуск таким, каким он был. В Windows это запись `FastRevers` в разделе `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, в версии из Store — механизм автозапуска самого Store. На Mac — файл `~/Library/LaunchAgents/io.github.u-said.ls.plist`. В Linux служба и значок запускаются всегда: их ставит установщик. Чтобы это прекратить, удалите программу (см. «Как удалить программу и её данные»).

## Чего в программе нет

Телеметрии, аналитики, рекламы и учётных записей. FastRevers не отправляет ни автору, ни кому-либо ещё ни нажатий, ни текста, ни настроек, ни исключений. В сеть программа обращается только для проверки новой версии, и только если вы это разрешили (раздел [«Проверка новой версии»](#проверка-новой-версии)). Браузер открывается только пунктами меню «Конфиденциальность…» (эта страница) и «[Поддержать проект…](https://app.lava.top/4179967925)» и такими же кнопками в окне настроек; там же есть кнопка fastrevers.com. Ещё страницу выпусков на GitHub открывает кнопка «Открыть страницу», если обновление из программы не получилось, а в Linux — «Обновить», если служба FastRevers не запущена.

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

## Проверка новой версии

Если вы разрешили проверку (в окне при первом запуске или в меню «Проверять обновления»), FastRevers раз в 12 часов скачивает с fastrevers.com небольшой файл с номером последней версии. В запросе нет ни нажатий, ни текста, ни настроек, ни идентификаторов: сайт получает только ваш IP-адрес и то, что запрос пришёл от FastRevers. Сайт обслуживает Cloudflare (см. «Сайт fastrevers.com»); автор видит только общее число запросов. Если вышла новая версия, FastRevers сообщает об этом. По нажатию «Обновить» он скачивает новую версию с dl.fastrevers.com (его обслуживает Cloudflare), а если не вышло — с github.com (запрос получает GitHub по своей политике), и проверяет её контрольную сумму. В Linux версию проверяет помощник в вашем сеансе, а скачивает и ставит обновление служба с правами администратора. Сеть та же: файл с fastrevers.com и архив с dl.fastrevers.com или github.com, контрольная сумма проверяется до установки. Если вы ставили FastRevers через winget, Scoop или Homebrew, он показывает команду обновления. Выключить проверку можно в меню, снять галочку «Проверять обновления». Версия из Microsoft Store сама в сеть не обращается: её обновляет Store.

**Устанавливать обновления автоматически** — отдельная галочка в меню, по умолчанию снята, доступна только при включённой проверке. Если её включить, найденная версия ставится сама:

- в Windows и на Mac — после минуты без клавиатуры и мыши;
- в Linux — сразу.

Новых обращений в сеть она не добавляет. Версии из winget, Scoop, Microsoft Store и Homebrew обновляет их источник.

## Поля паролей

В Windows FastRevers пропускает классические поля паролей. Поля паролей в браузерах он не распознаёт, но слово исправляется только после пробела, а в паролях пробелов обычно нет. На Mac нажатия в полях паролей скрывает от программ сама система.

В Linux поля паролей не распознаются ни в каких программах. Служба видит нажатия и там, но слово исправляется только после пробела, в паролях пробелов обычно нет, и нажатия нигде не сохраняются. В GNOME и KDE под Wayland FastRevers не знает и программу на переднем плане. Поэтому там на время ввода паролей можно выключить автопереключение в меню или исправлять слова только вручную.

## Сторонние сервисы

- **GitHub** — скачивание программы и обновлений, Issues. Действует [политика конфиденциальности GitHub](https://docs.github.com/site-policy/privacy-policies/github-general-privacy-statement).
- **lava.top** — добровольный донат по пункту «[Поддержать проект…](https://app.lava.top/4179967925)». Платёж принимает платформа lava.top (LAVALANE LTD, Кипр). Данные плательщика обрабатывают она и её платёжные провайдеры по своим правилам: <https://lava.top/docs/terms>.
- **Магазины расширений** — Chrome Web Store (Google), Microsoft Edge Add-ons (Microsoft), Firefox Add-ons (Mozilla) и Opera add-ons (Opera). Через них расширение устанавливается и обновляется; они обрабатывают данные по своим политикам. В их панелях автор видит только общие цифры: число установок и пользователей и их разбивку (например, по странам, языкам или версиям), а также отзывы, которые пользователи публикуют сами. Сведений об отдельных пользователях у автора нет.

## Сайт fastrevers.com

- Сайт обслуживает Cloudflare, Inc. (США): страницы отдаются через его сеть. Cloudflare получает ваш IP-адрес и данные браузера, когда вы открываете страницу. Политика Cloudflare: <https://www.cloudflare.com/privacypolicy/>.
- Файлы программы скачиваются с github.com, их получает GitHub по своей политике (см. «Сторонние сервисы»).
- На сайте нет счётчиков статистики, внешних скриптов и cookies. Автор видит только общие цифры: в Cloudflare — число посещений и страны, в GitHub — число скачиваний каждого файла; сведений об отдельных посетителях у автора нет.

## Расширение для браузеров

Расширение FastRevers для Chrome, Edge, Opera, Яндекс Браузера, Brave и Firefox работает только внутри браузера и распознаёт слова так же, как программа. Раздел относится к расширению в каждом из этих браузеров, в том числе в Microsoft Edge.

**Что расширение обрабатывает** — только на открытой странице и только в её памяти:

- **Нажатия клавиш текущего слова** в полях ввода: какая клавиша нажата, с Shift или CapsLock, и какой символ она дала, не больше 100 клавиш слова. Последнее слово хранится, пока вы не начнёте следующее, чтобы его можно было исправить или отменить исправление. Слово забывается при Enter, Tab, стрелках, Esc и других клавишах, которые не печатают символ, при клике мышью, переходе в другое поле, вкладку или окно и при сочетаниях с Ctrl, Alt, Win или Cmd; при закрытии страницы память освобождается. Нажатия не учитываются в полях паролей, почты и чисел и в веб-терминалах на основе xterm.js. Если сайт показывает пароль открытым текстом, такое поле считается обычным.
- **Текст перед курсором** в поле, где вы печатаете, — столько символов, сколько в текущем слове: при каждом нажатии и перед заменой расширение сверяет его с набранным словом, чтобы не испортить чужой текст.
- **Выделенный текст**, когда вы исправляете его через `Shift+Pause` или меню правой кнопки, а также через `Pause` или двойной Shift, если текущего слова нет. Расширение берёт его прямо из поля; буфер обмена не используется.
- **Имя сайта** страницы или встроенного в неё кадра (например, `example.com`) — чтобы сверить его со строками `@сайт` в исключениях и показать имя страницы в окне расширения. Сохраняется, только если вы выключили исправление на этом сайте.

**Что хранится.** В хранилище расширения в этом браузере на этом компьютере (`storage.local`):

- настройки: автопереключение и двойной Shift;
- текст исключений: слова, исправление которых вы отменили (в том виде, как они были набраны), строки, которые вы добавили сами, и сайты, где вы выключили исправление. В нём могут оказаться имена и другие слова, которые вы набирали.

Синхронизация браузера (`storage.sync`) не используется, так что исключения не попадают в облако браузера. Историю, закладки, cookies и содержимое страниц вне полей ввода расширение не читает.

**Разрешения:**

- **доступ к страницам всех сайтов** — чтобы исправлять слова в полях на любом сайте; браузер и магазины называют его «чтение и изменение данных на всех сайтах». Расширение меняет только исправляемое слово в поле, где вы печатаете;
- **`storage`** — хранить настройки и исключения;
- **`contextMenus`** — пункт «Исправить раскладку выделенного» в меню правой кнопки.

**Чего в расширении нет:** сетевого кода, телеметрии, аналитики, рекламы, учётных записей и загружаемого кода. Расширение ничего не отправляет ни автору, ни кому-либо ещё. Сайты открываются только ссылками в окне расширения и на странице исключений: «Конфиденциальность» (эта страница), «[Поддержать проект](https://app.lava.top/4179967925)» и fastrevers.com. Устанавливает и обновляет расширение магазин браузера по своим правилам (Chrome Web Store, Microsoft Edge Add-ons, Firefox Add-ons и др.). Обращение с данными в расширении соответствует политике Chrome Web Store о данных пользователей (Chrome Web Store User Data Policy), включая требования Limited Use.

**Что видит сайт.** Исправленное слово расширение вставляет в поле как обычный ввод. Сайт видит его так же, как набранный вами текст, и обрабатывает или отправляет по своим правилам. Нажатие пробела или Pause, которым расширение исправляет слово, сайт не получает.

**Удаление.** Удалите расширение на странице расширений браузера (`chrome://extensions`, `edge://extensions`, в Firefox — `about:addons`). Браузер удалит вместе с ним его настройки и исключения.

## Дети

Программа и расширение для браузеров не собирают данные ни о ком, в том числе о детях.

## Как удалить программу и её данные

Пошагово — в README, раздел [«Удаление»](README.md#удаление) для Windows и для macOS. Установленную версию удаляют в «Параметры → Приложения → FastRevers → Удалить». Удаляются программа, ярлык, запись в «Приложениях» и автозапуск, если он вёл в эту папку. Настройки и исключения удаляются, только если поставить галочку «Удалить также настройки и исключения»; иначе они остаются в `%LOCALAPPDATA%\Programs\FastRevers`. При тихом удалении (`--quiet`) они остаются всегда. Работающую программу Windows удалить не даёт, поэтому она переносится во временную папку как `FastRevers-uninstall.exe`; Windows очищает её сама, а следующее удаление стирает этот файл. Версия из Microsoft Store удаляется через «Параметры → Приложения» вместе со всеми своими данными. В Linux — `sudo sh /opt/fastrevers/uninstall.sh`. Скрипт удаляет программу, службу, автозапуск, журнал и кэш обновлений. Ваши настройки и исключения в `~/.config/fastrevers` остаются: удалите эту папку сами, если они не нужны. Расширение для браузеров — см. раздел [«Расширение для браузеров»](#расширение-для-браузеров).

## Изменения

Дата редакции указана вверху; все изменения видны в истории этого файла на GitHub.

---

# Privacy policy

[Русский](#конфиденциальность-fastrevers) · **English**

Version of 30 December 2026, for FastRevers 2.6 (Windows, macOS, Linux) and the FastRevers browser extension 1.0 (see [Browser extension](#browser-extension)). Before version 2.2 the app was called LiteSwitcher, and LS before 2.1. Earlier versions are in this file's git history.

## Who is responsible

FastRevers is free, open-source software (MIT License) by [U-Said](https://github.com/U-Said). Ask privacy questions in [Issues](https://github.com/U-Said/FastRevers/issues). Issues are public, so do not post personal data there. Report vulnerabilities privately as described in [SECURITY.md](SECURITY.md).

## What the app processes on your device

- **The keys of the current word.** FastRevers keeps them in memory only, at most 100 keys, to tell whether the word was typed in the wrong layout. The word is forgotten on Enter, Tab, arrows, a mouse click, a window switch and keyboard shortcuts (Ctrl, Alt, Win; Cmd on a Mac). Keystrokes are never written to disk.
- **On Linux a system service reads the keys.** The service `fastreversd` runs with administrator rights (root) and starts with the computer; this is the only way the app works the same on X11 and Wayland. It receives the key presses of every keyboard of the computer in every app, password fields included: Linux gives no way to tell them apart (see “Password fields”). It does not intercept or delay them. It also sees mouse and touchpad clicks, only to forget the current word. As on other systems, it keeps only the keys of the current word in memory and never writes them to disk or to any log. It types the fix through its own virtual keyboard (`/dev/uinput`). If a key on a real keyboard is still held at that moment, the service first releases it by writing only a “key released” event to that keyboard's device. The service helps only the user who is at the screen. To that user's session helper it passes a word whose fix you undid, so that it is added to the exceptions, and, if a key pressed through such a virtual device (XTest) is still held, the code of that key, so that the helper releases it (see below). It passes no other key presses to it. The service goes online only to install an update (see “Checking for a new version”). The helper `fastrevers` runs as you: it reads and switches the layout through your desktop and shows the icon and its menu. On X11 the helper also receives the key codes and clicks of virtual input devices that have no device file (XTest): remote desktop programs (such as RustDesk or VNC), on-screen keyboards and other programs that type for you use them. The service cannot see them through `/dev/input`. The helper passes only the key and click codes to the service over the local socket `/run/fastrevers.sock`, as a keyboard does, and stores them nowhere; it discards the events of real keyboards. On Wayland this is not needed: such input goes through `/dev/uinput`, which the service already sees.
- **Selected text when you convert it, change its case or transliterate it (Windows and Mac).** To do this FastRevers copies it via the clipboard, like Ctrl+C (Cmd+C on a Mac), and then restores the previous clipboard contents. The selection is copied by the app you are working in, so if Windows clipboard history (Win+V) or its sync is on, the copied fragment may be saved there; on a Mac, in clipboard managers and Universal Clipboard. The converted text is marked so that it is not. Linux has no conversion of selected text.
- **Pasting in the settings window.** If you paste a word into the “New word” field (Ctrl+V, Cmd+V on a Mac), FastRevers reads no more than 200 characters of text from the clipboard. They go into the exceptions file only when you press “Add” or Enter.
- **The name of the active app** (the process name on Windows, the bundle id on a Mac), only to check it against the exceptions list and to leave terminals alone. It is not stored. On Linux, the window class, and only on X11, Sway and Hyprland; under Wayland in GNOME and KDE the app in front is not known.

## What is written to disk, and where

- **Settings.** `FastRevers.ini` on Windows; the app's preferences on a Mac (`defaults`, domain `io.github.u-said.ls`). On Windows `FastRevers.ini` also keeps the shortcuts and options you choose (sections `[Keys]`, `[Options]`). On Linux, the file `~/.config/fastrevers/settings.ini` keeps the same options and the time of the last update check.
- **Exceptions**, the file `exceptions.txt`. Words whose fix you undid are added to it as plain text, together with lines you add yourself. If undoing a fix with Backspace is on, a word undone that way is added to this file too. It may contain names and other words you typed.
- **Location.** On Windows, next to `FastRevers.exe`, or `%APPDATA%\FastRevers` if that folder is read-only. In the installed version (`FastRevers-Setup.exe`), also next to the app, in `%LOCALAPPDATA%\Programs\FastRevers`. When installing, FastRevers copies `FastRevers.ini` and `exceptions.txt` there from the copy that was running or set to start with Windows, unless the new folder already has its own. The old files stay where they were; delete them yourself if you do not need them. In the Microsoft Store version, the package's data folder (`%LOCALAPPDATA%\Packages\<package>\LocalState`). On a Mac, `~/Library/Application Support/FastRevers`. If the folder is synced to a cloud service (OneDrive, iCloud Drive and the like), these files end up in that service. That is why it is better to keep the app in a folder that is not synced, such as `%LOCALAPPDATA%\Programs\FastRevers`. On Linux, `~/.config/fastrevers`; the temporary file `version.json.tmp` is deleted right after the check.
- **The installed version on Windows** also creates a Start menu shortcut (`%APPDATA%\Microsoft\Windows\Start Menu\Programs\FastRevers.lnk`) and an entry in Settings → Apps (the key `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\FastRevers`: name, version, publisher, folder, size, links to fastrevers.com and GitHub). They contain none of your data.
- **System files on Linux.** The installer puts the app in `/opt/fastrevers` and creates:
  - the service entry (`/etc/systemd/system/fastrevers.service`, or in `/etc/init.d` or `/etc/sv`);
  - `/etc/modules-load.d/fastrevers.conf` (the virtual keyboard module);
  - the icon's autostart entry `/etc/xdg/autostart/fastrevers.desktop`;
  - icons in `/usr/share/icons/hicolor`.

  The update log `/var/log/fastrevers-update.log` contains only version numbers and the result, no typed text. A downloaded update is kept in `/var/cache/fastrevers` and deleted after installing.
- **Start at login.** Only if you turn it on in the menu or leave “Start with Windows” ticked in the install window (it is ticked by default), or if it is carried over from an earlier version (LiteSwitcher or LS) where it was on. A silent install (`--quiet`, used by winget) leaves start at login as it was. On Windows it is the `FastRevers` value under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`; in the Store version, the Store's own startup mechanism. On a Mac, the file `~/Library/LaunchAgents/io.github.u-said.ls.plist`. On Linux the service and the icon always start; the installer sets them up. To stop this, remove the app (see “Removing the app and its data”).

## What the app does not have

No telemetry, analytics, ads or accounts. FastRevers sends nothing you type, no settings and no exceptions to its author or anyone else. It goes online only to check for a new version, and only if you allowed it (section [“Checking for a new version”](#checking-for-a-new-version)). A browser opens only from the menu items “Privacy…” (this page) and “[Support the project…](https://app.lava.top/4179967925)” and from the same buttons in the settings window, which also has a fastrevers.com button. The releases page on GitHub also opens from the “Open the page” button if updating from inside the app fails, and on Linux from “Update” if the FastRevers service is not running.

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

## Checking for a new version

If you allowed it (in the window at first start or with “Check for updates” in the menu), every 12 hours FastRevers downloads a small file with the latest version number from fastrevers.com. The request contains no keystrokes, text, settings or identifiers: the website receives only your IP address and the fact that the request comes from FastRevers. The website is served by Cloudflare (see “Website fastrevers.com”); the author sees only the total number of requests. If a new version is out, FastRevers tells you. When you press “Update”, it downloads the new version from dl.fastrevers.com (served by Cloudflare) or, if that fails, from github.com (GitHub receives the request under its own policy), and verifies its checksum. On Linux the helper in your session checks the version; the service, with administrator rights, downloads and installs the update. The network use is the same: the file from fastrevers.com and the archive from dl.fastrevers.com or github.com, with the checksum verified before installing. If you installed FastRevers with winget, Scoop or Homebrew, it shows the update command instead. To turn checking off, untick “Check for updates” in the menu. The Microsoft Store version does not go online itself: the Store updates it.

**Install updates automatically** is a separate menu option, off by default, available only when checking is on. When it is on, a new version installs by itself:

- on Windows and a Mac, after a minute without keyboard or mouse input;
- on Linux, at once.

It adds no network requests. Versions from winget, Scoop, Microsoft Store and Homebrew are updated by their source.

## Password fields

On Windows FastRevers skips classic password boxes. It cannot detect password fields in browsers, but a word is only fixed after Space, and passwords rarely contain spaces. On a Mac the system itself hides keystrokes in password fields from other apps.

On Linux password fields are not recognised in any app. The service sees the keys there too, but a word is only fixed after Space, passwords rarely contain spaces, and keys are never stored. Under Wayland in GNOME and KDE FastRevers also cannot know the app in front. There you can turn auto-switching off in the menu while typing passwords, or fix words by hand only.

## Third-party services

- **GitHub**: downloads of the app and its updates, and Issues, under [GitHub's privacy statement](https://docs.github.com/site-policy/privacy-policies/github-general-privacy-statement).
- **lava.top**: voluntary donations from “[Support the project…](https://app.lava.top/4179967925)”. The payment is accepted by the lava.top platform (LAVALANE LTD, Cyprus); payer data is processed by it and its payment providers under their own terms: <https://lava.top/docs/terms>.
- **Extension stores**: Chrome Web Store (Google), Microsoft Edge Add-ons (Microsoft), Firefox Add-ons (Mozilla) and Opera add-ons (Opera). They install and update the extension and handle data under their own policies. In their dashboards the author sees only totals: installs and users and their breakdown (for example by country, language or version), plus reviews that users publish themselves; nothing about individual users.

## Website fastrevers.com

- The website is served by Cloudflare, Inc. (USA) through its network. Cloudflare receives your IP address and browser data when you open a page. See the Cloudflare Privacy Policy: <https://www.cloudflare.com/privacypolicy/>.
- The app's files are downloaded from github.com and received by GitHub under its own policy (see “Third-party services”).
- The website has no statistics script, no third-party scripts and sets no cookies. The author sees only totals: visits and countries in Cloudflare, downloads per file on GitHub; nothing about individual visitors.

## Browser extension

The FastRevers extension for Chrome, Edge, Opera, Yandex Browser, Brave and Firefox works only inside the browser and judges words exactly like the app. This section applies to the extension in each of these browsers, Microsoft Edge included.

**What the extension processes**, only on the open page and only in its memory:

- **The keys of the current word** in input fields: which key was pressed, with Shift or CapsLock, and which character it produced, at most 100 keys of the word. The last word is kept until you start the next one, so that you can fix it or undo a fix. The word is forgotten on Enter, Tab, arrows, Esc and other keys that type no character, a mouse click, moving to another field, tab or window, and shortcuts with Ctrl, Alt, Win or Cmd; closing the page frees the memory. Keys are ignored in password, e-mail and number fields and in web terminals built on xterm.js. If a site shows a password as plain text, that field counts as an ordinary one.
- **The text before the caret** in the field you are typing in, as many characters as the current word has: on each key press and before a replacement the extension checks that it matches the typed word, so that it never damages other text.
- **Selected text**, when you convert it with `Shift+Pause` or the right-click menu, or with `Pause` or a double Shift when there is no current word. The extension reads it straight from the field; the clipboard is not used.
- **The site name** of the page or of a frame embedded in it (for example `example.com`), to check it against `@site` lines in the exceptions and to show the page's name in the extension's popup. It is stored only if you turn fixing off on that site.

**What is stored.** In the extension's storage in this browser on this computer (`storage.local`):

- settings: auto-switching and double Shift;
- the exceptions text: words whose fix you undid (as they were typed), lines you added yourself, and sites where you turned fixing off. It may contain names and other words you typed.

Browser sync (`storage.sync`) is not used, so the exceptions do not go to the browser's cloud. The extension does not read history, bookmarks, cookies or page content outside input fields.

**Permissions:**

- **access to pages on all sites**, to fix words in fields on any site; browsers and stores call it “read and change your data on all websites”. The extension changes only the word being fixed, in the field you are typing in;
- **`storage`**, to keep the settings and exceptions;
- **`contextMenus`**, for the “Fix the layout of the selection” item in the right-click menu.

**What the extension does not have:** no network code, telemetry, analytics, ads, accounts or remotely loaded code. It sends nothing to its author or anyone else. Websites open only from the links in its popup and exceptions page: “Privacy” (this page), “[Support the project](https://app.lava.top/4179967925)” and fastrevers.com. The extension is installed and updated by the browser's store under its own terms (Chrome Web Store, Microsoft Edge Add-ons, Firefox Add-ons and others). The extension's handling of user data complies with the Chrome Web Store User Data Policy, including the Limited Use requirements.

**What the site sees.** The extension inserts the fixed word into the field as ordinary input. The site sees it like any text you type and handles or sends it under its own rules. The Space or Pause press that triggers a fix is not passed to the site.

**Removal.** Remove the extension on the browser's extensions page (`chrome://extensions`, `edge://extensions`, `about:addons` in Firefox). The browser deletes its settings and exceptions with it.

## Children

Neither the app nor the browser extension collects data about anyone, children included.

## Removing the app and its data

Step by step in the README, section [Uninstall](README.md#uninstall), for Windows and macOS. Remove the installed version in Settings → Apps → FastRevers → Uninstall. This removes the app, its shortcut, its Apps entry and start at login if it pointed to that folder. Settings and exceptions are deleted only if you tick “Also delete settings and exceptions”; otherwise they stay in `%LOCALAPPDATA%\Programs\FastRevers`. A silent uninstall (`--quiet`) always keeps them. Windows does not allow deleting a running program, so it is moved to the temporary folder as `FastRevers-uninstall.exe`; Windows cleans that folder by itself, and the next uninstall deletes the file. The Microsoft Store version is removed in Settings → Apps together with all its data. On Linux, `sudo sh /opt/fastrevers/uninstall.sh`. It removes the app, the service, the autostart entry, the update log and cache. Your settings and exceptions in `~/.config/fastrevers` stay; delete that folder yourself if you do not need them. For the browser extension, see [Browser extension](#browser-extension).

## Changes

The version date is at the top; every change is visible in this file's history on GitHub.
