import os
import re

from paho.mqtt import client as mqtt


device_id = os.getenv("MQTT_DEVICE_ID", "device-01")
if not re.fullmatch(r"[A-Za-z0-9_-]{1,16}", device_id):
    raise ValueError("MQTT_DEVICE_ID must have 1–16 letters, digits, underscores or hyphens")

broker_host = os.getenv("MQTT_HOST", "127.0.0.1")
broker_port = int(os.getenv("MQTT_PORT", "18883"))
topic_root = f"hmi-test/{device_id}"
telemetry_topic = f"{topic_root}/telemetry"
command_topic = f"{topic_root}/command"
reply_topic = f"{topic_root}/reply"


def new_client(client_id):
    return mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=client_id,
        protocol=mqtt.MQTTv311,
        clean_session=True,
    )
