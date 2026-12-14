import { useState, useRef } from 'react'
import { createRoot } from 'react-dom/client'
import { Market } from './market'
import { z } from 'zod'
import './ui.css'

const vector = z.array(z.number()).max(5001)
const model = z.object({
  net: z.number(),
  loss: z.number(),
  fees: z.number(),
  turnover: z.number(),
  equity: vector,
  drawdowns: vector,
  events: z.array(vector.length(4)).max(5000),
})
const response = z.object({
  version: z.literal(1),
  test: model,
  base: model,
  fast: z.number(),
  slow: z.number(),
  start: z.number(),
  dates: vector.min(10),
  features: z.array(z.array(z.number().nullable()).length(14)).min(80).max(5000),
  training: z.number(),
  stress: vector.length(6),
  grid: z.array(z.tuple([z.number(), z.number(), z.number().nullable()])).length(9),
  folds: z.array(vector.length(4)),
  bootstrap: vector.length(4).nullable(),
  stats: z.array(z.number().nullable()).length(8),
  bins: vector,
  centers: vector,
  acf: z.array(z.number().nullable()),
  pacf: z.array(z.number().nullable()),
})
type Study = z.infer<typeof response>
const defaults = { symbol: 'DEMO', auto: true, fast: 5, slow: 20, fee: 5, spread: 2, slip: 2 }
type Settings = typeof defaults
declare global {
  interface Window {
    quant: {
      quotes: (s: string[]) => Promise<unknown>
      stopQuotes: () => void
      offline: boolean
      study: (s: Settings) => Promise<unknown>
      cancel: () => void
    }
  }
}
const errors: Record<string, string> = {
  symbols: 'Укажите от 1 до 20 разных тикеров латинскими буквами и цифрами.',
  timeout: 'MOEX не ответила за 12 секунд. Опрос остановлен.',
  dns: 'Не удалось определить адрес iss.moex.com. Проверьте соединение и настройки DNS.',
  network: 'Не удалось связаться с MOEX. Проверьте подключение или откройте ДЕМО.',
  http: 'MOEX отклонила запрос. Проверьте тикер и повторите позже.',
  tls: 'Не удалось проверить сертификат MOEX. Проверьте дату и время Windows. Проверка TLS остаётся включённой.',
  limit: 'Подождите перед повторным запросом. Биржа ограничивает частоту обращений.',
  short: 'Меньше 80 закрытых свечей за год. Проверьте тикер или выберите другую бумагу.',
  cancel: 'Расчёт отменён или истекло время ожидания. Новый результат не опубликован.',
  busy: 'Предыдущий расчёт ещё завершается.',
  offline: 'Автономный запуск. Для MOEX откройте программу без --offline.',
  input: 'Проверьте тикер, издержки и периоды средних. Быстрая средняя должна быть короче медленной.',
  worker: 'Проверьте наличие quant_worker рядом с ресурсами программы и параметры расчёта.',
  format: 'Ответ не прошёл проверку формата. Данные отклонены.',
}
const fmt = (v: number | null, dp = 2) =>
  v == null ? '—' : v.toLocaleString('ru-RU', { maximumFractionDigits: dp, minimumFractionDigits: dp })
