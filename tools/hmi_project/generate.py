"""Deterministic host/profile build input generation."""

from __future__ import annotations

import hashlib
import json
import re
import shutil
import uuid
from pathlib import Path

from .manifest import Profile, ProfileRegistry, SUPPORTED_HOSTS
from .pages import check_page_source_isolation, load_page_registry

GENERATOR_VERSION = 45
RELEASE_VERSION_CONFIG = "release_version.txt"
VERSION_PATTERN = re.compile(r"(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}")

# ESP32-P4의 슬롯 0(TF)과 슬롯 1(Hosted)이 쓰는 공통 SDK 경계.
JC8012P4A1_SDMMC_WRAPPERS = (
    "init", "init_slot", "deinit", "deinit_slot", "do_transaction",
    "set_bus_width", "set_card_clk", "set_bus_ddr_mode", "set_cclk_always_on",
    "set_input_delay", "io_int_enable",
)

MODULE_INPUTS = {
    name: {
        "sources": tuple(f"modules/{name}/src/{source}.cpp" for source in sources),
        "include_dirs": (f"modules/{name}/include",),
    }
    for name, sources in {
        "camera": ("camera_gallery_controller", "gallery_index", "photo_jpeg"),
        "connectivity": (
            "wifi_ap_runtime", "wifi_ap_web_controller", "wifi_ap_web_protocol",
            "wifi_scan_service", "wifi_sta_registration", "wifi_station_settings",
        ),
        "i18n": ("locale", "format"),
        "goapi": ("go_api_parser", "go_api_time", "go_data_service", "history_aggregator", "visibility_set"),
        "http": (),
        "json": ("json_reader",),
        "mqtt": ("mqtt_broker_settings", "mqtt_message_history", "mqtt_monitor"),
        "polylink-ci": ("polylink_ci",),
        "power": ("screen_power_controller",),
        "qr": ("scanner",),
        "settings": ("level_settings",),
        "storage": ("storage_access_controller", "wav_reader", "wav_stream"),
        "text": ("utf8", "editor", "hangul_composer", "input_model", "keyboard_layout"),
        "time": ("date_time", "date_time_model", "time_sync_controller"),
        "ui": ("components", "theme", "font_repository", "virtual_keyboard", "screen_wake_guard",
               "user_text_label", "user_text_input_line"),
    }.items()
}
MODULE_INPUTS["lcd-cache-safe"] = {"sources": (), "include_dirs": ()}
MODULE_INPUTS["qr"]["sources"] += tuple(
    f"modules/qr/src/third_party/quirc/{name}.c"
    for name in ("quirc", "identify", "decode", "version_db")
)
MODULE_HMI_SOURCES = {
    "lcd-cache-safe": (
        "platform/hmi/display/cache_safe/idf_5_5_4/dw_gdma.c",
        "platform/hmi/display/cache_safe/idf_5_5_4/esp_lcd_panel_dpi.c",
        "platform/hmi/display/cache_safe/idf_5_5_4/esp_cam_ctlr_csi.c",
    ),
    "http": ("platform/hmi/http/esp_https_client.cpp",),
    "mqtt": ("platform/hmi/mqtt/esp_mqtt_client.cpp", "platform/hmi/mqtt/preferences_mqtt_settings_store.cpp"),
    "power": ("platform/hmi/power/board_screen_power.cpp",),
    "camera": ("platform/hmi/camera/board_camera_preview.cpp",),
    "connectivity": (
        "platform/hmi/connectivity/esp_hosted_wifi_ap.cpp",
        "platform/hmi/connectivity/esp_hosted_wifi_sta.cpp",
        "platform/hmi/connectivity/preferences_wifi_station_settings_store.cpp",
    ),
    "storage": ("platform/hmi/storage/board_storage_access.cpp",),
    "settings": ("platform/hmi/settings/preferences_text_settings.cpp",),
    "time": ("platform/hmi/time/esp_network_time.cpp",),
}
MODULE_WINDOWS_SOURCES = {
    "http": ("platform/windows/http/winhttp_client.cpp",),
    "mqtt": ("platform/windows/mqtt/mqtt_packet_codec.cpp",
             "platform/windows/mqtt/winsock_mqtt_client.cpp", "platform/windows/mqtt/registry_mqtt_settings_store.cpp"),
    "power": ("platform/windows/power/memory_screen_power_settings.cpp",),
    "camera": ("platform/windows/camera/virtual_camera_port.cpp",),
    "connectivity": (
        "platform/windows/connectivity/virtual_wifi_sta.cpp",
        "platform/windows/connectivity/virtual_wifi_ap.cpp",
    ),
    "time": ("platform/windows/time/virtual_time_sync_ports.cpp",),
    "settings": ("platform/windows/settings/memory_text_settings.cpp",),
}

