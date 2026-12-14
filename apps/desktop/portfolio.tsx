import { useRef, useState, useEffect } from 'react'
import { z } from 'zod'
const nums = z.array(z.number())
const schema = z.object({
  dcc: nums,
  passive: nums.length(3),
  dependence: z.array(z.number().nullable()).min(3).max(500),
  arimax: nums,
  sarimax: nums,
  system: z
    .object({
      trace: nums,
      beta: nums,
      alpha: nums,
      share: nums,
      pca: nums,
      var: z.array(nums),
      irf: z.array(nums),
      f: z.number(),
      p: z.number(),
    })
    .nullable(),
  version: z.literal(1),
  net: z.number(),
  loss: z.number(),
  cash: z.number(),
  baseline: z.number(),
  fees: z.number(),
  turnover: z.number(),
  shocked: z.number(),
  real: z.number(),
  halt: z.string(),
  train: z.number(),
  days: z.number(),
  equity: nums,
  times: nums,
  frontier: z.array(nums),
  positions: z.array(
    z.object({
      symbol: z.string(),
      dividends: z.number(),
      weight: z.number(),
      units: z.number(),
      value: z.number(),
      pnl: z.number(),
      risk: z.number().nullable(),
      rho: z.array(z.number().nullable()),
      excluded: z.number(),
    }),
  ),
  events: z.array(z.tuple([z.number(), z.string(), z.number(), z.number(), z.number()])),
})
const initial = {
  demo: true,
  symbols: ['SBER', 'GAZP', 'LKOH'],
  mode: 0,
  fx: 0,
  cap: 80,
  groupCap: 0,
  sectors: [[1,0,0,1],[2,0,0,1],[3,0,0,1]],
  rebalance: 20,
  fee: 5,
  daily: 5,
  loss: 20,
  shock: -15,
  inflation: 2,
  view: 1,
  stop: 0,
}
const methods = [
  'Равные доли',
  'Иерархический паритет риска (HRP)',
  'Black–Litterman',
  'Минимальный CVaR, сетка 5%',
  'Паритет риска',
]
const f = (v: number) => v.toLocaleString('ru-RU', { maximumFractionDigits: 2 })
const pct = (v: number | null) => (v === null ? '—' : f(v * 100) + ' %')
const when = (v: number) => new Date(v).toLocaleDateString('ru-RU', { timeZone: 'Europe/Moscow' })
const rules: [keyof Omit<typeof initial, 'demo' | 'symbols' | 'sectors'>, string, number, number][] = [
  ['fx','Изменение курса, ₽ за единицу валюты, %',-90,200],
  ['cap','Максимум на бумагу, %',1,80],
  ['groupCap','Максимум на отрасль, %, 0 отключает',0,100],
  ['rebalance', 'Ребалансировка, свечей', 0, 500],
  ['fee', 'Комиссия, б.п.', 0, 100],
  ['loss', 'Лимит просадки, %', 1, 100],
  ['daily', 'Дневной лимит, %', 1, 100],
  ['stop', 'Стоп после N свечей', 0, 500],
  ['inflation', 'Инфляция за период, %', 0, 100],
  ['shock', 'Шок первой бумаги, %', -100, 100],
]
export function Portfolio({ errors }: { errors: Record<string, string> }) {
  const [o, edit] = useState(initial),
    [report, set] = useState<z.infer<typeof schema>>(),
    [status, say] = useState(''),
    [busy, working] = useState(false)
  const id = useRef(0)
  const [step, seek] = useState<number | null>(null)
  const [playing, play] = useState(false)
  useEffect(() => {
    if (!playing || step === null || !report) return
    if (step >= report.days) {
      play(false)
      return
    }
    const timer = window.setTimeout(() => seek(step + 1), 350)
    return () => window.clearTimeout(timer)
  }, [step, playing, report])
  useEffect(
    () => () => {
      if (id.current > 0) window.quant.cancel()
      id.current++
    },
    [],
  )
  function change(v: Partial<typeof initial>) {
    play(false)
    seek(null)
    edit({ ...o, ...v })
    set(undefined)
    say('')
  }
  async function start(options = o, replay = false) {
    play(false)
    seek(null)
    if (!Number.isFinite(options.fx) || options.fx < -90 || options.fx > 200) {
      say('Задайте изменение курса от −90 до 200%.')
      return
    }
    const token = ++id.current
    working(true)
    say('')
    set(undefined)
    try {
      const raw = await window.quant.basket(options)
      if (token !== id.current) return
      const error = z.object({ error: z.string() }).safeParse(raw)
      if (error.success) {
        say(
          error.data.error === 'worker'
            ? 'Проверьте лимиты, день события и пересечение историй. Требуется 80 общих свечей.'
            : errors[error.data.error] || errors.network,
        )
        return
      }
      set(schema.parse(raw))
      if (replay) seek(1)
    } catch {
      if (token === id.current) say(errors.format)
    } finally {
      if (token === id.current) working(false)
    }
  }
  const r = report
  return (
    <>
      <p>
        Начальный капитал 100 000 ₽. В акции распределяем до 80%, остальную сумму оставляем в резерве. Веса
        определяем по первым 80% общих свечей, проверяем на последних 20%.
      </p>
      <article>
        <fieldset disabled={busy}>
          <div className="choices">
            <button aria-pressed={o.demo} onClick={() => change({ demo: true })}>
              Синтетическое ДЕМО
            </button>
            <button
              disabled={window.quant.offline}
              aria-pressed={!o.demo}
              onClick={() => change({ demo: false })}
            >
              MOEX с задержкой
            </button>
          </div>
          {!o.demo && (
            <div className="fields">
              {o.symbols.map((name, i) => (
                <label key={i}>
                  Тикер {i + 1}
                  <input
                    value={name}
                    maxLength={12}
                    onChange={(e) =>
                      change({
                        symbols: o.symbols.map((v, k) => (i === k ? e.target.value.toUpperCase() : v)),
                      })
                    }
                  />
                </label>
              ))}
            </div>
          )}
          <label>
            Распределение капитала
            <select value={o.mode} onChange={(e) => change({ mode: +e.target.value })}>
              {methods.map((m, i) => (
                <option key={m} value={i}>
                  {m}
                </option>
              ))}
            </select>
          </label>
          {o.mode === 2 && (
            <label>
              Ожидаемое преимущество первой бумаги над второй за день, б.п.
              <input
                type="number"
                min={-100}
                max={100}
                value={o.view}
                onChange={(e) => change({ view: +e.target.value })}
              />
            </label>
          )}
          <details>
            <summary>Расходы, риск и стресс-сценарий</summary>
            <div className="fields">
              {rules.map(([key, name, min, max]) => (
                <label key={key}>
                  {name}
                  <input
                    type="number"
                    min={min}
                    max={max}
                    value={o[key]}
                    onChange={(e) => change({ [key]: +e.target.value })}
                  />
                </label>
              ))}
            </div>
            <p>
              Ноль отключает периодическую ребалансировку или плановую остановку. При превышении лимита
              выход происходит на следующем общем открытии, если оно есть. Лот 1, шаг цены 0,01 ₽. Спред
              и проскальзывание по 2 б.п.
            </p>
          </details>
          <details>
            <summary>Отрасли, дивиденды и дробления</summary>
            <p>Укажите одинаковый номер отрасли для связанных бумаг. Лимиты задаются в разделе риска.
              Превышение пропорционально уменьшает целевые доли, остаток остаётся в деньгах.</p>
            <p>Ручной сценарий, без проверки биржей. День 1 означает первую общую свечу после подбора.
              Ноль отключает событие. Дивиденд начисляется на прежние акции перед открытием.
              Для дробления используйте исходные цены с уже отражённым падением цены за акцию.
              В ДЕМО цена автоматически не меняется.</p>
            {o.sectors.map((row,j)=><fieldset key={j}>
              <legend>{o.demo ? ['DEMOA','DEMOB','DEMOC'][j] : o.symbols[j]}</legend>
              <div className="fields">
                {['Номер отрасли','День события','Дивиденд на акцию, ₽','Новых акций за одну'].map((title,k)=>
                  <label key={k}>{title}<input type="number" min={[1,0,0,1][k]} max={[12,100,1000000,100][k]}
                    step={k===2 ? 0.01 : 1} value={row[k]} onChange={e=>{
                      const sectors=structuredClone(o.sectors)
                      sectors[j][k]=+e.target.value
                      change({sectors})
                    }}/></label>)}
              </div>
            </fieldset>)}
          </details>
          <button className="primary" onClick={() => start()}>
            Рассчитать портфель
          </button>
          <button onClick={() => start(o, true)}>Пошаговая проверка</button>
        </fieldset>
        {busy && (
          <button
            onClick={() => {
              id.current++
              window.quant.cancel()
              working(false)
              say('Расчёт остановлен.')
            }}
          >
            Остановить расчёт
          </button>
        )}
        <div role="status">{status}</div>
      </article>
      {r && step !== null && (
        <article>
          <div className="row">
            <h2>Проверка на истории</h2>
            <strong>
              {step} из {r.days} свечей
            </strong>
          </div>
          <p>
            Закрытие к {when(r.times[step])}. Капитал {f(r.equity[step])} ₽. Показываем только уже
            пройденные свечи.
          </p>
          <Curve values={r.equity.slice(0, step + 1)} />
          <div className="choices">
            <button disabled={step === r.days} onClick={() => play(!playing)}>
              {playing ? 'Пауза' : 'Продолжить'}
            </button>
            <button
              disabled={step === r.days}
              onClick={() => {
                play(false)
                seek(step + 1)
              }}
            >
              Следующая свеча
            </button>
            {o.demo && (
              <button
                className="stop"
                disabled={step === r.days}
                onClick={() => {
                  const frozen = { ...o, stop: o.stop ? Math.min(o.stop, step) : step }
                  edit(frozen)
                  start(frozen)
                }}
              >
                Остановить на этой свече
              </button>
            )}
            <button
              onClick={() => {
                play(false)
                seek(null)
              }}
            >
              Показать итог
            </button>
          </div>
          <p>
            {o.demo
              ? 'При остановке повторяем ДЕМО с лимитом на выбранной свече. Позиции закрываются на следующем доступном открытии.'
              : 'Просмотр загруженной истории. Задайте остановку до расчёта в параметрах риска.'}
          </p>
          <table>
            <thead>
              <tr>
                <th>Открытие МСК</th>
                <th>Тикер</th>
                <th>Штук</th>
                <th>Цена, ₽</th>
              </tr>
            </thead>
            <tbody>
              {r.events
                .filter((e) => e[0] < r.times[step])
                .map(([t, s, n, p], i) => (
                  <tr key={i}>
                    <td>{when(t)}</td>
                    <td>{s}</td>
                    <td>{n}</td>
                    <td>{f(p)}</td>
                  </tr>
                ))}
            </tbody>
          </table>
        </article>
      )}
      {r && step === null && (
        <>
          <h2>{o.demo ? 'ДЕМО, три синтетических ряда' : 'MOEX ISS, задержанные цены'}</h2>
          <p>
            Подбор на {r.train} свечах. Проверка с {when(r.times[0])}, общих свечей — {r.days}. База с
            равными долями без ребалансировки и защитных остановок дала {pct(r.baseline)}.
          </p>
          {r.halt && (
            <article role="alert">
              Сработал лимит —{' '}
              {r.halt === 'MANUAL_STOP'
                ? 'плановая остановка'
                : r.halt === 'DAILY_LOSS'
                  ? 'дневной убыток'
                  : 'просадка'}
              . Проверьте остатки позиций.
            </article>
          )}
          <div className="metrics">
            {[
              ['Доходность', pct(r.net)],
              ['Просадка', pct(r.loss)],
              ['Капитал', f(r.equity.at(-1)!) + ' ₽'],
              ['Свободно', f(r.cash) + ' ₽'],
            ].map(([a, b]) => (
              <div key={a}>
                <small>{a}</small>
                <b>{b}</b>
              </div>
            ))}
          </div>
          <article>
            <h2>Виртуальный счёт</h2>
            <Curve values={r.equity} />
            <table>
              <thead>
                <tr>
                  {['Акция', 'Цель', 'Вклад в риск', 'Штук', 'Стоимость, ₽', 'Итог, ₽', 'Исключено'].map(
                    (n) => (
                      <th key={n}>{n}</th>
                    ),
                  )}
                </tr>
              </thead>
              <tbody>
                {r.positions.map((p) => (
                  <tr key={p.symbol}>
                    <td>{p.symbol}</td>
                    <td>{pct(p.weight)}</td>
                    <td>{pct(p.risk)}</td>
                    <td>{p.units}</td>
                    <td>{f(p.value)}</td>
                    <td>{f(p.pnl)}</td>
                    <td>{p.excluded}</td>
                  </tr>
                ))}
              </tbody>
            </table>
            <details>
              <summary>Валютный сценарий и эффект ребалансировки</summary>
              <p>В выбранной валюте доходность {pct((1+r.net)/(1+o.fx/100)-1)} при изменении
                рублёвой цены валюты на {o.fx}%. Сценарий пересчитывает весь капитал по конечному курсу.</p>
              <p>С теми же начальными весами и защитой, без плановой ребалансировки,
                доходность {pct(r.passive[0])}, комиссии {f(r.passive[1])} ₽ и оборот {pct(r.passive[2])}.
                Изменение комиссий {f(r.fees-r.passive[1])} ₽.</p>
            </details>
            <p>Целевой резерв {pct(1-r.positions.reduce((sum,p)=>sum+p.weight,0))}.</p>
            {r.positions.map((p,j)=>o.sectors[j][1] > 0 && <p key={p.symbol}>
              {p.symbol}, день {o.sectors[j][1]}, начислено {f(p.dividends)} ₽,
              коэффициент дробления {o.sectors[j][3]}.
            </p>)}
            <p>
              «Исключено» показывает число свечей бумаги без общего интервала для всей корзины. Комиссии{' '}
              {f(r.fees)} ₽. Оборот к стартовому капиталу {pct(r.turnover)}. Доходность после учёта
              инфляции {pct(r.real)}. При изменении последней цены {r.positions[0].symbol} на {o.shock}%
              капитал составил бы {f(r.shocked)} ₽.
            </p>
            <details>
              <summary>Корреляции на периоде подбора</summary>
              <p>Для {r.positions[0].symbol} и {r.positions[1].symbol} коэффициент Спирмена
                {' '}{r.dependence[0] == null ? '—' : f(r.dependence[0])}, Кендалла τ-b
                {' '}{r.dependence[1] == null ? '—' : f(r.dependence[1])}.
                Частичная корреляция с контролем {r.positions[2].symbol}
                {' '}{r.dependence[2] == null ? '—' : f(r.dependence[2])}.</p>
              <h3>Скользящая корреляция, 20 доходностей</h3>
              {r.dependence.slice(3).every(x=>x!==null) && r.dependence.length>4 ?
                <Curve label="Корреляция двух первых бумаг" values={r.dependence.slice(3) as number[]} /> :
                <p>В отдельных окнах нет вариации.</p>}
              <table>
                <thead>
                  <tr>
                    <th>Акция</th>
                    {r.positions.map((p) => (
                      <th key={p.symbol}>{p.symbol}</th>
                    ))}
                  </tr>
                </thead>
                <tbody>
                  {r.positions.map((p) => (
                    <tr key={p.symbol}>
                      <td>{p.symbol}</td>
                      {p.rho.map((v, i) => (
                        <td key={i}>{v == null ? '—' : f(v)}</td>
                      ))}
                    </tr>
                  ))}
                </tbody>
              </table>
            </details>
            <details>
              <summary>Граница портфелей, риск и доходность на одну свечу</summary>
              <table>
                <thead>
                  <tr>
                    <th>Отклонение</th>
                    <th>Средняя доходность</th>
                  </tr>
                </thead>
                <tbody>
                  {r.frontier.map(([m, s], i) => (
                    <tr key={i}>
                      <td>{pct(s)}</td>
                      <td>{pct(m)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </details>
            <details>
              <summary>Эконометрика трёх рядов</summary>
              <h3>DCC-GARCH, первые две бумаги</h3>
              <p>
                {r.dcc.length
                  ? 'Оценка условной корреляции на первый шаг проверки — ' +
                    r.dcc[2].toFixed(3) +
                    '. Параметры α = ' +
                    f(r.dcc[0]) +
                    ', β = ' +
                    f(r.dcc[1]) +
                    '.'
                  : 'Нет устойчивой оценки.'}{' '}
                Нормируем остатки двух GARCH(1,1). Параметры корреляции выбраны на обучении по сетке 0,05
                при сумме не выше 0,95.
              </p>
              <h3>Прогноз однодневной логарифмической доходности {r.positions[0].symbol}</h3>
              <p>
                На каждом шаге доступны только прошлые значения. Внешние факторы — вчерашние доходности
                двух остальных акций. Коэффициенты фиксируются до проверки.
              </p>
              <table>
                <thead>
                  <tr>
                    <th>Модель</th>
                    <th>MAE</th>
                    <th>RMSE</th>
                    <th>Следующая свеча</th>
                  </tr>
                </thead>
                <tbody>
                  {[r.arimax, r.sarimax].map((v, i) => (
                    <tr key={i}>
                      <td>{i ? 'SARIMAX, период 5' : 'ARIMAX(1,1,0)'}</td>
                      {v.length ? (
                        v.slice(0, 3).map((x, k) => <td key={k}>{pct(x)}</td>)
                      ) : (
                        <td colSpan={3}>Оценка недоступна</td>
                      )}
                    </tr>
                  ))}
                </tbody>
              </table>
              <p>
                Модели применяются к логарифмам цен с одним разностным преобразованием. Сезонный
                множитель (1,0,0) с периодом 5. Оценка условным методом наименьших квадратов.
              </p>
              {r.system ? (
                <SystemPanel system={r.system} names={r.positions.map((p) => p.symbol)} />
              ) : (
                <p>Система вырождена. Проверьте, различаются ли цены и доходности.</p>
              )}
            </details>
            <details>
              <summary>Журнал виртуальных исполнений ({r.events.length})</summary>
              <table>
                <thead>
                  <tr>
                    {['МСК', 'Тикер', 'Изменение', 'Цена', 'Комиссия'].map((n) => (
                      <th key={n}>{n}</th>
                    ))}
                  </tr>
                </thead>
                <tbody>
                  {r.events.map(([t, s, n, p, c], i) => (
                    <tr key={i}>
                      <td>{when(t)}</td>
                      <td>{s}</td>
                      <td>{n}</td>
                      <td>{f(p)}</td>
                      <td>{f(c)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </details>
          </article>
        </>
      )}
    </>
  )
}
function Curve({ values, label }: { values: number[]; label?: string }) {
  const lo = Math.min(...values),
    hi = Math.max(...values)
  return (
    <svg viewBox="0 0 720 150" className="plot" role="img" aria-label={label || "Капитал портфеля по общим свечам"}>
      {[lo, hi].map((x, i) => (
        <text key={i} x="0" y={i ? 18 : 139}>
          {f(x)}
        </text>
      ))}
      <polyline
        points={values
          .map(
            (v, i) =>
              92 + (620 * i) / (values.length - 1) + ',' + (138 - (120 * (v - lo)) / (hi - lo || 1)),
          )
          .join(' ')}
      />
    </svg>
  )
}

function SystemPanel({
  system: s,
  names,
}: {
  system: NonNullable<z.infer<typeof schema>['system']>
  names: string[]
}) {
  function table(rows: number[][], headers: string[], label: string) {
    return (
      <table>
        <thead>
          <tr>
            <th>{label}</th>
            {names.map((n) => (
              <th key={n}>{n}</th>
            ))}
          </tr>
        </thead>
        <tbody>
          {rows.map((row, i) => (
            <tr key={i}>
              <td>{headers[i]}</td>
              {row.map((v, k) => (
                <td key={k}>{v.toFixed(5)}</td>
              ))}
            </tr>
          ))}
        </tbody>
      </table>
    )
  }
  return (
    <>
      <p>
        Расчёт по общим датам до начала проверки. Порядок бумаг важен для откликов. Все три ряда должны
        быть положительными.
      </p>
      <h3>VAR(1), логарифмические доходности</h3>
      {table(s.var, names, 'Ряд / лаг')}
      <p>
        Совместный тест Грейнджера для лагов {names[1]} и {names[2]} в уравнении {names[0]}. F ={' '}
        {s.f.toFixed(3)}, p = {s.p.toPrecision(4)}.{' '}
        {s.p < 0.05
          ? 'Нулевая гипотеза о двух нулевых коэффициентах отвергается на уровне 5%.'
          : 'На уровне 5% оснований отвергнуть гипотезу о нулевых коэффициентах недостаточно.'}{' '}
        Это тест прогнозной связи. Причинный эффект он не устанавливает.
      </p>
      <h3>Отклик {names[0]} на один стандартный шок</h3>
      {table(
        s.irf,
        s.irf.map((_, i) => String(i)),
        'Шаг',
      )}
      <p>
        Доли дисперсии ошибки на пятом шаге по разложению Холецкого в порядке таблицы —{' '}
        {s.share.map(pct).join(' / ')}. Доли трёх главных компонент стандартизованных доходностей —{' '}
        {s.pca.map(pct).join(' / ')}.
      </p>
      <h3>Йохансен и VECM</h3>
      <p>
        Логарифмы цен, константа и один лаг разностей. Статистики следа для ранга не выше 0, 1 и 2 —{' '}
        {s.trace.map((v) => f(v)).join(' / ')}. Проверяйте порядок интегрированности перед
        интерпретацией.
      </p>
      <p>
        В учебной VECM условно принят ранг 1. Нормировка по первой бумаге. Ранг не выбирается
        автоматически.
      </p>
      {table([s.beta, s.alpha], ['Связь β', 'Коррекция α'], 'Вектор')}
    </>
  )
}
