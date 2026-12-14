const { app, BrowserWindow, ipcMain, session } = require('electron')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { demo, history, calculate, validate } = require('./engine.cjs')
const index = pathToFileURL(path.join(__dirname, 'dist/index.html')).href
const exe = 'quant_worker' + (process.platform === 'win32' ? '.exe' : '')
const binary = app.isPackaged
  ? path.join(process.resourcesPath, exe)
  : path.resolve(__dirname, '../../build-desktop', process.platform === 'win32' ? 'Release' : '', exe)
let win,
  active,
  lastRequest = 0
const offline = process.argv.includes('--offline')
function trusted(e) {
  return (
    win &&
    !win.isDestroyed() &&
    e.senderFrame === win.webContents.mainFrame &&
    e.senderFrame.url === index
  )
}
function cancel() {
  active?.abort()
}
ipcMain.on('cancel', (e) => {
  if (trusted(e)) cancel()
})
ipcMain.handle('study', async (e, o) => {
  if (!trusted(e)) return { error: 'input' }
  if (active) return { error: 'busy' }
  const controller = (active = new AbortController())
  const timer = setTimeout(() => controller.abort(), 20000)
  try {
    validate(o)
    if (offline && o.symbol !== 'DEMO') return { error: 'offline' }
    if (o.symbol !== 'DEMO') {
      if (Date.now() - lastRequest < 5000) return { error: 'limit' }
      lastRequest = Date.now()
    }
    const bars = o.symbol === 'DEMO' ? demo : await history(o.symbol, controller.signal)
    return await calculate(binary, bars, o, controller.signal)
  } catch (err) {
    if (controller.signal.aborted) return { error: 'cancel' }
    if (/CERT|TLS|SSL|ISSUER/.test(err.code || '')) return { error: 'tls' }
    if (err.code === 'ENOENT') return { error: 'worker' }
    return {
      error: ['worker', 'short', 'input', 'http', 'limit', 'format', 'tls'].includes(err.message)
        ? err.message
        : 'network',
    }
  } finally {
    clearTimeout(timer)
    active = null
  }
})
app.whenReady().then(() => {
  session.defaultSession.setPermissionRequestHandler((_, __, cb) => cb(false))
  session.defaultSession.webRequest.onBeforeRequest(
    { urls: ['http://*/*', 'https://*/*', 'ws://*/*', 'wss://*/*'] },
    (_, cb) => cb({ cancel: true }),
  )
  win = new BrowserWindow({
    width: 1320,
    height: 860,
    minWidth: 920,
    minHeight: 620,
    backgroundColor: '#10141e',
    webPreferences: {
      preload: path.join(__dirname, 'preload.cjs'),
      sandbox: true,
      contextIsolation: true,
      nodeIntegration: false,
      additionalArguments: offline ? ['--qpl-offline'] : [],
    },
  })
  win.removeMenu()
  win.webContents.setWindowOpenHandler(() => ({ action: 'deny' }))
  win.webContents.on('will-navigate', (event) => event.preventDefault())
  win.webContents.on('render-process-gone', cancel)
  win.on('closed', cancel)
  win.loadURL(index)
})
app.on('window-all-closed', () => app.quit())
app.on('before-quit', cancel)
