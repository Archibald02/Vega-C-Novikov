import { useEffect, useState } from 'react'
import { z } from 'zod'

export const response = z.object({
  quotes: z
    .array(
      z.object({
        symbol: z.string(),
        last: z.number().positive(),
        bid: z.number().nullable(),
        ask: z.number().nullable(),
        change: z.number().nullable(),
        stamp: z.string(),
      }),
    )
    .max(20),
  duplicates: z.number().int().nonnegative(),
  rejected: z.number().int().nonnegative(),
  missing: z.array(z.string()).max(20),
})
const catalog = z.array(z.object({
  symbol: z.string().regex(/^[A-Z0-9]{1,12}$/),
  name: z.string().max(120),
  lot: z.number().int().positive(),
})).max(1500)
const price = (n: number | null) =>
  n === null ? '—' : n.toLocaleString('ru-RU', { maximumFractionDigits: 4 })
type Snapshot = z.infer<typeof response>
export function Market({ pick, errors, favorites, remember }: { favorites:string; remember:(s:string)=>void; pick: (s: string) => void; errors: Record<string, string> }) {
  const [list, edit] = useState(favorites || 'SBER, GAZP, LKOH, YDEX')
  const [failures, count] = useState(0)
  const [latency, elapsed] = useState(0)
  const [now, clock] = useState(Date.now)
  const [items, fill] = useState<z.infer<typeof catalog>>([])
  const [loading, load] = useState(false)
  const [query, search] = useState('')
  const selected = new Set(list.toUpperCase().split(/[\s,]+/).filter(Boolean))
  const visible = items.filter(x => (x.symbol + ' ' + x.name).toLowerCase().includes(query.trim().toLowerCase()))
  useEffect(() => () => window.quant.stopQuotes(), [])
  async function fetchCatalog() {
    load(true)
    say('Получаем список акций…')
    try {
      const raw = await window.quant.catalog()
      const error = z.object({ error: z.string() }).safeParse(raw)
      if (error.success) return say(errors[error.data.error] || errors.network)
      const rows = catalog.parse(raw)
      fill(rows)
      say('Доступно акций TQBR ' + rows.length)
    } catch {
      say(errors.format)
    } finally {
      load(false)
    }
  }
  const [running, start] = useState(false),
    [loop, poll] = useState(false)
  const [snapshot, set] = useState<Snapshot>(),
    [status, say] = useState('')
  useEffect(() => {
    if (!running) return
    let active = true,
      timer: number | undefined
    const symbols = Array.from(
      new Set(
        list
          .toUpperCase()
          .split(/[\s,]+/)
          .filter(Boolean),
      ),
    )
    async function refresh() {
      say('Ожидаем ответ MOEX…')
      try {
        const before = performance.now()
        const raw = await window.quant.quotes(symbols)
        if (!active) return
        const error = z.object({ error: z.string() }).safeParse(raw)
        if (error.success) {
          count(n=>n+1)
          say(errors[error.data.error] || errors.network)
          start(false)
          return
        }
        const result = response.parse(raw)
        elapsed(Math.round(performance.now()-before))
        clock(Date.now())
        set(result)
        say(
          result.quotes.length
            ? 'Получено цен — ' + result.quotes.length + ' из ' + symbols.length
            : 'Доступных цен LAST нет.',
        )
        if (loop) timer = window.setTimeout(refresh, 30000)
        else start(false)
      } catch {
        if (active) {
          count(n=>n+1)
          say(errors.format)
          start(false)
        }
      }
    }
    refresh()
    return () => {
      active = false
      window.clearTimeout(timer)
      window.quant.stopQuotes()
    }
  }, [running, loop, list, errors])
  useEffect(() => {
    if (!snapshot) return
    const timer = window.setInterval(()=>clock(Date.now()),60000)
    return () => window.clearInterval(timer)
  }, [snapshot])
  const age = (stamp:string) => Math.floor((now-Date.parse(stamp.replace(' ','T')+'+03:00'))/60000)
  return (
    <article>
      <h2>Котировки MOEX с задержкой</h2>
      <p>
        До 20 акций. Время снимка ISS указано по Москве. Нажмите на тикер, чтобы выбрать его для
        исследования. При уходе с этой страницы опрос остановится.
      </p>
      <button disabled={running || loading} onClick={fetchCatalog}>
        {items.length ? 'Обновить каталог' : 'Каталог акций'}
      </button>
      {items.length > 0 && <section>
        <label>Найти по названию или тикеру
          <input value={query} maxLength={120} onChange={e => search(e.target.value)} />
        </label>
        <small>Найдено {visible.length}, выбрано {selected.size} из 20</small>
        <div className="catalog">
          {visible.map(x => <label key={x.symbol}>
            <input type="checkbox" checked={selected.has(x.symbol)}
              disabled={running || loading || (!selected.has(x.symbol) && selected.size >= 20)}
              onChange={() => {
                if (selected.has(x.symbol)) selected.delete(x.symbol)
                else selected.add(x.symbol)
                edit([...selected].join(', '))
                set(undefined)
              }} /> <strong>{x.symbol}</strong> {x.name}, лот {x.lot} шт.
          </label>)}
        </div>
      </section>}
      <label>
        Тикеры
        <input
          className="symbols"
          value={list}
          disabled={running}
          maxLength={260}
          onChange={(e) => {
            edit(e.target.value)
            set(undefined)
            say('')
          }}
        />
      </label>
      <label>
        <input
          type="checkbox"
          disabled={running}
          checked={loop}
          onChange={(e) => poll(e.target.checked)}
        />{' '}
        Обновлять каждые 30 секунд
      </label>
      <button
        disabled={loading}
        className="primary"
        onClick={() => {
          if (running) say('Опрос остановлен.')
          start(!running)
        }}
      >
        {running ? 'Остановить' : 'Запросить котировки'}
      </button>
      <button disabled={running || !selected.size || selected.size>20 ||
        [...selected].some(s=>!/^[A-Z0-9]{1,12}$/.test(s))} onClick={()=>{
          remember([...selected].join(', '))
          say('Избранное сохранено до закрытия программы.')
        }}>В избранное</button>
      {favorites && <button disabled={running} onClick={()=>{ edit(favorites); set(undefined); say('') }}>
        Открыть избранное</button>}
      <p role="status">{status}</p>
      <small>Ошибок запроса за время просмотра {failures}</small>
      {snapshot && (
        <>
          <h3>Качество последнего ответа</h3>
          <p>Ответ за {latency} мс. Нет цен для {snapshot.missing.length} бумаг.
            Дубли {snapshot.duplicates}, отклонённые строки {snapshot.rejected}.
            Старше часа {snapshot.quotes.filter(q=>age(q.stamp)>=60).length}.
            Возраст снимка не показывает время последней сделки.</p>
          <small>Последний принятый снимок. Прочерк означает, что значение отсутствует.</small>
          <table>
            <thead>
              <tr>
                {['Тикер', 'Цена, ₽', 'Спрос', 'Предложение', 'За день, %', 'Снимок МСК'].map((s) => (
                  <th key={s}>{s}</th>
                ))}
              </tr>
            </thead>
            <tbody>
              {snapshot.quotes.map((q) => (
                <tr key={q.symbol}>
                  <td>
                    <button onClick={() => pick(q.symbol)}>{q.symbol}</button>
                  </td>
                  <td>{price(q.last)}</td>
                  <td>{price(q.bid)}</td>
                  <td>{price(q.ask)}</td>
                  <td>{price(q.change)}</td>
                  <td>{q.stamp}<br/><small>{age(q.stamp)<0 ? 'Проверьте часы' : age(q.stamp)+' мин назад'}</small></td>
                </tr>
              ))}
            </tbody>
          </table>
          {snapshot.missing.length > 0 && (
            <p>Нет подтверждённых цен для {snapshot.missing.join(', ')}</p>
          )}
        </>
      )}
    </article>
  )
}
