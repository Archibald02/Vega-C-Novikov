import { importRules } from './legacy'
import { Editor, initialVisual, issue, visualSchema, type Visual } from './visual'
import { Paper } from './paper'
import { Portfolio } from './portfolio'
import { Rules, Forecast, Candles, forecastSchema, riskSettings } from './research'
import { templateNames } from './templates'
import { useState, useRef } from 'react'
import { createRoot } from 'react-dom/client'
import { Market } from './market'
import { z } from 'zod'
import './ui.css'

const vector = z.array(z.number()).max(5001)
const model = z.object({
  ratios: z.array(z.number().nullable()).length(4),
  net: z.number(),
  loss: z.number(),
  reasons: z.array(z.string()),
  fees: z.number(),
  turnover: z.number(),
  equity: vector,
  drawdowns: vector,
  events: z.array(vector.length(4)).max(5000),
})
const response = z.object({
  version: z.literal(1),
  test: model,
  signals: vector,
  trace: z.array(z.tuple([z.string(),z.number(),z.number(),z.number(),z.number(),z.number(),z.number(),z.number(),z.number()])).max(5000),
  resampling: z.array(z.number().nullable()).length(6),
  scaling: z.array(z.number().nullable()).length(4),
  scenarios: z.array(z.number().nullable()).max(9),
  relative: z.array(z.number().nullable()).length(7),
  base: model,
  fast: z.number(),
  slow: z.number(),
  start: z.number(),
  dates: vector.min(10),
  regimes: vector,
  regimeParameters: vector,
  quantiles: z.array(vector.length(4)).length(3),
  purged: vector,
  combinations: vector,
  kalman: vector,
  seasonal: vector,
  distributionChecks: z.array(z.number().nullable()).length(5),
  forecast: forecastSchema,
  ohlc: z.array(vector.length(5)),
  templates: z.array(z.tuple([z.number(), z.string(), z.number(), z.number(), z.number()])),
  selection: z.array(z.number().nullable()).length(2),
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
const defaults = {
  rules: riskSettings,
  symbol: 'DEMO',
  auto: true,
  fast: 5,
  slow: 20,
  fee: 5,
  spread: 2,
  slip: 2,
}
type Settings = typeof defaults & { local?: number[][]; visual?: Visual }
declare global {
  interface Window {
    quant: {
      daily: (s: string) => Promise<unknown>
      catalog: () => Promise<unknown>
      quotes: (s: string[]) => Promise<unknown>
      stopQuotes: () => void
      basket: (s: unknown) => Promise<unknown>
      pdf: () => Promise<boolean>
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
const labels = [
  'Начало',
  'Рынок',
  'Стратегия',
  'Результат',
  'Аналитика',
  'Сделки',
  'Устойчивость',
  'Прогноз',
  'Портфель',
  'Проект',
  'Обучение',
  'Счёт',
]
const icons = [
  'M3 10 12 3 21 10V21H15V14H9V21H3Z',
  'M4 3V21 M2 8H6V15H2Z M12 4V19 M10 6H14V12H10Z M20 9V22 M18 12H22V18H18Z',
  'M3 6H10M14 6H21M3 18H14M18 18H21M10 3V9H14V3ZM14 15V21H18V15Z',
  'M3 20V4M3 20H22M6 15L11 10L15 13L21 5',
  'M4 20V14H8V20ZM10 20V4H14V20ZM16 20V9H20V20Z',
  'M5 3H19V21H5ZM8 8H16M8 12H16M8 16H12',
  'M3 4H21V20H3ZM3 12H21M9 4V20M15 4V20',
  'M3 18L10 11L14 14L21 5M14 5H21V12',
  'M3 6H21V21H3ZM8 6V3H16V6M3 12H21M12 10V15',
  'M3 4H10L13 7H21V21H3Z',
  'M12 6Q7 2 2 5V19Q7 16 12 20Q17 16 22 19V5Q17 2 12 6V20',
  'M3 5H20V20H3ZM20 10H13V15H20',
]
function Chart({
  a,
  b = [],
  times,
  loss = false,
  cursor, select,
}: {
  a: number[]
  b?: number[]
  times: number[]
  loss?: boolean
  cursor?: number
  select?: (index: number) => void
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
  const i = cursor ?? (hover >= 0 && hover < a.length ? hover : a.length - 1)
  return (
    <>
      <svg
        className="plot"
        viewBox="0 0 800 244"
        role="img"
        aria-label={loss ? 'Просадка' : 'Динамика в рублях'}
        onClick={select ? (e) => {
          const box = e.currentTarget.getBoundingClientRect()
          const fraction = ((e.clientX - box.left) * 800 / box.width - 82) / 694
          select(Math.round(Math.max(0,Math.min(1,fraction)) * (a.length - 1)))
        } : undefined}
        onMouseMove={(e) => {
          if (select) return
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
const gates: Record<string,string> = {
  'predefined end': 'Закрытие позиции в конце теста',
  halt: 'Торговля остановлена по лимиту',
  'session halt': 'До конца сессии действует ограничение',
  'exit pending': 'Ожидается исполнение выхода',
  'entry pending': 'Ожидается исполнение входа',
  'partial pending': 'Ожидается частичный выход',
  'higher exit blocked': 'Выход заблокирован старшим периодом',
  holding: 'Позиция остаётся открытой',
  cooldown: 'Действует пауза после сделки',
  'entry limit': 'Исчерпан дневной лимит входов',
  'higher entry blocked': 'Вход заблокирован старшим периодом',
  confirmation: 'Ждём подтверждения',
  'no entry condition': 'Условия для входа нет',
}
function Review({ r }: { r: Study }) {
  const [position, move] = useState(0)
  const [notes, update] = useState<Record<number, string>>({})
  const bars = r.features.slice(r.start)
  const times = bars.map(f => f[0]!)
  const index = Math.min(position, bars.length - 1)
  const current = times[index]
  const [gate,before,after,buy,sell,cooldown,entryWait,exitWait,held]=r.trace[index]
  const [open, high, low, close] = r.ohlc[r.start + index]
  const trades = r.test.events.map(([time, units, fill], j) => ({
    time, units, fill, why: reason(r.test.reasons[j] || ''),
  }))
  const preceding = trades.filter(t => t.time < current).at(-1)
  const following = trades.find(t => t.time > current)
  const jump = (time: number) => {
    const next = times.indexOf(time)
    if (next >= 0) move(next)
  }
  const note = notes[index] ?? ''
  return <article>
    <h2>Разбор по дням</h2>
    <p>Выберите день на любом графике или перейдите к сделке. Цена, капитал и просадка
      показаны на закрытии выбранной свечи. Это разбор уже рассчитанной истории.</p>
    <div className="choices">
      <button disabled={!preceding} onClick={() => jump(preceding!.time)}>Предыдущая сделка</button>
      <button disabled={!following} onClick={() => jump(following!.time)}>Следующая сделка</button>
      <strong>{date(current)}, день {index + 1} из {times.length}</strong>
    </div>
    <input className="scrub" type="range" min="0" max={times.length-1} value={index}
      aria-label="День проверки" onChange={e => move(Number(e.target.value))} />
    <strong>Открытие {fmt(open)}, максимум {fmt(high)}, минимум {fmt(low)}, закрытие {fmt(close)} ₽</strong>
    <h3>{gates[gate] || 'Состояние на закрытии'}</h3>
    <p>Позиция до свечи {before} шт., после {after} шт. Срок удержания {held} свечей.
      Подтверждений входа {buy}, выхода {sell}. Пауза {cooldown}, задержка входа {entryWait},
      выхода {exitWait}.</p>
    <p>На закрытии условие входа {(r.signals[index] & 1) ? 'выполнено' : 'не выполнено'},
      выхода {(r.signals[index] & 2) ? 'выполнено' : 'не выполнено'}.
      Подтверждение, лимиты и задержка могут изменить решение. Сделки этого дня могли быть запланированы ранее.</p>
    {trades.filter(t => t.time === current).map((t,j) =>
      <p key={j}>{t.units > 0 ? 'Покупка' : 'Продажа'} {Math.abs(t.units)} шт. по {fmt(t.fill)} ₽, {t.why}</p>)}
    {!trades.some(t => t.time === current) && <p>В этот день исполнений нет.</p>}
    <h3>Цена закрытия, ₽</h3>
    <Chart a={bars.map(f => f[1]!)} times={times} cursor={index} select={move} />
    <h3>Капитал, ₽</h3>
    <Chart a={r.test.equity.slice(1)} b={r.base.equity.slice(1)} times={times} cursor={index} select={move} />
    <h3>Просадка</h3>
    <Chart loss a={r.test.drawdowns.slice(1)} times={times} cursor={index} select={move} />
    <label>Заметка на {date(current)}. До ухода из раздела, максимум 50 дат
      <input value={note} maxLength={200} disabled={!note && Object.keys(notes).length >= 50}
        onChange={e => {
          const next = { ...notes }
          if (e.target.value) next[index] = e.target.value
          else delete next[index]
          update(next)
        }} />
    </label>
    {Object.entries(notes).map(([key, value]) =>
      <p key={key} className="annotation"><button onClick={() => move(Number(key))}>{date(times[+key])}</button> {value}</p>)}
  </article>
}
function Report({
  r,
  tab,
  title,
  choose,
}: {
  r: Study
  tab: number
  title: string
  choose: (id: number) => void
}) {
  const [loss, setLoss] = useState(false)
  const [tax, rate] = useState(0)
  const { test, base } = r
  if (tab === 7)
    return (
      <>
        <Forecast data={r.forecast} />
        <article>
          <h2>Условные квантили логарифмической доходности</h2>
          <p>
            Квантильная регрессия с константой и одним лагом. Наклон ограничен диапазоном от −10 до 10.
            Ошибка рассчитана на последних 20% истории с асимметричными штрафами.
          </p>
          <table>
            <thead>
              <tr>
                <th>Квантиль</th>
                <th>Наклон</th>
                <th>Оценка на шаг</th>
                <th>Ошибка</th>
              </tr>
            </thead>
            <tbody>
              {r.quantiles.map((v, j) => (
                <tr key={j}>
                  <td>{10 + j * 40}%</td>
                  <td>{fmt(v[1], 4)}</td>
                  <td>{pct(v[2])}</td>
                  <td>{fmt(v[3], 6)}</td>
                </tr>
              ))}
            </tbody>
          </table>
          <h3>Фильтр двух режимов волатильности</h3>
          <p>
            Вес режима повышенной волатильности на последней свече — {pct(r.regimes.at(-1) ?? null)}.
            {r.regimeParameters.length === 4 ? <>
              Вероятность перехода из спокойного режима в волатильный за шаг {pct(r.regimeParameters[0])},
              обратного перехода {pct(r.regimeParameters[1])}. Стандартные отклонения доходностей
              {' '}{pct(Math.sqrt(r.regimeParameters[2]))} и {pct(Math.sqrt(r.regimeParameters[3]))}.
              Подбор по правдоподобию на первых 80% истории, сетка из 144 вариантов.
              Вероятность на закрытии учитывает доходность этого дня.
            </> : 'Недостаточно вариации для разделения режимов.'}
          </p>
        </article>
        <article>
          <h2>Сравнение прогнозов логарифмической доходности</h2>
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
              {[r.kalman, r.seasonal].map((v, i) => (
                <tr key={i}>
                  <td>{i ? 'SARIMA (1,1,0) × (1,0,0), период 5' : 'Фильтр Калмана'}</td>
                  {v.length ? (
                    v.slice(0, 3).map((x, k) => <td key={k}>{pct(x)}</td>)
                  ) : (
                    <td colSpan={3}>Нет устойчивой оценки</td>
                  )}
                </tr>
              ))}
            </tbody>
          </table>
          <p>
            Фильтр локального уровня с отношением дисперсий 0,01. Для SARIMA берём логарифмы цен и
            оцениваем параметры на первых 80% данных. Сравнение ведётся на оставшемся участке до
            обновления состояния.
          </p>
        </article>
      </>
    )
  if (tab === 6)
    return (
      <>
        <p>
          Все проверки ниже используют только первые {r.start - 5} свечей. Финальные данные исключены.
        </p>
        <article>
          <details>
            <summary>Случайные даты старта и порядок сделок</summary>
            <p>Для 20 стартов из первой половины периода подбора результат от {pct(r.resampling[0])}
              до {pct(r.resampling[2])}. Медиана {pct(r.resampling[1])}, у удержания {pct(r.resampling[3])}.
              Даты могут повторяться, финиш общий. Начальное значение генератора 42.</p>
            <p>Закрытых сделок {r.resampling[4]}. Переставляем их денежные результаты 200 раз
              без пересчёта размера позиций. Квантиль 95% максимальной просадки по завершённым
              сделкам {pct(r.resampling[5])}. Нужно минимум три сделки.</p>
          </details>
          {r.scenarios.length===9 && <details>
            <summary>Что изменится без лучших сделок</summary>
            <p>На периоде подбора исключено прибыльных входов {r.scenarios[4]}.
              Стратегия пересчитана заново. Такой выбор возможен только задним числом.</p>
            {['Исходные правила','Удержание','Две ступени и скользящий стоп 3%','Без лучших входов'].map((name,i)=>
              <div className="row" key={name}>{name}<b>{pct(r.scenarios[i])}</b></div>)}
            <p>Первая комиссия с неположительным результатом на сетке от 0 до 100 б.п. с шагом 2 б.п.
              {' '}{r.scenarios[5] == null ? 'не найдена' : r.scenarios[5]+' б.п.'}.</p>
            <p>Результаты по состояниям предшествующих 20 свечей. Рост выше 2% — {pct(r.scenarios[6])},
              падение ниже −2% — {pct(r.scenarios[7])}, остальные дни — {pct(r.scenarios[8])}.</p>
          </details>}
          <h2>Риск подбора под историю</h2>
          <div className="row">
            <b>PBO {pct(r.selection[0])}</b>
            <b>Deflated Sharpe {pct(r.selection[1])}</b>
          </div>
          <p>
            Для {r.templates.length} шаблонов PBO показывает долю из 20 разбиений, где победитель
            оказался в нижней половине на дополнении. DSR учитывает число попыток и форму распределения.
            Допущение о независимости похожих правил может искажать оценку.
          </p>
          <details>
            <summary>Разбиения с защитным промежутком</summary>
            <p>
              В каждом из шести блоков отбрасываем по шесть свечей с обоих краёв. Счёт и индикаторы
              каждый раз начинаются заново. Подбираем шаблон по Sharpe вне проверочных блоков.
              Короткие блоки ограничивают выбор шаблонов. В подбор могут попасть более поздние даты.
              Для последовательной проверки используйте walk-forward.
            </p>
            {[r.purged, r.combinations].map((v, i) => (
              <p key={i}>
                {i ? 'Два блока из шести' : 'Один блок из шести'} —{' '}
                {v.length ? v.map((x) => pct(x)).join(' / ') : 'нужно от 300 свечей для подбора'}
              </p>
            ))}
          </details>
          <details>
            <summary>Сравнить шаблоны на обучении</summary>
            <table>
              <thead>
                <tr>
                  <th>Настроить</th>
                  <th>Доходность</th>
                  <th>Просадка</th>
                  <th>Исполнений</th>
                </tr>
              </thead>
              <tbody>
                {r.templates.map(([id, name, net, dd, n]) => (
                  <tr key={id}>
                    <td>
                      <button onClick={() => choose(id)}>{name}</button>
                    </td>
                    <td>{pct(net)}</td>
                    <td>{pct(dd)}</td>
                    <td>{n}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </details>
        </article>
        <article>
          <h2>Чувствительность к периодам SMA</h2>
          <p>Для правил, которые не используют SMA, результат по сетке одинаков.</p>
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
      <>
      <Review r={r} />
      <article>
        <h2>Виртуальные исполнения</h2>
        <p>
          Обычные сигналы исполняются после закрытия с заданной задержкой. Защитные уровни могут
          сработать внутри свечи. Оставшаяся позиция закрывается в конце проверки.
        </p>
        <table>
          <thead>
            <tr>
              <th>Дата МСК</th>
              <th>Операция</th>
              <th>Акции</th>
              <th>Цена, ₽</th>
              <th>Остаток, ₽</th>
              <th>Причина</th>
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
                <td>{reason(test.reasons[j])}</td>
              </tr>
            ))}
          </tbody>
        </table>
        {!test.events.length && <p>Сделок за этот период нет.</p>}
        {test.events.length > 0 && title.startsWith('SMA ') && (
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
      </>
    )
  if (tab === 4)
    return (
      <>
        <article>
          <h2>Цена закрытия, ₽</h2>
          <p>Весь ряд, включая финальный период. {r.features.length} дневных свечей.</p>
          <Chart a={r.features.map((f) => f[1]!)} times={r.features.map((f) => f[0]!)} />
        </article>
        <details>
          <summary>Календарь перерывов между дневными свечами</summary>
          <p>Даты по Москве. Выходные и праздники входят в число пропущенных календарных дней.
            По ценам нельзя установить причину перерыва. Показаны последние 50 интервалов.</p>
          {r.features.slice(1).map((f,i)=>({from:r.features[i][0]!,to:f[0]!}))
            .filter(d=>d.to-d.from>86400000).slice(-50).map(d=>
              <div className="row" key={d.from}>{date(d.from)} – {date(d.to)}
                <b>Дней без свечи {Math.round((d.to-d.from)/86400000)-1}</b></div>)}
        </details>
        <Candles bars={r.ohlc} times={r.features.map((f) => f[0]!)} />
        <div className="cols">
          <article>
            <details>
              <summary>Разброс, выбросы и периодичность</summary>
              <p>Показатель Хёрста по размаху R/S {fmt(r.scaling[0],3)}. На коротких рядах оценка
                нестабильна и не доказывает наличие долгой памяти.</p>
              <p>Хвостовой индекс Хилла {fmt(r.scaling[1],4)}. Оценка 99% квантили потерь
                по логарифмической доходности {pct(r.scaling[2])}. Для оценки нужны хотя бы
                10 превышений порога. Предположение о степенном хвосте может не выполняться.</p>
              {[
                'MAD логдоходностей',
                'Выбросы за 3,5 робастных σ',
                'Энтропия знака, бит',
                'Доля энергии деталей Хаара',
                'Пик периодограммы, свечей',
              ].map((k, i) => (
                <div className="row" key={k}>
                  {k}
                  <b>{fmt(r.distributionChecks[i], i === 1 ? 0 : 4)}</b>
                </div>
              ))}
              <p>
                Пик спектра по окну Ханна показывает наиболее сильное колебание в выборке. Повторение
                цикла не гарантируется.
              </p>
            </details>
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
          <strong>━ {title}</strong>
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
          {r.dates.length}. Разница доходностей правила и удержания составила {fmt(difference)} п. п.
        </p>
        <details>
          <summary>Метрики риска и издержек</summary>
          <label>Условный налог на положительный итог, %
            <input type="number" min="0" max="100" value={tax}
              onChange={e=>rate(Math.min(100,Math.max(0,+e.target.value)))}/>
          </label>
          <p>После условного налога {fmt(test.equity.at(-1)! - Math.max(0,test.equity.at(-1)!-test.equity[0])*tax/100)} ₽.
            Учебный сценарий без вычетов и переноса убытков. Исходные метрики не меняются.</p>
          {['Альфа за свечу','Бета к удержанию','Трейнор за свечу','Омега','Индекс просадок Ulcer',
            'Ошибка следования','Информационное отношение'].map((name,i)=>
            <div className="row" key={name}>{name}<b>{fmt(r.relative[i],5)}</b></div>)}
          <p>Для сравнения берём покупку и удержание. Бета показывает чувствительность к базе,
            ошибка следования измеряет разброс разностей доходностей. Ulcer учитывает глубину
            и продолжительность просадок. Доходности даны в долях за свечу.</p>
          {[
            'Sharpe на свечу',
            'Sortino на свечу',
            'Calmar по годовой доходности',
            'Издержки исполнения, ₽',
          ].map((name, i) => (
            <div className="row" key={name}>
              {name}
              <b>{fmt(test.ratios[i], 3)}</b>
            </div>
          ))}
          <p>
            Безрисковая ставка равна нулю. Стратегия учитывает комиссию отдельно. Прочерк означает, что
            расчёт недоступен.
          </p>
        </details>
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
                <td>{i ? 'Удержание' : 'Правило'}</td>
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
function reason(s: string) {
  if (s.includes('both touched'))
    return s.includes('stop-first') ? 'Два уровня, сначала стоп' : 'Два уровня, сначала цель'
  if (s.startsWith('stop')) return 'Стоп'
  if (s.startsWith('target')) return 'Цель'
  if (s.includes('end of')) return 'Конец периода'
  if (s.includes('PARTIAL')) return 'Частичная продажа'
  if (s.includes('BUY')) return 'Правило входа'
  if (s.includes('time')) return 'Срок позиции'
  return 'Выход из позиции'
}
const project = z
  .object({
    version: z.literal(1),
    options: z
      .object({
        symbol: z.string().regex(/^[A-Z0-9]{1,12}$/),
        auto: z.boolean(),
        fast: z.number().int().min(2).max(100),
        slow: z.number().int().min(2).max(100),
        fee: z.number().min(0).max(100),
        slip: z.number().min(0).max(100),
        spread: z.number().min(0).max(100),
        visual: visualSchema.optional(),
        rules: z.array(z.number().int().min(-100000).max(100000)).length(16),
      })
      .strict(),
  })
  .strict()
function App() {
  const [history, versions] = useState<Array<{options:Settings; title:string; net:number; loss:number; last:number}>>([])
  const [favorites, remember] = useState('')
  const [tab, go] = useState(0),
    [dark, theme] = useState(false),
    [o, edit] = useState<Settings>(defaults)
  const [result, set] = useState<Study>(),
    [busy, working] = useState(false),
    [error, fail] = useState('')
  const [seen, mark] = useState(false),
    revision = useRef(0),
    opened = useRef(new Set<string>())
  const change = (x: Partial<Settings>) => {
    edit({ ...o, ...(x === defaults ? { visual: undefined } : {}), ...x, ...(x.symbol !== undefined ? { local: undefined } : {}) })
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
        r.ohlc.length !== r.features.length || r.signals.length !== r.dates.length ||
        r.trace.length !== r.dates.length ||
        [r.base, r.test].some(
          (m) => m.equity.length !== r.dates.length + 1 || m.drawdowns.length !== m.equity.length,
        )
      )
        throw Error()
      const key = (options.local ? chosen : options.symbol) + '-' + r.dates.at(-1)
      mark(opened.current.has(key))
      if (opened.current.size >= 256 && !opened.current.has(key))
        opened.current.delete(opened.current.values().next().value!)
      opened.current.add(key)
      if (!options.local) versions(old=>[{
        options, title: options.symbol+' / '+(options.auto ? 'Автоподбор' : options.visual ? 'Вложенные правила' :
          templateNames[options.rules[0]] || 'SMA')+' '+r.fast+'/'+r.slow,
        net:r.test.net, loss:r.test.loss, last:r.dates.at(-1)!
      },...old.slice(0,11)])
      set(r)
      go(3)
    } catch {
      if (id === revision.current) fail(errors.format)
    } finally {
      if (id === revision.current) working(false)
    }
  }
  const [legacy, offer] = useState<ReturnType<typeof importRules>>()
  const [series, listSeries] = useState<Record<string,number[][]>>({})
  const [chosen, selectSeries] = useState('')
  function useSeries(name: string, data: number[][]) {
    selectSeries(name)
    edit({ ...defaults, symbol: 'LOCAL', local: data })
    set(undefined)
    fail('')
  }
  const [notice, notify] = useState('')
  function choose(id: number) {
    change({ auto: false, visual: undefined, rules: [id, ...riskSettings.slice(1)], fast: 5, slow: 20 })
    go(2)
  }
  const title =
    !o.auto && o.visual ? 'Вложенные условия' : o.auto || o.rules.every((x, i) => x === riskSettings[i])
      ? 'SMA ' + result?.fast + '/' + result?.slow
      : o.rules[8] || o.rules[12] || o.rules[4]
        ? 'Свой набор правил'
        : templateNames[o.rules[0]] || 'Свой набор правил'
  async function openFile(file: File) {
    try {
      if (file.size > 8388608) throw Error()
      const raw = JSON.parse(await file.text())
      if (raw?.format === 'QuantPriceLive' || raw?.format === 'QuantPriceLiveSnapshot') {
        let compatible: ReturnType<typeof importRules> | undefined
        try { compatible = importRules(raw) } catch { /* Unsupported rules leave prices available. */ }
        if (raw.format === 'QuantPriceLive' && raw.schema === 1 && !raw.series && compatible) {
          listSeries({})
          offer(undefined)
          edit({...defaults,...compatible})
          set(undefined)
          fail('')
          notify('Настройки Qt открыты на ДЕМО. Проверьте правила и параметры риска перед запуском.')
          go(2)
          return
        }
        const selected =
          raw.format === 'QuantPriceLive' &&
          raw.schema === 1 &&
          typeof raw.selected === 'string' &&
          Object.hasOwn(raw.series, raw.selected)
            ? raw.series[raw.selected]
            : raw.format === 'QuantPriceLiveSnapshot' && [5, 6, 7, 8].includes(raw.schema)
              ? raw.bars
              : null
        const local = z.array(vector.length(8)).min(80).max(5000).parse(selected)
        if (local.some((b) => b[1] - b[0] !== 86400000)) throw Error()
        if (raw.format === 'QuantPriceLive' && (!/^[A-Z0-9._-]{1,32}$/i.test(raw.selected) ||
            Object.keys(raw.series).length > 20)) throw Error()
        const rows: Record<string,number[][]> = Object.create(null)
        const name = raw.format === 'QuantPriceLive' ? raw.selected : 'Снимок'
        rows[name] = local
        if (raw.format === 'QuantPriceLive') {
          for (const [symbol, values] of Object.entries(raw.series).slice(0, 20)) {
            if (symbol === name || !/^[A-Z0-9]{1,12}$/.test(symbol)) continue
            const parsed = z.array(vector.length(8)).min(80).max(5000).safeParse(values)
            if (parsed.success && parsed.data.every(b => b[1] - b[0] === 86400000))
              rows[symbol] = parsed.data
          }
        }
        offer(compatible)
        listSeries(rows)
        useSeries(name, local)
        notify(
          'Открыты дневные свечи. Проверьте источник. Результаты, состояние счёта и целостность снимка не подтверждены.',
        )
        go(2)
        return
      }
      const x = project.parse(raw).options
      if (
        x.symbol === 'LOCAL' ||
        x.fast >= x.slow ||
        x.rules[0] < -1 ||
        x.rules[0] >= templateNames.length ||
        (window.quant.offline && x.symbol !== 'DEMO')
      )
        throw Error()
      listSeries({})
      change({ ...x, visual: x.visual })
      go(2)
    } catch {
      notify(
        'Неподдерживаемый файл. Выберите настройки Electron v1, дневной проект Qt или снимок с 80–5000 свечами.',
      )
    }
  }
  function save() {
    const data = URL.createObjectURL(
      new Blob([JSON.stringify({ version: 1, options: { ...o, local: undefined } }, null, 2)], {
        type: 'application/json',
      }),
    )
    const a = document.createElement('a')
    a.href = data
    a.download = 'strategy.qpl-settings.json'
    a.click()
    setTimeout(() => URL.revokeObjectURL(data), 2000)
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
          <button
            key={i}
            disabled={busy}
            aria-current={tab === i}
            onClick={() => {
              go(i)
              window.scrollTo(0, 0)
            }}
          >
            <svg viewBox="0 0 24 24">
              <path d={icons[i]} />
            </svg>
            {s}
          </button>
        ))}
        <footer>
          <button onClick={() => theme(!dark)}>{dark ? '☀ Светлая тема' : '◐ Тёмная тема'}</button>
          <small>8.0 beta 1 / C++17</small>
        </footer>
      </aside>
      <main>
        <div className="top">
          <span className="badge">
            {tab === 11 ? 'Счёт / Учебная модель' : tab === 8
              ? 'Портфель / Учебная модель'
              : o.local && tab !== 1
                ? 'ЛОКАЛЬНЫЙ РЯД / источник не проверен'
                : tab === 1 && !window.quant.offline
                  ? 'Рынок / MOEX ISS с задержкой'
                  : demo
                    ? 'ДЕМО / Синтетические цены'
                    : 'MOEX ISS / С задержкой'}
          </span>
          <span>Только виртуальные сделки</span>
          <button
            disabled={busy}
            onClick={async () => {
              const ok = await window.quant.pdf()
              notify(ok ? 'PDF сохранён' : 'PDF не создан. Выберите новое имя файла.')
            }}
          >
            Сохранить PDF
          </button>
        </div>
        <div className="body">
          <h1>{tab === 0 ? 'Проверим стратегию на истории' : labels[tab]}</h1>
          {notice && (
            <div role="status">
              {notice} <button onClick={() => notify('')}>Закрыть</button>
            </div>
          )}
          <Paper visible={tab === 11 && !busy} errors={errors} />
          {busy ? (
            <article role="status">
              <h2>{demo || o.local ? 'Проверяем стратегию…' : 'Загружаем закрытые свечи и считаем…'}</h2>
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
              {error && tab < 8 && (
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
              {(tab === 2 || tab === 9) && Object.keys(series).length > 0 && (
                <article>
                  <h2>Дневные ряды из файла Qt</h2>
                  {legacy && o.local ? <>
                    <p>Можно перенести условия, периоды, процентную комиссию, спред и проскальзывание.
                      Капитал, лот, шаг, риск на сделку и доля частичного выхода остаются стандартными для Electron.
                      Расчёт будет выполнен заново на отложенном участке.</p>
                    <button onClick={()=>{ change(legacy); go(2); notify('Настройки Qt применены. Проверьте условия перед запуском.') }}>Применить правила Qt</button>
                  </> : <p>Для переноса условий нужен совместимый набор правил и активный локальный ряд.</p>}
                  <p>При выборе ряда параметры стратегии сбросятся. Источник и подлинность данных не проверены.</p>
                  <div className="choices">
                    {Object.entries(series).map(([name, data]) =>
                      <button key={name} disabled={!!o.local && chosen === name}
                        onClick={() => { useSeries(name, data); go(2) }}>{name} ({data.length})</button>)}
                    <button onClick={() => { listSeries({}); change(defaults) }}>Закрыть файл</button>
                  </div>
                </article>
              )}
              {tab === 1 && !window.quant.offline && (
                <Market favorites={favorites} remember={remember}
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
                  <h2>
                    {o.local ? chosen : o.symbol} /{' '}
                    {o.visual && !o.auto ? 'Вложенные условия' : o.auto || o.rules[0] === -1 ? 'Пересечение SMA' : templateNames[o.rules[0]]}
                  </h2>
                  <p>
                    Начальный капитал 100 000 ₽. В автоматическом режиме покупаем после пересечения
                    средних снизу вверх и продаём при обратном пересечении. Для своего правила выключите
                    подбор.
                  </p>
                  <label>
                    <input
                      type="checkbox"
                      checked={o.auto}
                      onChange={(e) => change({ auto: e.target.checked })}
                    />{' '}
                    Подобрать периоды на первых 80% истории
                  </label>
                  {!o.auto && <>
                    <label><input type="checkbox" checked={!!o.visual} onChange={e=>change({
                      visual: e.target.checked ? initialVisual() : undefined,
                      rules: [-1,...o.rules.slice(1,8),...riskSettings.slice(8)]
                    })}/> Вложенные условия вместо шаблона</label>
                    {o.visual && <Editor v={o.visual} edit={visual=>change({visual})}/>}
                    <Rules visual={!!o.visual} values={o.rules} update={(rules) => change({ rules })} />
                  </>}
                  <div className="fields">
                    {(['fast', 'slow', 'fee', 'spread', 'slip'] as const).map((k, i) =>
                      i < 2 && (o.auto || o.rules[0] >= 0) ? null : (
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
                  <button className="primary" disabled={!o.auto && !!o.visual && !!issue(o.visual)} onClick={() => run(o)}>
                    Проверить стратегию
                  </button>
                </article>
              )}
              {tab === 8 && <Portfolio errors={errors} />}
              {tab === 9 && (
                <article>
                  {history.length>0 && <details>
                    <summary>Версии стратегий за сеанс ({history.length})</summary>
                    <p>Последние 12 расчётов для ДЕМО и MOEX. Различия показаны относительно текущих
                      настроек. При повторном запросе история MOEX может измениться.</p>
                    {history.map((h,i)=>{
                      const names: Record<string,string> = {symbol:'бумага',auto:'подбор',fast:'быстрая SMA',
                        slow:'медленная SMA',fee:'комиссия',spread:'спред',slip:'проскальзывание',
                        rules:'правила и исполнение',visual:'вложенные условия'}
                      const diff=(Object.keys(names) as (keyof Settings)[]).filter(k=>
                        JSON.stringify(o[k])!==JSON.stringify(h.options[k])).map(k=>names[k])
                      return <article key={i}>
                        <b>{h.title}</b>
                        <p>До {date(h.last)}, доходность {pct(h.net)}, просадка {pct(h.loss)}.</p>
                        <p>{diff.length ? 'Отличаются '+diff.join(', ') : 'Настройки совпадают'}</p>
                        <button onClick={()=>{edit(h.options); set(undefined); fail(''); go(2)}}>Восстановить настройки</button>
                      </article>
                    })}
                    <button onClick={()=>versions([])}>Очистить версии</button>
                  </details>}
                  <h2>Настройки стратегии</h2>
                  <p>
                    Файл содержит тикер, параметры правила и издержки. Цены и ключи в него не входят. При
                    открытии данные не запрашиваются автоматически.
                  </p>
                  <button className="primary" disabled={!!o.local} onClick={save}>
                    Сохранить настройки
                  </button>
                  <label>
                    Открыть настройки, дневной проект Qt или снимок
                    <input
                      type="file"
                      accept=".json"
                      onChange={(e) => {
                        const f = e.target.files?.[0]
                        if (f) openFile(f)
                      }}
                    />
                  </label>
                  <p>
                    Из Qt можно выбрать дневной ряд для нового расчёта. Для полного воспроизведения старого
                    проекта используйте 7.x. Для экспорта открытой страницы нажмите «Сохранить PDF».
                  </p>
                </article>
              )}
              {tab === 10 && (
                <article>
                  <h2>Три практических задания</h2>
                  <h3>1. Проверьте риски</h3>
                  <p>
                    Запустите пример и сравните просадки. Почему меньшая просадка не означает прибыль?
                  </p>
                  <button onClick={() => run(defaults)}>Запустить пример</button>
                  <h3>2. Измените расходы</h3>
                  <p>
                    Удвойте комиссию в «Стратегии» и сравните итоговые суммы. Повторная проверка того же
                    периода уже не независима.
                  </p>
                  <button onClick={() => go(2)}>Изменить комиссию</button>
                  <h3>3. Соберите портфель</h3>
                  <p>
                    Сравните равные доли с HRP. Изучите, чем отличается доля капитала от вклада в риск.
                  </p>
                  <button onClick={() => go(8)}>Перейти к портфелю</button>
                </article>
              )}
              {tab >= 3 &&
                tab <= 7 &&
                (result ? (
                  <>
                    <div className="context">
                      {o.local ? chosen : o.symbol} / {title} / Проверка МСК, до правой границы /{' '}
                      {date(result.features[result.start][0]!)} – {date(result.dates.at(-1)!)}{' '}
                      {seen && ' / Повторная проверка'}
                    </div>
                    <Report key={tab} r={result} tab={tab} title={title} choose={choose} />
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
