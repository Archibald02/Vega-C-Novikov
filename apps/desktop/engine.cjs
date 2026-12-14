const { spawn } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')
const https = require('node:https')
const tls = require('node:tls')
const { X509Certificate } = require('node:crypto')
const root = fs.existsSync(path.join(__dirname, 'example.sma'))
  ? __dirname
  : path.resolve(__dirname, '../..')
const example = path.join(root, root === __dirname ? 'example.sma' : 'docs/defense/example.sma')
const pem = path.join(
  root,
  root === __dirname ? 'moex.pem' : 'app/certificates/russian_trusted_root_ca.pem',
)
const demo = fs
  .readFileSync(example, 'utf8')
  .trim()
  .split(/\r?\n/)
  .slice(3)
  .map((s) => s.split(/\s+/).map(Number))
const day = 86400000
function parseCandles(doc, now) {
  const { columns, data } = doc.candles
  const fields = ['begin', 'open', 'high', 'low', 'close', 'volume'].map((k) => columns.indexOf(k))
  if (fields.includes(-1) || !Array.isArray(data) || data.length > 500) throw Error('format')
  const bars = []
  for (const row of data) {
    if (!Array.isArray(row)) throw Error('format')
    const [date, ...prices] = fields.map((i) => row[i])
    if (typeof date !== 'string' || !/^\d{4}-\d\d-\d\d 00:00:00$/.test(date)) throw Error('format')
    const t = Date.parse(date.slice(0, 10) + 'T00:00:00+03:00')
    if (
      !Number.isFinite(t) ||
      new Date(t + 10800000).toISOString().slice(0, 10) !== date.slice(0, 10) ||
      !prices.every(Number.isFinite) ||
      t <= (bars.at(-1)?.[0] ?? 0)
    )
      throw Error('format')
    if (t + day <= now - 1200000) bars.push([t, t + day, ...prices, 10800])
  }
  if (bars.length < 80) throw Error('short')
  return bars
}
function history(symbol, signal) {
  if (!/^[A-Z0-9]{1,12}$/.test(symbol)) throw Error('input')
  const now = Date.now()
  const date = (n) => new Date(now + 10800000 - n * day).toISOString().slice(0, 10)
  const url =
    'https://iss.moex.com/iss/engines/stock/markets/shares/boards/TQBR/securities/' +
    symbol +
    '/candles.json?iss.meta=off&interval=24&limit=500&from=' +
    date(365) +
    '&till=' +
    date(0)
  return request(url, signal, (doc) => parseCandles(doc, now))
}
function request(url, signal, parse) {
  const ca = fs.readFileSync(pem, 'utf8')
  if (
    new X509Certificate(ca).fingerprint256.replaceAll(':', '').toLowerCase() !==
    'd26d2d0231b7c39f92cc738512ba54103519e4405d68b5bd703e9788ca8ecf31'
  )
    throw Error('tls')
  return new Promise((resolve, reject) => {
    const req = https.get(url, { signal, agent: false, ca: [...tls.rootCertificates, ca] }, (res) => {
      res.on('error', reject)
      if (res.statusCode !== 200) {
        reject(Error(res.statusCode === 429 ? 'limit' : 'http'))
        res.destroy()
        return
      }
      const chunks = []
      let bytes = 0
      res.on('data', (chunk) => {
        bytes += chunk.length
        if (bytes > 512 * 1024) res.destroy(Error('format'))
        else chunks.push(chunk)
      })
      res.on('end', () => {
        try {
          resolve(parse(JSON.parse(Buffer.concat(chunks).toString())))
        } catch (e) {
          reject(Error(e.message === 'short' ? 'short' : 'format'))
        }
      })
    })
    req.on('error', reject)
  })
}
function validate(o) {
  if (
    !o ||
    typeof o.symbol !== 'string' ||
    !/^[A-Z0-9]{1,12}$/.test(o.symbol) ||
    typeof o.auto !== 'boolean' ||
    ![o.fast, o.slow].every(Number.isInteger) ||
    o.fast < 2 ||
    o.slow > 100 ||
    o.fast >= o.slow ||
    ![o.fee, o.spread, o.slip].every((x) => Number.isFinite(x) && x >= 0 && x <= 100)
  )
    throw Error('input')
}
function calculate(binary, bars, o, signal) {
  validate(o)
  signal.throwIfAborted()
  const split = Math.floor(bars.length * 0.8)
  const input =
    [
      'QPL-SMA-1',
      [o.symbol, bars.length, split, 5].join(' '),
      [100000, o.fee / 10000, 0, o.spread, o.slip, 1, 1, 0.01].join(' '),
      ...bars.map((b) => b.join(' ')),
    ].join('\n') + '\n'
  const args = o.auto ? ['v1'] : ['v1', String(o.fast), String(o.slow)]
  if (!o.auto && o.rules !== undefined) {
    if (
      !Array.isArray(o.rules) ||
      o.rules.length !== 16 ||
      o.rules.some((x) => !Number.isSafeInteger(x) || Math.abs(x) > 100000)
    )
      throw Error('input')
    args[0] = 'v2'
    args.push(o.rules.join(' '))
    if (o.visual) {
      const {controls, groups, friction = [0,0,0]} = o.visual
      const valid = (row,n) => Array.isArray(row) && row.length === n && row.every(Number.isFinite)
      if (o.rules[0] !== -1 || o.rules[8] || o.rules[12] || !valid(controls,7) || !valid(friction,3) ||
          !Array.isArray(groups) || groups.length !== 2 || groups.some(g =>
            !Array.isArray(g) || g.length !== 4 || g.some(row => !valid(row,8)))) throw Error('input')
      args[0] = 'v3'
      args.push([...controls.map((v,i) => i < 4 ? v : v/100), friction[0]/100,friction[1],friction[2]/100,...groups.flat(2)].join(' '))
    }
  }
  return execute(binary, args, input, signal)
}
function execute(binary, args, input, signal) {
  signal.throwIfAborted()
  return new Promise((resolve, reject) => {
    const child = spawn(binary, args, { signal, windowsHide: true, stdio: ['pipe', 'pipe', 'ignore'] })
    const output = []
    let bytes = 0
    child.on('error', reject)
    child.stdin.on('error', () => {
      child.kill()
      reject(Error('worker'))
    })
    child.stdout.on('data', (chunk) => {
      bytes += chunk.length
      if (bytes > 4 * 1024 * 1024) child.kill()
      else output.push(chunk)
    })
    child.on('close', (code) => {
      if (code !== 0 || signal.aborted || bytes > 4 * 1024 * 1024) return reject(Error('worker'))
      try {
        resolve(JSON.parse(Buffer.concat(output).toString()))
      } catch {
        reject(Error('worker'))
      }
    })
    child.stdin.end(input)
  })
}
module.exports = { demo, parseCandles, history, validate, calculate }

