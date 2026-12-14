import { z } from 'zod'
import { initialVisual, issue, type Visual } from './visual'
import { riskSettings } from './research'

type Rows = Visual['groups'][number]
const groupSchema = z.object({
  expression: z.array(z.number().int().min(-2).max(3)).max(7).default([]),
  all: z.boolean(),
  rules: z.array(z.tuple([z.number(),z.number(),z.number(),z.number(),z.boolean()])).min(1).max(4),
})

// Expand postfix Qt groups to fully parenthesized rows, preserving operand order.
function snapshotRows(input: unknown): Rows {
  const { rules, expression, all } = groupSchema.parse(input)
  const rows = initialVisual().groups[0]
  for (const row of rows) row[4] = 0
  const used = new Set<number>()
  const stack: Rows[] = []
  for (const token of expression.length ? expression : rules.map((_,i)=>i)) {
    if (token >= 0) {
      if (used.has(token) || !rules[token]) throw Error('operand')
      used.add(token)
      const [left,right,op,n,on] = rules[token]
      stack.push([[on ? left : 1,right,op,n,+on,+!all,0,0]])
    } else {
      const b = stack.pop(), a = stack.pop()
      if (!b || !a) throw Error('expression')
      a[0][6]++
      b[0][5] = token === -1 ? 0 : 1
      b[b.length-1][7]++
      stack.push([...a,...b])
    }
  }
  if (used.size !== rules.length || (expression.length && stack.length !== 1)) throw Error('group')
  stack.flat().forEach((row,i)=>{ rows[i]=row })
  return rows
}

// Convert only explicitly supported fields. Historical account state is never executed.
export function importRules(raw: Record<string,unknown>) {
  const snapshot = raw.format === 'QuantPriceLiveSnapshot'
  const c = z.record(z.string(),z.unknown()).parse(snapshot ? raw.config :
    z.object({values:z.unknown()}).parse(raw.parameters).values)
  const value = (key:string, fallback?:number) => {
    const n = c[snapshot ? key : 'study_'+key]
    return z.number().parse(n === undefined ? fallback : n)
  }
  const fraction = (key:string) => Math.round(value(key,0)*(snapshot ? 100 : 1)*1e6)/1e6
  if (c.buy_hold || value('higher_factor',0)) throw Error('unsupported')
  const visual = initialVisual()
  visual.controls = [value('entry_confirmation',1),value('exit_confirmation',1),
    value('cooldown_bars',0),value('window'),fraction('allocation'),
    fraction(snapshot?'drawdown':'max_dd'),fraction('daily')]
  for (const [g,side] of ['entry','exit'].entries()) {
    if (snapshot) {
      visual.groups[g]=snapshotRows(c[side])
      continue
    }
    const nested = value(side+'_expression',0) === 1
    const join = +!z.boolean().parse(c['study_'+side+'_all'])
    visual.groups[g].forEach((_,i)=>{
      const prefix='rule_'+g+'_'+i+'_'
      const enabled=z.boolean().parse(c['study_'+prefix+'enabled'] ?? false)
      visual.groups[g][i]=[enabled?value(prefix+'lhs'):1,value(prefix+'rhs',0),value(prefix+'op',0),
        value(prefix+'value',0),+enabled,nested?value(prefix+'link',0):join,
        nested?value(prefix+'open',0):0,nested?value(prefix+'close',0):0]
    })
  }
  const rules = [-1,fraction('stop'),fraction('target'),snapshot ? +!c.pessimistic : value('ambiguity'),
    value(snapshot?'delay':'signal_delay',0),fraction('participation'),fraction('partial_target'),
    value('max_holding_bars',0),...riskSettings.slice(8)]
  const fast=value('fast'),slow=value('slow')
  const fee=Math.round(value('commission')*(snapshot?10000:100)*1e6)/1e6
  const spread=value('spread'),slip=value('slippage')
  if (issue(visual) || !rules.every(Number.isInteger) ||
      rules.slice(1,8).some((v,i)=>v<0 || v>[90,90,1,10,100,90,500][i]) ||
      ![fast,slow].every(Number.isInteger) || fast<2 || slow>100 || fast>=slow ||
      [fee,spread,slip].some(v=>v<0 || v>100)) throw Error('settings')
  return {visual, rules, fast, slow, fee, spread, slip, auto:false}
}
