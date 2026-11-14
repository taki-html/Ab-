import { useState } from 'react';
import { Link, Navigate, useNavigate, useParams } from 'react-router-dom';
import {
  Activity, AudioLines, Bell, CalendarDays, ChevronDown, Factory, FileSpreadsheet, Home, RadioTower,
} from 'lucide-react';
import { ApiError, NoReadings } from '../components/ApiState';
import { usePolling } from '../hooks/usePolling';
import { clock, dateTime, inAlert, placeName } from '../lib/format';
import Events from './dashboard/Events';
import Machines from './dashboard/Machines';
import Noise from './dashboard/Noise';
import Overview from './dashboard/Overview';
import Reports from './dashboard/Reports';
import Sensors from './dashboard/Sensors';
import Vibration from './dashboard/Vibration';
import './Dashboard.css';

// uses: quais séries de leituras a aba precisa. Só essas são buscadas.
const TABS = [
  { id: 'visao-geral', label: 'Visão geral', icon: Home, page: Overview, uses: ['VIBRATION', 'NOISE'],
    title: 'Visão geral', sub: 'O que os sensores mandaram agora' },
  { id: 'vibracao', label: 'Vibração', icon: Activity, page: Vibration, uses: ['VIBRATION'],
    title: 'Análise de vibração', sub: 'Velocidade, aceleração, picos de frequência e energia por faixa' },
  { id: 'ruido', label: 'Ruído', icon: AudioLines, page: Noise, uses: ['NOISE'],
    title: 'Monitoramento de ruído', sub: 'Nível em dB(A), acumulados da jornada e energia por faixa' },
  { id: 'sensores', label: 'Sensores e rádio', icon: RadioTower, page: Sensors, uses: ['VIBRATION', 'NOISE'],
    title: 'Sensores e rádio', sub: 'Gateway, força do sinal e pacotes perdidos' },
  { id: 'eventos', label: 'Eventos', icon: Bell, page: Events, uses: [], count: true,
    title: 'Eventos', sub: 'Mudanças de status dos últimos 7 dias' },
  { id: 'maquinas', label: 'Máquinas e áreas', icon: Factory, page: Machines, uses: [],
    title: 'Máquinas e áreas', sub: 'Estado de cada ponto monitorado' },
  { id: 'relatorios', label: 'Relatórios', icon: FileSpreadsheet, page: Reports, uses: ['VIBRATION', 'NOISE'],
    title: 'Relatórios', sub: 'Exporte leituras e eventos em CSV' },
];

// Uma leitura a cada ~5 s por sensor.
const WINDOWS = [
  { limit: 60, label: 'Últimos 5 min' },
  { limit: 120, label: 'Últimos 10 min' },
  { limit: 360, label: 'Últimos 30 min' },
  { limit: 720, label: 'Última hora' },
];

function DeviceSelect({ label, nodes, value, onChange }) {
  if (!nodes.length) return null;
  return (
    <label>
      <span>{label}</span>
      <div className="select-wrap">
        <Factory size={14} />
        <select value={value} onChange={(event) => onChange(event.target.value)}>
          {nodes.map((node) => (
            <option key={node.device_id} value={node.device_id}>
              {placeName(node.sensor_type, node.last)} · {node.device_id}
            </option>
          ))}
        </select>
        <ChevronDown size={14} />
      </div>
    </label>
  );
}

