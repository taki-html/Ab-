// Mensagens de quando ainda não há nada para mostrar. Um lugar só para as três páginas.
export function ApiError({ message }) {
  return (
    <div className="max-w-xl mx-auto mt-16 px-4">
      <h1 className="text-2xl font-bold text-hive-alert mb-3">Sem resposta da API</h1>
      <p className="text-hive-muted mb-3">
        A página tenta de novo sozinha. Confira se os containers estão rodando com{' '}
        <code className="text-hive-yellow">docker compose ps</code>.
      </p>
      <p className="text-sm text-hive-muted">Detalhe: {message}</p>
    </div>
  );
}

export function NoReadings() {
  return (
    <div className="max-w-xl mx-auto mt-16 px-4">
      <h1 className="text-2xl font-bold mb-3">Nenhuma leitura ainda</h1>
      <p className="text-hive-muted mb-3">
        Ligue os nós e o gateway, ou rode o nó falso para ver o painel funcionando:
      </p>
      <code className="block bg-hive-brown text-hive-yellow p-3 text-sm overflow-x-auto">
        docker compose exec backend python tools/fake-node.py
      </code>
    </div>
  );
}
