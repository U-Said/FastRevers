# FastRevers — расширение для браузеров: тексты и ответы для магазинов

Черновик для подачи в магазины расширений; перед подачей тексты и ответы ещё раз сверяются с кодом этой версии. Этот файл в пакеты не входит: `tools/extension/build.mjs` его пропускает.

- **Пакеты** — собирает `node tools/extension/build.mjs`, кладёт в `build/extension/`; в CI это артефакт `FastRevers-extension`. Сборка воспроизводимая: одинаковые исходники дают одинаковый SHA-256.
  - `FastRevers-Extension-<версия>-chrome.zip` — для Chrome Web Store, Microsoft Edge Add-ons и Opera add-ons;
  - `FastRevers-Extension-<версия>-firefox.zip` — для addons.mozilla.org (AMO).
- **Где ставят без отдельной подачи.** Brave ставит из Chrome Web Store. Яндекс Браузер — из каталога Opera или из Chrome Web Store.
- **Safari** в этот выпуск не входит: нужен Xcode, Mac и аккаунт Apple Developer.
- **Версия** — `version` в `extension/manifest.json`, от номера программы не зависит. Новая версия — новый номер; уже поданный пакет не заменять.
- **Политика конфиденциальности:** <https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md#browser-extension> (RU — `#расширение-для-браузеров`). Ссылка работает, когда раздел есть в `main` на GitHub.
- **Поддержка:** support@fastrevers.com · <https://github.com/U-Said/FastRevers/issues>. **Сайт:** <https://fastrevers.com>.
- **Донат** — ссылка <https://app.lava.top/4179967925> в окне расширения и на странице исключений. Убирать и скрывать нельзя. Если магазин потребует убрать — не подавать без решения автора.

Правила текстов:

- имя — FastRevers™ при первом упоминании, автор U-Said;
- без чужих марок и названий других программ;
- без «free» и цен в ключевых словах;
- «sends nothing» — верно, «logs nothing» — нет;
- только то, что умеет эта версия.

## Тексты

### Название (из `_locales`, до 75 символов)

- EN: `FastRevers — wrong keyboard layout fixer`
- RU: `FastRevers — исправление раскладки`

### Краткое описание (из `_locales`, до 132 символов)

- EN: `Fixes words typed in the wrong keyboard layout, Russian ↔ English, as you type. Free and open source; sends nothing anywhere.`
- RU: `Исправляет слова, набранные не в той раскладке (русская ↔ английская), при наборе. Бесплатно, код открыт, ничего не отправляет.`

### Полное описание — EN

```
FastRevers™ fixes words typed in the wrong keyboard layout. Typed "ghbdtn" when you meant "привет", or "руддщ" instead of "hello"? Press Space and FastRevers retypes the word in the right layout.

It is the browser edition of the FastRevers desktop app for Windows and macOS, with the same word detector: Russian and English spelling rules and lists of common words, no dictionaries.

• Automatic fix on Space in text fields, text areas and editable areas of web pages.
• Pause or double Shift fixes the last word by hand. Right after an automatic fix the same key undoes it, and the word is remembered as an exception.
• Shift+Pause or "Fix the layout of the selection" in the right-click menu fixes the selected text, without the clipboard.
• Turn auto-switching, double Shift or a single site off in the popup; edit the exceptions list on its own page.
• Password fields and terminals on web pages are left alone.

Good to know
• An extension cannot switch the system keyboard layout. After a fix, switch it yourself (Win+Space; Control+Space on a Mac). Until you do, FastRevers keeps fixing the next words too.
• Editors that draw text themselves are skipped: FastRevers replaces a word only when it sees exactly that word before the caret.
• Browsers do not let extensions work on their own pages and in extension stores.

Privacy
FastRevers has no network code and sends nothing anywhere. The keys of the current word stay in the page's memory; settings and exceptions stay in this browser on this computer. Privacy policy: https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md#browser-extension

Free and open source (MIT): https://github.com/U-Said/FastRevers
Website: https://fastrevers.com
Support the project: https://app.lava.top/4179967925
```

### Полное описание — RU

```
FastRevers™ исправляет слова, набранные не в той раскладке. Набрали «ghbdtn» вместо «привет» или «руддщ» вместо «hello»? Нажмите пробел — FastRevers перепечатает слово в нужной раскладке.

Это версия программы FastRevers для Windows и macOS, работающая в браузере, с тем же распознаванием слов: правила русского и английского языков и списки частых слов, без словарей.

• Автоисправление по пробелу в полях ввода, многострочных полях и редактируемых областях страниц.
• Pause или двойной Shift исправляют последнее слово вручную. Сразу после автоисправления та же клавиша отменяет его, а слово запоминается в исключениях.
• Shift+Pause или пункт «Исправить раскладку выделенного» в меню правой кнопки исправляют выделенный текст, без буфера обмена.
• В окне расширения можно выключить автопереключение, двойной Shift или отдельный сайт; список исключений редактируется на своей странице.
• Поля паролей и терминалы на сайтах расширение не трогает.

Важно знать
• Раскладку системы расширение переключить не может. После исправления переключите её сами (Win+Пробел; на Mac — Control+Пробел). Пока вы этого не сделали, FastRevers исправляет и следующие слова.
• В редакторах, которые рисуют текст сами, автоисправление не срабатывает: FastRevers заменяет слово, только если точно видит его перед курсором.
• На служебные страницы браузера и в магазины расширений браузеры расширения не пускают.

Конфиденциальность
Сетевого кода в FastRevers нет, он ничего никуда не отправляет. Нажатия текущего слова остаются в памяти страницы, настройки и исключения — в этом браузере на этом компьютере. Политика конфиденциальности: https://github.com/U-Said/FastRevers/blob/main/PRIVACY.md#расширение-для-браузеров

Бесплатно, с открытым кодом (MIT): https://github.com/U-Said/FastRevers
Сайт: https://fastrevers.com
Поддержать проект: https://app.lava.top/4179967925
```

