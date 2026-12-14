const { app } = require('electron')
const assert = require('node:assert/strict')
const fs = require('node:fs')
const timeout = setTimeout(() => app.exit(3), 30000)
app.once('browser-window-created', (_, win) => {
  win.webContents.once('did-finish-load', async () => {
    const evaluate = (script) => win.webContents.executeJavaScript(script)
    const wait = async (text) => {
      for (let i = 0; i < 100; i++) {
        if ((await evaluate('document.body.innerText')).includes(text)) return
        await new Promise((resolve) => setTimeout(resolve, 60))
      }
      throw Error('Missing ' + text)
    }
    const click = (label) =>
      evaluate(
        '[...document.querySelectorAll("button")].find(b=>b.textContent.includes(' +
          JSON.stringify(label) +
          ')).click()',
      )
    try {
      await wait('Попробовать на примере')
      assert(await evaluate('window.quant.offline && typeof require==="undefined"'))
      await click('Попробовать на примере')
      await wait('Проверено свечей — 91')
      assert.equal(await evaluate('document.querySelectorAll("polyline").length'), 2)
      assert((await evaluate('document.body.innerText')).includes('9,89'))
      if (process.env.QPL_SCREENSHOT)
        fs.writeFileSync(process.env.QPL_SCREENSHOT, (await win.webContents.capturePage()).toPNG())
      await click('Просадка')
      await wait('Просадка, %')
      await click('Разобрать сделки')
      await wait('772')
      await click('Аналитика')
      await wait('KPSS')
      await click('Устойчивость')
      await wait('Блочный Bootstrap')
      await click('Рынок')
      await wait('Автономный запуск')
      assert.equal(await evaluate("window.quant.quotes(['SBER']).then(r=>r.error)"), 'offline')
      await click('Начало')
      await wait('Попробовать на примере')
      await click('Попробовать на примере')
      await wait('Повторная проверка')
      await click('Прогноз')
      await wait('Монте-Карло')
      await click('Портфель')
      await wait('Рассчитать портфель')
      await click('Рассчитать портфель')
      await wait('Виртуальный счёт')
      assert.equal(
        await evaluate('document.querySelectorAll("article table:first-of-type tbody tr").length>=3'),
        true,
      )
      await click('Пошаговая проверка')
      await wait('Остановить на этой свече')
      await click('Следующая свеча')
      await wait('2 из 96')
      await click('Остановить на этой свече')
      await wait('плановая остановка')
      await click('Обучение')
      await wait('Три практических задания')
      console.log('Desktop offline smoke passed')
      clearTimeout(timeout)
      app.exit(0)
    } catch (e) {
      console.error(e)
      app.exit(1)
    }
  })
})
require('./main.cjs')
