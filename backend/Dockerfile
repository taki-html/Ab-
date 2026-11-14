# Estágio 1: compila o dashboard. O contexto do build é a raiz do repositório.
FROM node:24-slim AS frontend
WORKDIR /frontend
COPY frontend/package.json frontend/package-lock.json ./
RUN npm ci
COPY frontend ./
RUN npm run build

# Estágio 2: a API, que também serve o dashboard compilado.
FROM python:3.12-slim
WORKDIR /code
ENV PYTHONUNBUFFERED=1

# requirements antes do código: o pip só roda de novo se ele mudar
COPY backend/requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY backend/app ./app
COPY backend/tools ./tools
COPY --from=frontend /frontend/dist ./static

CMD ["uvicorn", "app.main:app", "--host", "0.0.0.0", "--port", "8000"]
