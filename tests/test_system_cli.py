"""Unit tests for scripts/system/ (conj_bootc, conj-hardware, conj-update) and shipped configs."""

from __future__ import annotations

import importlib.machinery
import importlib.util
import json
import pathlib
import sys
import xml.etree.ElementTree as ET

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SYS_SCRIPTS = ROOT / "scripts" / "system"
sys.path.insert(0, str(SYS_SCRIPTS))

import conj_bootc as cb  # noqa: E402


def _load_script(name: str, module_name: str):
    path = SYS_SCRIPTS / name
    loader = importlib.machinery.SourceFileLoader(module_name, str(path))
    spec = importlib.util.spec_from_loader(module_name, loader)
    mod = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(mod)
    return mod


hw = _load_script("conj-hardware", "conj_hardware_mod")
upd = _load_script("conj-update", "conj_update_mod")


def _state(
    booted_image="ghcr.io/echo-ilovech3ss/conjunction:stable",
    booted_version="45.1",
    booted_digest="sha256:aaa",
    staged=None,
    rollback=None,
    rollback_queued=False,
    available=None,
    last_checked="2026-12-22T00:00:00+00:00",
):
    return {
        "booted": {"image": booted_image, "transport": "registry", "version": booted_version,
                   "digest": booted_digest, "built": "2026-12-20"},
        "staged": staged,
        "rollback": rollback,
        "rollback_queued": rollback_queued,
        "available": available,
        "last_checked": last_checked,
    }


def _emit_capture(monkeypatch):
    events = []
    monkeypatch.setattr(cb, "emit", events.append)
    return events


# --- conj_bootc ---------------------------------------------------------------

def test_plain_error_translations():
    assert "free space" in cb.plain_error("No space left on device").lower()
    assert "internet" in cb.plain_error("dial tcp: connection refused").lower()
    assert "update server" in cb.plain_error("manifest unknown").lower()
    assert "verified" in cb.plain_error("invalid signature").lower()
    assert "still works" in cb.plain_error("weird internal panic").lower()


def test_percent_progress_events():
    assert cb.percent({"type": "ProgressBytes", "bytes": 0, "bytesTotal": 100}) == 5
    assert cb.percent({"type": "ProgressBytes", "bytes": 50, "bytesTotal": 100}) == 45
    assert cb.percent({"type": "ProgressBytes", "bytes": 100, "bytesTotal": 100}) == 85
    assert cb.percent({"type": "ProgressSteps", "steps": 1, "stepsTotal": 2}) == 92
    assert cb.percent({"type": "ProgressBytes", "bytes": 10, "bytesTotal": 0}) is None
    assert cb.percent({"type": "Other"}) is None


def test_label_disambiguates_same_version():
    a = {"version": "45.1", "built": "2026-12-20"}
    b = {"version": "45.1", "built": "2026-12-21"}
    assert cb.label(a) == "45.1"
    assert cb.label(a, b) == "45.1 (2026-12-20)"


def test_finish_requires_root(monkeypatch):
    events = _emit_capture(monkeypatch)
    monkeypatch.setattr(cb, "is_root", lambda: False)
    assert cb.finish(lambda: _state()) == 1
    assert events == [{"done": False, "error": cb.NOT_ROOT}]


def test_state_roundtrip(tmp_path, monkeypatch):
    monkeypatch.setattr(cb, "STATE_DIR", str(tmp_path))
    data = _state()
    cb.write_state(data)
    assert cb.read_state() == data


# --- conj-hardware ------------------------------------------------------------