function symbolsValid(symbols) {
  return (
    Array.isArray(symbols) &&
    symbols.length > 0 &&
    symbols.length <= 20 &&
    symbols.every((s) => typeof s === 'string' && /^[A-Z0-9]{1,12}$/.test(s)) &&
    new Set(symbols).size === symbols.length
  )
}
function parseQuotes(doc, symbols, now) {
  const { columns, data } = doc.marketdata
  if (!Array.isArray(columns) || !Array.isArray(data) || data.length > 500) throw Error('format')
  const [id, last, bid, ask, change, time] = [
    'SECID',
    'LAST',
    'BID',
    'OFFER',
    'LASTTOPREVPRICE',
    'SYSTIME',
  ].map((k) => columns.indexOf(k))
  if ([id, last, time].includes(-1)) throw Error('format')
  const price = (v) => (Number.isFinite(v) && v > 0 && v <= 1e12 ? v : null)
  const result = new Map()
  let rejected = 0, duplicates = 0
  for (const row of data) {
    if (!Array.isArray(row)) { rejected++; continue }
    const symbol = row[id],
      stamp = row[time]
    if (!symbols.includes(symbol)) continue
    if (
      !price(row[last]) ||
      typeof stamp !== 'string' ||
      !/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d$/.test(stamp)
    ) { rejected++; continue }
    const t = Date.parse(stamp.replace(' ', 'T') + '+03:00')
    if (
      !Number.isFinite(t) ||
      t > now + 300000 ||
      t < 0 ||
      new Date(t + 10800000).toISOString().slice(0, 19).replace('T', ' ') !== stamp
    ) { rejected++; continue }
    if (result.has(symbol)) duplicates++
    if (result.has(symbol) && result.get(symbol).stamp >= stamp) continue
    result.set(symbol, {
      symbol,
      last: row[last],
      bid: price(row[bid]),
      ask: price(row[ask]),
      change: Number.isFinite(row[change]) ? row[change] : null,
      stamp,
    })
  }
  return {
    quotes: symbols.filter((s) => result.has(s)).map((s) => result.get(s)),
    rejected, duplicates,
    missing: symbols.filter((s) => !result.has(s)),
  }
}
function quotes(symbols, signal) {
  if (!symbolsValid(symbols)) throw Error('symbols')
  const url =
    'https://iss.moex.com/iss/engines/stock/markets/shares/boards/TQBR/securities.json?iss.meta=off&iss.only=marketdata&marketdata.columns=SECID,LAST,BID,OFFER,LASTTOPREVPRICE,SYSTIME&securities=' +
    symbols.join(',')
  return request(url, signal, (doc) => parseQuotes(doc, symbols, Date.now()))
}
module.exports.quotes = quotes
module.exports.parseQuotes = parseQuotes
module.exports.symbolsValid = symbolsValid

