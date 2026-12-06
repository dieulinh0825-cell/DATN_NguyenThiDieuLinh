import math

THRESHOLD_KEYS = ("watch_cm", "warning_cm", "danger_cm")


def number(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


DEFAULT_THRESHOLDS = {"watch_cm": 10, "warning_cm": 20, "danger_cm": 40}


def validate_thresholds(value):
    if not isinstance(value, dict) or set(value) != set(THRESHOLD_KEYS):
        return DEFAULT_THRESHOLDS.copy()
    levels = [value[key] for key in THRESHOLD_KEYS]
    if not all(number(level) for level in levels) or not 0 < levels[0] < levels[1] < levels[2] <= 1000:
        return DEFAULT_THRESHOLDS.copy()
    return dict(zip(THRESHOLD_KEYS, levels))


def snapshot(root, now_ms):
    root = {} if root is None else root
    if not isinstance(root, dict):
        raise ValueError("Expected a database object.")
    settings = root.get("settings")
    settings = {} if settings is None else settings
    raw_devices = root.get("devices")
    raw_devices = {} if raw_devices is None else raw_devices
    if not isinstance(settings, dict) or not isinstance(raw_devices, dict):
        raise ValueError("Expected settings and devices objects.")
    thresholds = validate_thresholds(settings.get("thresholds"))
    devices = []
    for device_id, raw in raw_devices.items():
        if not isinstance(raw, dict):
            continue
        config = raw.get("config") if isinstance(raw.get("config"), dict) else raw
        data = raw.get("telemetry") if isinstance(raw.get("telemetry"), dict) else raw
        lat, lng = data.get("lat"), data.get("lng")
        has_position = number(lat) and number(lng) and -90 <= lat <= 90 and -180 <= lng <= 180
        updated = data.get("updated_at")
        online = number(updated) and -5000 <= now_ms - updated <= 6000
        fix_at = data.get("fix_at")
        fresh_fix = number(fix_at) and -5000 <= now_ms - fix_at <= 6000
        sensor = (data.get("water_source") == "jsn_sr04t" or
                  config.get("water_sensor") == "jsn_sr04t" or
                  "water_valid" in data or "water_level_cm" in data)
        height = config.get("sensor_height_cm", 80)
        height = height if number(height) and height > 0 else 80
        distance = None
        if sensor:
            water = data.get("water_level_cm")
            sample_age = data.get("water_sample_age_ms", 0)
            if not (online and data.get("water_valid") is True and
                    number(sample_age) and 0 <= sample_age < 2000 and
                    number(water) and 0 <= water <= height):
                water = None
            if water is not None and number(data.get("distance_cm")):
                distance = data["distance_cm"]
        else:
            # Keep older demo stations readable, never use their value as sensor fallback.
            water = config.get("static_water_level_cm")
        level = "unknown"
        if number(water) and water >= 0:
            level = "normal"
            for key, status in zip(THRESHOLD_KEYS, ("watch", "warning", "danger")):
                if water >= thresholds[key]:
                    level = status
        else:
            water = None
        gps_valid = online and fresh_fix and has_position and data.get("gps_valid") is True
        if "gps_valid" in data and not gps_valid:
            has_position = False
        devices.append({
            "id": device_id, "name": config.get("name") or device_id,
            "lat": lat if has_position else None, "lng": lng if has_position else None,
            "online": online, "gps_valid": gps_valid,
            "updated_at": updated if number(updated) else None,
            "fix_at": fix_at if (number(fix_at) and has_position) else None,
            "satellites": data.get("satellites", 0),
            "water_level_cm": water, "water_valid": water is not None,
            "water_source": "jsn_sr04t" if sensor else "static",
            "distance_cm": distance, "sensor_height_cm": height if sensor else None,
            "level": level,
        })
    return {"devices": devices, "thresholds": thresholds, "server_time": now_ms}