def test_hardware_channels_use_stable_and_stable_nvidia(monkeypatch):
    calls = []
    current = [_state(booted_image="ghcr.io/echo-ilovech3ss/conjunction:sha-deadbeef")]
    monkeypatch.setattr(hw.platform, "machine", lambda: "x86_64")
    monkeypatch.setattr(hw, "find_gpus", lambda: [
        {"vendor": "NVIDIA", "name": "RTX 4070", "pci_id": "10de:2786", "_driver": "nouveau"},
    ])
    monkeypatch.setattr(hw, "secure_boot_on", lambda: False)
    # Even if booted from an arbitrary tag like :sha-deadbeef, target must be :stable-nvidia / :stable
    monkeypatch.setattr(cb, "refresh_state", lambda: current[0])

    def fake_run(args, msg):
        calls.append(args)
        current[0] = _state(
            booted_image=current[0]["booted"]["image"],
            staged={"image": args[1], "transport": "registry", "version": "45.1",
                    "digest": "sha256:new", "built": "2026-12-22"},
        )

    monkeypatch.setattr(cb, "run_bootc", fake_run)
    monkeypatch.setattr(cb, "progress", lambda v, m: None)

    hw.install_nvidia()
    assert calls == [["switch", "ghcr.io/echo-ilovech3ss/conjunction:stable-nvidia"]]

    calls.clear()
    current[0] = _state(booted_image="ghcr.io/echo-ilovech3ss/conjunction:nvidia-legacy")
    hw.use_standard()
    assert calls == [["switch", "ghcr.io/echo-ilovech3ss/conjunction:stable"]]


def test_hardware_refuses_when_secure_boot_on(monkeypatch):
    monkeypatch.setattr(hw.platform, "machine", lambda: "x86_64")
    monkeypatch.setattr(hw, "find_gpus", lambda: [
        {"vendor": "NVIDIA", "name": "RTX 4070", "pci_id": "10de:2786", "_driver": "nouveau"},
    ])
    monkeypatch.setattr(hw, "secure_boot_on", lambda: True)
    monkeypatch.setattr(cb, "refresh_state", lambda: _state())
    with pytest.raises(cb.PlainError, match="Secure Boot"):
        hw.install_nvidia()


def test_hardware_status_json_schema(monkeypatch, capsys):
    monkeypatch.setattr(hw.platform, "machine", lambda: "x86_64")
    monkeypatch.setattr(hw, "find_gpus", lambda: [
        {"vendor": "NVIDIA", "name": "GTX 1060", "pci_id": "10de:1c03", "_driver": "nouveau"},
    ])
    monkeypatch.setattr(hw, "secure_boot_on", lambda: False)
    monkeypatch.setattr(hw, "current_state", lambda: _state())
    assert hw.main(["status", "--json"]) == 0
    payload = json.loads(capsys.readouterr().out)
    assert payload["nvidia"]["present"] is True
    assert payload["nvidia"]["supported"] is False  # Pascal < Turing
    assert payload["nvidia"]["recommended"] is False
    assert payload["reboot_required"] is False
    assert "gpus" in payload and "image" in payload
    assert "_driver" not in payload["gpus"][0]


# --- conj-update --------------------------------------------------------------

def test_update_describe_states():
    assert upd.describe({})["state"] == "unknown"
    assert upd.describe(_state())["state"] == "up-to-date"

    avail = _state(available={"image": "ghcr.io/echo-ilovech3ss/conjunction:stable",
                              "transport": "registry", "version": "45.2",
                              "digest": "sha256:bbb", "built": "2026-12-22"})
    assert upd.describe(avail)["state"] == "available"

    staged = _state(staged={"image": "ghcr.io/echo-ilovech3ss/conjunction:stable",
                            "transport": "registry", "version": "45.2",
                            "digest": "sha256:bbb", "built": "2026-12-22"},
                    rollback={"image": "ghcr.io/echo-ilovech3ss/conjunction:stable",
                              "transport": "registry", "version": "45.0",
                              "digest": "sha256:000", "built": "2026-12-01"})
    info = upd.describe(staged)
    assert info["state"] == "staged"
    assert info["staged_version"] == "45.2"
    assert info["can_rollback"] is True

    # Rolled-back image should be withheld until a newer digest appears
    rolled = _state(
        available={"digest": "sha256:bad", "version": "45.2", "built": "2026-12-22"},
        rollback={"digest": "sha256:bad", "version": "45.2", "built": "2026-12-22"},
    )
    assert upd.describe(rolled)["state"] == "up-to-date"
    assert "went back" in upd.describe(rolled)["message"].lower()


