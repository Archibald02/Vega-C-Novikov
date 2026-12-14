const { app, BrowserWindow, ipcMain, session, dialog } = require('electron')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { catalog, basket, quotes, demo, history, calculate, validate } = require('./engine.cjs')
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
let quoteController,
  nextPoll = 0
function errorCode(err) {
  if (/CERT|TLS|SSL|ISSUER/.test(err.code || '')) return 'tls'
  if (err.code === 'ENOTFOUND' || err.code === 'EAI_AGAIN') return 'dns'
  return ['symbols', 'worker', 'short', 'input', 'http', 'limit', 'format', 'tls'].includes(err.message)
    ? err.message
    : 'network'
}
ipcMain.on('stop-quotes', (e) => {
  if (trusted(e)) quoteController?.abort()
})
ipcMain.handle('quotes', (e, symbols) => requestMarket(e, signal => quotes(symbols, signal)))
ipcMain.handle('daily', (e, symbol) => requestMarket(e, signal => {
  if (typeof symbol !== 'string' || !/^[A-Z0-9]{1,12}$/.test(symbol)) throw Error('symbols')
  return history(symbol, signal)
}))
ipcMain.handle('catalog', e => requestMarket(e, catalog, true))
let nextCatalog = 0
async function requestMarket(e, fetchData, isCatalog = false) {
  if (!trusted(e) || offline) return { error: 'offline' }
  if (quoteController) return { error: 'busy' }
  if (Date.now() < (isCatalog ? nextCatalog : nextPoll)) return { error: 'limit' }
  const controller = (quoteController = new AbortController())
  const timer = setTimeout(() => controller.abort(), 12000)
  try {
    const data = fetchData(controller.signal)
    if (isCatalog) nextCatalog = Date.now() + 5000
    else nextPoll = Date.now() + 5000
    return await data
  } catch (err) {
    if (err.message === 'limit') nextCatalog = nextPoll = Date.now() + 60000
    return { error: controller.signal.aborted ? 'timeout' : errorCode(err) }
  } finally {
    clearTimeout(timer)
    quoteController = null
  }
}
function cancel() {
  quoteController?.abort()
  active?.abort()
}
ipcMain.on('cancel', (e) => {
  if (trusted(e)) cancel()
})
let printing = false
ipcMain.handle('pdf', async (e) => {
  if (!trusted(e) || printing) return false
  printing = true
  try {
    const { filePath, canceled } = await dialog.showSaveDialog(win, {
      title: 'Сохранить текущую страницу в PDF',
      defaultPath: 'Quant-report.pdf',
      filters: [{ name: 'PDF', extensions: ['pdf'] }],
    })
    if (canceled || !filePath || !filePath.toLowerCase().endsWith('.pdf')) return false
    const bytes = await win.webContents.printToPDF({ printBackground: true, pageSize: 'A4' })
    await require('node:fs/promises').writeFile(filePath, bytes, { flag: 'wx' })
    return true
  } catch {
    return false
  } finally {
    printing = false
  }
})
ipcMain.handle('study', (e, o) => job(e, o, false))
ipcMain.handle('basket', (e, o) => job(e, o, true))
async function job(e, o, portfolio) {
  if (!trusted(e)) return { error: 'input' }
  if (active) return { error: 'busy' }
  const controller = (active = new AbortController())
  const timer = setTimeout(() => controller.abort(), 20000)
  try {
    if (portfolio) {
      if (!o?.demo) {
        if (offline) return { error: 'offline' }
        if (Date.now() - lastRequest < 5000) return { error: 'limit' }
        lastRequest = Date.now()
      }
      return await basket(binary, o, offline, controller.signal)
    }
    validate(o)
    if (o.symbol === 'LOCAL') {
      if (
        !Array.isArray(o.local) ||
        o.local.length < 80 ||
        o.local.length > 5000 ||
        !o.local.every(
          (b) =>
            Array.isArray(b) && b.length === 8 && b.every(Number.isFinite) && b[1] - b[0] === 86400000,
        )
      )
        return { error: 'input' }
      return await calculate(binary, o.local, o, controller.signal)
    }
    if (offline && o.symbol !== 'DEMO') return { error: 'offline' }
    if (o.symbol !== 'DEMO') {
      if (Date.now() - lastRequest < 5000) return { error: 'limit' }
      lastRequest = Date.now()
    }
    const bars = o.symbol === 'DEMO' ? demo : await history(o.symbol, controller.signal)
    return await calculate(binary, bars, o, controller.signal)
  } catch (err) {
    if (controller.signal.aborted) return { error: 'cancel' }
    if (err.message === 'limit') lastRequest = Date.now() + 55000
    return { error: err.code === 'ENOENT' ? 'worker' : errorCode(err) }
  } finally {
    clearTimeout(timer)
    active = null
  }
}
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
