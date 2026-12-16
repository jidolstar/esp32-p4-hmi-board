import json
import os
from queue import Empty, Queue
from time import monotonic
from uuid import uuid4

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


def wait_for(queue, description, deadline):
    try:
        return queue.get(timeout=max(0, deadline - monotonic()))
    except Empty:
        raise AssertionError(f"Timed out waiting for {description}") from None


def main():
    subscriptions = Queue()
    telemetry = Queue()
    replies = Queue()
    client = new_client(f"probe-{uuid4().hex[:16]}")

    def on_connect(connection, _userdata, _flags, reason_code, _properties):
        if reason_code.is_failure:
            subscriptions.put(False)
            return
        result, _ = connection.subscribe([(telemetry_topic, 0), (reply_topic, 0)])
        if result != mqtt.MQTT_ERR_SUCCESS:
            subscriptions.put(False)

    def on_subscribe(_connection, _userdata, _mid, reason_codes, _properties):
        subscriptions.put(len(reason_codes) == 2 and all(not code.is_failure for code in reason_codes))

    def on_message(_connection, _userdata, message):
        if message.topic == telemetry_topic:
            telemetry.put(message)
        elif message.topic == reply_topic:
            replies.put(message)

    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    client.connect_async(broker_host, broker_port, keepalive=15)
    client.loop_start()

    interval = float(os.getenv("MQTT_TELEMETRY_INTERVAL", "1"))
    deadline = monotonic() + max(20, 2 * interval + 10)
    try:
        if not wait_for(subscriptions, "SUBACK", deadline):
            raise AssertionError("Broker rejected the probe subscription")

        previous_sequence = 0
        for _ in range(2):
            message = wait_for(telemetry, telemetry_topic, deadline)
            payload = json.loads(message.payload)
            assert not message.retain and message.qos == 0, "Unexpected telemetry flags"
            assert payload["device_id"] == device_id, "Unexpected device ID"
            assert payload["seq"] > previous_sequence, "Telemetry sequence did not increase"
            previous_sequence = payload["seq"]
        print("PASS periodic telemetry (QoS 0)")

        binary = b"\x00\xff\x80" + uuid4().bytes
        for payload in (binary, b"", bytes(range(256)) * 2):
            info = client.publish(command_topic, payload, qos=0, retain=False)
            assert info.rc == mqtt.MQTT_ERR_SUCCESS, f"Command publish failed: {info.rc}"
            message = wait_for(replies, reply_topic, deadline)
            assert not message.retain and message.qos == 0, "Unexpected reply flags"
            assert message.payload == payload, f"Reply changed the {len(payload)}-byte payload"
        print("PASS byte-exact command/reply (binary, empty, 512 bytes)")
    finally:
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    main()