WINDOWS_INPUTS = {
    "sources": (
        "hosts/windows/main.cpp",
        "platform/windows/level_settings_adapter.cpp",
        "platform/windows/lvgl_mem.cpp",
        "platform/windows/sdl_lvgl_port.cpp",
    ),
    "include_dirs": ("include", "platform/windows"),
}

HMI_INPUTS = {
    "sources": ("hosts/hmi/main.cpp", "platform/hmi/lvgl_mem.cpp",
                "platform/hmi/level_settings_adapter.cpp"),
    "include_dirs": ("include", "platform/hmi"),
}

BOARD_INPUTS = {
    "jc8012p4a1": {
        "sources": (
            "boards/jc8012p4a1/board.cpp",
            "boards/jc8012p4a1/storage.cpp",
            "boards/jc8012p4a1/internal/sdmmc_bus.cpp",
            "boards/jc8012p4a1/internal/lvgl_port.cpp",
            "boards/jc8012p4a1/internal/mipi_dsi_display.cpp",
            "boards/jc8012p4a1/internal/touch_controller.cpp",
            "boards/jc8012p4a1/internal/audio_preview.cpp",
            "boards/jc8012p4a1/internal/vendor/lcd/esp_lcd_jd9365.c",
            "boards/jc8012p4a1/internal/vendor/touch/esp_lcd_gsl3680.c",
            "boards/jc8012p4a1/internal/vendor/touch/esp_lcd_touch.c",
            "boards/jc8012p4a1/internal/vendor/touch/gsl_point_id.c",
        ),
        "storage_sources": ("boards/jc8012p4a1/internal/usb_msc_driver.cpp",),
        "time_sources": ("boards/jc8012p4a1/internal/rx8025t.cpp",),
        "camera_sources": ("boards/jc8012p4a1/camera.cpp",
                           "boards/jc8012p4a1/internal/mipi_csi_camera.cpp"),
        "include_dirs": ("boards/jc8012p4a1",),
    },
    "jc1060p470c": {
        "sources": tuple(f"boards/jc1060p470c/{name}.cpp" for name in (
            "board", "storage", "internal/sd_storage", "internal/lvgl_port",
            "internal/i2c_transaction", "internal/mipi_dsi_display", "internal/touch_controller",
            "audio", "internal/audio_service", "internal/audio_output", "internal/wav_reader",
        )),
        "storage_sources": ("boards/jc1060p470c/internal/usb_msc_driver.cpp",),
        "asset_sources": ("boards/jc1060p470c/internal/asset_usb_updater.cpp",),
        "camera_sources": ("boards/jc1060p470c/camera.cpp",
                           "boards/jc1060p470c/internal/mipi_csi_camera.cpp"),
        "include_dirs": ("boards/jc1060p470c",),
    },
}


class GenerationError(RuntimeError):
    """Generated input is invalid, stale, or could not be committed safely."""

    def __init__(self, code: str, message: str) -> None:
        super().__init__(message)
        self.code = code

    def __str__(self) -> str:
        return f"[{self.code}] {super().__str__()}"


def _unique(values: list[str]) -> list[str]:
    return list(dict.fromkeys(values))


def _repository_path(path: Path, repository_root: Path) -> str:
    try:
        return path.resolve().relative_to(repository_root.resolve()).as_posix()
    except ValueError as error:
        raise GenerationError(
            "generator-path-escape", f"path '{path}' is outside the repository"
        ) from error


def _require_files(repository_root: Path, values: list[str], group: str) -> None:
    for value in values:
        if not (repository_root / value).is_file():
            raise GenerationError(
                "missing-generator-input", f"{group} file '{value}' does not exist"
            )


def _require_directories(repository_root: Path, values: list[str], group: str) -> None:
    for value in values:
        if not (repository_root / value).is_dir():
            raise GenerationError(
                "missing-generator-input", f"{group} directory '{value}' does not exist"
            )


