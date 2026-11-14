import { RadioTower, Signal, Wifi } from 'lucide-react';
import { Bars, ChartCard, KpiCard, OnlinePill, SectionTitle, Table, TrendLines } from '../../components/monitor';
import { COLORS } from '../../lib/colors';
import { clock, dateTime, EMPTY, num, placeName, series, shiftLabel } from '../../lib/format';

function GatewayFacts({ gateway }) {
  const status = gateway?.status;
  if (!status) {
    return <p className="chart-note">Nenhum status recebido ainda. O gateway publica um a cada 30 s em fabrica/gateway/01/status.</p>;
  }
  const facts = [
    ['Último status', dateTime(gateway.received_at)],
    ['Endereço', status.ip ?? EMPTY],
    ['Firmware', status.firmware ?? EMPTY],
    ['Jornada', shiftLabel(status.shift_id)],
    ['Pacotes de ruído', status.noise_packets ?? EMPTY],
    ['Pacotes de vibração', status.vibration_packets ?? EMPTY],
    ['Erros de CRC', status.crc_errors ?? EMPTY],
    ['Perdidos na fila', status.queue_drops ?? EMPTY],
  ];
  return (
    <div className="limit-list">
      {facts.map(([label, value]) => <div key={label}><span>{label}</span><strong>{value}</strong></div>)}
    </div>
  );
}

function RssiChart({ node, readings, windowLabel }) {
  if (!node) return null;
  const data = series(readings, (d) => ({ rssi: d.radio_rssi_dbm, snr: d.radio_snr_db }));
  return (
    <ChartCard title={`Força do sinal · ${placeName(node.sensor_type, node.last)}`} sub={`Mais perto de zero é melhor · ${windowLabel}`}
      action={<span className="mini-chip">dBm</span>}>
      <TrendLines data={data} lines={[{ key: 'rssi', name: 'RSSI', color: COLORS.yellow, width: 2.5 }]} />
    </ChartCard>
  );
}

export default function Sensors({ nodes, gateway, vibrationNode, noiseNode, vibrationReadings, noiseReadings, windowLabel }) {
  const online = nodes.filter((n) => n.online).length;
  const received = nodes.reduce((sum, n) => sum + n.packets.received, 0);
  const lost = nodes.reduce((sum, n) => sum + n.packets.lost, 0);
  const windowHours = nodes[0]?.packets.window_hours;

  return (
    <>
      <div className="kpi-grid three-kpis">
        <KpiCard icon={Wifi} label="Sensores online" value={`${online} / ${nodes.length}`}
          foot={online < nodes.length ? 'Confira alimentação e alcance do gateway' : 'Todos mandando leitura'} tone="green" accent={online < nodes.length} />
        <KpiCard icon={Signal} label="Taxa de entrega" value={received + lost ? `${num((100 * received) / (received + lost))}%` : EMPTY}
          foot={`${received} recebidos, ${lost} perdidos em ${windowHours} h`} tone="green" />
        <KpiCard icon={RadioTower} label="Gateway" value={gateway?.online ? 'Online' : 'Offline'}
          foot={gateway?.status?.ip ? `Em ${gateway.status.ip}` : 'Sem status'} accent={!gateway?.online} tone={gateway?.online ? 'green' : ''} />
      </div>

      <div className="chart-grid two">
        <ChartCard title="Pacotes por sensor" sub={`Recebidos e perdidos nas últimas ${windowHours} h`}>
          <Bars data={nodes.map((n) => ({ label: placeName(n.sensor_type, n.last), received: n.packets.received, lost: n.packets.lost }))}
            bars={[{ key: 'received', name: 'Recebidos' }, { key: 'lost', name: 'Perdidos', color: '#b9573f' }]} />
        </ChartCard>
        <section className="panel">
          <SectionTitle title="Gateway" sub="Último status publicado pelo gateway" action={<OnlinePill online={gateway?.online} />} />
          <GatewayFacts gateway={gateway} />
        </section>
      </div>

      <div className="chart-grid two">
        <RssiChart node={vibrationNode} readings={vibrationReadings} windowLabel={windowLabel} />
        <RssiChart node={noiseNode} readings={noiseReadings} windowLabel={windowLabel} />
      </div>

      <section className="panel">
        <SectionTitle title="Inventário de sensores" sub="Perdidos = buracos no número de sequência, dentro do mesmo boot" />
        <Table rows={nodes} rowKey={(n) => n.device_id} columns={[
          { key: 'device_id', label: 'Sensor', render: (id) => <strong>{id}</strong> },
          { key: 'place', label: 'Local', render: (_, n) => placeName(n.sensor_type, n.last) },
          { key: 'online', label: 'Estado', render: (v) => <OnlinePill online={v} /> },
          { key: 'last_reading_at', label: 'Última leitura', render: (v, n) => `${clock(v)} (${n.age_s} s)` },
          { key: 'rssi', label: 'RSSI', render: (_, n) => `${n.last.radio_rssi_dbm} dBm` },
          { key: 'snr', label: 'SNR', render: (_, n) => `${num(n.last.radio_snr_db)} dB` },
          { key: 'received', label: 'Recebidos', render: (_, n) => n.packets.received },
          { key: 'lost', label: 'Perdidos', render: (_, n) => `${n.packets.lost} (${num(n.packets.loss_pct)}%)` },
          { key: 'seq', label: 'Último pacote', render: (_, n) => `nº ${n.last.seq} · boot ${n.last.boot_id}` },
        ]} />
      </section>
    </>
  );
}
