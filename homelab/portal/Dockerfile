FROM python:3.13-slim

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1

WORKDIR /app

# Message cards need letters with accents, and color emoji. libfribidi0 lets Pillow join
# emoji parts, such as skin tones and flags.
RUN apt-get update \
    && apt-get install -y --no-install-recommends fonts-liberation fonts-noto-color-emoji libfribidi0 \
    && rm -rf /var/lib/apt/lists/*

COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY app.py cards.py store.py weather.py ./
COPY templates ./templates
COPY static ./static

RUN useradd --create-home --uid 10001 portal
USER portal

EXPOSE 8000

CMD ["gunicorn", "--bind", "0.0.0.0:8000", "--workers", "2", "--threads", "2", "--access-logfile", "-", "app:app"]