def resolve_profile_inputs(
    repository_root: Path, profile: Profile, host: str, board_id: str | None = None
) -> dict:
    if host not in SUPPORTED_HOSTS:
        raise GenerationError("unsupported-host", f"unsupported host '{host}'")
    if host not in profile.enabled_hosts:
        raise GenerationError(
            "unsupported-profile-host",
            f"profile '{profile.id}' does not enable host '{host}'",
        )

    repository_root = repository_root.resolve()
    profile_sources: list[str] = []
    for source_group in ("common", host):
        for source in profile.data["sources"][source_group]:
            profile_sources.append(
                _repository_path(profile.root / source, repository_root)
            )

    page_sources: list[str] = []
    page_descriptors: list[dict] = []
    page_registry = load_page_registry(repository_root, profile)
    if page_registry is not None:
        for page in page_registry.pages:
            for source_group in ("common", host):
                for source in page.data["sources"][source_group]:
                    page_sources.append(
                        _repository_path(profile.root / source, repository_root)
                    )
            page_descriptors.append(
                {
                    "id": page.data["id"],
                    "dashboard_title_key": page.data.get(
                        "dashboard_title_key", page.data["title_key"]
                    ),
                    "title_key": page.data["title_key"],
                    "description_key": page.data["description_key"],
                    "order": page.data["order"],
                    "data_key": page.data["data_key"],
                    "entry": {
                        "header": _repository_path(
                            profile.root / page.data["entry"]["header"],
                            repository_root,
                        ),
                        "type": page.data["entry"]["type"],
                    },
                    "capabilities": page.data["capabilities"],
                    "verification": page.data["verification"],
                    **(
                        {"dashboard_symbol": page.data["dashboard_symbol"]}
                        if "dashboard_symbol" in page.data
                        else {}
                    ),
                    # schema 2 registry에는 없다. 생성 descriptor도 이 값이 있을 때만 필드를 더한다.
                    **(
                        {"section": page.data["section"]}
                        if "section" in page.data
                        else {}
                    ),
                }
            )

    profile_include_dirs = [
        _repository_path(profile.root / include_dir, repository_root)
        for include_dir in profile.data["include_dirs"]
    ]
    module_sources: list[str] = []
    module_include_dirs: list[str] = []
    for module in profile.data["modules"]:
        if module not in MODULE_INPUTS:
            raise GenerationError(
                "unsupported-module", f"module '{module}' has not been ported"
            )
        module_input = MODULE_INPUTS[module]
        module_sources.extend(module_input["sources"])
        module_include_dirs.extend(module_input["include_dirs"])
    if {"ui", "time"}.issubset(profile.data["modules"]):
        module_sources.append("modules/ui/src/date_time_view.cpp")
    if {"ui", "connectivity"}.issubset(profile.data["modules"]):
        module_sources.append("modules/ui/src/wifi_settings_view.cpp")

    host_input = WINDOWS_INPUTS if host == "windows" else HMI_INPUTS
    host_sources = list(host_input["sources"])
    host_include_dirs = list(host_input["include_dirs"])
    module_host_sources = MODULE_WINDOWS_SOURCES if host == "windows" else MODULE_HMI_SOURCES
    for module in profile.data["modules"]:
        host_sources.extend(module_host_sources.get(module, ()))
    if host == "windows" and {"camera", "storage"}.issubset(profile.data["modules"]):
        host_sources.append("platform/windows/camera/virtual_gallery_storage.cpp")
    board_sources: list[str] = []
    board_include_dirs: list[str] = []
    if host == "hmi":
        if {"camera", "storage"}.issubset(profile.data["modules"]):
            host_sources.extend(("platform/hmi/camera/board_gallery_storage.cpp",
                                 "platform/hmi/camera/gallery_sd_files.cpp",
                                 "platform/hmi/camera/gallery_jpeg.cpp"))
        board_id = profile.select_hmi_board(board_id)
        if board_id not in BOARD_INPUTS:
            raise GenerationError(
                "unsupported-board", f"generator has no input map for board '{board_id}'"
            )
        board_sources.extend(BOARD_INPUTS[board_id]["sources"])
        if "time" in profile.data["modules"]:
            board_sources.extend(BOARD_INPUTS[board_id].get("time_sources", ()))
        if "storage" in profile.data["modules"]:
            board_sources.extend(BOARD_INPUTS[board_id].get("storage_sources", ()))
        if "camera" in profile.data["modules"]:
            board_sources.extend(BOARD_INPUTS[board_id].get("camera_sources", ()))
        if profile.data["assets"]:
            board_sources.extend(BOARD_INPUTS[board_id].get("asset_sources", ()))
        board_include_dirs.extend(BOARD_INPUTS[board_id]["include_dirs"])

    all_sources = _unique(
        profile_sources + page_sources + module_sources + host_sources + board_sources
    )
    all_include_dirs = _unique(
        ["."]
        + profile_include_dirs
        + module_include_dirs
        + host_include_dirs
        + board_include_dirs
    )
    _require_files(repository_root, all_sources, "source")
    _require_directories(repository_root, all_include_dirs, "include")

    entry_header = _repository_path(
        profile.root / profile.data["entry"]["header"], repository_root
    )
    asset_files: list[Path] = []
    for asset_entry in profile.data["assets"]:
        source_path = profile.root / asset_entry
        if source_path.is_file():
            asset_files.append(source_path)
            continue
        if source_path.is_dir():
            asset_files.extend(path for path in source_path.rglob("*") if path.is_file())

    assets = []
    for source_path in sorted(asset_files, key=lambda path: path.as_posix()):
        relative_asset = source_path.relative_to(profile.root).as_posix()
        assets.append(
            {
                "source": _repository_path(source_path, repository_root),
                "relative_path": relative_asset,
                "size": source_path.stat().st_size,
                "sha256": hashlib.sha256(source_path.read_bytes()).hexdigest(),
            }
        )
    asset_root = (
        f"A:{_repository_path(profile.root, repository_root)}/"
        if host == "windows"
        else f"A:/sdcard/{profile.data['data']['hmi_sd_root']}/"
    )
    return {
        "schema_version": 1,
        "generator_version": GENERATOR_VERSION,
        "host": host,
        "board_id": board_id,
        "profile": {
            "id": profile.id,
            "kind": profile.kind,
            "manifest": _repository_path(profile.manifest_path, repository_root),
            "root": _repository_path(profile.root, repository_root),
            "modules": list(profile.data["modules"]),
            "data": dict(profile.data["data"]),
        },
        "entry": {
            "header": entry_header,
            "type": profile.data["entry"]["type"],
        },
        "asset_root": asset_root,
        "asset_destination_root": profile.data["data"]["hmi_sd_root"],
        "assets": assets,
        "source_groups": {
            "profile": profile_sources,
            "pages": page_sources,
            "modules": module_sources,
            "host": host_sources,
            "board": board_sources,
        },
        "include_groups": {
            "profile": profile_include_dirs,
            "modules": module_include_dirs,
            "host": host_include_dirs,
            "board": board_include_dirs,
        },
        "all_sources": all_sources,
        "all_include_dirs": all_include_dirs,
        "pages": page_descriptors,
        "verification": profile.data["verification"],
    }


