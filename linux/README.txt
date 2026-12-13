FastRevers for Linux
====================

FastRevers fixes words typed in the wrong keyboard layout: "ghbdtn" becomes "привет", "руддщ" becomes "hello".
Languages: English paired with Russian, Ukrainian or Hebrew.
Works on X11 and Wayland: GNOME, KDE Plasma, Cinnamon, Xfce, MATE, LXQt, Budgie, Sway, Hyprland, i3 and others.

Install
  tar -xzf FastRevers-Linux-x64.tar.gz
  sh FastRevers-Linux-x64/install.sh
The installer asks for the administrator password: it installs the system service fastreversd
(systemd, OpenRC or runit) that starts with the computer, and the FastRevers icon that starts at login.

Use
  - Type: a word in the wrong layout is fixed after Space.
  - Double Shift or Pause: fix the last word by hand (again: back). Undoing a fix teaches FastRevers that word.
  - The icon menu: auto-switching on/off, double Shift, exceptions, updates, privacy,
    support the project: https://app.lava.top/4179967925
  - Exceptions: ~/.config/fastrevers/exceptions.txt (one word per line; @program turns FastRevers off there).
  - fastrevers --probe shows what FastRevers found in your session.

How it works and what it keeps
  The service reads the keyboards (/dev/input) and types through its own virtual keyboard (/dev/uinput):
  this is the only way that works the same under X11 and Wayland. It keeps in memory only the keys of the
  word being typed (at most 100) and writes nothing of what you type anywhere. Nothing you type is sent.
  The session helper switches the layout through your desktop and keeps the settings in ~/.config/fastrevers.
  Update check (only if you allow it): every 12 hours the version number is read from fastrevers.com;
  the update is downloaded from github.com/U-Said/FastRevers and installed only if its SHA-256 matches.
  Privacy: https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md

Limits
  - Password fields are not recognised on Linux. In terminals FastRevers is off, and @program lines work,
    on X11, Sway and Hyprland; on GNOME and KDE under Wayland the program in front cannot be known, so there
    turn auto-switching off in the menu while typing passwords, or fix words by hand only.
  - On desktops whose layout cannot be read (not GNOME, KDE, Sway, Hyprland or X11) only the manual fix works.
  - Fixing selected text is not available on Linux.

Remove
  sudo sh /opt/fastrevers/uninstall.sh

-------------------------------------------------------------------------------

FastRevers для Linux
====================

FastRevers исправляет слова, набранные не в той раскладке: «ghbdtn» станет «привет», «руддщ» — «hello».
Языки: английский в паре с русским, украинским или ивритом.
Работает в X11 и Wayland: GNOME, KDE Plasma, Cinnamon, Xfce, MATE, LXQt, Budgie, Sway, Hyprland, i3 и других.

Установка
  tar -xzf FastRevers-Linux-x64.tar.gz
  sh FastRevers-Linux-x64/install.sh
Установщик спросит пароль администратора: он ставит системную службу fastreversd (systemd, OpenRC или runit),
которая запускается вместе с компьютером, и значок FastRevers, который запускается при входе.

Как пользоваться
  - Печатайте: слово в неверной раскладке исправится после пробела.
  - Двойной Shift или Pause: исправить последнее слово вручную (ещё раз — вернуть). Отменённое исправление
    FastRevers запоминает.
  - Меню значка: автопереключение, двойной Shift, исключения, обновления, конфиденциальность,
    поддержать проект: https://app.lava.top/4179967925
  - Исключения: ~/.config/fastrevers/exceptions.txt (одно слово в строке; @программа отключает FastRevers в ней).
  - fastrevers --probe покажет, что FastRevers нашёл в вашей сессии.

Как устроено и что хранит
  Служба читает клавиатуры (/dev/input) и печатает через свою виртуальную клавиатуру (/dev/uinput): только так
  одинаково работает и в X11, и в Wayland. В памяти — только клавиши набираемого слова (не больше 100); ничего
  из набранного никуда не записывается. Набранный текст никуда не отправляется.
  Помощник в сессии переключает раскладку средствами рабочего стола и хранит настройки в ~/.config/fastrevers.
  Проверка обновлений (только если вы разрешили): раз в 12 часов номер версии читается с fastrevers.com;
  обновление скачивается с github.com/U-Said/FastRevers и ставится, только если совпал SHA-256.
  Конфиденциальность: https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md

Ограничения
  - Поля паролей в Linux не распознаются. В терминалах FastRevers выключен, и строки @программа работают —
    в X11, Sway и Hyprland; в GNOME и KDE под Wayland узнать программу на переднем плане нельзя, поэтому там
    на время ввода паролей выключите автопереключение в меню или исправляйте слова только вручную.
  - Где раскладку прочитать нельзя (не GNOME, KDE, Sway, Hyprland и не X11), работает только ручное исправление.
  - Исправление выделенного текста в Linux недоступно.

Удаление
  sudo sh /opt/fastrevers/uninstall.sh