def test_update_rollback_is_idempotent_when_queued(monkeypatch):
    calls = []
    monkeypatch.setattr(cb, "refresh_state", lambda: _state(
        rollback={"digest": "sha256:old", "version": "45.0", "built": "2026-12-01"},
        rollback_queued=True,
    ))
    monkeypatch.setattr(upd.subprocess, "run", lambda *a, **k: calls.append(a))
    monkeypatch.setattr(cb, "progress", lambda v, m: None)
    upd.do_rollback()
    assert calls == []


def test_update_low_battery_detection(tmp_path):
    bat = tmp_path / "BAT0"
    bat.mkdir()
    (bat / "type").write_text("Battery\n", encoding="utf-8")
    (bat / "scope").write_text("System\n", encoding="utf-8")
    (bat / "status").write_text("Discharging\n", encoding="utf-8")
    (bat / "capacity").write_text("25\n", encoding="utf-8")
    assert upd.on_low_battery(str(tmp_path)) is True
    (bat / "capacity").write_text("80\n", encoding="utf-8")
    assert upd.on_low_battery(str(tmp_path)) is False


def test_update_status_json_schema(monkeypatch, capsys):
    monkeypatch.setattr(upd, "current_state", lambda: _state())
    assert upd.main(["status", "--json"]) == 0
    payload = json.loads(capsys.readouterr().out)
    for key in ("state", "version", "staged_version", "can_rollback", "last_checked", "message"):
        assert key in payload


# --- shipped config files -----------------------------------------------------

def test_polkit_system_policy_valid():
    policy = ROOT / "os/files/usr/share/polkit-1/actions/org.conjunction.system.policy"
    tree = ET.parse(policy)
    paths = {
        ann.text
        for ann in tree.findall(".//annotate[@key='org.freedesktop.policykit.exec.path']")
    }
    assert paths == {"/usr/bin/conj-hardware", "/usr/bin/conj-update"}


def test_sddm_enables_virtual_keyboard():
    conf = (ROOT / "os/files/etc/sddm.conf.d/10-conjunction.conf").read_text(encoding="utf-8")
    assert "InputMethod=qtvirtualkeyboard" in conf


def test_shipped_files_use_lf():
    paths = [
        ROOT / "scripts/system/conj_bootc.py",
        ROOT / "scripts/system/conj-hardware",
        ROOT / "scripts/system/conj-update",
        ROOT / "os/files/usr/share/conjunction/dual-boot.conf",
        ROOT / "os/files/etc/sddm.conf.d/10-conjunction.conf",
        ROOT / "os/files/etc/udisks2/mount_options.conf",
        ROOT / "os/files/usr/share/polkit-1/actions/org.conjunction.system.policy",
        ROOT / "os/files/usr/lib/systemd/system/conj-update.service",
        ROOT / "os/files/usr/lib/systemd/system/conj-update.timer",
        ROOT / "os/files/usr/lib/systemd/system/conj-update-refresh.service",
        ROOT / "os/files/usr/lib/tmpfiles.d/conjunction-state.conf",
        ROOT / "os/files/usr/lib/greenboot/check/required.d/50-conjunction-display.sh",
        ROOT / "os/nvidia/usr/lib/modprobe.d/conjunction-nvidia-power.conf",
    ]
    for path in paths:
        assert b"\r\n" not in path.read_bytes(), f"CRLF found in {path}"


def test_containerfile_uses_retry_on_curl_and_keeps_loops():
    cf = (ROOT / "os/Containerfile").read_text(encoding="utf-8")
    for line in cf.splitlines():
        if "curl -" in line:
            assert "--retry 5 --retry-all-errors" in line, f"missing retry on curl: {line}"
    assert "CMAKE_COMPONENTS=" in cf
    for comp in ("conjunction-setup", "conjunction-software", "conjunction-settings"):
        assert comp in cf
    assert "conj-appd" in cf
    assert "conj-hardware" in cf and "conj-update" in cf and "conj_bootc.py" in cf
    assert "greenboot-healthcheck.service" in cf
    assert "bootc-fetch-apply-updates.timer" in cf