def input_hash(profile: Profile, host: str, resolved: dict) -> str:
    payload = {
        "generator_version": GENERATOR_VERSION,
        "host": host,
        "manifest": profile.data,
        "resolved": resolved,
    }
    canonical = json.dumps(
        payload, ensure_ascii=True, separators=(",", ":"), sort_keys=True
    ).encode("utf-8")
    return hashlib.sha256(canonical).hexdigest()


def _json_text(value: dict) -> str:
    return json.dumps(value, indent=2, sort_keys=True) + "\n"


def _selected_header(resolved: dict) -> str:
    profile = resolved["profile"]
    entry = resolved["entry"]
    return (
        "// Generated by tools/project.py. Do not edit.\n"
        "#pragma once\n\n"
        '#include "profiles/runtime/app_contract.hpp"\n'
        f'#include "{entry["header"]}"\n\n'
        "namespace hmi::profiles::generated {\n\n"
        f"using SelectedProfileApp = {entry['type']};\n"
        f'inline constexpr char kSelectedProfileId[] = "{profile["id"]}";\n'
        f'inline constexpr char kSelectedHostId[] = "{resolved["host"]}";\n\n'
        f"inline constexpr bool kSelectedHasAssets = {str(bool(resolved['assets'])).lower()};\n"
        f"inline constexpr bool kSelectedHasConnectivity = "
        f"{str('connectivity' in profile['modules']).lower()};\n"
        f"inline constexpr bool kSelectedHasStorage = "
        f"{str('storage' in profile['modules']).lower()};\n"
        f'inline constexpr char kSelectedAssetRoot[] = "{resolved["asset_root"]}";\n\n'
        f'inline constexpr char kSelectedAssetStorageRoot[] = "/{resolved["asset_destination_root"]}";\n\n'
        f'inline constexpr char kSelectedNvsNamespace[] = "{resolved["profile"]["data"]["nvs_namespace"]}";\n'
        f"inline constexpr bool kSelectedHasSettings = "
        f"{str('settings' in resolved['profile']['modules']).lower()};\n\n"
        f"inline constexpr bool kSelectedHasAudio = "
        f"{str('audio' in resolved['profile']['modules']).lower()};\n\n"
        f"inline constexpr bool kSelectedHasTime = "
        f"{str('time' in resolved['profile']['modules']).lower()};\n\n"
        "}  // namespace hmi::profiles::generated\n"
    )


