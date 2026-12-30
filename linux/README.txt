FastRevers for Linux
====================

FastRevers fixes words typed in the wrong keyboard layout: "ghbdtn" becomes "привет", "руддщ" becomes "hello".
Languages: English paired with Russian, Ukrainian or Hebrew.
Works on X11 and Wayland: GNOME, KDE Plasma, Cinnamon, Xfce, MATE, LXQt, Budgie, Sway, Hyprland, i3 and others.

Install
  tar -xzf FastRevers-Linux-x64.tar.gz
  sh FastRevers-Linux-x64/install.sh
The installer asks for the administrator password: it installs the system service fastreversd
with administrator rights (root) (systemd, OpenRC or runit) that starts with the computer, and the FastRevers icon that starts at login.

Use
  - Type: a word in the wrong layout is fixed after Space.
  - Double Shift or Pause: fix the last word by hand (again: back). Undoing a fix teaches FastRevers that word.
  - The icon menu: Settings (the window with everything), auto-switching on/off, double Shift, Backspace undoes a fix, fixing TWo CApitals,
    exceptions, updates, privacy,
    support the project: https://app.lava.top/4179967925
  - Exceptions: ~/.config/fastrevers/exceptions.txt (one word per line; @program turns FastRevers off there).
  - fastrevers --probe shows what FastRevers found in your session.

How it works and what it keeps
  The service reads the keyboards (/dev/input) and types through its own virtual keyboard (/dev/uinput):
  this is the only way that works the same under X11 and Wayland. It keeps in memory only the keys of the
  word being typed (at most 100) and writes none of them to disk; only words whose fix you undo are saved,
  in ~/.config/fastrevers/exceptions.txt. Nothing you type is sent.
  The session helper switches the layout through your desktop and keeps the settings in ~/.config/fastrevers.
  Update check (only if you allow it): every 12 hours the version number is read from fastrevers.com;
  the update is downloaded from github.com/U-Said/FastRevers and installed only if its SHA-256 matches.
  Install updates automatically (off by default) installs a new version by itself.
  Privacy: https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md

Limits
  - Password fields are not recognised on Linux. The service sees the keys in password fields too, but keeps
    nothing. In terminals FastRevers is off, and @program lines work,
    on X11, Sway and Hyprland; on GNOME and KDE under Wayland the program in front cannot be known, so there
    turn auto-switching off in the menu while typing passwords, or fix words by hand only.
  - On desktops whose layout cannot be read (not GNOME, KDE, Sway, Hyprland or X11) only the manual fix works.
  - Fixing selected text is not available on Linux.
  - Typing through RustDesk on X11: choose the keyboard mode Map in RustDesk. In its other modes RustDesk itself
    switches the layout while you type, and words cannot be fixed reliably.

Remove
  sudo sh /opt/fastrevers/uninstall.sh
Your settings in ~/.config/fastrevers stay; delete the folder if you do not need them.

-------------------------------------------------------------------------------

FastRevers для Linux
====================

FastRevers исправляет слова, набранные не в той раскладке: «ghbdtn» станет «привет», «руддщ» — «hello».
Языки: английский в паре с русским, украинским или ивритом.
Работает в X11 и Wayland: GNOME, KDE Plasma, Cinnamon, Xfce, MATE, LXQt, Budgie, Sway, Hyprland, i3 и других.

Установка
  tar -xzf FastRevers-Linux-x64.tar.gz
  sh FastRevers-Linux-x64/install.sh
Установщик спросит пароль администратора: он ставит системную службу fastreversd с правами администратора (root)
(systemd, OpenRC или runit),
которая запускается вместе с компьютером, и значок FastRevers, который запускается при входе.

Как пользоваться
  - Печатайте: слово в неверной раскладке исправится после пробела.
  - Двойной Shift или Pause: исправить последнее слово вручную (ещё раз — вернуть). Отменённое исправление
    FastRevers запоминает.
  - Меню значка: «Настройки…» (окно, где есть всё), автопереключение, двойной Shift, отмена исправления клавишей Backspace, исправление
    ДВух ЗАглавных, исключения, обновления, конфиденциальность,
    поддержать проект: https://app.lava.top/4179967925
  - Исключения: ~/.config/fastrevers/exceptions.txt (одно слово в строке; @программа отключает FastRevers в ней).
  - fastrevers --probe покажет, что FastRevers нашёл в вашей сессии.

Как устроено и что хранит
  Служба читает клавиатуры (/dev/input) и печатает через свою виртуальную клавиатуру (/dev/uinput): только так
  одинаково работает и в X11, и в Wayland. В памяти — только клавиши набираемого слова (не больше 100), и на
  диск их служба не записывает; сохраняются только слова, исправление которых вы отменили, —
  в ~/.config/fastrevers/exceptions.txt. Набранный текст никуда не отправляется.
  Помощник в сессии переключает раскладку средствами рабочего стола и хранит настройки в ~/.config/fastrevers.
  Проверка обновлений (только если вы разрешили): раз в 12 часов номер версии читается с fastrevers.com;
  обновление скачивается с github.com/U-Said/FastRevers и ставится, только если совпал SHA-256.
  Галочка «Устанавливать обновления автоматически» (по умолчанию снята) ставит новую версию сама.
  Конфиденциальность: https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md

Ограничения
  - Поля паролей в Linux не распознаются. Нажатия в полях паролей служба тоже видит, но ничего не сохраняет.
    В терминалах FastRevers выключен, и строки @программа работают —
    в X11, Sway и Hyprland; в GNOME и KDE под Wayland узнать программу на переднем плане нельзя, поэтому там
    на время ввода паролей выключите автопереключение в меню или исправляйте слова только вручную.
  - Где раскладку прочитать нельзя (не GNOME, KDE, Sway, Hyprland и не X11), работает только ручное исправление.
  - Исправление выделенного текста в Linux недоступно.
  - Ввод через RustDesk в X11: выберите в RustDesk режим клавиатуры Map. В других режимах RustDesk сам
    переключает раскладку, пока вы печатаете, и надёжно исправлять слова нельзя.

Удаление
  sudo sh /opt/fastrevers/uninstall.sh
Настройки в ~/.config/fastrevers остаются; удалите папку, если они не нужны.