### Картинки

- Значок 128×128: `extension/icons/fr-128.png`.
- Снимки экрана 1280×800: `node tools/extension/build.mjs && node tools/extension/shots.mjs` → `build/extension/screenshots/<ru|en>-1..3.png` (исправление при наборе, окно расширения, страница исключений). Всё на снимках — настоящее расширение: слова набираются клавишами и исправляются им самим.
- Промо-плитка Chrome 440×280 — по желанию.

## Chrome Web Store

Аккаунт разработчика — разовый взнос $5. Регистрируется и платит автор.

- **Категория:** Productivity → Tools. **Языки:** English, Russian.
- **Single purpose:** `Fixes words typed in the wrong keyboard layout (Russian/English) in text fields on web pages, automatically on Space or by a key press.`
- **Обоснования разрешений:**
  - `storage`: `Keeps the user's settings (auto-switching, double Shift) and the exceptions list (words and sites not to fix) locally in chrome.storage.local.`
  - `contextMenus`: `Adds one item, "Fix the layout of the selection", to the right-click menu of editable fields.`
  - **Host permissions**, content script on `<all_urls>`: `The content script watches the keys typed into text fields on any site the user types in, to detect a word typed in the wrong layout and replace it in that field. It reads only the current word, the text right before the caret and the selection the user asks to convert; nothing is stored except the exceptions the user creates, and nothing leaves the device.`
- **Remote code:** `No, I am not using remote code.` Весь код в пакете; `eval`, загрузки и сетевых запросов нет.
- **Data usage:**
  - Ни одна категория не отмечена: расширение ничего не собирает и не передаёт. Нажатия и текст полей обрабатываются только на устройстве и не покидают его.
  - Отметить все три заверения: не продаём данные; не используем их для целей, не связанных с назначением; не используем для кредитных решений.
  - Перед подачей сверить ответы с текущими формулировками формы: данные обрабатываются только на устройстве и никуда не передаются.
- **Privacy policy URL:** см. выше.

## Microsoft Edge Add-ons (Partner Center)

Бесплатно. Вход в Partner Center тот же, что для Microsoft Store; программу «Microsoft Edge» в нём, возможно, придётся включить отдельно.

- **Пакет** — `…-chrome.zip`.
- **Категория:** Productivity.
- **Privacy policy URL** — тот же. Ответ «доступ к личной информации»: «нет, данные не покидают устройство».
- **Тексты** — из раздела «Тексты».
- **Notes for certification** — как для AMO (ниже).

## Opera add-ons

Бесплатно, аккаунт на addons.opera.com.

- **Пакет** — `…-chrome.zip`.
- **Категория:** Productivity.
- **Проверка** — вручную, бывает долгой.
- **Тексты** — те же.
- **Яндекс Браузер** ставит расширения из этого каталога.

## Firefox Add-ons (AMO)

Бесплатно, аккаунт Mozilla.

- **Пакет:** `…-firefox.zip`.
  - ID `fastrevers@fastrevers.com`, Firefox 140+.
  - `data_collection_permissions: none` — Firefox сам покажет «не собирает данные».
- **Категория:** Language Support. **Лицензия:** MIT. **Homepage:** <https://fastrevers.com>. **Support email:** support@fastrevers.com.
- **Summary** (до 250 символов) — краткое описание выше.
- **Contributions URL.** AMO принимает только ссылки из своего списка сервисов (PayPal, Patreon, Ko-fi, Liberapay, GitHub Sponsors и др.); lava.top в нём, насколько известно, нет — проверить при подаче. Поле оставить пустым: ссылка на донат есть в самом расширении и в описании. Если AMO потребует убрать её и оттуда — не подавать без решения автора.
- **Исходный код.**
  - Сжатого и минифицированного кода нет.
  - `core-data.js` создаётся при сборке из `core/ls_core.c` и остаётся читаемым.
  - Если AMO попросит исходники — архив репозитория на теге и инструкция `node tools/extension/build.mjs` (Node.js 22+, без пакетов).
- **Notes to reviewer:**

```
How to test: open any page with a text field (for example https://www.mozilla.org/ search box), type "ghbdtn" and press Space: the word becomes "привет". Type "hello": it stays. Press Pause right after a fix to undo it (the word is then added to the exceptions). The popup turns features off; "Exceptions…" opens the list.
The extension has no network code. core-data.js is generated from core/ls_core.c of https://github.com/U-Said/FastRevers by tools/extension/build.mjs (Node.js 22+, no npm packages); the build is reproducible.
```

## Проверка перед подачей

1. Пройти проверки.
   - `node tools/extension/test-core.mjs build\Release\coretest.exe`: 0 расхождений с ядром на C.
   - `node tools/extension/e2e.mjs`: всё «ok» в Chrome и Firefox. Пропуски в Firefox ожидаемы: WebDriver BiDi не передаёт кириллические клавиши, а меню тест вызвать не может.
2. Сверить пакеты.
   - SHA-256 пакетов совпадает с артефактом CI того же коммита.
   - В `manifest.json` пакета — нужная версия.
3. PRIVACY.md с разделом о расширении уже есть в `main` на GitHub.