def _cmake_list(name: str, values: list[str]) -> str:
    lines = [f"set({name}"]
    lines.extend(f'  "${{HMI_REPOSITORY_ROOT}}/{value}"' for value in values)
    lines.append(")")
    return "\n".join(lines)


def _cmake_input(resolved: dict) -> str:
    groups = resolved["source_groups"]
    include_dirs = resolved["all_include_dirs"]
    profile_root = Path(resolved["profile"]["manifest"]).parent.as_posix()
    test_ids = resolved["verification"]["tests"]
    profile_sources = groups["profile"] + groups["pages"]
    profile_source_input = _cmake_list("HMI_PROFILE_SOURCES", profile_sources)
    if resolved["pages"]:
        profile_source_input += (
            '\nlist(APPEND HMI_PROFILE_SOURCES '
            '"${CMAKE_CURRENT_LIST_DIR}/page_registry.cpp")'
        )
    return "\n\n".join(
        [
            "# Generated by tools/project.py. Do not edit.\n"
            'get_filename_component(HMI_REPOSITORY_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)',
            f'set(HMI_PROFILE_ID "{resolved["profile"]["id"]}")',
            f'set(HMI_PROFILE_ROOT "${{HMI_REPOSITORY_ROOT}}/{profile_root}")',
            f"set(HMI_PROFILE_HAS_CONNECTIVITY {int('connectivity' in resolved['profile']['modules'])})",
            f"set(HMI_PROFILE_HAS_CAMERA {int('camera' in resolved['profile']['modules'])})",
            f"set(HMI_PROFILE_HAS_QR {int('qr' in resolved['profile']['modules'])})",
            f"set(HMI_PROFILE_HAS_STORAGE {int('storage' in resolved['profile']['modules'])})",
            "set(HMI_PROFILE_HAS_AUDIO "
            + ("1" if "audio" in resolved["profile"]["modules"] else "0")
            + ")",
            "set(HMI_PROFILE_HAS_TIME "
            + ("1" if "time" in resolved["profile"]["modules"] else "0")
            + ")",
            "set(HMI_PROFILE_HAS_MQTT "
            + ("1" if "mqtt" in resolved["profile"]["modules"] else "0")
            + ")",
            "set(HMI_PROFILE_HAS_POWER "
            + ("1" if "power" in resolved["profile"]["modules"] else "0")
            + ")",
            "set(HMI_PROFILE_HAS_GOAPI "
            + ("1" if "goapi" in resolved["profile"]["modules"] else "0")
            + ")",
            "set(HMI_PROFILE_TEST_IDS\n"
            + "\n".join(f'  "{test_id}"' for test_id in test_ids)
            + "\n)",
            profile_source_input,
            _cmake_list("HMI_MODULE_SOURCES", groups["modules"]),
            _cmake_list("HMI_HOST_SOURCES", groups["host"]),
            _cmake_list("HMI_BOARD_SOURCES", groups["board"]),
            _cmake_list("HMI_INCLUDE_DIRS", include_dirs),
            'set(HMI_SELECTED_PROFILE_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}")',
        ]
    ) + "\n"


def platformio_environment_name(board_id: str, profile_id: str) -> str:
    return f"hmi-{board_id}-{profile_id}"


