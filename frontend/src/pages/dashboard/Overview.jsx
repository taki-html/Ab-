import { Activity, ArrowUpRight, AudioLines, Bell, Database, RadioTower, Signal, Wifi } from 'lucide-react';
import {
  Bars, ChartCard, KpiCard, SectionTitle, StatusPill, Table, TrendArea, TrendLines,
} from '../../components/monitor';
import { COLORS } from '../../lib/colors';
import {
  bandsOf, clock, dateTime, EMPTY, inAlert, mainValue, NOISE_BANDS, num, placeName, series, statusInfo, VIBRATION_BANDS,
} from '../../lib/format';

const LIMIT_DBA = 85; // a partir daqui a NR-15 começa a contar dose

export default function Overview({ nodes, gateway, events, vibrationNode, noiseNode, vibrationReadings, noiseReadings, windowLabel, goTo }) {
  const online = nodes.filter((n) => n.online).length;
  const alerts = nodes.filter(inAlert).length;
  const received = nodes.reduce((sum, n) => sum + n.packets.received, 0);
  const lost = nodes.reduce((sum, n) => sum + n.packets.lost, 0);
  const windowHours = nodes[0]?.packets.window_hours;
  const vib = vibrationNode?.last;
  const noise = noiseNode?.last;
  const noiseSafe = noise?.safety_valid === true;

  const vibrationSeries = series(vibrationReadings, (d) => ({
    velocity: d.velocity_rms_mm_s_est, x: d.rms_x_g, y: d.rms_y_g, z: d.rms_z_g,
  }));
  const noiseSeries = series(noiseReadings, (d) => ({ spl: d.spl_dba_slow }));
  const nodeById = Object.fromEntries(nodes.map((n) => [n.device_id, n]));

  return (
    <>
      <div className="kpi-grid">
        <KpiCard icon={RadioTower} label="Sensores" value={nodes.length}
          foot={`${nodes.length - nodes.filter((n) => n.sensor_type === 'NOISE').length} de vibração, ${nodes.filter((n) => n.sensor_type === 'NOISE').length} de ruído`} />
        <KpiCard icon={Wifi} label="Sensores comunicando" value={`${online} / ${nodes.length}`}
          foot={`${Math.round((online / nodes.length) * 100)}% online`} tone="green" accent={online < nodes.length} />
        <KpiCard icon={Activity} label="Velocidade de vibração"
          value={vib ? `${num(vib.velocity_rms_mm_s_est, 2)} mm/s` : EMPTY}
          foot={vibrationNode ? `${placeName('VIBRATION', vib)} · ${statusInfo(vibrationNode.status).label}` : 'Sem sensor de vibração'} />
        <KpiCard icon={AudioLines} label="Nível sonoro"
          value={noise ? `${num(noise.spl_dba_slow)} dB(A)` : EMPTY}
          foot={noiseNode ? (noiseSafe ? `${placeName('NOISE', noise)} · ${statusInfo(noiseNode.status).label}` : 'Estimativa: nó não calibrado') : 'Sem sensor de ruído'} />
        <KpiCard icon={Bell} label="Em alerta agora" value={alerts} foot="Sensores em Atenção ou pior" accent={alerts > 0} tone="yellow" />
        <KpiCard icon={Database} label="Pacotes recebidos" value={received.toLocaleString('pt-BR')} foot={`Nas últimas ${windowHours} h`} />
        <KpiCard icon={Signal} label="Taxa de entrega" value={received + lost ? `${num((100 * received) / (received + lost))}%` : EMPTY}
          foot={`${lost} perdidos (buracos na sequência)`} tone="green" />
        <KpiCard icon={RadioTower} label="Gateway" value={gateway?.online ? 'Online' : 'Offline'}
          foot={gateway?.received_at ? `Último status às ${clock(gateway.received_at)}` : 'Nenhum status recebido'}
          accent={!gateway?.online} tone={gateway?.online ? 'green' : ''} />
      </div>

      <div className="chart-grid two">
        <ChartCard title="Velocidade de vibração" sub={`${placeName('VIBRATION', vib)} · ${windowLabel}`} action={<span className="mini-chip">mm/s</span>}>
          <TrendLines data={vibrationSeries} lines={[{ key: 'velocity', name: 'Velocidade estimada', color: COLORS.yellow, width: 2.5 }]} />
        </ChartCard>
        <ChartCard title="Nível sonoro" sub={`${placeName('NOISE', noise)} · ${windowLabel}`} action={<span className="mini-chip">dB(A)</span>}>
          <TrendArea data={noiseSeries} dataKey="spl" name="Nível" limit={{ y: LIMIT_DBA, label: `${LIMIT_DBA} dB(A)` }} />
        </ChartCard>
      </div>

      <div className="chart-grid three">
        <ChartCard title="Aceleração por eixo" sub="RMS de X, Y e Z, em g">
          <TrendLines data={vibrationSeries} lines={[
            { key: 'x', name: 'Eixo X', color: COLORS.yellow },
            { key: 'y', name: 'Eixo Y', color: COLORS.orange },
            { key: 'z', name: 'Eixo Z', color: COLORS.sand },
          ]} />
        </ChartCard>
        <ChartCard title="Energia da vibração por faixa" sub="% da potência na leitura mais recente">
          <Bars data={bandsOf(VIBRATION_BANDS, vib)} bars={[{ key: 'pct', name: '% da potência' }]} unit="%" />
        </ChartCard>
        <ChartCard title="Energia do som por faixa" sub="% da potência ponderada A, leitura mais recente">
          <Bars data={bandsOf(NOISE_BANDS, noise)} bars={[{ key: 'pct', name: '% da potência' }]} unit="%" />
        </ChartCard>
      </div>

      <div className="data-grid two">
        <section className="panel">
          <SectionTitle title="Sensores" sub="Última leitura de cada um"
            action={<button className="text-button" onClick={() => goTo('maquinas')}>Ver todos <ArrowUpRight size={14} /></button>} />
          <Table rows={nodes} rowKey={(n) => n.device_id} columns={[
            { key: 'place', label: 'Local', render: (_, n) => <strong>{placeName(n.sensor_type, n.last)}</strong> },
            { key: 'status', label: 'Estado', render: (s, n) => <StatusPill status={s} online={n.online} /> },
            { key: 'value', label: 'Valor', render: (_, n) => mainValue(n.sensor_type, n.last) },
            { key: 'last_reading_at', label: 'Última leitura', render: clock },
          ]} />
        </section>
        <section className="panel">
          <SectionTitle title="Eventos recentes" sub="Mudanças de status"
            action={<button className="text-button" onClick={() => goTo('eventos')}>Ver todos <ArrowUpRight size={14} /></button>} />
          <Table rows={events.slice(0, 5)} empty="Nenhuma mudança de status nos últimos 7 dias" columns={[
            { key: 'ts', label: 'Data e hora', render: dateTime },
            { key: 'device_id', label: 'Local', render: (id, e) => placeName(e.sensor_type, nodeById[id]?.last) },
            { key: 'status', label: 'Para', render: (s) => <StatusPill status={s} /> },
          ]} />
        </section>
      </div>
    </>
  );
}
