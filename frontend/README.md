# Dashboard (React)

Roda fora do Docker, em dev:

```bash
npm create vite@latest . -- --template react
npm install recharts
npm run dev
```

A API está em `http://localhost:8000`. O CORS já está liberado para as
portas 5173 e 3000.

**Endpoints**

- `GET  /api/nodes`
- `GET  /api/readings?node_id=n1&limit=50`
- `POST /api/nodes/n1/toggle` com corpo `{"sampling": false}`

Cada leitura traz `spectrum`: uma lista de 33 objetos `{hz, amp}` — é isso
que vai direto no `<LineChart>` do Recharts. Faça polling a cada 2 s.
