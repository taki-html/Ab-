import { useEffect, useState } from 'react';

// Busca a rota a cada intervalo. A próxima busca só agenda depois que a anterior termina.
// path nulo = não busca nada (ex.: ainda não há sensor daquele tipo).
export function usePolling(path, intervalMs = 2000) {
  const [data, setData] = useState(null);
  const [error, setError] = useState(null);

  useEffect(() => {
    if (!path) return undefined;
    let active = true;
    let timer;

    const load = async () => {
      try {
        const response = await fetch(path);
        if (!response.ok) throw new Error(`A API respondeu ${response.status}`);
        const result = await response.json();
        if (active) {
          setData(result);
          setError(null);
        }
      } catch (err) {
        if (active) setError(err.message);
      } finally {
        if (active) timer = setTimeout(load, intervalMs);
      }
    };

    load();
    return () => {
      active = false;
      clearTimeout(timer);
    };
  }, [path, intervalMs]);

  return { data, error };
}
