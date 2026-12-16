FROM python:3.12.12-slim-bookworm

ENV PYTHONUNBUFFERED=1
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY mqtt_fixture.py device.py integration_test.py ./
