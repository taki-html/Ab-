const STATUS_NOISE = [
  ['Sem alerta', 'Abaixo de 85 dB(A) e dose estimada abaixo de 50%.'],
  ['Atenção', 'Nível de 85 dB(A) ou mais, ou dose estimada de 50% ou mais.'],
  ['Dose estimada excedida', 'A dose da jornada chegou a 100%.'],
  ['Acima de 115 dB(A)', 'Nível acima do máximo da tabela da NR-15.'],
  ['Não calibrado', 'O nó ainda não foi calibrado: nenhum status de ruído vale até lá.'],
];

const STATUS_VIBRATION = [
  ['Normal', 'Dentro do que a máquina fazia ao gravar a linha de base.'],
  ['Atenção', 'Algum indicador está a 2 desvios da linha de base, ou o espectro mudou 8%.'],
  ['Anomalia', 'Algum indicador está a 3 desvios da linha de base, ou o espectro mudou 15%.'],
  ['Sem linha de base', 'Ainda não foi gravada a linha de base no nó.'],
];

function StatusList({ title, items }) {
  return (
    <section className="mb-10">
      <h2 className="text-xl font-bold text-hive-gold mb-4">{title}</h2>
      <dl className="flex flex-col gap-3">
        {items.map(([name, meaning]) => (
          <div key={name}>
            <dt className="font-semibold">{name}</dt>
            <dd className="text-hive-muted">{meaning}</dd>
          </div>
        ))}
      </dl>
    </section>
  );
}

export default function Guide() {
  return (
    <div className="max-w-2xl mx-auto p-4 md:p-8 leading-relaxed">
      <h1 className="text-2xl md:text-3xl font-bold mb-6">Como ler a Colmeia</h1>

      <section className="mb-10">
        <p className="mb-4">
          Dois sensores ficam junto da máquina. Eles analisam o sinal ali mesmo e mandam só os
          resultados por rádio LoRa, a cada 5 segundos. O gateway recebe e repassa por MQTT, e este
          painel mostra o que chegou. O painel só observa: ele não comanda os sensores nem a máquina.
        </p>
        <p className="border-l-4 border-hive-yellow pl-4">
          Os valores de ruído são indicativos do ponto onde o sensor está. Não substituem dosímetro,
          sonômetro nem avaliação da NR-15, e o painel de vibração não substitui um analisador
          industrial.
        </p>
      </section>

      <StatusList title="Status do ruído" items={STATUS_NOISE} />
      <StatusList title="Status da vibração" items={STATUS_VIBRATION} />

      <section className="mb-10">
        <h2 className="text-xl font-bold text-hive-gold mb-4">Ajustes feitos no próprio nó</h2>
        <p className="mb-4">
          Calibração e linha de base ficam na memória do nó. Conecte o cabo USB, abra a serial em
          115200 baud e use estes comandos:
        </p>
        <ul className="flex flex-col gap-2">
          <li>
            <strong>Calibrar o ruído:</strong> <code className="text-hive-yellow">CAL P1 70.0</code>,{' '}
            <code className="text-hive-yellow">CAL P2 90.0</code> (com o valor lido no sonômetro) e{' '}
            <code className="text-hive-yellow">CAL SAVE</code>.
          </li>
          <li>
            <strong>Gravar a linha de base:</strong> com a máquina saudável,{' '}
            <code className="text-hive-yellow">BASE START</code>, espere pelo menos 20 s e{' '}
            <code className="text-hive-yellow">BASE SAVE</code>.
          </li>
        </ul>
      </section>
    </div>
  );
}