def _platformio_profile_input(
    resolved: dict,
    *,
    output_relative: str,
    board_id: str,
) -> str:
    sources = list(resolved["all_sources"])
    if resolved["pages"]:
        sources.append(f"{output_relative}/page_registry.cpp")
    source_filter = ["  -<*>"] + [
        f"  +<{source}>" for source in sources
    ]
    build_flags = [f"  -I {value}" for value in resolved["all_include_dirs"]]
    build_flags.append(f"  -D HMI_BOARD_{board_id.upper()}=1")
    build_flags.append(f"  -I {output_relative}")
    build_flags.append(
        f"  -D HMI_PROFILE_HAS_ASSETS={1 if resolved['assets'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_SETTINGS="
        f"{1 if 'settings' in resolved['profile']['modules'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_AUDIO="
        f"{1 if 'audio' in resolved['profile']['modules'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_CONNECTIVITY="
        f"{1 if 'connectivity' in resolved['profile']['modules'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_STORAGE="
        f"{1 if 'storage' in resolved['profile']['modules'] else 0}"
    )
    profile = resolved["profile"]
    if "lcd-cache-safe" in profile["modules"]:
        build_flags.append("  -D HMI_LCD_CACHE_SAFE=1")
    if board_id == "jc8012p4a1" and {"storage", "connectivity"}.issubset(profile["modules"]):
        build_flags.extend(
            f"  -Wl,--wrap=sdmmc_host_{name}" for name in JC8012P4A1_SDMMC_WRAPPERS
        )
        build_flags.append("  -Wl,--wrap=hosted_sdio_init")
    build_flags.append(
        "  -D HMI_PROFILE_HAS_TIME="
        f"{1 if 'time' in resolved['profile']['modules'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_MQTT="
        f"{1 if 'mqtt' in resolved['profile']['modules'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_POWER="
        f"{1 if 'power' in resolved['profile']['modules'] else 0}"
    )
    build_flags.append(
        "  -D HMI_PROFILE_HAS_GOAPI="
        f"{1 if 'goapi' in resolved['profile']['modules'] else 0}"
    )
    if "camera" in resolved["profile"]["modules"]:
        build_flags.append("  -D HMI_PROFILE_HAS_CAMERA=1")
    if "qr" in resolved["profile"]["modules"]:
        build_flags.append("  -D HMI_PROFILE_HAS_QR=1")
    environment = platformio_environment_name(board_id, profile["id"])
    profile_input = (
        "; Generated by tools/project.py. Do not edit.\n"
        f"[env:{environment}]\n"
        f"extends = board_{board_id}\n"
        "build_src_filter =\n"
        + "\n".join(source_filter)
        + "\n"
        "build_flags =\n"
        f"  ${{board_{board_id}.build_flags}}\n"
        + "\n".join(build_flags)
        + "\n"
    )
    return profile_input


# registry schema 3의 section 값을 owner page 계약의 enum 이름으로 옮긴다.
# 생성 코드는 owner namespace 안에 있으므로 이름만 쓴다.
_PAGE_SECTION_ENUM = {
    "monitor": "PageSection::kMonitor",
    "settings": "PageSection::kSettings",
}


def _page_registry_namespace(resolved: dict) -> str:
    # page registry는 profile entry type과 같은 namespace 아래 generated에 둔다.
    # 예: hmi::apps::main::MainApp -> hmi::apps::main::generated
    owner_namespace = resolved["entry"]["type"].rsplit("::", 1)[0]
    return f"{owner_namespace}::generated"


def _page_registry_header(resolved: dict) -> str:
    namespace = _page_registry_namespace(resolved)
    return (
        "// Generated by tools/project.py. Do not edit.\n"
        "#pragma once\n\n"
        "#include <cstddef>\n\n"
        '#include "page_contract.hpp"\n\n'
        f"namespace {namespace} {{\n\n"
        "const PageDescriptor *page_descriptors() noexcept;\n"
        "std::size_t page_descriptor_count() noexcept;\n\n"
        f"}}  // namespace {namespace}\n"
    )


def _cpp_string(value: str) -> str:
    return json.dumps(value, ensure_ascii=True)


def _page_registry_source(resolved: dict) -> str:
    namespace = _page_registry_namespace(resolved)
    pages = resolved["pages"]
    includes = "\n".join(
        f'#include "{page["entry"]["header"]}"' for page in pages
    )
    factories = []
    descriptors = []
    for index, page in enumerate(pages):
        factories.append(
            f"PageDescriptor::PageType *create_page_{index}() noexcept {{\n"
            f"  return new (std::nothrow) {page['entry']['type']}();\n"
            "}"
        )
        descriptors.append(
            "    {"
            + ", ".join(
                (
                    _cpp_string(page["id"]),
                    _cpp_string(page["dashboard_title_key"]),
                    _cpp_string(page["title_key"]),
                    _cpp_string(page["description_key"]),
                    str(page["order"]),
                    _cpp_string(page["data_key"]),
                    f"&create_page_{index}",
                )
                + (
                    (_PAGE_SECTION_ENUM[page.get("section", "monitor")],)
                    if "section" in page or "dashboard_symbol" in page
                    else ()
                )
                + ((f"LV_SYMBOL_{page['dashboard_symbol']}",) if "dashboard_symbol" in page else ())
            )
            + "},"
        )
    return (
        "// Generated by tools/project.py. Do not edit.\n"
        '#include "page_registry.hpp"\n\n'
        "#include <array>\n"
        "#include <new>\n\n"
        + includes
        + f"\n\nnamespace {namespace} {{\n"
        "namespace {\n\n"
        + "\n\n".join(factories)
        + "\n\nconstexpr std::array<PageDescriptor, "
        + str(len(pages))
        + "> kPageDescriptors = {{\n"
        + "\n".join(descriptors)
        + "\n}};\n\n"
        "}  // namespace\n\n"
        "const PageDescriptor *page_descriptors() noexcept {\n"
        "  return kPageDescriptors.data();\n"
        "}\n\n"
        "std::size_t page_descriptor_count() noexcept {\n"
        "  return kPageDescriptors.size();\n"
        "}\n\n"
        f"}}  // namespace {namespace}\n"
    )


