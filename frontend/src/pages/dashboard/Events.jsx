import { useState } from 'react';
import { CircleCheck, History, ShieldAlert } from 'lucide-react';
import { Bars, ChartCard, KpiCard, SectionTitle, StatusPill, Table } from '../../components/monitor';
import { dateTime, placeName, statusInfo } from '../../lib/format';

const MEANINGS = [
  ['ANOMALIA', 'Vibração a 3 desvios da linha de base, ou espectro 15% diferente. Verifique a máquina.'],
  ['DOSE_EXCEDIDA', 'A dose de ruído estimada da jornada chegou a 100%.'],
  ['ATENCAO', 'Vibração a 2 desvios da linha de base, ou ruído de 85 dB(A) ou dose de 50%.'],
  ['NAO_CALIBRADO', 'Nó de ruído sem calibração: nenhum status de ruído vale até lá.'],
];

export default function Events({ nodes, events }) {
  const [device, setDevice] = useState('');
  const nodeById = Object.fromEntries(nodes.map((n) => [n.device_id, n]));
  const shown = device ? events.filter((e) => e.device_id === device) : events;
  const worse = shown.filter((e) => ['warn', 'alert'].includes(statusInfo(e.status).tone)).length;
  const better = shown.filter((e) => statusInfo(e.status).tone === 'ok').length;

  const byStatus = Object.values(shown.reduce((acc, e) => {
    const { label } = statusInfo(e.status);
    acc[label] = { label, count: (acc[label]?.count ?? 0) + 1 };
    return acc;
  }, {}));

  const filter = (
    <div className="select-wrap">
      <select value={device} onChange={(event) => setDevice(event.target.value)} aria-label="Filtrar por sensor">
        <option value="">Todos os sensores</option>
        {nodes.map((n) => <option key={n.device_id} value={n.device_id}>{placeName(n.sensor_type, n.last)}</option>)}
      </select>
    </div>
  );

  return (
    <>
      <div className="kpi-grid three-kpis">
        <KpiCard icon={History} label="Mudanças de status" value={shown.length} foot="Nos últimos 7 dias" />
        <KpiCard icon={ShieldAlert} label="Pioraram" value={worse} foot="Entraram em Atenção ou pior" accent={worse > 0} />
        <KpiCard icon={CircleCheck} label="Voltaram ao normal" value={better} foot="Para Normal ou Sem alerta" tone="green" />
      </div>

      <section className="panel">
        <SectionTitle title="Histórico de mudanças" sub="Calculado pelo backend a partir das leituras gravadas" action={filter} />
        <Table rows={shown} empty="Nenhuma mudança de status nos últimos 7 dias" columns={[
          { key: 'ts', label: 'Data e hora', render: dateTime },
          { key: 'device_id', label: 'Local', render: (id, e) => <strong>{placeName(e.sensor_type, nodeById[id]?.last)}</strong> },
          { key: 'sensor', label: 'Sensor', render: (_, e) => e.device_id },
          { key: 'previous_status', label: 'De', render: (s) => <StatusPill status={s} /> },
          { key: 'status', label: 'Para', render: (s) => <StatusPill status={s} /> },
        ]} />
      </section>

      <div className="chart-grid two">
        <ChartCard title="Mudanças por status de chegada" sub="Para qual status cada mudança foi">
          <Bars data={byStatus} bars={[{ key: 'count', name: 'Mudanças' }]} />
        </ChartCard>
        <section className="panel">
          <SectionTitle title="Como ler os estados" sub="Regras do §8 da arquitetura, calculadas no nó" />
          <div className="legend-list">
            {MEANINGS.map(([status, text]) => (
              <div key={status}><StatusPill status={status} /><span>{text}</span></div>
            ))}
            <p className="chart-note">Um evento é uma mudança de status calculada no nó. Ele não confirma, sozinho, uma falha.</p>
          </div>
        </section>
      </div>
    </>
  );
}
