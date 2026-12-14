const { contextBridge, ipcRenderer } = require('electron')
contextBridge.exposeInMainWorld('quant', {
  offline: process.argv.includes('--qpl-offline'),
  quotes: (symbols) => ipcRenderer.invoke('quotes', symbols),
  stopQuotes: () => ipcRenderer.send('stop-quotes'),
  study: (options) => ipcRenderer.invoke('study', options),
  cancel: () => ipcRenderer.send('cancel'),
})
