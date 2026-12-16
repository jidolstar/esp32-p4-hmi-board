import json
import math
import os
import signal
from threading import Event

from paho.mqtt import client as mqtt

from mqtt_fixture import (
    broker_host,
    broker_port,
    command_topic,
    device_id,
    new_client,
    reply_topic,
    telemetry_topic,
)


def main():
    interval = float(os.getenv("MQTT_TELEMETRY_INTERVAL", "1"))
    if not math.isfinite(interval) or interval <= 0:
        raise ValueError("MQTT_TELEMETRY_INTERVAL must be a positive finite number")

    stopped = Event()
    subscribed = Event()
    client = new_client(f"sim-{device_id}")

    def on_connect(connection, _userdata, _flags, reason_code, _properties):
        if reason_code.is_failure:
            print(f"MQTT connection rejected: {reason_code}")
            return
        result, _ = connection.subscribe(command_topic, qos=0)
        if result != mqtt.MQTT_ERR_SUCCESS:
            print(f"MQTT subscribe request failed: {result}")

    def on_subscribe(_connection, _userdata, _mid, reason_codes, _properties):
        if len(reason_codes) != 1 or reason_codes[0].is_failure:
            print(f"MQTT subscription rejected: {reason_codes}")
            return
        subscribed.set()
        print(f"Subscribed to {command_topic}")

    def on_disconnect(_connection, _userdata, _flags, reason_code, _properties):
        subscribed.clear()
        print(f"MQTT disconnected: {reason_code}")

    def on_message(connection, _userdata, message):
        if message.topic == command_topic and not message.retain:
            connection.publish(reply_topic, message.payload, qos=0, retain=False)

    def stop(_signum, _frame):
        stopped.set()

    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_disconnect = on_disconnect
    client.on_message = on_message
    client.reconnect_delay_set(min_delay=1, max_delay=5)
    client.connect_async(broker_host, broker_port, keepalive=15)
    client.loop_start()

    sequence = 0
    try:
        while not stopped.wait(interval):
            if subscribed.is_set():
                sequence += 1
                payload = json.dumps({"device_id": device_id, "seq": sequence})
                client.publish(telemetry_topic, payload, qos=0, retain=False)
    finally:
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    main()
