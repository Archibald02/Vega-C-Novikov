// Fixture injection stays outside the portable bundle.
const { app } = require('electron')
const https = require('node:https')
const assert = require('node:assert/strict')
const { Readable } = require('node:stream')
const { EventEmitter } = require('node:events')
let calls = 0
https.get = (url, options, callback) => {
  assert.equal(new URL(url).origin, 'https://iss.moex.com')
  const catalog = new URL(url).searchParams.get('iss.only') === 'securities'
  if (!catalog) assert.equal(new URL(url).searchParams.get('securities'), 'GAZP,LKOH,YDEX,SBER')
  assert(options.ca.length > 1)
  assert.notEqual(options.rejectUnauthorized, false)
  calls++
  const doc = catalog ? {
    securities: { columns:['SECID','SHORTNAME','LOTSIZE','STATUS'], data:[['SBER','Сбербанк',10,'A']] }
  } : {
    marketdata: {
      columns: ['SECID', 'LAST', 'BID', 'OFFER', 'LASTTOPREVPRICE', 'SYSTIME'],
      data: [['SBER', 276.97, null, null, -0.37, '2025-01-13 07:15:09']],
    },
  }
  const res = Readable.from([Buffer.from(JSON.stringify(doc))])
  res.statusCode = 200
  setImmediate(() => callback(res))
  return new EventEmitter()
}
setTimeout(() => app.exit(3), 30000)
app.once('browser-window-created', (_, win) => {
  win.webContents.once('did-finish-load', async () => {
    const run = (src) => win.webContents.executeJavaScript(src)
    const click = (text) =>
      run(
        '[...document.querySelectorAll("button")].find(b=>b.textContent===' +
          JSON.stringify(text) +
          ').click()',
      )
    const wait = async (text) => {
      for (let i = 0; i < 100; i++) {
        if ((await run('document.body.innerText')).includes(text)) return
        await new Promise((resolve) => setTimeout(resolve, 50))
      }
      throw Error('Missing ' + text)
    }
    try {
      await wait('Попробовать на примере')
      assert.equal(calls, 0)
      await click('Рынок')
      await wait('Запросить котировки')
      await click('Каталог акций')
      await wait('Сбербанк')
      await run('document.querySelector(".catalog input").click()')
      await wait('выбрано 3 из 20')
      await run('document.querySelector(".catalog input").click()')
      await wait('выбрано 4 из 20')
      await click('Запросить котировки')
      await wait('276,97')
      await wait('Нет подтверждённых цен')
      await click('SBER')
      await wait('SBER / Пересечение SMA')
      assert.equal(calls, 2)
      console.log('Market fixture smoke passed')
      app.exit(0)
    } catch (err) {
      console.error(err)
      app.exit(1)
    }
  })
})
require('./main.cjs')
