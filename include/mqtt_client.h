// espMqttClientAsync 1.7.3 mit ESPAsyncTCP 2.0.0 auf dem ESP8266:
// AsyncClient meldet disconnected(), bis der TCP-Aufbau fertig ist. Der MQTT-Client hält das für einen
// Fehlschlag, verwirft sein CONNECT-Paket und hängt, sobald TCP kurz darauf doch steht.
// Außerdem schließt stop() auf dem ESP8266 die Verbindung nicht. Beides korrigiert diese Zwischenschicht.
#pragma once
#include <Arduino.h>
#include <espMqttClientAsync.h>

class GwonMqtt : public espMqttClientAsync {
 public:
  GwonMqtt() : transport_(*this) { _transport = &transport_; }

 private:
  static constexpr uint32_t kConnectLimitMs = 60000;  // nur Notbremse, echte Fehler melden sich per Callback

  struct Fixed : espMqttClientInternals::Transport {
    explicit Fixed(GwonMqtt& o) : owner(o) {}
    GwonMqtt& owner;
    uint32_t started = 0;
    espMqttClientInternals::ClientAsync& inner() { return owner._clientAsync; }

    bool connect(IPAddress ip, uint16_t port) override { started = millis(); return inner().connect(ip, port); }
    bool connect(const char* host, uint16_t port) override { started = millis(); return inner().connect(host, port); }
    size_t write(const uint8_t* buf, size_t size) override { return inner().write(buf, size); }
    int read(uint8_t* buf, size_t size) override { return inner().read(buf, size); }
    void stop() override { if (inner().connected()) inner().client.close(); }
    bool connected() override { return inner().connected(); }
    bool disconnected() override {
      if (owner._state == State::connectingTcp2) return millis() - started > kConnectLimitMs;
      return inner().disconnected();
    }
  } transport_;
};
