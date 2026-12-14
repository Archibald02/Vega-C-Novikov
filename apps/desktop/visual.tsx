import { z } from 'zod'

const integer = (a:number, b:number) => z.number().int().min(a).max(b)
const row = z.tuple([integer(1,13), integer(0,13), integer(0,3), z.number().min(-1e12).max(1e12),
  integer(0,1), integer(0,1), integer(0,3), integer(0,3)])
export const visualSchema = z.object({
  controls: z.tuple([integer(1,50), integer(1,50), integer(0,500), integer(2,500),
    integer(1,100), integer(1,100), integer(1,100)]),
  friction: z.tuple([integer(0,100),integer(0,500),integer(0,100)]).optional(),
  groups: z.array(z.array(row).length(4)).length(2),
})
export type Visual = z.infer<typeof visualSchema>
const names = ['Число','Цена','Быстрая SMA','Медленная SMA','EMA','RSI','MACD','Сигнал MACD',
  'Верхняя полоса','Нижняя полоса','ATR','NATR','Z-score','Объём']
const ops = ['выше','ниже','пересекает вверх','пересекает вниз']
export function initialVisual(): Visual {
  return {
    controls: [1,1,0,20,100,100,100],
    groups: [2,3].map(op => [[2,3,op,0,1,0,0,0],[5,0,1,70,0,0,0,0],
      [1,4,0,0,0,0,0,0],[13,0,0,1000,0,0,0,0]]),
  }
}
export function issue(v: Visual) {
  if (!visualSchema.safeParse(v).success) return 'Проверьте границы числовых полей.'
  for (const rows of v.groups) {
    if (!rows.some(r => r[4])) return 'Для входа и выхода нужно хотя бы одно активное условие.'
    let depth = 0
    for (const r of rows) {
      depth += r[6]
      if (depth > 3) return 'Разрешено до трёх уровней вложенности.'
      depth -= r[7]
      if (depth < 0) return 'Лишняя закрывающая скобка.'
    }
    if (depth) return 'Закройте все скобки.'
  }
  return ''
}
function explain(rows: Visual['groups'][number]) {
  const active = rows.filter(r=>r[4])
  const text = rows.map(([left,right,op,value,on,join,open,close],i)=>
    (i ? (join ? ' ИЛИ ' : ' И ') : '') + '('.repeat(Math.max(0,Math.min(3,open))) +
    (on ? names[left]+' '+ops[op]+' '+(right ? names[right] : value) : 'пропуск') +
    ')'.repeat(Math.max(0,Math.min(3,close)))).join('')
  const impossible = active.some(([left,right])=>left===right)
  const conflict = rows.slice(1).every(r=>!r[5]) && active.some(([left,right,op,n])=>
    active.some(([x,y,z,m])=>left===x && y===right && !(op%2) && !!(z%2) && (right!==0 || n>=m)))
  return <p>{text}
    {impossible && <strong> Сравнение индикатора с самим собой всегда ложно.</strong>}
    {conflict && <strong> Противоречие. Верхняя граница не выше нижней, все условия одновременно невыполнимы.</strong>}
  </p>
}
export function Editor({v, edit}: {v: Visual; edit: (v:Visual)=>void}) {
  return <>
    <p>И выполняется раньше ИЛИ. Чтобы изменить порядок, расставьте скобки.
      Неактивные условия исключаются из групп.</p>
    {v.groups.map((rows,g) => <fieldset key={g}>
      <legend>{g ? 'Условия выхода' : 'Условия входа'}</legend>
      {rows.map((r,i) => {
        function set(k:number,n:number) {
          const copy = structuredClone(v)
          copy.groups[g][i][k] = n
          edit(copy)
        }
        function select(k:number, title:string, labels:string[]) {
          return <select aria-label={title+' '+(i+1)} value={r[k]} onChange={e=>set(k,+e.target.value)}>
            {labels.map((name,j)=><option key={j} value={j} disabled={k===0 && j===0}>{name}</option>)}
          </select>
        }
        return <div key={i} className="expression">
          <label><input type="checkbox" checked={!!r[4]} onChange={e=>set(4,+e.target.checked)}/> {i+1}</label>
          {i>0 && select(5,'Связка',['И','ИЛИ'])}
          {select(6,'Открыть',['—','(','((','((('])}
          {select(0,'Слева',names)}
          {select(2,'Сравнение',ops)}
          {select(1,'Справа',names)}
          {(!r[0] || !r[1]) && <input type="number" step="any" aria-label={'Порог '+(i+1)}
            value={r[3]} onChange={e=>set(3,+e.target.value)}/>}
          {select(7,'Закрыть',['—',')','))',')))'])}
        </div>
      })}
      {explain(rows)}
    </fieldset>)}
    <div className="fields">
      {['Подтверждение входа, свечей','Подтверждение выхода, свечей','Пауза после выхода, свечей',
        'Окно индикаторов','Доля на вход, %','Лимит просадки, %','Дневной лимит, %'].map((label,i)=>
          <label key={i}>{label}<input type="number" min={[1,1,0,2,1,1,1][i]} max={[50,50,500,500,100,100,100][i]}
            value={v.controls[i]} onChange={e=>{
              const copy=structuredClone(v)
              copy.controls[i]=+e.target.value
              edit(copy)
            }}/></label>)}
    </div>
    <details>
      <summary>Переменные издержки</summary>
      <p>К полному спреду добавляется доля диапазона прошлой свечи относительно закрытия.
        Надбавка за объём растёт до максимума, когда целевая стоимость позиции достигает
        оборота прошлой свечи. При нулевом объёме берётся максимум.
        Скидка начинает действовать со следующей свечи после оборота в один стартовый капитал.</p>
      <div className="fields">{['Доля диапазона, %','Предел надбавки, б.п.','Скидка комиссии, %'].map((text,i)=>
        <label key={i}>{text}<input type="number" min={0} max={i===1 ? 500 : 100}
          value={v.friction?.[i] ?? 0} onChange={e=>{
            const copy=structuredClone(v)
            copy.friction ??= [0,0,0]
            copy.friction[i]=+e.target.value
            edit(copy)
          }}/></label>)}</div>
    </details>
    {issue(v) && <p role="alert">{issue(v)}</p>}
  </>
}
