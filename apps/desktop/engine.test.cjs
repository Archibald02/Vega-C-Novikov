const { test } = require('node:test')
const assert = require('node:assert/strict')
const path = require('node:path')
const { demo, calculate, parseCandles, validate } = require('./engine.cjs')
const binary = path.resolve(
  __dirname,
  '../../build-desktop',
  process.platform === 'win32' ? 'Release/quant_worker.exe' : 'quant_worker',
)
const options = { symbol: 'DEMO', auto: true, fast: 5, slow: 20, fee: 5, spread: 2, slip: 2 }
test('Reject invalid IPC options before spawn', () => {
  for (const bad of [
    { fast: 1 },
    { fee: Infinity },
    { spread: -1 },
    { auto: 'true' },
    { symbol: '../SBER' },
    { symbol: 'https://example.org' },
  ])
    assert.throws(() => validate({ ...options, ...bad }))
})
test('Only ordered, closed daily MOEX bars pass', () => {
  const data = demo
    .slice(0, 81)
    .map((row) => [
      new Date(row[0] + 10800000).toISOString().slice(0, 10) + ' 00:00:00',
      ...row.slice(2, 7),
    ])
  const doc = { candles: { columns: ['begin', 'open', 'high', 'low', 'close', 'volume'], data } }
  assert.equal(parseCandles(doc, demo[80][1]).length, 80)
  data[20] = data[19]
  assert.throws(() => parseCandles(doc, Date.now()))
})
test('Holdout cannot change fitted windows or training diagnostics', async () => {
  const signal = new AbortController().signal
  const r = await calculate(binary, demo, options, signal)
  assert.equal(r.dates.length, 91)
  assert.equal(r.folds.length, 6)
  assert.equal(r.test.events[0][1], 772)
  const changed = structuredClone(demo)
  for (const bar of changed.slice(389)) for (let i = 2; i < 6; i++) bar[i] *= 1.5
  const next = await calculate(binary, changed, options, signal)
  for (const k of [
    'fast',
    'slow',
    'stress',
    'grid',
    'bootstrap',
    'folds',
    'purged',
    'combinations',
    'selection',
  ])
    assert.deepEqual(next[k], r[k])
  assert.notDeepEqual(next.features, r.features)
})
test('Cancellation refuses a stale response', async () => {
  const c = new AbortController()
  const promise = calculate(binary, demo, options, c.signal)
  c.abort()
  await assert.rejects(promise)
})
test('MOEX snapshots tolerate null book, reject bad prices, dates, and duplicate symbols', () => {
  const { parseQuotes, symbolsValid } = require('./engine.cjs')
  const stamp = '2026-12-13 07:15:09'
  const doc = {
    marketdata: {
      columns: ['BID', 'SECID', 'OFFER', 'LAST', 'SYSTIME', 'LASTTOPREVPRICE'],
      data: [
        [null, 'SBER', null, 276.97, stamp, -0.37],
        [null, 'SBER', null, 275, '2026-12-13 06:15:09', 0],
        [null, 'LKOH', null, null, stamp, 0],
        [null, 'GAZP', null, 1, '2026-02-30 10:00:00', 0],
      ],
    },
  }
  const r = parseQuotes(doc, ['SBER', 'LKOH', 'GAZP'], Date.UTC(2026, 11, 14))
  assert.deepEqual(r, {
    quotes: [{ symbol: 'SBER', stamp, bid: null, ask: null, last: 276.97, change: -0.37 }],
    missing: ['LKOH', 'GAZP'],
  })
  for (const list of [[], ['A', 'A'], ['SBER&'], Array.from({ length: 21 }, (_, i) => String(i))])
    assert.equal(symbolsValid(list), false)
})