def profile_release_version(profile: Profile, version_override: str | None = None) -> str | None:
    if RELEASE_VERSION_CONFIG not in profile.data["config"]:
        if version_override is not None:
            raise GenerationError("unversioned-profile", f"{profile.id} has no {RELEASE_VERSION_CONFIG}")
        return None
    version = version_override if version_override is not None else (profile.root / RELEASE_VERSION_CONFIG).read_text(encoding="utf-8").strip()
    if not VERSION_PATTERN.fullmatch(version):
        raise GenerationError("invalid-release-version", "expected a numeric version such as 1.0.0")
    return version


def release_identity(profile_id: str, version: str, board_id: str | None) -> str:
    return f"HMI_RELEASE|{profile_id}|{version}|{board_id or 'windows'}|"


def render_generated_files(
    repository_root: Path,
    profile: Profile,
    host: str,
    output_root: Path,
    board_id: str | None = None,
    version_override: str | None = None,
) -> dict[str, str]:
    resolved = resolve_profile_inputs(repository_root, profile, host, board_id)
    board_id = resolved["board_id"]
    digest = input_hash(profile, host, resolved)
    resolved_with_hash = dict(resolved)
    resolved_with_hash["input_hash"] = digest
    metadata = {
        "schema_version": 1,
        "generator_version": GENERATOR_VERSION,
        "host": host,
        "board_id": board_id,
        "profile_id": profile.id,
        "input_hash": digest,
    }
    output_directory = _target_directory(output_root, host, profile.id, board_id)
    try:
        output_relative = output_directory.resolve().relative_to(
            repository_root.resolve()
        ).as_posix()
    except ValueError:
        output_relative = output_directory.as_posix()

    files = {
        "selected_profile.hpp": _selected_header(resolved),
        "resolved_profile.json": _json_text(resolved_with_hash),
        "metadata.json": _json_text(metadata),
        "asset_manifest.json": _json_text(
            {
                "schema_version": 1,
                "profile_id": profile.id,
                "destination_root": resolved["asset_destination_root"],
                "assets": resolved["assets"],
            }
        ),
    }
    version = profile_release_version(profile, version_override)
    if version is not None:
        metadata["product_version"] = version
        files["metadata.json"] = _json_text(metadata)
        files["profile_release.hpp"] = (
            "// Generated by tools/project.py. Do not edit.\n"
            "#pragma once\n"
            + ("#define HMI_PROFILE_RELEASE_PACKAGE 1\n" if version_override is not None else "")
            + "\nnamespace hmi::profiles::generated {\n"
            f'inline constexpr char kProductVersion[] = "{version}";\n'
            f'inline constexpr char kReleaseIdentity[] = "{release_identity(profile.id, version, board_id)}";\n'
            "}\n"
        )
    if resolved["pages"]:
        files["page_registry.hpp"] = _page_registry_header(resolved)
        files["page_registry.cpp"] = _page_registry_source(resolved)
    if host == "windows":
        files["profile.cmake"] = _cmake_input(resolved)
    else:
        files["profile.ini"] = _platformio_profile_input(
            resolved,
            output_relative=output_relative,
            board_id=board_id,
        )
    return files


def _write_staging_file(path: Path, content: str) -> None:
    path.write_text(content, encoding="utf-8", newline="\n")


