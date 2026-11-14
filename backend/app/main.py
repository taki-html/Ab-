"""API REST e dashboard. Um processo: FastAPI + cliente MQTT + MySQL (§7 da arquitetura)."""
from contextlib import asynccontextmanager
from pathlib import Path

import pymysql
from fastapi import FastAPI, Query, Request
from fastapi.responses import JSONResponse
from fastapi.staticfiles import StaticFiles

from . import db, mqtt_client

STATIC_DIR = Path(__file__).parent.parent / "static"


@asynccontextmanager
async def lifespan(app):
    mqtt_client.start()
    yield
    mqtt_client.stop()


app = FastAPI(title="PA20-22", lifespan=lifespan)


@app.exception_handler(pymysql.err.OperationalError)
def database_unavailable(request: Request, exc):
    return JSONResponse(status_code=503, content={"detail": "Banco de dados indisponível"})


@app.get("/api/nodes")
def nodes():
    return db.list_nodes()


@app.get("/api/readings")
def readings(device: str | None = None, limit: int = Query(50, ge=1, le=1000)):
    return db.list_readings(device, limit)


@app.get("/api/events")
def events(device: str | None = None, limit: int = Query(50, ge=1, le=1000)):
    return db.list_events(device, limit)


@app.get("/api/gateway")
def gateway():
    return mqtt_client.gateway_snapshot()


# Por último: tudo que não é /api é o dashboard já compilado.
if STATIC_DIR.is_dir():
    app.mount("/", StaticFiles(directory=STATIC_DIR, html=True), name="dashboard")
