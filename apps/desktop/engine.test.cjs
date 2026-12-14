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
  for (const k of ['fast', 'slow', 'stress', 'grid', 'bootstrap', 'folds'])
    assert.deepEqual(next[k], r[k])
  assert.notDeepEqual(next.features, r.features)
})
test('Cancellation refuses a stale response', async () => {
  const c = new AbortController()
  const promise = calculate(binary, demo, options, c.signal)
  c.abort()
  await assert.rejects(promise)
})