const { basket, syntheticSeries } = require('./engine.cjs')
const allocation = {
  demo: true,
  mode: 1,
  view: 1,
  shock: -15,
  loss: 20,
  daily: 5,
  fee: 5,
  rebalance: 20,
  inflation: 2,
  stop: 0,
  symbols: ['AAA', 'BBB', 'CCC'],
}
const runBasket = (params = {}, loader) =>
  basket(binary, { ...allocation, ...params }, !loader, new AbortController().signal, loader)
test('Three-asset model matches independent statsmodels estimates', async () => {
  const r = await runBasket()
  assert.equal(r.train, 384)
  assert.equal(r.days, 96)
  assert.equal(r.times.length, r.equity.length)
  assert.ok(Math.abs(r.cash + r.positions.reduce((s, p) => s + p.value, 0) - r.equity.at(-1)) < 1e-6)
  const near = (vector, ref) => ref.forEach((x, i) => assert.ok(Math.abs(vector[i] - x) < 1e-7))
  near(r.system.trace, [278.5901462123046, 148.2517468278056, 60.811789284750354])
  near(r.system.beta, [1, 0.5632710332491798, -0.24732375458685352])
  near([r.system.f, r.system.p], [0.4987240883108297, 0.6077040720994984])
  assert.ok(Math.abs(r.system.share.reduce((s, v) => s + v, 0) - 1) < 1e-9)
})
test('Portfolio inputs stay offline and all allocations ignore future prices', async () => {
  let calls = 0
  await assert.rejects(
    basket(binary, { ...allocation, demo: false }, true, new AbortController().signal, () => ++calls),
  )
  assert.equal(calls, 0)
  const get = async (s) => structuredClone(syntheticSeries(allocation.symbols.indexOf(s)))
  for (let mode = 0; mode <= 4; mode++) {
    const a = await runBasket({ mode, demo: false }, get)
    const b = await runBasket({ mode, demo: false }, async (s) => {
      const bars = await get(s)
      for (const bar of bars.slice(384)) for (let j = 2; j <= 5; j++) bar[j] *= 1.5
      return bars
    })
    assert.deepEqual(a.system, b.system)
    assert.equal(a.dcc.length, 3)
    assert.deepEqual(a.dcc, b.dcc)
    assert.deepEqual(
      a.positions.map((p) => p.weight),
      b.positions.map((p) => p.weight),
    )
    assert.ok(Math.abs(a.positions.reduce((n, p) => n + p.weight, 0) - 0.8) < 1e-8)
  }
  const swapped = await runBasket({ mode: 2, demo: false, symbols: ['CCC', 'AAA', 'BBB'] }, get)
  assert.deepEqual(
    swapped.positions.map((p) => p.symbol),
    ['CCC', 'AAA', 'BBB'],
  )
  const stopped = await runBasket({ stop: 4 })
  assert.equal(stopped.halt, 'MANUAL_STOP')
  assert.ok(stopped.positions.every((p) => p.units === 0))
})
test('All 35 strategy templates can execute, checked filter settings and selection diagnostics', async () => {
  const run = (rules) =>
    calculate(binary, demo, { ...options, auto: false, rules }, new AbortController().signal)
  const settings = [-1, 0, 0, 0, 0, 0, 0, 0, 0, 5, 1, 30, 0, 5, 0, 70]
  const ref = await run(settings)
  assert.equal(ref.templates.length, 35)
  assert.equal(ref.forecast.arima.length, 6)
  assert.equal(ref.forecast.mid.length, 30)
  for (const [i] of ref.templates) {
    const r = await run([i, ...settings.slice(1)])
    assert.equal(r.test.equity.length, 92)
    assert.deepEqual(r.selection, ref.selection)
  }
  const impossible = await run([-1, 0, 0, 0, 0, 0, 0, 0, 1, 5, 0, 110, 0, 5, 0, 70])
  assert.equal(impossible.test.events.length, 0)
  await assert.rejects(run([200, ...settings.slice(1)]))
})
test('Report excludes unmatched intervals before splitting and retains user order', async () => {
  const symbols = ['ZZZ', 'BBB', 'AAA']
  const r = await runBasket({ demo: false, symbols }, async (s) =>
    syntheticSeries(symbols.indexOf(s)).filter((_, i) => s !== 'BBB' || i !== 18),
  )
  assert.deepEqual(
    r.positions.map((p) => p.symbol),
    symbols,
  )
  assert.deepEqual(
    r.positions.map((p) => p.excluded),
    [1, 0, 1],
  )
  assert.equal(r.days + r.train, 479)
})

