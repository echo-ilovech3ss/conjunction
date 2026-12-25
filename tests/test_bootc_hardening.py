"""Boot health and rollback, staged updates, NVIDIA settings, image packages and the weekly rebuild."""

from __future__ import annotations

import configparser
import importlib.machinery
import importlib.util
import json
import pathlib
import re
import subprocess
import sys
import tomllib

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
FILES = ROOT / "os/files"
UNITS = FILES / "usr/lib/systemd/system"
HEALTH = FILES / "usr/bin/conj-health-check"
STAGE = FILES / "usr/bin/conj-stage-update"


def _load(path: pathlib.Path):
    name = path.name.replace("-", "_") + "_mod"
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    # Bytecode next to the program would end up in the image.
    keep, sys.dont_write_bytecode = sys.dont_write_bytecode, True
    try:
        loader.exec_module(mod)
    finally:
        sys.dont_write_bytecode = keep
    return mod


def _text(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def _commands(containerfile: str) -> str:
    """Containerfile without comments, with line continuations joined."""
    lines = [ln for ln in _text(containerfile).splitlines() if not ln.lstrip().startswith("#")]
    return re.sub(r"\\\n\s*", " ", "\n".join(lines))


def _installed(containerfile: str) -> set[str]:
    """Words of every `dnf5 ... install` command that must succeed (no --skip-unavailable)."""
    found: set[str] = set()
    for command in re.findall(r"dnf5 [^;]*?\binstall\b[^;]*", _commands(containerfile)):
        if "--skip-unavailable" not in command:
            found |= set(command.split())
    return found


# --- conj-health-check --------------------------------------------------------

class FakePC:
    """Answers the commands conj-health-check runs. Like the real one, a second rollback undoes the first."""

    def __init__(self, booted="sha256:new", rollback="sha256:old", staged=None):
        self.booted, self.rollback, self.staged = booted, rollback, staged
        self.queued = False
        self.default_target = "graphical.target"
        self.down: set[str] = set()
        self.target = {"ActiveState": "inactive", "Job": "12"}  # still queued, as during a real start
        self.restarts = iter(())
        self.grubenv: dict[str, str] = {}
        self.calls: list[tuple[str, ...]] = []
        self.rollback_works = True
        self.boot = 1

    def status(self):
        def entry(digest):
            return {"image": {"imageDigest": digest}} if digest else None
        return {"booted": entry(self.booted), "rollback": entry(self.rollback),
                "staged": entry(self.staged), "rollbackQueued": self.queued}

    def run(self, *args, timeout=0):
        self.calls.append(args)
        if args[:2] == ("bootc", "status"):
            return (0, json.dumps({"status": self.status()})) if self.booted else (1, "")
        if args == ("bootc", "rollback"):
            if not self.rollback_works:
                return 1, ""
            self.queued = not self.queued
            return 0, ""
        if args[:2] == ("systemctl", "get-default"):
            return 0, self.default_target + "\n"
        if args[:2] == ("systemctl", "show"):
            name = args[-1]
            if name == "graphical.target":
                props = self.target
            else:
                props = {"ActiveState": "failed" if name in self.down else "active",
                         "NRestarts": next(self.restarts, "0")}
            return 0, "".join(f"{k}={v}\n" for k, v in props.items())
        if args[0] == "grub2-editenv":
            for item in args[3:]:
                if args[2] == "set":
                    key, value = item.split("=")
                    self.grubenv[key] = value
                else:
                    self.grubenv.pop(item, None)
            return 0, ""
        if args == ("/usr/bin/conj-update", "refresh"):
            return 0, ""
        raise AssertionError(f"unexpected command: {args}")

    @property
    def rollbacks(self):
        return self.calls.count(("bootc", "rollback"))

    def next_boot(self):
        self.boot += 1
        if self.queued:
            self.booted, self.rollback, self.queued = self.rollback, self.booted, False

    def break_desktop(self):
        self.down |= {"sddm.service", "plasmalogin.service", "display-manager.service"}


@pytest.fixture
def hc(tmp_path, monkeypatch):
    mod = _load(HEALTH)
    grubenv = tmp_path / "grubenv"
    grubenv.write_text("")
    monkeypatch.setattr(mod, "STATE_DIR", str(tmp_path / "boot-health"))
    monkeypatch.setattr(mod, "GRUBENV", str(grubenv))
    monkeypatch.setattr(mod, "WAIT_SECONDS", 0)
    monkeypatch.setattr(mod.time, "sleep", lambda s: None)
    mod.pc = FakePC()
    monkeypatch.setattr(mod, "run", lambda *a, **k: mod.pc.run(*a, **k))
    monkeypatch.setattr(mod, "boot_id", lambda: f"boot-{mod.pc.boot}")
    return mod


def _failed_boots(hc, count):
    reports = []
    for _ in range(count):
        hc.boot_start()
        reports.append(hc.check())
        hc.boot_stop()
        if len(reports) < count:
            hc.pc.next_boot()
    return reports


def test_first_boot_is_healthy(hc):
    hc.boot_start()
    report = hc.check()
    assert (report["result"], report["failures"], report["action"]) == ("healthy", 0, "none")
    record = hc.load()["sha256:new"]
    assert record["healthy"] is True and record["pending"] is False
    assert hc.pc.grubenv == {"boot_success": "1"}
    assert hc.pc.rollbacks == 0


def test_two_failures_count_without_rollback(hc):
    hc.pc.break_desktop()
    reports = _failed_boots(hc, 2)
    assert [r["failures"] for r in reports] == [1, 2]
    assert all(r["result"] == "unhealthy" and r["action"] == "none" for r in reports)
    assert hc.pc.rollbacks == 0
    assert "boot_success" not in hc.pc.grubenv


def test_third_failure_rolls_back_once(hc):
    hc.pc.break_desktop()
    # What greenboot leaves behind; with its deployment id still set it would go forward again.
    hc.pc.grubenv = {"boot_counter": "1", "greenboot_next_deployment_id": "sha256:new",
                     "greenboot_rollback_trigger": "1", "saved_entry": "keep"}
    report = _failed_boots(hc, 3)[-1]
    assert report["failures"] == 3 and report["action"] == "rolled-back"
    assert hc.pc.rollbacks == 1 and hc.pc.queued
    assert hc.pc.grubenv == {"saved_entry": "keep"}
    # A second check in the same start must not undo it.
    assert hc.check()["action"] == "none"
    assert hc.pc.rollbacks == 1
    hc.pc.next_boot()
    assert hc.pc.booted == "sha256:old"


def test_no_rollback_without_previous_deployment(hc):
    hc.pc.rollback = None
    hc.pc.break_desktop()
    report = _failed_boots(hc, 5)[-1]
    assert report["failures"] == 5 and report["action"] == "none"
    assert "no previous version" in report["reason"]
    assert hc.pc.rollbacks == 0


def test_new_digest_starts_from_zero(hc):
    hc.pc.break_desktop()
    _failed_boots(hc, 2)
    hc.pc.next_boot()
    hc.pc.booted, hc.pc.rollback = "sha256:newer", "sha256:new"
    assert _failed_boots(hc, 1)[0]["failures"] == 1
    assert hc.load()["sha256:new"]["failures"] == 2
    assert "sha256:old" not in hc.load()  # no longer installed


def test_success_resets_the_count(hc):
    hc.pc.break_desktop()
    _failed_boots(hc, 2)
    hc.pc.next_boot()
    hc.pc.down.clear()
    assert hc.check()["failures"] == 0
    assert hc.load()["sha256:new"]["failures"] == 0


def test_version_that_worked_is_not_rolled_back(hc):
    hc.check()
    hc.pc.break_desktop()
    hc.pc.next_boot()
    report = _failed_boots(hc, 4)[-1]
    assert report["action"] == "none" and "worked before" in report["reason"]
    assert hc.pc.rollbacks == 0


def test_no_ping_pong_between_two_broken_versions(hc):
    hc.pc.break_desktop()
    _failed_boots(hc, 3)
    hc.pc.next_boot()
    assert hc.pc.booted == "sha256:old"
    report = _failed_boots(hc, 3)[-1]
    assert report["action"] == "none" and "did not work either" in report["reason"]
    assert hc.pc.rollbacks == 1


def test_rollback_already_waiting_is_left_alone(hc):
    hc.pc.queued = True
    hc.pc.break_desktop()
    hc.save({"sha256:new": {"failures": 2}})
    assert hc.check()["action"] == "none"
    assert hc.pc.rollbacks == 0 and hc.pc.queued


def test_failed_rollback_is_reported_and_keeps_greenboot_notes(hc):
    hc.pc.rollback_works = False
    hc.pc.grubenv = {"boot_counter": "1"}
    hc.pc.break_desktop()
    hc.save({"sha256:new": {"failures": 2}})
    report = hc.check()
    assert report["action"] == "none" and "failed" in report["reason"]
    assert hc.pc.grubenv == {"boot_counter": "1"}


def test_same_boot_counts_once(hc):
    hc.pc.break_desktop()
    assert [hc.check()["failures"] for _ in range(4)] == [1, 1, 1, 1]


def test_hanging_starts_count_and_roll_back(hc):
    for expected in (0, 1, 2):
        assert hc.boot_start()["failures"] == expected
        assert hc.boot_start()["failures"] == expected  # service restarted in the same start
        hc.pc.next_boot()  # power button held: neither check nor boot_stop ran
    report = hc.boot_start()
    assert report["failures"] == 3 and report["action"] == "rolled-back"


def test_cut_starts_followed_by_healthy_boot_cancels_rollback(hc):
    for _ in range(3):
        hc.boot_start()
        hc.pc.next_boot()
    start = hc.boot_start()
    assert start["failures"] == 3 and start["action"] == "rolled-back"
    assert hc.pc.queued is True
    # Fourth boot turns out healthy: cancel the rollback that boot_start queued.
    report = hc.check()
    assert report["result"] == "healthy"
    assert report["action"] == "rollback-cancelled"
    assert hc.pc.queued is False
    assert hc.load()["sha256:new"]["healthy"] is True
    assert "rollback_boot_id" not in hc.load()["sha256:new"]
    hc.pc.next_boot()
    assert hc.pc.booted == "sha256:new"


def test_normal_shutdown_before_the_check_is_no_failure(hc):
    for _ in range(5):
        hc.boot_start()
        hc.boot_stop()
        hc.pc.next_boot()
    assert hc.boot_start()["failures"] == 0


def test_shutdown_arms_grub_counter_only_for_a_new_update(hc):
    hc.boot_stop()
    assert hc.pc.grubenv == {}
    hc.pc.staged = "sha256:newer"
    assert hc.boot_stop()["action"] == "counting"
    assert hc.pc.grubenv == {"boot_success": "0", "boot_counter": "3"}


@pytest.mark.parametrize("unit, words", [
    ("NetworkManager.service", "network"),
    ("dbus-broker.service", None),  # dbus.service is an accepted alternative
])
def test_critical_services(hc, unit, words):
    hc.pc.down.add(unit)
    report = hc.check()
    assert report["result"] == ("unhealthy" if words else "healthy")
    assert not words or words in report["problems"][0]


def test_plasmalogin_counts_as_login_screen(hc):
    hc.pc.down |= {"sddm.service", "display-manager.service"}
    assert hc.check()["result"] == "healthy"


def test_restarting_login_screen_is_unhealthy(hc):
    hc.pc.restarts = iter(str(n) for n in range(100))
    assert "keeps restarting" in hc.check()["problems"][0]


def test_graphical_target_must_be_reached_or_queued(hc):
    hc.pc.target = {"ActiveState": "active"}
    assert hc.check()["result"] == "healthy"
    hc.pc.target = {"ActiveState": "inactive"}
    assert hc.check()["result"] == "unhealthy"


def test_text_boot_is_skipped(hc):
    hc.pc.default_target = "multi-user.target"
    hc.pc.break_desktop()
    assert hc.check()["result"] == "skipped"
    assert hc.load() == {}


def test_dry_run_changes_nothing(hc, capsys):
    hc.pc.break_desktop()
    hc.save({"sha256:new": {"failures": 2}})
    assert hc.main(["--check", "--dry-run", "--json"]) == 1
    report = json.loads(capsys.readouterr().out)
    assert report["action"] == "would-roll-back" and report["failures"] == 3
    assert hc.load() == {"sha256:new": {"failures": 2}}
    assert hc.pc.rollbacks == 0 and hc.pc.grubenv == {}


def test_status_json(hc, capsys):
    hc.save({"sha256:new": {"failures": 1}})
    assert hc.main(["--status", "--json"]) == 0
    report = json.loads(capsys.readouterr().out)
    assert report["digest"] == "sha256:new" and report["max_failures"] == 3
    assert report["rollback_available"] is True
    assert report["deployments"]["sha256:new"]["failures"] == 1


@pytest.mark.parametrize("content", ["", "{", "[]", '{"deployments": []}', '{"deployments": {"sha256:new": 3}}'])
def test_damaged_state_file_is_ignored(hc, content):
    folder = pathlib.Path(hc.STATE_DIR)
    folder.mkdir()
    (folder / "state.json").write_text(content)
    assert hc.check()["result"] == "healthy"


def test_without_bootc_nothing_is_recorded(hc):
    hc.pc.booted = None
    hc.boot_start()
    assert hc.check()["reason"] == "not a bootc system"
    assert not pathlib.Path(hc.STATE_DIR).exists()


def test_status_runs_as_a_program():
    """The real file, on a machine without bootc."""
    out = subprocess.run([sys.executable, str(HEALTH), "--status", "--json"], capture_output=True, text=True, timeout=60)
    assert out.returncode == 0, out.stderr
    assert json.loads(out.stdout)["result"] == "status"


def test_health_check_never_restarts_or_touches_windows():
    code = HEALTH.read_text(encoding="utf-8").split('"""', 2)[2]
    for word in ("efibootmgr", "systemctl reboot", '"reboot"', "bcdedit", "/dev/", "shutdown -", "bootnext"):
        assert word not in code


# --- conj-stage-update --------------------------------------------------------

@pytest.fixture
def stage(tmp_path, monkeypatch):
    mod = _load(STAGE)
    monkeypatch.setattr(mod, "STATE_DIR", str(tmp_path))
    mod.told, mod.commands = [], []
    monkeypatch.setattr(mod, "signed_in_users", lambda: [1000, 1001])
    monkeypatch.setattr(mod, "notify", lambda uid: mod.told.append(uid) or True)
    monkeypatch.setattr(mod.subprocess, "run",
                        lambda cmd, **k: mod.commands.append(cmd) or subprocess.CompletedProcess(cmd, 0))
    mod.write = lambda **state: (tmp_path / "os-state.json").write_text(json.dumps(state))
    return mod


def test_staged_update_is_announced_once(stage):
    stage.write(staged={"digest": "sha256:a"})
    assert stage.main() == 0 and stage.main() == 0
    assert stage.told == [1000, 1001]
    stage.write(staged={"digest": "sha256:b"})
    stage.main()
    assert len(stage.told) == 4


def test_announcement_waits_until_someone_is_signed_in(stage, monkeypatch):
    stage.write(staged={"digest": "sha256:a"})
    monkeypatch.setattr(stage, "signed_in_users", lambda: [])
    stage.main()
    monkeypatch.setattr(stage, "signed_in_users", lambda: [1000])
    stage.main()
    assert stage.told == [1000]


@pytest.mark.parametrize("state", [{}, {"staged": None},
                                   {"staged": {"digest": "sha256:a"}, "rollback_queued": True}])
def test_nothing_to_announce(stage, state):
    stage.write(**state)
    stage.main()
    assert stage.told == []


def test_notification_call(monkeypatch):
    mod, seen = _load(STAGE), []
    monkeypatch.setattr(mod.subprocess, "run",
                        lambda cmd, **k: seen.append((cmd, k)) or subprocess.CompletedProcess(cmd, 0))
    assert mod.notify(1000) is True
    command, options = seen[0]
    assert command.index("--") < command.index("call")  # "-1" at the end is a value
    assert command[command.index("susssasa{sv}i") + 1:] == [
        "Conjunction", "0", "system-software-update", mod.TITLE, mod.BODY, "0", "0", "-1"]
    assert options["user"] == 1000
    assert options["env"]["DBUS_SESSION_BUS_ADDRESS"] == "unix:path=/run/user/1000/bus"


def test_updates_are_never_applied_with_a_restart(stage):
    stage.main()
    assert stage.commands == [["/usr/bin/conj-update", "auto"]]
    code = STAGE.read_text(encoding="utf-8").split('"""', 2)[2]
    code += _text("scripts/system/conj-update") + _text("scripts/system/conj_bootc.py")
    code += _text("os/files/usr/lib/systemd/system/conj-stage-update.service")
    for word in ("--apply", '"reboot"', "systemctl reboot", '"--soft-reboot'):
        assert word not in code
    # What `conj-update auto` runs.
    assert 'cb.run_bootc(["upgrade"], DOWNLOADING)' in code
    assert '["bootc", "upgrade", "--check"]' in code


def test_version_we_went_back_from_is_not_staged_again():
    """Otherwise a rollback by conj-health-check would be undone by the next timer run."""
    sys.path.insert(0, str(ROOT / "scripts/system"))
    upd = _load(ROOT / "scripts/system/conj-update")
    bad = {"digest": "sha256:bad"}
    assert not upd.has_new({"booted": {"digest": "sha256:old"}, "rollback": bad, "available": bad})
    assert upd.has_new({"booted": {"digest": "sha256:old"}, "rollback": bad, "available": {"digest": "sha256:fix"}})


# --- systemd units ------------------------------------------------------------

def _unit(name):
    parser = configparser.ConfigParser(strict=False, interpolation=None)
    parser.optionxform = str
    parser.read_string((UNITS / name).read_text(encoding="utf-8"))
    return parser


def test_units_run_the_shipped_programs():
    commands = {"conj-boot-guard.service": "/usr/bin/conj-health-check --boot-start",
                "conj-health-check.service": "/usr/bin/conj-health-check --check",
                "conj-stage-update.service": "/usr/bin/conj-stage-update"}
    for name, command in commands.items():
        service = _unit(name)["Service"]
        assert service["Type"] == "oneshot" and service["ExecStart"] == command
        assert (FILES / command.split()[0].lstrip("/")).is_file()


def test_health_check_order():
    health, guard = _unit("conj-health-check.service"), _unit("conj-boot-guard.service")
    # greenboot restarts after a failure, so the failure must be recorded first.
    assert "greenboot-healthcheck.service" in health["Unit"]["Before"]
    assert "conj-boot-guard.service" in health["Unit"]["After"]
    # Waiting for graphical.target here would block the start: that target waits for this unit.
    assert "graphical.target" not in health["Unit"]["After"]
    assert health["Install"]["WantedBy"] == guard["Install"]["WantedBy"] == "multi-user.target"
    assert guard["Service"]["RemainAfterExit"] == "yes"
    assert guard["Service"]["ExecStop"].endswith("--boot-stop")


def test_only_one_update_timer_is_enabled():
    timer = _unit("conj-stage-update.timer")
    assert timer["Timer"]["OnUnitActiveSec"] and timer["Install"]["WantedBy"] == "timers.target"
    enabled = " ".join(re.findall(r"systemctl enable ([^;]*)", _commands("os/Containerfile"))).split()
    assert "conj-stage-update.timer" in enabled
    assert "conj-update.timer" not in enabled


# --- images -------------------------------------------------------------------

def test_base_image_packages():
    packages = _installed("os/Containerfile")
    assert {"qt6-qtvirtualkeyboard", "ntfs-3g", "greenboot"} <= packages
    # Fedora has no package called ldmtool: the program is in libldm.
    assert "libldm" in packages and "ldmtool" not in packages
    assert "test -x /usr/bin/ldmtool" in _commands("os/Containerfile")


def test_base_image_units():
    commands = _commands("os/Containerfile")
    enabled = " ".join(re.findall(r"systemctl enable ([^;]*)", commands)).split()
    masked = " ".join(re.findall(r"systemctl mask ([^;]*)", commands)).split()
    assert {"conj-boot-guard.service", "conj-health-check.service", "greenboot-healthcheck.service",
            "greenboot-set-rollback-trigger.service"} <= set(enabled)
    assert {"bootc-fetch-apply-updates.timer", "bootc-fetch-apply-updates.service"} <= set(masked)
    chmod = re.search(r"chmod 0755\s+/usr/bin/conjunction-session [^;]*", commands).group()
    assert "/usr/bin/conj-health-check" in chmod and "/usr/bin/conj-stage-update" in chmod


def test_windows_drive_helpers_are_installed_where_they_look():
    commands = _commands("os/Containerfile")
    for name, module in (("conj-ntfs-check", "conj_ntfs_check.py"), ("conj-ldm-mount", "conj_ldm_mount.py")):
        assert f'scripts/dual-boot/{name}.sh" /out/usr/bin/{name};' in commands
        assert re.search(rf'install -Dm644 -t /out/usr/lib/conjunction [^;]*scripts/dual-boot/{module}"', commands)
        assert f"/usr/lib/conjunction/{module}" in _text(f"scripts/dual-boot/{name}.sh")


def test_nvidia_image():
    commands = _commands("os/Containerfile.nvidia")
    assert {"xorg-x11-drv-nvidia-power", "libva-nvidia-driver"} <= _installed("os/Containerfile.nvidia")
    enabled = " ".join(re.findall(r"systemctl enable ([^;]*)", commands)).split()
    assert {"nvidia-suspend.service", "nvidia-resume.service", "nvidia-hibernate.service",
            "nvidia-suspend-then-hibernate.service"} <= set(enabled)
    # Everything under os/nvidia is copied to the same place in the image.
    for path in (p for p in (ROOT / "os/nvidia").rglob("*") if p.is_file()):
        target = path.relative_to(ROOT / "os/nvidia").as_posix()
        assert f"COPY os/nvidia/{target} /{target}" in commands


def test_nvidia_module_options_and_kargs():
    options = dict(re.findall(r"^options nvidia (\w+)=(\S+)$",
                              _text("os/nvidia/usr/lib/modprobe.d/conjunction-nvidia-power.conf"), re.M))
    assert options == {"NVreg_PreserveVideoMemoryAllocations": "1", "NVreg_TemporaryFilePath": "/var/tmp"}
    kargs = tomllib.loads(_text("os/nvidia/usr/lib/bootc/kargs.d/05-nvidia.toml"))["kargs"]
    assert "nvidia-drm.modeset=1" in kargs


def test_video_decoding():
    script = _text("os/nvidia/etc/profile.d/conjunction-nvidia-vaapi.sh")
    assert "export LIBVA_DRIVER_NAME=nvidia" in script
    assert "/proc/driver/nvidia/version" in script
    # Not in the image for AMD and Intel.
    for path in (p for p in FILES.rglob("*") if p.is_file()):
        assert b"LIBVA_DRIVER_NAME" not in path.read_bytes(), path
    prefs = json.loads(_text("os/files/etc/firefox/policies/policies.json"))["policies"]["Preferences"]
    assert prefs["media.ffmpeg.vaapi.enabled"] == {"Value": True, "Status": "default"}


def test_new_files_use_lf():
    for path in [HEALTH, STAGE, *UNITS.glob("conj-*"), *(p for p in (ROOT / "os/nvidia").rglob("*") if p.is_file()),
                 ROOT / "os/Containerfile", ROOT / "os/Containerfile.nvidia"]:
        assert b"\r" not in path.read_bytes(), path


# --- CI -----------------------------------------------------------------------

@pytest.fixture(scope="module")
def workflow():
    yaml = pytest.importorskip("yaml")
    return yaml.safe_load(_text(".github/workflows/ci.yml"))


def test_weekly_rebuild_is_scheduled_and_published(workflow):
    triggers = workflow[True]  # YAML 1.1 reads the key `on` as true
    assert triggers["schedule"] == [{"cron": "0 4 * * 1"}]
    assert {"push", "pull_request", "workflow_dispatch"} <= set(triggers)
    # A rebuild that isn't pushed helps nobody.
    publishing = [step for step in workflow["jobs"]["build-image"]["steps"]
                  if "podman push" in step.get("run", "") or "login-action" in step.get("uses", "")]
    assert len(publishing) == 3
    for item in [*publishing, workflow["jobs"]["publish-manifest"]]:
        assert "github.event_name == 'schedule'" in item["if"]
        assert "github.ref == 'refs/heads/main'" in item["if"]


def test_ci_checks_both_images(workflow):
    checks = "\n".join(step.get("run", "") for step in workflow["jobs"]["build-image"]["steps"]
                       if step["name"].startswith("Verify"))
    assert checks.count("bootc container lint --fatal-warnings") == 2
    for word in ("conj-health-check", "conj-stage-update", "ldmtool", "bootc-fetch-apply-updates.timer",
                 "xorg-x11-drv-nvidia-power", "libva-nvidia-driver"):
        assert word in checks
