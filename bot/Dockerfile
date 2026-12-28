FROM python:3.13-slim
RUN pip install --no-cache-dir paho-mqtt==2.1.0
COPY gwon_bot.py /app/gwon_bot.py
USER 10001:10001
CMD ["python", "-u", "/app/gwon_bot.py"]
