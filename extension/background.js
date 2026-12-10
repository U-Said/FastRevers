/* FastRevers for browsers — background: the context menu item and the default exceptions file. */
const api = globalThis.browser ?? globalThis.chrome;
const MENU_ID = 'fastrevers-convert';

function setupMenu() {
  Promise.resolve(api.contextMenus.removeAll())
    .then(() => api.contextMenus.create({ id: MENU_ID, title: api.i18n.getMessage('menuConvert'), contexts: ['editable'] }))
    .catch(() => {});
}

api.runtime.onInstalled.addListener(async () => {
  setupMenu();
  const { exceptions } = await api.storage.local.get('exceptions');
  if (exceptions === undefined) {
    const head = ['excHeader1', 'excHeader2'].map(k => api.i18n.getMessage(k)).join('\n');
    await api.storage.local.set({ exceptions: head + '\n' });
  }
});
api.runtime.onStartup.addListener(setupMenu);

api.contextMenus.onClicked.addListener((info, tab) => {
  if (info.menuItemId !== MENU_ID || !tab || tab.id == null) return;
  Promise.resolve(api.tabs.sendMessage(tab.id, { type: 'convertSelection' }, { frameId: info.frameId || 0 }))
    .catch(() => {});
});