const pct = (v: number | null) => (v == null ? '—' : fmt(100 * v) + ' %')
const date = (ms: number) => new Date(ms).toLocaleDateString('ru-RU', { timeZone: 'Europe/Moscow' })
const labels = ['Начало', 'Рынок', 'Стратегия', 'Результат', 'Аналитика', 'Сделки', 'Устойчивость']
const icons = [
  'M3 10 12 3 21 10V21H15V14H9V21H3Z',
  'M4 3V21 M2 8H6V15H2Z M12 4V19 M10 6H14V12H10Z M20 9V22 M18 12H22V18H18Z',
  'M3 6H10M14 6H21M3 18H14M18 18H21M10 3V9H14V3ZM14 15V21H18V15Z',
  'M3 20V4M3 20H22M6 15L11 10L15 13L21 5',
  'M4 20V14H8V20ZM10 20V4H14V20ZM16 20V9H20V20Z',
  'M5 3H19V21H5ZM8 8H16M8 12H16M8 16H12',
  'M3 4H21V20H3ZM3 12H21M9 4V20M15 4V20',
]
function Chart({
  a,
  b = [],
  times,
  loss = false,
}: {
  a: number[]
  b?: number[]
  times: number[]
  loss?: boolean
}) {
  const [hover, setHover] = useState(-1)
  const all = [...a, ...b],
    lo = Math.min(...all),
    hi = Math.max(...all),
    range = hi - lo || 1
  const x = (i: number) => 82 + (694 * i) / (a.length - 1)
  const y = (v: number) => (loss ? 18 + (190 * (v - lo)) / range : 208 - (190 * (v - lo)) / range)
  const path = (values: number[]) => values.map((v, i) => x(i) + ',' + y(v)).join(' ')
  const display = (v: number) => (loss ? pct(v) : fmt(v, hi > 5000 ? 0 : 2))
  const i = hover >= 0 && hover < a.length ? hover : a.length - 1
  return (
    <>
      <svg
        className="plot"
        viewBox="0 0 800 244"
        role="img"
        aria-label={loss ? 'Просадка' : 'Динамика в рублях'}
        onMouseMove={(e) => {
          const box = e.currentTarget.getBoundingClientRect()
          setHover(
            Math.max(
              0,
              Math.min(
                a.length - 1,
                Math.round(((((e.clientX - box.left) * 800) / box.width - 82) * (a.length - 1)) / 694),
              ),
            ),
          )
        }}
        onMouseLeave={() => setHover(-1)}
      >
        {[0, 0.25, 0.5, 0.75, 1].map((t) => {
          const n = Math.round(t * (a.length - 1)),
            v = lo + t * (hi - lo)
          return (
            <g key={t}>
              <line x1="82" x2="776" y1={y(v)} y2={y(v)} />
              <text x="72" y={y(v) + 5} textAnchor="end">
                {display(v)}
              </text>
              <text x={x(n)} y="237" textAnchor={t === 1 ? 'end' : 'middle'}>
                {date(times[n])}
              </text>
            </g>
          )
        })}
        {b.length > 0 && <polyline points={path(b)} className="compare" />}
        <polyline points={path(a)} />
        <line x1={x(i)} x2={x(i)} y1="10" y2="211" className="guide" />
        <circle cx={x(i)} cy={y(a[i])} r="5" />
      </svg>
      <div className="legend">
        {date(times[i])} <strong>{display(a[i])}</strong>{' '}
        {b.length > 0 && <span>Удержание {display(b[i])}</span>}
      </div>
    </>
  )
}
function Report({ r, tab }: { r: Study; tab: number }) {
  const [loss, setLoss] = useState(false)
  const { test, base } = r
  if (tab === 6)
    return (
      <>
        <p>
          Все проверки ниже используют только первые {r.start - 5} свечей. Финальные данные исключены.
        </p>
        <article>
          <h2>Чувствительность к периодам SMA</h2>
          <p>
            В каждой ячейке указаны периоды быстрой и медленной средних, а также доходность за обучающий
            период.
          </p>
          <div className="grid">
            {r.grid.map(([f, s, v], j) => (
              <div key={j} className={v == null ? '' : v >= 0 ? 'gain' : 'negative'}>
                {f} / {s}
                <b>{pct(v)}</b>
              </div>
            ))}
          </div>
          <h3>Как влияют условия исполнения</h3>
          {[
            'Исходные настройки',
            'Комиссия ×2',
            'Спред и проскальзывание ×3, плюс по 2 б.п.',
            'Вход с задержкой на свечу',
            'Пропуск каждой десятой свечи',
            'Пауза на пять свечей',
            'Лимит 1% предыдущего объёма',
          ].map((title, j) => (
            <div className="row" key={j}>
              {title}
              <b>{pct([r.training, ...r.stress][j])}</b>
            </div>
          ))}
        </article>
        {r.bootstrap && (
          <article>
            <h2>Блочный Bootstrap</h2>
            <p>
              400 повторов по блокам из 10 доходностей капитала. Начальное значение генератора 42. Первый
              уровень отсчёта — капитал на первом закрытии.
            </p>
            <div className="row">
              {['5%', 'Медиана', '95%', 'Доля убытков'].map((n, j) => (
                <div key={j}>
                  <small>{n}</small>
                  <b>{pct(r.bootstrap![j])}</b>
                </div>
              ))}
            </div>
            <p>
              Это разброс результатов при пересборке прошлых доходностей. Он не задаёт вероятность
              будущего убытка.
            </p>
          </article>
        )}
        <article>
          <h2>Walk-forward</h2>
          <p>
            Подбираем периоды на 120 свечах и проверяем на следующих 40. Каждое окно подбирается заново,
            независимо от ручных настроек SMA.
          </p>
          {r.folds.length ? (
            <table>
              <thead>
                <tr>
                  <th>Начало проверки</th>
                  <th>SMA</th>
                  <th>Доходность</th>
                </tr>
              </thead>
              <tbody>
                {r.folds.map(([t, f, s, v]) => (
                  <tr key={t}>
                    <td>{date(t)}</td>
                    <td>
                      {f}/{s}
                    </td>
                    <td>{pct(v)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          ) : (
            <p>Нужно хотя бы 160 свечей обучающего участка.</p>
          )}
        </article>
      </>
    )
  if (tab === 5)
    return (
      <article>
        <h2>Виртуальные исполнения</h2>
        <p>
          Сигнал формируется на закрытии. Сделка проходит на следующем открытии. Оставшаяся позиция
          закрывается в конце проверки.
        </p>
        <table>
          <thead>
            <tr>
              <th>Дата МСК</th>
              <th>Операция</th>
              <th>Акции</th>
              <th>Цена, ₽</th>
              <th>Остаток, ₽</th>
            </tr>
          </thead>
          <tbody>
            {test.events.map(([t, q, p, c], j) => (
              <tr key={j}>
                <td>{date(t)}</td>
                <td>{q > 0 ? 'Покупка' : 'Продажа'}</td>
                <td>{Math.abs(q)}</td>
                <td>{fmt(p)}</td>
                <td>{fmt(c)}</td>
              </tr>
            ))}
          </tbody>
        </table>
        {!test.events.length && <p>Сделок за этот период нет.</p>}
        {test.events.length > 0 && (
          <details>
            <summary>Почему произошла первая покупка?</summary>
            {r.features
              .filter((_, j) => r.features[j + 1]?.[0] === test.events[0][0])
              .map((f) => (
                <p key={f[0]}>
                  На закрытии {date(f[0]!)} быстрая SMA {r.fast} ({fmt(f[2])}) пересекла медленную SMA{' '}
                  {r.slow} ({fmt(f[3])}) снизу вверх.
                </p>
              ))}
          </details>
        )}
      </article>
    )
  if (tab === 4)
    return (
      <>
        <article>
          <h2>Цена закрытия, ₽</h2>
          <p>Весь ряд, включая финальный период. {r.features.length} дневных свечей.</p>
          <Chart a={r.features.map((f) => f[1]!)} times={r.features.map((f) => f[0]!)} />
        </article>
        <div className="cols">
          <article>
            <h2>Последняя свеча</h2>
            {[
              'Цена',
              'Быстрая SMA',
              'Медленная SMA',
              'EMA',
              'RSI',
              'MACD',
              'Сигнал',
              'Верхняя полоса',
              'Нижняя полоса',
              'ATR',
              'NATR',
              'Z-score',
              'Объём',
            ].map((s, i) => (
              <div className="row" key={s}>
                {s}
                <b>{fmt(r.features.at(-1)![i + 1])}</b>
              </div>
            ))}
          </article>
          <article>
            <h2>Дневные доходности</h2>
            {[
              'Средняя',
              'Стандартное отклонение',
              'Квантиль 5%',
              'Медиана',
              'Квантиль 95%',
              'ADF',
              'Порог ADF, 5%',
              'KPSS',
            ].map((s, i) => (
              <div className="row" key={s}>
                {s}
                <b>{i < 5 ? pct(r.stats[i]) : fmt(r.stats[i], 3)}</b>
              </div>
            ))}
            <p>
              ADF проверяет гипотезу единичного корня в ценах, KPSS — стационарность уровня. Результаты
              зависят от лагов и длины ряда.
            </p>
            <h3>Распределение доходностей</h3>
            <svg viewBox="0 0 300 90" className="bins" role="img" aria-label="Гистограмма доходностей">
              {r.bins.map((n, j) => {
                const h = (80 * n) / Math.max(...r.bins, 1)
                return (
                  <rect key={j} x={j * 15} y={85 - h} width={13} height={h}>
                    <title>
                      {pct(r.centers[j])}, наблюдений {n}
                    </title>
                  </rect>
                )
              })}
            </svg>
            <div className="row">
              <small>{pct(r.centers[0])}</small>
              <small>{pct(r.centers.at(-1)!)}</small>
            </div>
            <details>
              <summary>ACF и PACF логарифмических доходностей</summary>
              <table>
                <thead>
                  <tr>
                    <th>Лаг</th>
                    <th>ACF</th>
                    <th>PACF</th>
                  </tr>
                </thead>
                <tbody>
                  {r.acf.map((v, i) => (
                    <tr key={i}>
                      <td>{i}</td>
                      <td>{fmt(v, 3)}</td>
                      <td>{fmt(r.pacf[i], 3)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </details>
          </article>
        </div>
      </>
    )
  const difference = (test.net - base.net) * 100
  return (
    <>
      <div className="metrics">
        {[
          ['Доходность', pct(test.net)],
          ['Макс. просадка', pct(test.loss)],
          ['Капитал', fmt(test.equity.at(-1)!) + ' ₽'],
          ['Сделок', test.events.length],
        ].map(([k, v]) => (
          <div key={k}>
            <small>{k}</small>
            <b>{v}</b>
          </div>
        ))}
      </div>
      <article>
        <div className="row">
          <h2>{loss ? 'Просадка, %' : 'Капитал, ₽'}</h2>
          <button onClick={() => setLoss(!loss)}>{loss ? 'Капитал' : 'Просадка'}</button>
        </div>
        <div className="legend">
          <strong>
            ━ SMA {r.fast}/{r.slow}
          </strong>
          <span>┄ Купить и держать</span>
        </div>
        <Chart
          loss={loss}
          a={loss ? test.drawdowns : test.equity}
          b={loss ? base.drawdowns : base.equity}
          times={[r.features[r.start][0]!, ...r.dates]}
        />
        <p>
          {test.net < 0 && base.net < 0 ? 'Обе стратегии потеряли деньги. ' : ''}Проверено свечей —{' '}
          {r.dates.length}. Разница доходностей SMA и удержания составила {fmt(difference)} п. п.
        </p>
        <table>
          <thead>
            <tr>
              <th>Модель</th>
              <th>Доходность</th>
              <th>Просадка</th>
              <th>Комиссия</th>
            </tr>
          </thead>
          <tbody>
            {[test, base].map((m, i) => (
              <tr key={i}>
                <td>{i ? 'Удержание' : 'SMA'}</td>
                <td>{pct(m.net)}</td>
                <td>{pct(m.loss)}</td>
                <td>{fmt(m.fees)} ₽</td>
              </tr>
            ))}
          </tbody>
        </table>
      </article>
    </>
  )
}
function App() {
  const [tab, go] = useState(0),
    [dark, theme] = useState(false),
    [o, edit] = useState(defaults)
  const [result, set] = useState<Study>(),
    [busy, working] = useState(false),
    [error, fail] = useState('')
  const [seen, mark] = useState(false),
    revision = useRef(0),
    opened = useRef(new Set<string>())
  const change = (x: Partial<Settings>) => {
    edit({ ...o, ...x })
    set(undefined)
    fail('')
  }
  async function run(options: Settings) {
    if (options === defaults && o === defaults && result) {
      mark(true)
      go(3)
      return
    }
    const id = ++revision.current
    edit(options)
    working(true)
    fail('')
    set(undefined)
    try {
      const raw = await window.quant.study(options)
      if (id !== revision.current) return
      const e = z.object({ error: z.string() }).safeParse(raw)
      if (e.success) {
        fail(errors[e.data.error] || errors.format)
        return
      }
      const r = response.parse(raw)
      if (
        r.start + r.dates.length !== r.features.length ||
        [r.base, r.test].some(
          (m) => m.equity.length !== r.dates.length + 1 || m.drawdowns.length !== m.equity.length,
        )
      )
        throw Error()
      const key = options.symbol + '-' + r.dates.at(-1)
      mark(opened.current.has(key))
      if (opened.current.size >= 256 && !opened.current.has(key))
        opened.current.delete(opened.current.values().next().value!)
      opened.current.add(key)
      set(r)
      go(3)
    } catch {
      if (id === revision.current) fail(errors.format)
    } finally {
      if (id === revision.current) working(false)
    }
  }
  const demo = o.symbol === 'DEMO'
  return (
    <div className={dark ? 'app dark' : 'app'}>
      <aside>
        <header>
          <svg viewBox="0 0 32 32">
            <path d="M2 25L12 5L19 19L28 4M14 25H29" />
          </svg>
          Quant Price Live
        </header>
        <small>Исследование</small>
        {labels.map((s, i) => (
          <button key={i} disabled={busy} aria-current={tab === i} onClick={() => go(i)}>
            <svg viewBox="0 0 24 24">
              <path d={icons[i]} />
            </svg>
            {s}
          </button>
        ))}
        <footer>
          <button onClick={() => theme(!dark)}>{dark ? '☀ Светлая тема' : '◐ Тёмная тема'}</button>
          <small>8.0 alpha 1 / C++17</small>
        </footer>
      </aside>
      <main>
        <div className="top">
          <span className="badge">
            {tab === 1 && !window.quant.offline
              ? 'Рынок / MOEX ISS с задержкой'
              : demo
                ? 'ДЕМО / Синтетические цены'
                : 'MOEX ISS / С задержкой'}
          </span>
          <span>Только виртуальные сделки</span>
        </div>
        <div className="body">
          <h1>{tab === 0 ? 'Проверим стратегию на истории' : labels[tab]}</h1>
          {busy ? (
            <article role="status">
              <h2>{demo ? 'Проверяем стратегию…' : 'Загружаем закрытые свечи и считаем…'}</h2>
              <progress />
              <button
                onClick={() => {
                  revision.current++
                  window.quant.cancel()
                  working(false)
                  fail(errors.cancel)
                }}
              >
                Отменить
              </button>
            </article>
          ) : (
            <>
              {error && (
                <article role="alert">
                  <p>{error}</p>
                  <button onClick={() => run(defaults)}>Открыть ДЕМО</button>
                </article>
              )}
              {tab === 0 && (
                <>
                  <article className="hero">
                    <small>Учебный пример / 480 дневных свечей</small>
                    <h2>Когда стоит выйти из позиции?</h2>
                    <p>
                      Сравните пересечение скользящих средних с покупкой и удержанием. Узнайте, как
                      менялся капитал и почему совершилась каждая сделка.
                    </p>
                    <button className="primary" onClick={() => run(defaults)}>
                      Попробовать на примере
                    </button>
                    <button onClick={() => go(1)}>Выбрать акцию</button>
                  </article>
                  <h2>Как устроена проверка</h2>
                  <div className="steps">
                    {['384 свечи для подбора', '5 свечей пропуска', '91 свеча для проверки'].map(
                      (s, i) => (
                        <article key={i}>
                          <small>0{i + 1}</small>
                          <h3>{s}</h3>
                          {
                            [
                              'Сравниваем восемь пар периодов SMA.',
                              'Отделяем обучение от проверки.',
                              'Считаем результат с учётом расходов.',
                            ][i]
                          }
                        </article>
                      ),
                    )}
                  </div>
                </>
              )}
              {tab === 1 && !window.quant.offline && (
                <Market
                  errors={errors}
                  pick={(symbol) => {
                    change({ symbol })
                    go(2)
                  }}
                />
              )}
              {tab === 1 && (
                <article>
                  <h2>Источник истории</h2>
                  <p>
                    ДЕМО работает без интернета. Для MOEX загружаем закрытые дневные свечи TQBR за
                    последний год по вашему запросу.
                  </p>
                  <div className="choices">
                    {['DEMO', 'SBER', 'GAZP', 'LKOH', 'YDEX'].map((s) => (
                      <button
                        key={s}
                        disabled={window.quant.offline && s !== 'DEMO'}
                        aria-pressed={s === o.symbol}
                        onClick={() => change({ symbol: s })}
                      >
                        {s}
                      </button>
                    ))}
                  </div>
                  {window.quant.offline ? (
                    <p>{errors.offline}</p>
                  ) : (
                    <label>
                      Другой тикер TQBR
                      <input
                        maxLength={12}
                        value={o.symbol}
                        onChange={(e) =>
                          change({ symbol: e.target.value.toUpperCase().replace(/[^A-Z0-9]/g, '') })
                        }
                      />
                    </label>
                  )}
                  <p>
                    Цены без поправки на дивиденды и дробления. В модели один лот равен одной акции, шаг
                    цены 0,01 ₽. Проверьте допущения перед сравнением.
                  </p>
                  <button className="primary" disabled={!o.symbol} onClick={() => go(2)}>
                    Настроить стратегию
                  </button>
                </article>
              )}
              {tab === 2 && (
                <article>
                  <h2>{o.symbol} / Пересечение SMA</h2>
                  <p>
                    Покупаем после пересечения быстрой средней с медленной снизу вверх. Продаём при
                    обратном пересечении. Начальный капитал 100 000 ₽.
                  </p>
                  <label>
                    <input
                      type="checkbox"
                      checked={o.auto}
                      onChange={(e) => change({ auto: e.target.checked })}
                    />{' '}
                    Подобрать периоды на первых 80% истории
                  </label>
                  <div className="fields">
                    {(['fast', 'slow', 'fee', 'spread', 'slip'] as const).map((k, i) =>
                      i < 2 && o.auto ? null : (
                        <label key={k}>
                          {
                            [
                              'Быстрая SMA',
                              'Медленная SMA',
                              'Комиссия, б.п.',
                              'Спред, б.п.',
                              'Проскальзывание, б.п.',
                            ][i]
                          }
                          <input
                            type="number"
                            min={i < 2 ? 2 : 0}
                            max={100}
                            value={o[k]}
                            onChange={(e) => change({ [k]: Number(e.target.value) })}
                          />
                        </label>
                      ),
                    )}
                  </div>
                  <p>
                    1 базисный пункт равен 0,01%. После обучающего участка пропускаем пять свечей.
                    Повторный просмотр одного периода не даёт независимой проверки.
                  </p>
                  <button className="primary" onClick={() => run(o)}>
                    Проверить стратегию
                  </button>
                </article>
              )}
              {tab >= 3 &&
                (result ? (
                  <>
                    <div className="context">
                      {o.symbol} / SMA {result.fast} и {result.slow} / Проверка МСК, до правой границы /{' '}
                      {date(result.features[result.start][0]!)} – {date(result.dates.at(-1)!)}{' '}
                      {seen && ' / Повторная проверка'}
                    </div>
                    <Report key={tab} r={result} tab={tab} />
                    <button className="primary" onClick={() => go(tab === 3 ? 5 : 3)}>
                      {tab === 3 ? 'Разобрать сделки' : 'К результату'}
                    </button>{' '}
                    <button onClick={() => go(2)}>Изменить правила</button>
                  </>
                ) : (
                  <article>
                    <h2>Сначала запустите расчёт</h2>
                    <p>Выберите данные и проверьте правила. Здесь появятся результаты этого запуска.</p>
                    <button className="primary" onClick={() => go(2)}>
                      К стратегии
                    </button>
                  </article>
                ))}
            </>
          )}
        </div>
      </main>
    </div>
  )
}
createRoot(document.getElementById('root')!).render(<App />)
