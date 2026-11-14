export const EMPTY = '—';

export function num(value, digits = 1) {
  if (value === null || value === undefined) return EMPTY;
  return Number(value).toLocaleString('pt-BR', {
    minimumFractionDigits: digits,
    maximumFractionDigits: digits,
  });
}

export function clock(iso) {
  return iso ? new Date(iso).toLocaleTimeString('pt-BR', { hour12: false }) : EMPTY;
}

export function dateTime(iso) {
  return iso
    ? new Date(iso).toLocaleString('pt-BR', { dateStyle: 'short', timeStyle: 'medium' })
    : EMPTY;
}

// shift_id é AAAAMMDDT (ver §5 da arquitetura)
export function shiftLabel(shiftId) {
  if (!shiftId) return EMPTY;
  const text = String(shiftId);
  return `${text.slice(6, 8)}/${text.slice(4, 6)}/${text.slice(0, 4)}, turno ${text.slice(8)}`;
}

const STATUS = {
  OK: { label: 'Sem alerta', tone: 'ok' },
  NORMAL: { label: 'Normal', tone: 'ok' },
  ATENCAO: { label: 'Atenção', tone: 'warn' },
  DOSE_EXCEDIDA: { label: 'Dose estimada excedida', tone: 'alert' },
  CRITICO_115: { label: 'Acima de 115 dB(A)', tone: 'alert' },
  ANOMALIA: { label: 'Anomalia', tone: 'alert' },
  NAO_CALIBRADO: { label: 'Não calibrado', tone: 'none' },
  SEM_BASELINE: { label: 'Sem linha de base', tone: 'none' },
};

export function statusInfo(status) {
  return STATUS[status] ?? { label: status ?? EMPTY, tone: 'none' };
}

export const PROTECTOR = {
  SEM_INDICACAO_85: 'Sem indicação de protetor',
  SELECIONAR_EPI: 'Selecionar um protetor',
  EPI_OK: 'Protetor parece suficiente',
  EPI_INSUFICIENTE: 'Protetor parece insuficiente',
  CRITICO: 'Nível crítico',
};

// Classe da pílula de status do painel (Dashboard.css) para cada tom.
export const TONE_PILL = {
  ok: 'good',
  warn: 'warning',
  alert: 'danger',
  none: 'neutral',
};

export function placeName(sensorType, data) {
  return sensorType === 'NOISE' ? `Área ${data?.area_id ?? EMPTY}` : `Máquina ${data?.machine_id ?? EMPTY}`;
}

export const NOISE_BANDS = [
  ['31–125 Hz', 'noise_band_31_125_pct'],
  ['125–250', 'noise_band_125_250_pct'],
  ['250–500', 'noise_band_250_500_pct'],
  ['500–1 k', 'noise_band_500_1000_pct'],
  ['1–2 k', 'noise_band_1000_2000_pct'],
  ['2–4 k', 'noise_band_2000_4000_pct'],
  ['4–8 k', 'noise_band_4000_8000_pct'],
  ['8–15 k', 'noise_band_8000_15000_pct'],
];

export const VIBRATION_BANDS = [
  ['5–10 Hz', 'vib_band_5_10_pct'],
  ['10–25', 'vib_band_10_25_pct'],
  ['25–50', 'vib_band_25_50_pct'],
  ['50–100', 'vib_band_50_100_pct'],
  ['100–150', 'vib_band_100_150_pct'],
  ['150–180', 'vib_band_150_180_pct'],
];

export function bandsOf(definition, data) {
  return definition.map(([label, key]) => ({ label, pct: data?.[key] ?? null }));
}

// readings vem da API com a mais nova primeiro; gráfico e CSV querem da mais antiga para a mais nova.
export function series(readings, pick) {
  return [...(readings ?? [])].reverse().map((reading) => ({ time: clock(reading.ts), ...pick(reading.data, reading) }));
}

// CSV com ; e BOM: o Excel em pt-BR abre direto, com acentos.
export function downloadCsv(filename, rows) {
  if (!rows?.length) return;
  const columns = [...new Set(rows.flatMap((row) => Object.keys(row)))];
  const escape = (value) => `"${String(value ?? '').replaceAll('"', '""')}"`;
  const csv = '﻿' + [columns.map(escape).join(';'), ...rows.map((row) => columns.map((key) => escape(row[key])).join(';'))].join('\r\n');
  const url = URL.createObjectURL(new Blob([csv], { type: 'text/csv;charset=utf-8;' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = filename;
  link.click();
  URL.revokeObjectURL(url);
}

// Sensor online com status de Atenção ou pior.
export function inAlert(node) {
  return node.online && ['warn', 'alert'].includes(statusInfo(node.status).tone);
}

// O número principal de cada sensor: velocidade na vibração, nível na hora no ruído.
export function mainValue(sensorType, data) {
  return sensorType === 'NOISE' ? `${num(data?.spl_dba_slow)} dB(A)` : `${num(data?.velocity_rms_mm_s_est, 2)} mm/s`;
}
