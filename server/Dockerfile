FROM python:3.12-slim

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY schema_postgres.sql sync_server.py ./

ENV HOST=0.0.0.0
ENV PORT=8080
ENV MEDIA_BACKEND=local
ENV MEDIA_DIR=/data/media

EXPOSE 8080
CMD ["python3", "sync_server.py"]
