// Peças visuais do painel de monitoramento (vindas do redesenho do the-hive). Estilo em Dashboard.css.
import { Database } from 'lucide-react';
import {
  Area, AreaChart, Bar, BarChart, CartesianGrid, Legend, Line, LineChart,
  ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis,
} from 'recharts';
import { COLORS } from '../lib/colors';
import { num, statusInfo, TONE_PILL } from '../lib/format';

export function StatusPill({ status, online = true }) {
  const { label, tone } = statusInfo(status);
  const kind = online ? TONE_PILL[tone] : 'offline';
  return (
    <span className={`status-pill ${kind}`}>
      <span className="status-dot" />
      {online ? label : 'Sem comunicação'}
    </span>
  );
}

export function OnlinePill({ online }) {
  return (
    <span className={`status-pill ${online ? 'good' : 'offline'}`}>
      <span className="status-dot" />
      {online ? 'Online' : 'Offline'}
    </span>
  );
}

export function SectionTitle({ title, sub, action }) {
  return (
    <div className="section-title">
      <div>
        <h2>{title}</h2>
        {sub && <p>{sub}</p>}
      </div>
      {action}
    </div>
  );
}

export function KpiCard({ icon: Icon, label, value, foot, accent = false, tone = '' }) {
  return (
    <div className={`kpi-card ${accent ? 'accent' : ''}`}>
      <div className="kpi-head">
        <span className={`kpi-icon ${tone}`}><Icon size={19} /></span>
        <span className="kpi-label">{label}</span>
      </div>
      <div className="kpi-value">{value}</div>
      <div className="kpi-foot">{foot}</div>
    </div>
  );
}

export function ChartCard({ title, sub, children, action }) {
  return (
    <section className="panel chart-panel">
      <div className="panel-heading">
        <div>
          <h3>{title}</h3>
          {sub && <p>{sub}</p>}
        </div>
        {action}
      </div>
      <div className="chart-wrap">{children}</div>
    </section>
  );
}

export function EmptyState({ icon: Icon = Database, title = 'Nenhum dado disponível', sub = 'Quando chegarem leituras, elas aparecem aqui.' }) {
  return (
    <div className="empty-state">
      <Icon size={27} />
      <strong>{title}</strong>
      <span>{sub}</span>
    </div>
  );
}

export function InfoBanner({ icon: Icon, children }) {
  return (
    <div className="info-banner">
      <Icon size={18} />
      <span>{children}</span>
    </div>
  );
}

export function Table({ columns, rows, rowKey = (row) => row.id, empty = 'Nenhum registro encontrado' }) {
  if (!rows?.length) return <EmptyState title={empty} />;
  return (
    <div className="table-scroll">
      <table>
        <thead>
          <tr>{columns.map((c) => <th key={c.key}>{c.label}</th>)}</tr>
        </thead>
        <tbody>
          {rows.map((row) => (
            <tr key={rowKey(row)}>
              {columns.map((c) => <td key={c.key}>{c.render ? c.render(row[c.key], row) : (row[c.key] ?? '—')}</td>)}
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

// Gráficos: mesmas cores e eixos em todas as abas.
const GRID = <CartesianGrid strokeDasharray="3 5" stroke="#29251a" />;
const AXIS = { stroke: '#827967', tickLine: false, axisLine: false, tick: { fontSize: 11 } };
const TOOLTIP = {
  contentStyle: { background: '#17150f', border: '1px solid #4b3d18', borderRadius: 8, color: '#f6f0df', fontSize: 12 },
  formatter: (value) => (typeof value === 'number' ? num(value, 2) : value),
};

// lines: [{ key, name, color, width? }]; limit: { y, label } desenha a linha tracejada de referência.
export function TrendLines({ data, lines, limit, unit }) {
  return (
    <ResponsiveContainer width="100%" height="100%">
      <LineChart data={data}>
        {GRID}
        <XAxis dataKey="time" {...AXIS} minTickGap={24} />
        <YAxis {...AXIS} domain={[0, 'auto']} width={44} unit={unit ? ` ${unit}` : undefined} />
        <Tooltip {...TOOLTIP} />
        {lines.length > 1 && <Legend wrapperStyle={{ fontSize: 11, color: '#b7ad98' }} />}
        {limit && (
          <ReferenceLine y={limit.y} stroke={COLORS.red} strokeDasharray="5 5"
            label={{ value: limit.label, fill: COLORS.red, fontSize: 10, position: 'insideTopRight' }} />
        )}
        {lines.map((line) => (
          <Line key={line.key} type="monotone" dataKey={line.key} name={line.name} stroke={line.color}
            strokeWidth={line.width ?? 2} dot={false} isAnimationActive={false} connectNulls />
        ))}
      </LineChart>
    </ResponsiveContainer>
  );
}

export function TrendArea({ data, dataKey, name, unit, limit }) {
  const id = `area-${dataKey}`;
  return (
    <ResponsiveContainer width="100%" height="100%">
      <AreaChart data={data}>
        <defs>
          <linearGradient id={id} x1="0" y1="0" x2="0" y2="1">
            <stop offset="0%" stopColor="#e5ac19" stopOpacity={0.28} />
            <stop offset="95%" stopColor="#e5ac19" stopOpacity={0.01} />
          </linearGradient>
        </defs>
        {GRID}
        <XAxis dataKey="time" {...AXIS} minTickGap={24} />
        <YAxis {...AXIS} domain={['auto', 'auto']} width={44} unit={unit ? ` ${unit}` : undefined} />
        <Tooltip {...TOOLTIP} />
        {limit && (
          <ReferenceLine y={limit.y} stroke={COLORS.red} strokeDasharray="5 5"
            label={{ value: limit.label, fill: COLORS.red, fontSize: 10, position: 'insideTopRight' }} />
        )}
        <Area type="monotone" dataKey={dataKey} name={name} stroke={COLORS.yellow} fill={`url(#${id})`}
          strokeWidth={2.5} isAnimationActive={false} connectNulls />
      </AreaChart>
    </ResponsiveContainer>
  );
}

// Barras: data [{ [labelKey], ...valores }], bars [{ key, name, color? }].
export function Bars({ data, labelKey = 'label', bars, unit }) {
  return (
    <ResponsiveContainer width="100%" height="100%">
      <BarChart data={data}>
        {GRID}
        <XAxis dataKey={labelKey} {...AXIS} tick={{ fontSize: 10 }} interval={0} />
        <YAxis {...AXIS} allowDecimals={false} width={44} unit={unit ? ` ${unit}` : undefined} />
        <Tooltip {...TOOLTIP} cursor={{ fill: '#ffffff08' }} />
        {bars.length > 1 && <Legend wrapperStyle={{ fontSize: 11, color: '#b7ad98' }} />}
        {bars.map((bar) => (
          <Bar key={bar.key} dataKey={bar.key} name={bar.name} fill={bar.color ?? COLORS.gold}
            radius={[4, 4, 0, 0]} isAnimationActive={false} />
        ))}
      </BarChart>
    </ResponsiveContainer>
  );
}