def _replace_directory(target: Path, files: dict[str, str]) -> None:
    # 같은 빌드 입력의 mtime을 유지해 Ninja와 PlatformIO가 재컴파일을 건너뛴다.
    if target.is_dir():
        existing = {
            path.relative_to(target).as_posix()
            for path in target.rglob("*")
            if path.is_file()
        }
        try:
            if existing == files.keys() and all(
                (target / name).read_bytes() == content.encode("utf-8")
                for name, content in files.items()
            ):
                return
        except OSError:
            # 비교 중 파일이 교체되면 새 입력을 원래 원자적 경로로 게시한다.
            pass
    target.parent.mkdir(parents=True, exist_ok=True)
    token = uuid.uuid4().hex
    staging = target.parent / f".{target.name}.staging-{token}"
    backup = target.parent / f".{target.name}.backup-{token}"
    staging.mkdir()
    try:
        for relative_path, content in sorted(files.items()):
            destination = staging / relative_path
            destination.parent.mkdir(parents=True, exist_ok=True)
            _write_staging_file(destination, content)

        had_previous = target.exists()
        if had_previous:
            target.replace(backup)
        try:
            staging.replace(target)
        except BaseException:
            if had_previous and backup.exists() and not target.exists():
                backup.replace(target)
            raise
        if backup.exists():
            shutil.rmtree(backup)
    finally:
        if staging.exists():
            shutil.rmtree(staging)
        if backup.exists() and target.exists():
            shutil.rmtree(backup)


def _target_directory(output_root: Path, host: str, profile_id: str, board_id: str | None) -> Path:
    return (output_root / host / board_id / profile_id if board_id is not None
            else output_root / host / profile_id)


def prepare_profile(
    repository_root: Path,
    registry: ProfileRegistry,
    host: str,
    profile_id: str,
    *,
    output_root: Path | None = None,
    board_id: str | None = None,
    version_override: str | None = None,
) -> Path:
    repository_root = repository_root.resolve()
    profile = registry.get(profile_id)
    output_root = output_root or repository_root / ".generated"
    board_id = profile.select_hmi_board(board_id) if host == "hmi" else None
    target = _target_directory(output_root, host, profile.id, board_id)
    files = render_generated_files(
        repository_root, profile, host, output_root, board_id, version_override
    )
    _replace_directory(target, files)
    return target


def check_generated_isolation(
    repository_root: Path,
    registry: ProfileRegistry,
    *,
    output_root: Path | None = None,
) -> list[str]:
    repository_root = repository_root.resolve()
    output_root = output_root or repository_root / ".generated"
    checked: list[str] = []

    for profile in registry.profiles:
        check_page_source_isolation(repository_root, profile)

    forbidden_by_host = {
        "windows": ("hosts/hmi/", "platform/hmi/", "boards/"),
        "hmi": ("hosts/windows/", "platform/windows/"),
    }
    targets = {
        _target_directory(output_root, host, profile.id, board_id): (profile, host, board_id)
        for profile in registry.profiles for host in profile.enabled_hosts
        for board_id in (profile.hmi_boards if host == "hmi" else (None,))
    }
    # 이전 단일 보드 폴더는 새 PlatformIO glob에 포함되지 않는다.
    for pattern in ("windows/*/metadata.json", "hmi/*/*/metadata.json", "hmi/*/*/profile.ini"):
        for path in output_root.glob(pattern):
            if path.parent not in targets:
                raise GenerationError("stale-generated-profile", f"unknown generated target '{path.parent}'")

    for target, (profile, host, board_id) in targets.items():
        if not target.is_dir():
            continue
        metadata_path = target / "metadata.json"
        resolved_path = target / "resolved_profile.json"
        try:
            metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
            resolved = json.loads(resolved_path.read_text(encoding="utf-8"))
        except (OSError, UnicodeError, json.JSONDecodeError) as error:
            raise GenerationError(
                "invalid-generated-output", f"cannot read '{target}': {error}"
            ) from error

        expected_resolved = resolve_profile_inputs(repository_root, profile, host, board_id)
        expected_hash = input_hash(profile, host, expected_resolved)
        if metadata.get("input_hash") != expected_hash or metadata.get("board_id") != board_id:
            raise GenerationError(
                "stale-generated-output",
                f"generated input for {host}/{profile.id} does not match its manifest",
            )
        if resolved.get("input_hash") != expected_hash:
            raise GenerationError(
                "stale-generated-output",
                f"resolved input for {host}/{profile.id} does not match its manifest",
            )
        if resolved.get("all_sources") != expected_resolved["all_sources"]:
            raise GenerationError(
                "modified-generated-output",
                f"source list for {host}/{profile.id} was modified",
            )
        for source in resolved["all_sources"]:
            wrong_board = source.startswith("boards/") and not source.startswith(f"boards/{board_id}/")
            if wrong_board or source.startswith(forbidden_by_host[host]):
                raise GenerationError(
                    "host-source-leak",
                    f"{host}/{profile.id} contains forbidden source '{source}'",
                )
        checked.append(target.relative_to(output_root).as_posix())
    return checked
