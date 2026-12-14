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
      await click('Следующая сделка')
      await wait('Покупка 772 шт.')
      assert.equal(await evaluate('document.querySelectorAll(".legend strong").length'), 3)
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
      assert.equal(await evaluate('window.quant.catalog().then(r=>r.error)'), 'offline')
      await click('Счёт')
      await wait('Один снимок')
      await click('Один снимок')
      await wait('Набираем наблюдения 1/20')
      await click('Продолжить счёт')
      await wait('Идёт опрос')
      await click('Начало')
      await wait('Попробовать на примере')
      await click('Счёт')
      await wait('Пауза при выходе из раздела')
      await click('Аварийный стоп')
      await wait('Счёт остановлен')
      await click('Новый счёт')
      await click('Сбросить счёт')
      await wait('принято снимков 0')
      assert.equal(await evaluate("window.quant.daily('SBER').then(r=>r.error)"), 'offline')
      await evaluate(`(() => {
        const mode=document.querySelector('article select')
        mode.value='1'
        mode.dispatchEvent(new Event('change',{bubbles:true}))
      })()`)
      await wait('Одна свеча')
      await click('Одна свеча')
      await wait('принято свечей 1')
      await click('Проект')
      await wait('Открыть настройки')
      const bars = require('./engine.cjs').demo
      const project = {format:'QuantPriceLive', schema:1, selected:'SBER',
        series:{SBER:bars,GAZP:bars.slice(-400)}}
      await evaluate(`(() => {
        const input = document.querySelector('input[type=file]')
        const data = new DataTransfer()
        data.items.add(new File([${JSON.stringify(JSON.stringify(project))}], 'demo.qpl.json'))
        input.files = data.files
        input.dispatchEvent(new Event('change',{bubbles:true}))
      })()`)
      await wait('SBER / Пересечение SMA')
      await click('GAZP (400)')
      await wait('GAZP / Пересечение SMA')
      await click('Проверить стратегию')
      await wait('Проверено свечей — 75')
      await click('Проект')
      const group = op => ({all:true, rules:[[2,3,op,0,true],[5,0,1,70,false]],expression:[0,1,-1]})
      const snapshot = {format:'QuantPriceLiveSnapshot',schema:8,bars,
        config:{fast:5,slow:20,window:20,allocation:1,drawdown:1,daily:1,commission:0.0005,
          spread:2,slippage:2,pessimistic:true,entry:group(2),exit:group(3)}}
      await evaluate(`(() => {
        const input = document.querySelector('input[type=file]')
        const data = new DataTransfer()
        data.items.add(new File([${JSON.stringify(JSON.stringify(snapshot))}], 'demo.qps.json'))
        input.files = data.files
        input.dispatchEvent(new Event('change',{bubbles:true}))
      })()`)
      await wait('Применить правила Qt')
      await click('Применить правила Qt')
      await wait('Условия входа')
      assert.equal(await evaluate('document.querySelectorAll(".expression").length'),8)
      await click('Проверить стратегию')
      await wait('Проверено свечей — 91')
      await click('Разобрать сделки')
      await wait('На закрытии условие входа')
      await wait('772')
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
