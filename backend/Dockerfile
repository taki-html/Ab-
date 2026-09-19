FROM python:3.12-slim

WORKDIR /code

# requirements antes do codigo: o pip so roda de novo se ele mudar
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY app ./app

# --reload porque app/ esta montado como volume no compose
CMD ["uvicorn", "app.main:app", "--host", "0.0.0.0", "--port", "8000", "--reload"]
