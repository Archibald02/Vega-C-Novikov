import { useState } from 'react'
import { z } from 'zod'
import { templateNames } from './templates'

export const riskSettings = [-1, 0, 0, 0, 0, 0, 0, 0, 0, 5, 1, 30, 0, 5, 0, 70]
const numeric = z.number().nullable()
export const forecastSchema = z
  .object({
    train: z.number(),
    arima: z.array(z.array(numeric)),
    sigma: z.array(numeric),
    risk: z.array(numeric),
    low: z.array(z.number()),
    mid: z.array(z.number()),
    high: z.array(z.number()),
  })
  .nullable()
const fmt = (x: number | null, dp = 3) =>
  x === null ? '—' : x.toLocaleString('ru-RU', { maximumFractionDigits: dp })
const pct = (x: number | null) => (x === null ? '—' : fmt(x * 100, 2) + ' %')
const indicators = [
  'Цена',
  'Быстрая SMA',
  'Медленная SMA',
  'EMA',
  'RSI',
  'MACD',
  'Сигнальная линия',
  'Верхняя полоса',
  'Нижняя полоса',
  'ATR',
  'NATR',
  'Z-score',
  'Объём',
]
export function Rules({ values, update, visual }: { visual?: boolean; values: number[]; update: (v: number[]) => void }) {
  function set(i: number, v: number) {
    update(values.map((x, j) => (j === i ? v : x)))
  }
  const choice = (i: number, options: string[], offset = 0) => (
    <select value={values[i]} onChange={(e) => set(i, +e.target.value)}>
      {options.map((n, k) => (
        <option key={k} value={k + offset}>
          {n}
        </option>
      ))}
    </select>
  )
  const field = (i: number, name: string, min: number, max: number) => (
    <label key={i}>
      {name}
      <input
        type="number"
        value={values[i]}
        min={min}
        max={max}
        onChange={(e) => set(i, +e.target.value)}
      />
    </label>
  )
  return (
    <>
      {!visual && <><label>Базовое правило{choice(0, ['Свои периоды SMA', ...templateNames], -1)}</label>
      {[8, 12].map((i) => (
        <div key={i} className="filter">
          <label>
            {i === 8 ? 'Вход' : 'Выход'}
            {choice(i, ['Только основное правило', 'И условие', 'ИЛИ условие'])}
          </label>
          {!!values[i] && (
            <>
              <label>Индикатор{choice(i + 1, indicators, 1)}</label>
              <label>
                Сравнение{choice(i + 2, ['выше', 'ниже', 'пересекает вверх', 'пересекает вниз'])}
              </label>
              {field(i + 3, 'Порог', -100000, 100000)}
            </>
          )}
        </div>
      ))}
      </>}
      <details>
        <summary>Исполнение, стопы и частичная продажа</summary>
        <div className="fields">
          {field(1, 'Стоп, %', 0, 90)}
          {field(2, 'Цель, %', 0, 90)}
          {field(4, 'Задержка, свечей', 0, 10)}
          {field(5, 'Лимит от прошлого объёма, %', 0, 100)}
          {field(6, 'Продать половину при росте, %', 0, 90)}
          {field(7, 'Срок позиции, свечей', 0, 500)}
        </div>
        <label>Если стоп и цель внутри одной свечи{choice(3, ['Сначала стоп', 'Сначала цель'])}</label>
        <p>
          Ноль отключает соответствующее ограничение. Порог частичной продажи проверяется на закрытии.
          Ограничение по объёму моделирует ликвидность приближённо.
        </p>
      </details>
    </>
  )
}
export function Forecast({ data }: { data: z.infer<typeof forecastSchema> }) {
  const [horizon, set] = useState(10)
  if (!data) return <p>Недостаточно данных для оценки моделей.</p>
  const f = data.arima[0]
  return (
    <>
      <p>
        Модели оценены на первых {data.train} свечах и отсортированы по BIC. Ошибки измерены на
        оставшихся данных. Это отдельная проверка прогноза цены.
      </p>
      <article>
        <h2>ARIMA, прогноз следующего закрытия</h2>
        <table>
          <thead>
            <tr>
              {['Порядок', 'AIC', 'BIC', 'MAE', 'RMSE', 'MASE', 'Цена, ₽'].map((k) => (
                <th key={k}>{k}</th>
              ))}
            </tr>
          </thead>
          <tbody>
            {data.arima.map(([p, q, ...rest], i) => (
              <tr key={i}>
                <td>
                  ({p}, 1, {q})
                </td>
                {rest.slice(0, 6).map((v, k) => (
                  <td key={k}>{fmt(v)}</td>
                ))}
              </tr>
            ))}
          </tbody>
        </table>
        <p>
          Меньшие MAE и RMSE означают меньшую ошибку. MASE ниже единицы означает меньшую среднюю ошибку
          относительно масштаба наивного прогноза на обучении.
        </p>
        <details>
          <summary>Диагностика остатков первой модели</summary>
          <p>
            Жарка — Бера {fmt(f[8])}, Льюнг — Бокс {fmt(f[9])}, ARCH LM {fmt(f[10])}. Это статистики
            тестов. Без критических значений они не дают готового вывода.
          </p>
        </details>
      </article>
      <article>
        <h2>Риск и волатильность</h2>
        <div className="grid">
          {['GARCH', 'EGARCH', 'GJR-GARCH'].map((name, i) => (
            <div key={i} className="gain">
              {name}
              <b>{pct(data.sigma[i])}</b>
            </div>
          ))}
        </div>
        <p>
          Оценка волатильности следующей свечи. Исторический VaR 95% составляет {pct(data.risk[0])},
          средний убыток в худших 5% наблюдений — {pct(data.risk[1])}. CUSUM {fmt(data.risk[2])}.
        </p>
      </article>
      <article>
        <h2>Монте-Карло, 1 000 траекторий</h2>
        <p>
          Горизонт в свечах — {horizon}. Модель предполагает независимые нормальные логарифмические
          доходности с постоянной волатильностью по всей истории.
        </p>
        <input
          aria-label="Горизонт прогноза"
          type="range"
          min="1"
          max="30"
          value={horizon}
          onChange={(e) => set(+e.target.value)}
        />
        <div className="grid">
          {[data.low, data.mid, data.high].map((v, i) => (
            <div key={i}>
              {['5%', 'Медиана', '95%'][i]}
              <b>{fmt(v[horizon - 1], 2)} ₽</b>
            </div>
          ))}
        </div>
      </article>
    </>
  )
}
export function Candles({ bars, times }: { bars: number[][]; times: number[] }) {
  const [length, zoom] = useState(60),
    [hover, point] = useState(-1)
  const visible = bars.slice(-length),
    n = visible.length,
    hi = Math.max(...visible.map((v) => v[1])),
    lo = Math.min(...visible.map((v) => v[2])),
    max = Math.max(1, ...visible.map((v) => v[4]))
  const y = (v: number) => 12 + ((hi - v) * 175) / (hi - lo || 1),
    dx = 710 / n
  const index = hover < 0 ? n - 1 : Math.min(n - 1, hover),
    [o, h, l, c, v] = visible[index]
  return (
    <article>
      <div className="row">
        <h2>Дневные свечи и объём</h2>
        <select aria-label="Период графика" value={length} onChange={(e) => zoom(+e.target.value)}>
          {[30, 60, 120, 250, 500].map((x) => (
            <option value={x} key={x}>
              {x} св.
            </option>
          ))}
        </select>
      </div>
      <svg
        viewBox="0 0 800 255"
        className="plot"
        onMouseLeave={() => point(-1)}
        onMouseMove={(e) => {
          const b = e.currentTarget.getBoundingClientRect()
          point(Math.max(0, Math.floor((((e.clientX - b.left) * 800) / b.width - 83) / dx)))
        }}
      >
        <text x="0" y="16">
          {fmt(hi, 2)}
        </text>
        <text x="0" y="189">
          {fmt(lo, 2)}
        </text>
        {visible.map(([a, b, d, f, vol], j) => {
          const x = 83 + (j + 0.5) * dx
          return (
            <g key={j} className={a <= f ? 'up' : 'down'}>
              <path d={'M' + x + ' ' + y(b) + ' V' + y(d)} stroke="currentColor" />
              <rect
                x={x - dx * 0.32}
                y={y(Math.max(a, f))}
                width={dx * 0.64}
                height={Math.max(1, Math.abs(y(a) - y(f)))}
                fill="currentColor"
              />
              <rect
                x={x - dx * 0.32}
                y={248 - (vol * 44) / max}
                width={dx * 0.64}
                height={(vol * 44) / max}
                fill="currentColor"
                opacity=".55"
              />
            </g>
          )
        })}
        <line
          className="guide"
          x1={83 + (index + 0.5) * dx}
          x2={83 + (index + 0.5) * dx}
          y1="4"
          y2="251"
        />
      </svg>
      <small>
        {new Date(times[times.length - n + index]).toLocaleDateString('ru-RU', {
          timeZone: 'Europe/Moscow',
        })}{' '}
        / Открытие {fmt(o)} / Максимум {fmt(h)} / Минимум {fmt(l)} / Закрытие {fmt(c)} / Объём{' '}
        {fmt(v, 0)}
      </small>
    </article>
  )
}
