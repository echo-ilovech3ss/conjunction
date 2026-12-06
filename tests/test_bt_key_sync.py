from pathlib import Path
import importlib.util
import sys

SCRIPT_PATH = Path(__file__).resolve().parents[1] / "scripts" / "dual-boot" / "sync-bt-keys-from-windows.py"
SPEC = importlib.util.spec_from_file_location("sync_bt_keys", SCRIPT_PATH)
MOD = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
SPEC.loader.exec_module(MOD)


SAMPLE_REG = """Windows Registry Editor Version 5.00

[HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Keys\\aabbccddeeff]
"112233445566"=hex:01,02,03,04,05,06,07,08,09,0a,0b,0c,0d,0e,0f,10

[HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Keys\\aabbccddeeff\\cb0caaad56d6]
"LTK"=hex:aa,bb,cc,dd,ee,ff,00,11,22,33,44,55,66,77,88,99
"KeyLength"=dword:00000010
"ERand"=hex(b):11,22,33,44,55,66,77,88
"EDIV"=dword:00001234
"IRK"=hex:10,20,30,40,50,60,70,80,90,a0,b0,c0,d0,e0,f0,00
"""


def test_parse_and_convert_ble_and_classic_keys(tmp_path: Path) -> None:
    parsed = MOD.parse_windows_bt_reg(SAMPLE_REG)
    assert ("AA:BB:CC:DD:EE:FF", "11:22:33:44:55:66") in parsed
    assert ("AA:BB:CC:DD:EE:FF", "CB:0C:AA:AD:56:D6") in parsed

    ble = MOD.build_bluez_updates(parsed[("AA:BB:CC:DD:EE:FF", "CB:0C:AA:AD:56:D6")])
    assert ble["LongTermKey"]["Key"] == "AABBCCDDEEFF00112233445566778899"
    assert ble["LongTermKey"]["EncSize"] == "16"
    assert ble["LongTermKey"]["EDiv"] == str(0x1234)
    assert ble["LongTermKey"]["Rand"] == str(0x8877665544332211)
    assert ble["IdentityResolvingKey"]["Key"] == "102030405060708090A0B0C0D0E0F000"

    classic = MOD.build_bluez_updates(parsed[("AA:BB:CC:DD:EE:FF", "11:22:33:44:55:66")])
    assert classic["LinkKey"]["Key"] == "0102030405060708090A0B0C0D0E0F10"

    info = tmp_path / "info"
    info.write_text("[General]\nName=Lenovo WL310\n", encoding="utf-8")
    MOD.merge_bluez_info_file(info, ble)
    out = info.read_text(encoding="utf-8")
    assert "Name=Lenovo WL310" in out
    assert "Key=AABBCCDDEEFF00112233445566778899" in out
