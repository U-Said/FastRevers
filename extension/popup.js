/* FastRevers for browsers — the toolbar popup. */
const api = globalThis.browser ?? globalThis.chrome;
const $ = id => document.getElementById(id);
const t = (key, ...args) => api.i18n.getMessage(key, args);

document.documentElement.lang = api.i18n.getUILanguage().toLowerCase().startsWith('ru') ? 'ru' : 'en';
for (const el of document.querySelectorAll('[data-i18n]')) el.textContent = t(el.dataset.i18n);
document.getElementById('privacy').href = api.i18n.getMessage('privacyUrl');
$('ver').textContent = api.runtime.getManifest().version;
$('openOptions').addEventListener('click', e => {
  e.preventDefault();
  api.runtime.openOptionsPage();
  window.close();
});

// Lines of the exceptions text without "@site" lines that cover this host (the site itself or a parent domain).
const covers = (site, host) => host === site || host.endsWith('.' + site);
function withoutSite(text, host) {
  return text.split('\n').filter(line => {
    const l = line.trim().toLowerCase();
    return !(l.startsWith('@') && covers(l.slice(1), host));
  }).join('\n');
}

(async () => {
  const s = await api.storage.local.get({ auto: true, doubleShift: true, exceptions: '' });
  for (const id of ['auto', 'doubleShift']) {
    $(id).checked = s[id] !== false;
    $(id).addEventListener('change', () => api.storage.local.set({ [id]: $(id).checked }));
  }

  // Ask the page which site it is: the popup itself needs no access to the tab's address.
  let reply;
  try {
    const [tab] = await api.tabs.query({ active: true, currentWindow: true });
    reply = await api.tabs.sendMessage(tab.id, { type: 'host' }, { frameId: 0 });
  } catch {
    reply = undefined;
  }
  if (!reply) {
    $('noPage').hidden = false;
    return;
  }
  const host = reply.host;
  if (!host) return;
  $('siteText').textContent = t('optSiteOff', host);
  $('site').checked = [...FRCore.parseExceptions(s.exceptions).sites].some(site => covers(site, host));
  $('siteRow').hidden = false;
  $('site').addEventListener('change', async () => {
    const { exceptions } = await api.storage.local.get({ exceptions: '' });
    let text = withoutSite(exceptions, host);
    if ($('site').checked) text = (text && !text.endsWith('\n') ? text + '\n' : text) + '@' + host + '\n';
    await api.storage.local.set({ exceptions: text });
  });
})();
