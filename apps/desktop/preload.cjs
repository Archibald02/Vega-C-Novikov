const { contextBridge, ipcRenderer } = require('electron')
contextBridge.exposeInMainWorld('quant', {
  offline: process.argv.includes('--qpl-offline'),
  daily: symbol => ipcRenderer.invoke('daily', symbol),
  catalog: () => ipcRenderer.invoke('catalog'),
  quotes: (symbols) => ipcRenderer.invoke('quotes', symbols),
  stopQuotes: () => ipcRenderer.send('stop-quotes'),
  basket: (options) => ipcRenderer.invoke('basket', options),
  pdf: () => ipcRenderer.invoke('pdf'),
  study: (options) => ipcRenderer.invoke('study', options),
  cancel: () => ipcRenderer.send('cancel'),
})
