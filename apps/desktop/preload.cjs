const { contextBridge, ipcRenderer } = require('electron')
contextBridge.exposeInMainWorld('quant', {
  offline: process.argv.includes('--qpl-offline'),
  study: (options) => ipcRenderer.invoke('study', options),
  cancel: () => ipcRenderer.send('cancel'),
})