test('TQBR catalog accepts only active, unique, well formed equities', () => {
  const { parseCatalog } = require('./engine.cjs')
  const securities = {
    columns: ['STATUS', 'SHORTNAME', 'LOTSIZE', 'SECID'],
    data: [['A','Сбер',10,'SBER'], ['A','Сбер',10,'SBER'], ['N','Газпром',10,'GAZP'],
      ['A','Bad',0,'B'], ['A','Bad',10,'../']],
  }
  assert.deepEqual(parseCatalog({securities}), [{symbol:'SBER',name:'Сбер',lot:10}])
  assert.throws(() => parseCatalog({securities:{columns:[],data:[]}}))
})

const { account, mark, pause, tick } = require('./ledger.ts')
function signal() {
  let a = account()
  for (let i = 1; i <= 20; i++) a = tick(a, i, 80+i)
  return a
}
test('Paper account fills only on later marks, charges costs, rejects duplicates and stops before fills', () => {
  const a = signal()
  assert.equal(a.pending, 'buy')
  assert.equal(a.units, 0)
  assert.equal(tick(a, 20, 999), a)
  assert.equal(tick(a, 19, 1), a)
  const b = tick(a, 21, 110)
  assert.equal(b.units, 227)
  assert.ok(Math.abs(mark(b) - (100000 - 227*110*(1.0003*1.0005-1))) < 1e-8)
  const c = tick(b, 22, 40)
  assert.ok(c.stopped)
  assert.equal(c.units, 227)
  assert.equal(tick(c, 23, 120), c)
  assert.equal(tick(pause(a, 'pause'), 21, 100).units, 0)
  assert.equal(pause(b, 'pause').cash, b.cash)
  assert.equal(pause(b, 'pause').units, b.units)
})
test('Paper sell, emergency halt and memory bounds', () => {
  let a = tick(signal(), 21, 100)
  for (let i = 22; i <= 40; i++) a = tick(a, i, 100 - (i-21)*0.2)
  assert.equal(a.units, 0)
  assert.ok(a.journal.some(e => e.message.includes('Продажа')))
  for (let i = 41; i <= 10000; i++) a = tick(a, i, 95)
  assert.equal(a.count, 10000)
  assert.equal(a.prices.length, 20)
  assert.equal(a.journal.length, 200)
  const stopped = pause(a, 'stop', true)
  assert.equal(tick(stopped,10001,99), stopped)
})

test('Checkpoints restore balances only, never orders, quotes or a halted algorithm', () => {
  const { checkpoint, restore } = require('./ledger.ts')
  const a = tick(signal(),21,110)
  const file = checkpoint(a)
  assert.deepEqual(Object.keys(file).sort(),
    ['allocation','cash','count','fees','format','limit','peak','stopped','symbol','time','units'])
  const b = restore(JSON.parse(JSON.stringify(file)))
  assert.equal(b.cash, a.cash)
  assert.equal(b.units, a.units)
  assert.equal(b.peak, a.peak)
  assert.deepEqual(b.prices, [])
  assert.equal(restore(checkpoint(signal())).pending, null)
  assert.ok(restore(checkpoint(pause(a, 'halt', true))).stopped)
  for (const bad of [{units:-1},{cash:Infinity},{count:0},{time:1},{limit:0},{symbol:'../'}])
    assert.throws(() => restore({...file,...bad}))
})