export default function Dashboard() {
  const { aba = 'visao-geral' } = useParams();
  const navigate = useNavigate();
  const [chosen, setChosen] = useState({});
  const [limit, setLimit] = useState(120);

  const tab = TABS.find((t) => t.id === aba);
  const { data: nodes, error } = usePolling('/api/nodes');
  const { data: gateway } = usePolling('/api/gateway');
  const { data: events } = usePolling('/api/events?limit=200', 5000);

  const vibrationNodes = (nodes ?? []).filter((n) => n.sensor_type === 'VIBRATION');
  const noiseNodes = (nodes ?? []).filter((n) => n.sensor_type === 'NOISE');
  const vibrationNode = vibrationNodes.find((n) => n.device_id === chosen.VIBRATION) ?? vibrationNodes[0];
  const noiseNode = noiseNodes.find((n) => n.device_id === chosen.NOISE) ?? noiseNodes[0];

  const readingsPath = (node) =>
    tab?.uses.includes(node?.sensor_type) ? `/api/readings?device=${node.device_id}&limit=${limit}` : null;
  const { data: vibrationReadings } = usePolling(readingsPath(vibrationNode), 5000);
  const { data: noiseReadings } = usePolling(readingsPath(noiseNode), 5000);

  if (!tab) return <Navigate to="/dashboard" replace />;
  if (error && !nodes) return <ApiError message={error} />;
  if (!nodes) return null;
  if (nodes.length === 0) return <NoReadings />;

  const choose = (node) => setChosen((current) => ({ ...current, [node.sensor_type]: node.device_id }));
  const goTo = (tabId, node) => {
    if (node) choose(node);
    navigate(`/dashboard/${tabId}`);
    window.scrollTo(0, 0);
  };
  const alerts = nodes.filter(inAlert).length;
  const newest = nodes.map((n) => n.last_reading_at).filter(Boolean).sort().at(-1);
  const Page = tab.page;
  // Com a API fora, o último status do gateway é velho: não dá para dizer que ele está online.
  const linkOk = !error && gateway?.online;
  const linkText = error ? 'Sem resposta da API' : gateway?.online ? 'Gateway online' : 'Gateway offline';

  return (
    <div className="hive-monitor">
      <div className="page-content">
        <div className="page-heading">
          <div>
            <div className="eyebrow"><span /> CENTRAL DE MONITORAMENTO THE HIVE</div>
            <h1>{tab.title}</h1>
            <p>{tab.sub}</p>
          </div>
          <div className={`system-online ${linkOk ? '' : 'offline'}`}>
            <i />
            {linkText}
          </div>
        </div>

        <nav className="dashboard-section-nav" aria-label="Seções do monitoramento">
          {TABS.map((item) => (
            <Link key={item.id} to={`/dashboard/${item.id}`}
              className={`dashboard-section-tab ${item.id === tab.id ? 'active' : ''}`}
              aria-current={item.id === tab.id ? 'page' : undefined}>
              <item.icon size={16} />
              <span>{item.label}</span>
              {item.count && alerts > 0 && <b className="nav-count">{alerts}</b>}
            </Link>
          ))}
        </nav>

        {tab.uses.length > 0 && (
          <div className="filters-bar">
            {tab.uses.includes('VIBRATION') && (
              <DeviceSelect label="Sensor de vibração" nodes={vibrationNodes} value={vibrationNode?.device_id}
                onChange={(id) => setChosen((c) => ({ ...c, VIBRATION: id }))} />
            )}
            {tab.uses.includes('NOISE') && (
              <DeviceSelect label="Sensor de ruído" nodes={noiseNodes} value={noiseNode?.device_id}
                onChange={(id) => setChosen((c) => ({ ...c, NOISE: id }))} />
            )}
            <label>
              <span>Janela dos gráficos</span>
              <div className="select-wrap">
                <CalendarDays size={14} />
                <select value={limit} onChange={(event) => setLimit(Number(event.target.value))}>
                  {WINDOWS.map((w) => <option key={w.limit} value={w.limit}>{w.label}</option>)}
                </select>
                <ChevronDown size={14} />
              </div>
            </label>
            <div className="filter-context">
              <span className={`data-mode-dot ${error ? 'stale' : ''}`} />
              {error ? 'Sem resposta da API: mostrando as últimas leituras recebidas' : `Ao vivo · última leitura às ${clock(newest)}`}
            </div>
          </div>
        )}

        <Page
          nodes={nodes}
          gateway={gateway}
          events={events ?? []}
          vibrationNode={vibrationNode}
          noiseNode={noiseNode}
          vibrationReadings={vibrationReadings ?? []}
          noiseReadings={noiseReadings ?? []}
          windowLabel={WINDOWS.find((w) => w.limit === limit)?.label}
          goTo={goTo}
        />

        <footer className="footer">
          <div>
            <span className={`status-light ${linkOk ? '' : 'offline'}`} />
            {linkText}
            <span className="footer-sep">|</span>
            Última leitura: {dateTime(newest)}
          </div>
          <span>The Hive <i>·</i> LoRa → MQTT → Web <i>·</i> Só observa, não comanda</span>
        </footer>
      </div>
    </div>
  );
}