function syntheticSeries(index) {
  if (index === 0) return demo
  return demo.map(([t, end, o, h, l, c, v, offset], i) => {
    const factor =
      (index === 1 ? 1.3 : 0.8) *
      Math.exp(0.08 * Math.sin(i * (index === 1 ? 0.137 : 0.235)) + 0.025 * Math.cos(i * 0.581 * index))
    return [t, end, o * factor, h * factor, l * factor, c * factor, v, offset]
  })
}
async function basket(binary, o, offline, signal, fetchBars = history) {
  if (
    !o ||
    typeof o.demo !== 'boolean' ||
    !Array.isArray(o.symbols) ||
    o.symbols.length !== 3 ||
    !symbolsValid(o.symbols) ||
    !['mode', 'view', 'shock', 'inflation', 'rebalance', 'loss', 'daily', 'fee', 'stop'].every((k) =>
      Number.isSafeInteger(o[k]),
    ) ||
    o.fee < 0 ||
    o.fee > 100 ||
    o.rebalance > 500 ||
    o.loss < 1 ||
    o.loss > 100 ||
    o.daily < 1 ||
    o.daily > 100
  )
    throw Error('input')
  if (offline && !o.demo) throw Error('offline')
  const input = [
    [
      o.mode,
      o.view,
      o.shock,
      o.inflation,
      o.rebalance,
      o.loss / 100,
      o.daily / 100,
      o.fee / 10000,
      o.stop,
    ].join(' '),
  ]
  if (o.sectors) {
    if (!Array.isArray(o.sectors) || o.sectors.length !== 3 ||
        ![o.cap,o.groupCap].every(Number.isInteger) || o.cap < 1 || o.cap > 80 ||
        o.groupCap < 0 || o.groupCap > 100 || o.sectors.some(row => !Array.isArray(row) ||
          row.length !== 4 || !row.every(Number.isFinite) ||
          ![row[0],row[1],row[3]].every(Number.isInteger))) throw Error('input')
    input.push([o.cap/100, o.groupCap/100].join(' '))
  }
  for (let i = 0; i < 3; i++) {
    signal.throwIfAborted()
    const symbol = o.demo ? ['DEMOA', 'DEMOB', 'DEMOC'][i] : o.symbols[i]
    const bars = o.demo ? syntheticSeries(i) : await fetchBars(symbol, signal)
    input.push(symbol + ' ' + bars.length)
    if (o.sectors) input.push(o.sectors[i].join(' '))
    input.push(...bars.map((b) => b.join(' ')))
  }
  return execute(binary, [o.sectors ? 'basket2' : 'basket1'], input.join('\n') + '\n', signal)
}
module.exports.basket = basket
module.exports.syntheticSeries = syntheticSeries

function parseCatalog(doc) {
  const { columns, data } = doc.securities
  if (!Array.isArray(columns) || !Array.isArray(data) || data.length > 1500) throw Error('format')
  const [id, name, lot, status] = ['SECID', 'SHORTNAME', 'LOTSIZE', 'STATUS'].map(k => columns.indexOf(k))
  if ([id, name, lot, status].includes(-1)) throw Error('format')
  const items = new Map()
  for (const row of data) {
    if (!Array.isArray(row) || row[status] !== 'A' || !symbolsValid([row[id]]) ||
        typeof row[name] !== 'string' || !row[name].trim() || row[name].length > 120 ||
        !Number.isSafeInteger(row[lot]) || row[lot] < 1) continue
    items.set(row[id], { symbol: row[id], name: row[name], lot: row[lot] })
  }
  return Array.from(items.values()).sort((a,b) => a.symbol.localeCompare(b.symbol))
}
module.exports.parseCatalog = parseCatalog
module.exports.catalog = signal => request(
  'https://iss.moex.com/iss/engines/stock/markets/shares/boards/TQBR/securities.json?iss.meta=off&iss.only=securities&securities.columns=SECID,SHORTNAME,LOTSIZE,STATUS',
  signal, parseCatalog)
