import { useEffect, useState } from 'react'
import { z } from 'zod'
import { account, dailyUpdate, checkpoint, mark, pause, restore, tick } from './ledger'
import { response } from './market'

const money = (n: number) => n.toLocaleString('ru-RU', { maximumFractionDigits: 2 }) + ' ₽'
const demoPrice = (i: number) => Math.round(100 * (260 + 12 * Math.sin(i / 6) + i % 3)) / 100
export function Paper({ visible, errors }: { visible: boolean; errors: Record<string, string> }) {
  const [a, set] = useState(account())
  const [running, run] = useState(false)
  const [confirm, ask] = useState(false)
  const [status, say] = useState('')
  const demo = a.symbol === 'DEMO'
  function stop(message: string, emergency = false) {
    run(false)
    set(old => pause(old, message, emergency))
    say(message)
  }
  function step() {
    set(old => tick(old, old.count + 1, demoPrice(old.count),
      old.daily ? demoPrice(old.count-1) : demoPrice(old.count)))
  }
  useEffect(() => {
    if (!running) return
    if (!visible || a.stopped) {
      stop(a.stopped ? 'Сработала защита' : 'Пауза при выходе из раздела')
      return
    }
    if (demo) {
      const timer = window.setInterval(step, 1000)
      return () => window.clearInterval(timer)
    }
    let active = true, timer = 0
    async function refresh() {
      try {
        if (a.daily) {
          const data = await window.quant.daily(a.symbol)
          if (!active) return
          const error = z.object({error:z.string()}).safeParse(data)
          if (error.success) return stop(errors[error.data.error] || errors.network)
          const bars = z.array(z.array(z.number()).length(8)).min(20).max(500).parse(data)
          if (bars.some((b,i) => b[1]-b[0] !== 86400000 || (i>0 && b[0]<bars[i-1][1]) ||
            b[1]>Date.now() || b[2]<0.01 || b[5]<0.01 || b[3]<Math.max(b[2],b[5]) ||
            b[4]>Math.min(b[2],b[5]) || b[4]<=0 || b[3]>1e12 || b[6]<0)) return stop(errors.format)
          set(old => dailyUpdate(old,bars))
          say('Последний доступный день ' + new Date(bars.at(-1)![0]).toLocaleDateString('ru-RU',
            {timeZone:'Europe/Moscow'}) + '. Новая проверка через 15 минут.')
          timer = window.setTimeout(refresh, 900000)
          return
        }
        const raw = await window.quant.quotes([a.symbol])
        if (!active) return
        const parsed = response.safeParse(raw)
        if (!parsed.success) {
          const key = (raw as { error?: string })?.error
          stop(key && errors[key] || errors.format)
          return
        }
        const q = parsed.data.quotes.find(x => x.symbol === a.symbol)
        if (!q || q.last < 0.01) return stop('Нет допустимой цены. Опрос приостановлен.')
        const time = Date.parse(q.stamp.replace(' ', 'T') + '+03:00')
        const age = Date.now() - time
        if (!Number.isFinite(time) || age > 3600000 || age < 0)
          return stop('Снимок старше часа или из будущего. Проверьте часы и время торгов.')
        set(old => tick(old, time, q.last))
        say('Последний ответ ISS ' + q.stamp + ' МСК. Повторы и более ранние снимки пропускаются.')
        timer = window.setTimeout(refresh, 30000)
      } catch {
        if (active) stop(errors.network)
      }
    }
    refresh()
    return () => {
      active = false
      window.clearTimeout(timer)
      window.quant.stopQuotes()
    }
  }, [running, visible, a.symbol, a.stopped, a.daily, demo, errors])
  const [reading, read] = useState(false)
  async function open(file: File) {
    read(true)
    try {
      if (file.size > 4096) throw Error()
      const saved = restore(JSON.parse(await file.text()))
      if (saved.symbol !== 'DEMO' && window.quant.offline) {
        say('Для счёта MOEX откройте приложение без автономного режима.')
        return
      }
      set(saved)
      say('Счёт из файла, подлинность не проверена. Для сигнала средние рассчитываются заново.')
    } catch {
      say('Файл счёта повреждён или не поддерживается.')
    } finally {
      read(false)
    }
  }
  function save() {
    const link = document.createElement('a')
    link.href = URL.createObjectURL(new Blob([JSON.stringify(checkpoint(a))], {type:'application/json'}))
    link.download = 'account.paper.json'
    link.click()
    window.setTimeout(() => URL.revokeObjectURL(link.href), 2000)
  }
  const unpriced = !!a.units && !a.last
  const locked = reading || running || !!a.count || a.stopped
  if (!visible) return null
  return <>
    <article>
      <h2>{demo ? 'ДЕМО, синтетические цены' : 'MOEX ISS, данные с задержкой'}</h2>
      <p>Только учебные сделки. Стартовый капитал 100 000 ₽. При уходе из раздела счёт встанет на паузу.
        При закрытии приложения история исчезнет.</p>
      <div className="choices">
        <label>Режим <select disabled={locked} value={+a.daily} onChange={e=>set({...a,daily:!!+e.target.value})}>
          <option value={0}>Снимки LAST</option>
          <option value={1}>Закрытые дневные свечи</option>
        </select></label>
        <label>Инструмент <input disabled={locked} value={a.symbol} maxLength={12}
          onChange={e => set({ ...a, symbol: e.target.value.toUpperCase() })} /></label>
        <label>На вход, % <select disabled={locked} value={a.allocation}
          onChange={e => set({ ...a, allocation: Number(e.target.value) })}>
          {[10,25,50,100].map(n => <option key={n}>{n}</option>)}</select></label>
        <label>Стоп по просадке, % <select disabled={locked} value={a.limit}
          onChange={e => set({ ...a, limit: Number(e.target.value) })}>
          {[1,3,5,10,20].map(n => <option key={n}>{n}</option>)}</select></label>
      </div>
      {!locked && <div className="choices">
        {(window.quant.offline ? ['DEMO'] : ['DEMO','SBER','GAZP','LKOH','YDEX']).map(s =>
          <button key={s} onClick={() => set({...a, symbol:s})}>{s}</button>)}
      </div>}
      <div className="steps">
        <article><small>Капитал</small><h3>{unpriced ? 'Нет оценки' : money(mark(a))}</h3>Свободно {money(a.cash)}</article>
        <article><small>Позиция, шт.</small><h3>{a.units}</h3>Цена {a.last ? money(a.last) : '—'}</article>
        <article><small>Текущая просадка</small><h3>{unpriced ? '—' : ((1-mark(a)/a.peak)*100).toFixed(2) + ' %'}</h3>Комиссии {money(a.fees)}</article>
      </div>
      <div className="choices">
        <button className="primary" disabled={reading || a.stopped || !/^[A-Z0-9]{1,12}$/.test(a.symbol) || (!demo && window.quant.offline)}
          onClick={() => { ask(false); if (running) stop('Пауза'); else { say(''); run(true) } }}>
          {running ? 'Пауза' : a.count ? 'Продолжить счёт' : 'Запустить счёт'}</button>
        {demo && <button disabled={reading || running || a.stopped} onClick={() => { ask(false); step() }}>{a.daily ? 'Одна свеча' : 'Один снимок'}</button>}
        <button className="halt" disabled={reading || a.stopped} onClick={() => stop('Аварийная остановка', true)}>Аварийный стоп</button>
        {!reading && !running && <button onClick={() => ask(!confirm)}>{confirm ? 'Отмена' : 'Новый счёт'}</button>}
      </div>
      {!running && !confirm && (a.count ?
        <button onClick={save}>Сохранить счёт</button> :
        <label>Открыть счёт Electron (.paper.json)
          <input type="file" accept=".json" disabled={reading} onChange={e => {
            const file = e.target.files?.[0]
            if (file) open(file)
            e.target.value = ''
          }} />
        </label>)}
      <small>Файл содержит остаток, позицию, комиссии и параметры риска. Цены, журнал и ожидающий сигнал
        не сохраняются. После загрузки оценка позиции появится с новым снимком.</small>
      {confirm && <p>Удалить позицию и журнал этого счёта? <button onClick={() => {
        set(account()); ask(false); say('')
      }}>Сбросить счёт</button></p>}
      <p role="status">{a.stopped ? 'Счёт остановлен' : running ? 'Идёт опрос' : 'На паузе'}, принято {a.daily ? 'свечей' : 'снимков'} {a.count}. {status}</p>
      <details><summary>Как принимаются решения</summary>
        {a.daily ? <p>Решение принимается по SMA 5 и 20 на закрытии. Когда придёт следующая закрытая
          свеча, сделка будет смоделирована по её открытию. Расходы 0,03 % против сделки и 0,05 % комиссии.
          Для MOEX опрос раз в 15 минут. История нужна для расчёта средних, пропущенные сделки
          не восстанавливаются. В ДЕМО одна секунда соответствует дню.</p> :
        <p>Если SMA 5 выше SMA 20, покупаем. Иначе выходим. Средние строятся по последним снимкам,
          а не по свечам. Исполнение по следующему новому LAST с поправкой 0,03 % против сделки и комиссией 0,05 %.
          Размер лота условно равен одной акции. Интервал ДЕМО 1 секунда, MOEX 30 секунд.</p>}
        <p>Пауза снимает ожидающий сигнал. Стоп блокирует сделки и фиксирует оценку открытой позиции
          без продажи. Для повторного запуска потребуется новый счёт.</p>
      </details>
    </article>
    <article><h2>Журнал решений</h2>
      <small>Последние 200 событий. Сверху самое новое.</small>
      {a.journal.length > 0 && <table><thead><tr><th>{demo ? 'Шаг' : 'МСК'}</th><th>Цена</th><th>Решение</th><th>Остаток</th><th>Шт.</th></tr></thead>
        <tbody>{a.journal.map((e,i) => <tr key={i}><td>{demo || !e.time ? e.time : new Date(e.time).toLocaleString('ru-RU',{timeZone:'Europe/Moscow'})}</td>
          <td>{e.price ? money(e.price) : '—'}</td><td>{e.message}</td><td>{money(e.cash)}</td><td>{e.units}</td></tr>)}</tbody></table>}
    </article>
  </>
}
