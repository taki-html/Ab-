import { Activity, Gauge, Move, Thermometer, Waves, Zap } from 'lucide-react';
import { Bars, ChartCard, EmptyState, InfoBanner, KpiCard, StatusPill, TrendLines } from '../../components/monitor';
import { COLORS } from '../../lib/colors';
import { bandsOf, EMPTY, num, placeName, series, VIBRATION_BANDS } from '../../lib/format';

// 0 quer dizer "não houve segundo ou terceiro pico" (§5)
function peaksOf(last) {
  return [last.peak_2_frequency_hz, last.peak_3_frequency_hz].filter((hz) => hz > 0).map((hz) => num(hz, 1)).join(', ');
}

export default function Vibration({ vibrationNode: node, vibrationReadings, windowLabel }) {
  if (!node) return <section className="panel"><EmptyState icon={Activity} title="Nenhum sensor de vibração" sub="O nó de vibração ainda não mandou leitura." /></section>;

  const { last } = node;
  const data = series(vibrationReadings, (d) => ({
    velocity: d.velocity_rms_mm_s_est, rms: d.rms_vector_g, peak: d.peak_g, crest: d.crest_factor,
    x: d.rms_x_g, y: d.rms_y_g, z: d.rms_z_g, freq: d.dominant_frequency_hz,
  }));
  const sub = `${placeName('VIBRATION', last)} · ${windowLabel}`;
  const otherPeaks = peaksOf(last);

  return (
    <>
      {node.status === 'SEM_BASELINE' ? (
        <InfoBanner icon={Activity}>
          <strong>Sem linha de base:</strong> com a máquina saudável, mande <code>BASE START</code> pela serial,
          espere pelo menos 20 s e mande <code>BASE SAVE</code>. Até lá não há status de vibração.
        </InfoBanner>
      ) : (
        <InfoBanner icon={Activity}>
          <strong>Estimativas:</strong> velocidade e deslocamento são integrados acima de 10 Hz, com um sensor MEMS
          que vai até 180 Hz. Servem para acompanhar a máquina contra ela mesma; não substituem um analisador ISO 20816.
        </InfoBanner>
      )}

      <div className="kpi-grid">
        <KpiCard icon={Activity} label="Velocidade estimada" value={`${num(last.velocity_rms_mm_s_est, 2)} mm/s`}
          foot={<StatusPill status={node.status} online={node.online} />} />
        <KpiCard icon={Waves} label="Aceleração RMS" value={`${num(last.rms_vector_g, 3)} g`} foot={`${num(last.rms_vector_m_s2, 2)} m/s², sem a gravidade`} />
        <KpiCard icon={Zap} label="Pico" value={`${num(last.peak_g, 3)} g`} foot={`Eixo dominante: ${last.dominant_axis ?? EMPTY}`} />
        <KpiCard icon={Gauge} label="Fator de crista" value={num(last.crest_factor, 2)} foot="Pico dividido pelo RMS" />
        <KpiCard icon={Waves} label="Frequência dominante" value={`${num(last.dominant_frequency_hz, 1)} Hz`}
          foot={otherPeaks ? `Outros picos: ${otherPeaks} Hz` : 'Sem outros picos relevantes'} />
        <KpiCard icon={Gauge} label="Rotação estimada" value={`${num(last.dominant_rpm_est, 0)} rpm`} foot="Vale se o pico dominante for a rotação do eixo" />
        <KpiCard icon={Move} label="Deslocamento estimado" value={`${num(last.displacement_rms_um_est)} µm`} foot="RMS, acima de 10 Hz" />
        <KpiCard icon={Thermometer} label="Ambiente"
          value={last.environment_valid ? `${num(last.ambient_temperature_c)} °C` : EMPTY}
          foot={last.environment_valid ? `${num(last.pressure_hpa, 0)} hPa` : 'Barômetro sem resposta'} />
      </div>

      <div className="chart-grid two">
        <ChartCard title="Velocidade estimada" sub={sub} action={<span className="mini-chip">mm/s</span>}>
          <TrendLines data={data} lines={[{ key: 'velocity', name: 'Velocidade', color: COLORS.yellow, width: 2.5 }]} />
        </ChartCard>
        <ChartCard title="Aceleração RMS e pico" sub={sub} action={<span className="mini-chip">g</span>}>
          <TrendLines data={data} lines={[
            { key: 'rms', name: 'RMS', color: COLORS.yellow, width: 2.5 },
            { key: 'peak', name: 'Pico', color: COLORS.orange },
          ]} />
        </ChartCard>
      </div>

      <div className="chart-grid two">
        <ChartCard title="Aceleração por eixo" sub="RMS de cada eixo, em g">
          <TrendLines data={data} lines={[
            { key: 'x', name: 'Eixo X', color: COLORS.yellow },
            { key: 'y', name: 'Eixo Y', color: COLORS.orange },
            { key: 'z', name: 'Eixo Z', color: COLORS.sand },
          ]} />
        </ChartCard>
        <ChartCard title="Fator de crista" sub="Sobe quando aparecem impactos (ex.: rolamento)">
          <TrendLines data={data} lines={[{ key: 'crest', name: 'Fator de crista', color: COLORS.yellow, width: 2.5 }]} />
        </ChartCard>
      </div>

      <div className="chart-grid two">
        <ChartCard title="Energia por faixa de frequência" sub="% da potência de aceleração (3 eixos), leitura mais recente">
          <Bars data={bandsOf(VIBRATION_BANDS, last)} bars={[{ key: 'pct', name: '% da potência' }]} unit="%" />
        </ChartCard>
        <ChartCard title="Frequência dominante" sub={`Resolução de ${num(last.fft_resolution_hz, 2)} Hz`} action={<span className="mini-chip">Hz</span>}>
          <TrendLines data={data} lines={[{ key: 'freq', name: 'Frequência dominante', color: COLORS.yellow, width: 2.5 }]} />
        </ChartCard>
      </div>
    </>
  );
}
