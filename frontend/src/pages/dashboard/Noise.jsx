import { AudioLines, CalendarDays, Clock3, Gauge, HardHat, ShieldAlert, TrendingUp, Waves } from 'lucide-react';
import { Bars, ChartCard, EmptyState, InfoBanner, KpiCard, StatusPill, TrendLines } from '../../components/monitor';
import { COLORS } from '../../lib/colors';
import { bandsOf, EMPTY, NOISE_BANDS, num, placeName, PROTECTOR, series, shiftLabel } from '../../lib/format';

const LIMIT_DBA = 85; // a partir daqui a NR-15 começa a contar dose

export default function Noise({ noiseNode: node, noiseReadings, windowLabel }) {
  if (!node) return <section className="panel"><EmptyState icon={AudioLines} title="Nenhum sensor de ruído" sub="O nó de ruído ainda não mandou leitura." /></section>;

  const { last } = node;
  // Mesma trava do backend: sem calibração, nada de dose, tempo ou proteção (§8 e §11).
  const safe = last.safety_valid === true;
  const data = series(noiseReadings, (d) => ({
    spl: d.spl_dba_slow, laeq: d.laeq_dba, dose: d.nr15_dose_pct, freq: d.dominant_frequency_hz,
  }));
  const sub = `${placeName('NOISE', last)} · ${windowLabel}`;

  return (
    <>
      {safe ? (
        <InfoBanner icon={AudioLines}>
          <strong>Valores indicativos</strong> do ponto onde o sensor está. Não substituem dosímetro, sonômetro
          nem avaliação da NR-15.
        </InfoBanner>
      ) : (
        <InfoBanner icon={AudioLines}>
          <strong>Nó não calibrado:</strong> o dB(A) é uma estimativa pelo datasheet, e dose, tempo e proteção ficam
          escondidos. Calibre contra um sonômetro com <code>CAL P1</code>, <code>CAL P2</code> e <code>CAL SAVE</code> pela serial.
        </InfoBanner>
      )}

      <div className="kpi-grid">
        <KpiCard icon={AudioLines} label={safe ? 'Nível agora' : 'Nível agora (estimativa)'} value={`${num(last.spl_dba_slow)} dB(A)`}
          foot={<StatusPill status={node.status} online={node.online} />} />
        <KpiCard icon={TrendingUp} label="LAeq da jornada" value={`${num(last.laeq_dba)} dB(A)`} foot="Média de energia desde o início do turno" />
        <KpiCard icon={Gauge} label="Máximo da jornada" value={`${num(last.max_dba)} dB(A)`} foot="Maior nível SLOW do turno" />
        <KpiCard icon={CalendarDays} label="Jornada" value={node.shift_id ? `Turno ${String(node.shift_id).slice(8)}` : EMPTY} foot={shiftLabel(node.shift_id)} />
        {safe && (
          <>
            <KpiCard icon={ShieldAlert} label="Dose estimada" value={`${num(last.nr15_dose_pct)}%`} foot="Da jornada, pela tabela da NR-15" accent={last.nr15_dose_pct >= 50} tone="yellow" />
            <KpiCard icon={Clock3} label="Tempo restante estimado" value={last.remaining_minutes == null ? EMPTY : `${last.remaining_minutes} min`}
              foot={last.remaining_minutes == null ? 'Só conta acima de 85 dB(A)' : 'Até chegar a 100% de dose'} />
            <KpiCard icon={HardHat} label="Proteção (estimativa)" value={PROTECTOR[last.protector_status] ?? EMPTY}
              foot={last.required_attenuation_db ? `Atenuação necessária: ${num(last.required_attenuation_db)} dB` : 'Sem atenuação necessária'} />
          </>
        )}
        <KpiCard icon={Waves} label="Frequência dominante" value={`${num(last.dominant_frequency_hz)} Hz`} foot={`Precisão de ${num(last.fft_resolution_hz)} Hz`} />
      </div>

      <div className="chart-grid two">
        <ChartCard title="Nível sonoro" sub={sub} action={<span className="mini-chip">dB(A)</span>}>
          <TrendLines data={data} limit={{ y: LIMIT_DBA, label: `${LIMIT_DBA} dB(A)` }} lines={[
            { key: 'spl', name: 'Nível', color: COLORS.yellow, width: 2.5 },
            { key: 'laeq', name: 'LAeq', color: COLORS.sand },
          ]} />
        </ChartCard>
        <ChartCard title="Energia do som por faixa" sub="% da potência ponderada A, leitura mais recente">
          <Bars data={bandsOf(NOISE_BANDS, last)} bars={[{ key: 'pct', name: '% da potência' }]} unit="%" />
        </ChartCard>
      </div>

      <div className="chart-grid two">
        {safe && (
          <ChartCard title="Dose estimada da jornada" sub={sub} action={<span className="mini-chip">%</span>}>
            <TrendLines data={data} limit={{ y: 100, label: '100%' }} lines={[{ key: 'dose', name: 'Dose', color: COLORS.yellow, width: 2.5 }]} />
          </ChartCard>
        )}
        <ChartCard title="Frequência dominante" sub="Sem ponderação A" action={<span className="mini-chip">Hz</span>}>
          <TrendLines data={data} lines={[{ key: 'freq', name: 'Frequência dominante', color: COLORS.yellow, width: 2.5 }]} />
        </ChartCard>
      </div>
    </>
  );
}
