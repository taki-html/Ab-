import { Activity, AudioLines, Bell, Download } from 'lucide-react';
import { SectionTitle } from '../../components/monitor';
import { downloadCsv, inAlert } from '../../lib/format';

// Uma linha por leitura: hora, status calculado e todos os campos do JSON do firmware.
const readingRows = (readings) => [...readings].reverse().map((r) => ({ hora_utc: r.ts, status: r.status, ...r.data }));

function ReportCard({ icon: Icon, title, text, count, onDownload }) {
  return (
    <div className="report-card">
      <span className="report-icon"><Icon size={22} /></span>
      <h3>{title}</h3>
      <p>{text}</p>
      <button className="button primary" onClick={onDownload} disabled={!count}>
        <Download size={15} /> Baixar CSV ({count})
      </button>
    </div>
  );
}

export default function Reports({ nodes, events, vibrationNode, noiseNode, vibrationReadings, noiseReadings, windowLabel }) {
  const stamp = new Date().toISOString().slice(0, 16).replace(/[-:T]/g, '');
  const online = nodes.filter((n) => n.online).length;

  return (
    <>
      <div className="report-cards">
        <ReportCard icon={Activity} title="Leituras de vibração" count={vibrationReadings.length}
          text={`Todas as leituras de ${vibrationNode?.device_id ?? 'vibração'} na janela escolhida, com todos os campos.`}
          onDownload={() => downloadCsv(`vibracao-${stamp}.csv`, readingRows(vibrationReadings))} />
        <ReportCard icon={AudioLines} title="Leituras de ruído" count={noiseReadings.length}
          text={`Todas as leituras de ${noiseNode?.device_id ?? 'ruído'} na janela escolhida, com todos os campos.`}
          onDownload={() => downloadCsv(`ruido-${stamp}.csv`, readingRows(noiseReadings))} />
        <ReportCard icon={Bell} title="Eventos" count={events.length}
          text="Mudanças de status dos últimos 7 dias, de todos os sensores."
          onDownload={() => downloadCsv(`eventos-${stamp}.csv`, events)} />
      </div>
      <section className="panel">
        <SectionTitle title="Resumo" sub="Do que está carregado agora" />
        <div className="report-summary">
          <div><span>Sensores</span><strong>{nodes.length}</strong></div>
          <div><span>Online</span><strong>{online} / {nodes.length}</strong></div>
          <div><span>Em alerta agora</span><strong>{nodes.filter(inAlert).length}</strong></div>
          <div><span>Janela das leituras</span><strong>{windowLabel}</strong></div>
        </div>
        <p className="chart-note">Hora em UTC. Separador ponto e vírgula, para abrir direto no Excel em português.</p>
      </section>
    </>
  );
}
