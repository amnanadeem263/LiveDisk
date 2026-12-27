# Build from the repository root:  docker build -f backend/Dockerfile .
FROM python:3.12-slim
RUN apt-get update && apt-get install -y --no-install-recommends g++ make && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY engine engine
COPY backend backend
RUN rm -f engine/livedisk && make -C engine livedisk && pip install --no-cache-dir -r backend/requirements.txt
CMD ["sh", "-c", "uvicorn main:app --app-dir backend --host 0.0.0.0 --port ${PORT:-8000}"]
