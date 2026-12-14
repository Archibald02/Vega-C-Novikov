// Prices are snapshot marks. Only a strictly newer snapshot can fill a pending signal.
type Direction = 'buy' | 'sell' | null
type Entry = { time: number; message: string; price: number; cash: number; units: number }
export function account(symbol = 'DEMO', allocation = 25, limit = 5) {
  return {
    symbol, allocation, limit, cash: 100000, peak: 100000, units: 0, fees: 0,
    last: 0, time: 0, count: 0, pending: null as Direction,
    prices: [] as number[], journal: [] as Entry[], stopped: false,
  }
}
export type Account = ReturnType<typeof account>
export function mark(a: Account) {
  return a.cash + a.units * a.last
}
function record(a: Account, message: string) {
  const entry = { time: a.time, message, price: a.last, cash: a.cash, units: a.units }
  return { ...a, journal: [entry, ...a.journal.slice(0, 199)] }
}
export function pause(a: Account, reason: string, stopped = false): Account {
  if (a.stopped) return a
  return record({ ...a, pending: null, stopped }, reason + (a.pending ? ', сигнал отменён' : ''))
}
export function tick(a: Account, time: number, price: number): Account {
  if (a.stopped || time <= a.time || !Number.isSafeInteger(time) ||
      !Number.isFinite(price) || price < 0.01 || price > 1e12) return a
  const prices = [...a.prices.slice(-19), price]
  let b: Account = { ...a, time, prices, last: price, count: a.count + 1, pending: null }
  const limitHit = () => mark(b) <= b.peak * (1 - b.limit / 100)
  b.peak = Math.max(a.peak, mark(b))
  if (limitHit()) return pause({ ...b, pending: a.pending }, 'Лимит просадки', true)
  const fee = 0.0005
  if (a.pending) {
    const buying = a.pending === 'buy'
    const fill = price * (buying ? 1.0003 : 0.9997)
    const units = buying ? Math.floor(a.cash * a.allocation / 100 / (fill * (1 + fee))) : -a.units
    const cost = Math.abs(units) * fill * fee
    b.cash -= units * fill + cost
    b.fees += cost
    b.units += units
    b = record(b, units ? (buying ? 'Покупка ' : 'Продажа ') + Math.abs(units) +
      ' по ' + fill.toFixed(4) + ' ₽, комиссия ' + cost.toFixed(2) + ' ₽' : 'Лимита на одну акцию не хватает')
    if (limitHit()) return pause(b, 'Лимит просадки после расходов', true)
  }
  if (prices.length < 20) return record(b, 'Набираем наблюдения ' + prices.length + '/20')
  const mean = (n: number) => prices.slice(-n).reduce((x, y) => x + y, 0) / n
  const long = mean(5) > mean(20)
  b.pending = long && !b.units ? 'buy' : !long && b.units ? 'sell' : null
  return record(b, (long ? 'SMA 5 > SMA 20' : 'SMA 5 ≤ SMA 20') +
    (b.pending === 'buy' ? ', купить на следующем снимке' :
      b.pending === 'sell' ? ', продать на следующем снимке' : ', без сделки'))
}

// Explicit checkpoints contain no quote stream or pending instruction.
export function checkpoint(a: Account) {
  const { symbol, allocation, limit, cash, peak, units, fees, count, time, stopped } = a
  return { format: 'qpl.paper.1', symbol, allocation, limit, cash, peak, units, fees, count, time, stopped }
}

export function restore(value: unknown): Account {
  if (!value || typeof value !== 'object') throw Error('input')
  const x = value as ReturnType<typeof checkpoint>
  if (x.format !== 'qpl.paper.1' || typeof x.symbol !== 'string' ||
      !/^[A-Z0-9]{1,12}$/.test(x.symbol) || ![10,25,50,100].includes(x.allocation) ||
      ![1,3,5,10,20].includes(x.limit) || typeof x.stopped !== 'boolean' ||
      ![x.cash,x.peak,x.fees].every(n => Number.isFinite(n) && n >= 0 && n <= 1e15) ||
      x.peak < 100000 || x.cash > x.peak || !Number.isSafeInteger(x.units) ||
      x.units < 0 || x.units > 1e12 || !Number.isSafeInteger(x.count) ||
      x.count < 1 || x.count > 1e9 || !Number.isSafeInteger(x.time) ||
      (x.symbol === 'DEMO' ? x.time !== x.count : x.time <= 0 || x.time > Date.now()))
    throw Error('input')
  const a = account(x.symbol, x.allocation, x.limit)
  return { ...a, cash: x.cash, peak: x.peak, fees: x.fees, units: x.units,
    count: x.count, time: x.time, stopped: x.stopped }
}
