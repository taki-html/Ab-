import { ArrowUpRight, AudioLines, Factory } from 'lucide-react';
import { SectionTitle, StatusPill } from '../../components/monitor';
import { clock, mainValue, placeName } from '../../lib/format';

// Limites do firmware V8.1 (§8). Ficam no nó; o painel só mostra.
const LIMITS = [
  ['Ruído: começa a contar dose', '85 dB(A)'],
  ['Ruído: Atenção', '85 dB(A) ou 50% de dose'],
  ['Ruído: dose excedida', '100% de dose na jornada'],
  ['Ruído: crítico', 'Acima de 115 dB(A)'],
  ['Vibração: Atenção', '2 desvios da base ou espectro 8% diferente'],
  ['Vibração: Anomalia', '3 desvios da base ou espectro 15% diferente'],
];

export default function Machines({ nodes, goTo }) {
  return (
    <div className="chart-grid two">
      <section className="panel">
        <SectionTitle title="Pontos monitorados" sub="Cada máquina tem um nó de vibração; cada área, um nó de ruído" />
        <div className="machine-status-list">
          {nodes.map((n) => {
            const Icon = n.sensor_type === 'NOISE' ? AudioLines : Factory;
            return (
              <div className="machine-status-row" key={n.device_id}>
                <div className="machine-avatar"><Icon size={18} /></div>
                <div className="machine-label">
                  <strong>{placeName(n.sensor_type, n.last)} · {mainValue(n.sensor_type, n.last)}</strong>
                  <span>{n.device_id} · última leitura às {clock(n.last_reading_at)}</span>
                </div>
                <StatusPill status={n.status} online={n.online} />
                <button className="tiny-button" onClick={() => goTo(n.sensor_type === 'NOISE' ? 'ruido' : 'vibracao', n)}>
                  Detalhes <ArrowUpRight size={13} />
                </button>
              </div>
            );
          })}
        </div>
      </section>
      <section className="panel">
        <SectionTitle title="Limites usados" sub="Ficam no firmware do nó; o painel não altera" />
        <div className="limit-list">
          {LIMITS.map(([label, value]) => <div key={label}><span>{label}</span><strong>{value}</strong></div>)}
        </div>
        <button className="button secondary wide" onClick={() => goTo('eventos')}>Ver eventos <ArrowUpRight size={15} /></button>
      </section>
    </div>
  );
}
