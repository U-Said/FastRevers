/* FastRevers for browsers — the exceptions page: the same format as exceptions.txt of the program. */
const api = globalThis.browser ?? globalThis.chrome;
const $ = id => document.getElementById(id);

document.documentElement.lang = api.i18n.getUILanguage().toLowerCase().startsWith('ru') ? 'ru' : 'en';
for (const el of document.querySelectorAll('[data-i18n]')) el.textContent = api.i18n.getMessage(el.dataset.i18n);
document.getElementById('privacy').href = api.i18n.getMessage('privacyUrl');
document.title = api.i18n.getMessage('optionsTitle');

const box = $('exceptions');
let saved = '';

async function load() {
  const { exceptions } = await api.storage.local.get({ exceptions: '' });
  saved = exceptions;
  box.value = exceptions;
}

$('save').addEventListener('click', async () => {
  let text = box.value.replace(/\r\n?/g, '\n');
  if (text && !text.endsWith('\n')) text += '\n';
  await api.storage.local.set({ exceptions: text });
  saved = text;
  $('status').textContent = api.i18n.getMessage('optionsSaved');
  setTimeout(() => { $('status').textContent = ''; }, 2000);
});

// A word learned in another tab while this page is open: show it unless there are unsaved edits here.
api.storage.onChanged.addListener((changes, area) => {
  if (area === 'local' && changes.exceptions && box.value === saved) load();
});

load();
