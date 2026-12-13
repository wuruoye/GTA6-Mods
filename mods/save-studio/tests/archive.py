"""只使用合成副本和临时目录；不要把真实游戏存档放进本测试。"""
import ctypes
import hashlib
import os
import shutil
import struct
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from ctypes import wintypes as wt

import sys
module = Path(__file__).resolve().parents[1]
app_src = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else (module / "release" / "SaveArchive.exe")
assert app_src.is_file(), f"SaveArchive.exe not found: {app_src}"
checked = 0


def test(tmp):
    root = tmp / "save"
    source = root / "副本收件箱" / "v123"
    source.mkdir(parents=True)
    app = root / "SaveArchive.exe"
    shutil.copyfile(app_src, app)
    vault = root / "历史归档"
    external = tmp / "不属于副本"
    external.mkdir()
    (external / "原始").write_bytes(b"unchanged")
    blob = b"ASAV" + (bytes(range(256)) * 192)
    header = b"HEAD" + struct.pack("<I", len(blob)) + bytes(288)
    manifest = bytes(4) + b"SARC0015" + bytes(4) + b"SARC0015" + bytes(38)
    sample = {"0": blob, "1": header, "manifest": manifest}
    digest = hashlib.sha256(blob + header + manifest).hexdigest()

    def reset():
        for name, data in sample.items():
            (source / name).write_bytes(data)

    def contents(folder):
        return {f.name: f.read_bytes() for f in folder.iterdir()}

    def call(*args):
        return subprocess.run([str(app), *args], text=True, encoding="utf-8",
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              timeout=8, creationflags=subprocess.CREATE_NO_WINDOW)

    def check(ok, *args):
        global checked
        p = call(*args)
        assert p.returncode == (0 if ok else 1), (args, p.returncode, p.stdout)
        checked += 1
        return p.stdout.strip()

    reset()
    assert check(True, "--preview", "v123") == digest
    assert check(True, "--preview", "v123", digest) == digest
    assert not vault.exists()
    for bad in ("v0", "v01", "v-1", "../v123", str(external), "v123/../v123",
                "v123:ads", "v123 ", "v12345", "", "v1\\v2", "v1" + "3"*50):
        check(False, "--preview", bad)
    check(False, "--preview", "v123", "0" * 64)
    check(False, "--archive", "v123")
    check(False, "--archive", "v123", "missing")
    check(False, "--archive", "v123", "0" * 64)
    check(False, "--verify", "v123")
    check(False, "--restore", "v123")
    assert not vault.exists() and contents(source) == sample
    for name, bad in [
        ("0", b"FAIL" + blob[4:]), ("0", blob[:-1]), ("0", blob[:40]),
        ("1", header[1:]), ("1", bytes(296)), ("manifest", bytes(62)),
        ("manifest", manifest[:-1]), ("manifest", manifest.replace(b"0015", b"0014")),
    ]:
        (source / name).write_bytes(bad)
        before = contents(source)
        check(False, "--archive", "v123", digest)
        assert contents(source) == before and not vault.exists()
        reset()
    (source / "0").write_bytes(blob[:-1] + b"x")
    check(False, "--archive", "v123", digest)
    assert not vault.exists()
    reset()
    (source / "其他文件").write_bytes(b"?")
    check(False, "--preview", "v123")
    (source / "其他文件").unlink()
    (source / "1").unlink()
    check(False, "--preview", "v123")
    reset()
    os.link(source / "0", tmp / "link")
    check(False, "--archive", "v123", digest)
    (tmp / "link").unlink()
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, wt.LPVOID, wt.DWORD, wt.DWORD, wt.HANDLE]
    k32.CreateFileW.restype = wt.HANDLE
    k32.CloseHandle.argtypes = [wt.HANDLE]
    h = k32.CreateFileW(str(source / "0"), 0x80000000, 0, None, 3, 0, None)
    assert h not in (0, ctypes.c_void_p(-1).value)
    try:
        check(False, "--archive", "v123", digest)
    finally:
        k32.CloseHandle(h)
    assert not vault.exists() and contents(source) == sample
    vault.write_bytes(b"not a directory")
    check(False, "--archive", "v123", digest)
    assert vault.read_bytes() == b"not a directory" and contents(source) == sample
    vault.unlink()
    # 仅在本轮合成目录创建两个沙箱，不修改现有文件或目录的访问权限。
    # 第一种禁止建子目录；第二种允许建立临时目录，但禁止在里面写文件。
    class SecurityAttributes(ctypes.Structure):
        _fields_ = [("length", wt.DWORD), ("descriptor", wt.LPVOID), ("inherit", wt.BOOL)]

    adv = ctypes.WinDLL("advapi32", use_last_error=True)
    to_descriptor = adv.ConvertStringSecurityDescriptorToSecurityDescriptorW
    to_descriptor.argtypes = [wt.LPCWSTR, wt.DWORD, ctypes.POINTER(wt.LPVOID), wt.LPVOID]
    to_descriptor.restype = wt.BOOL
    k32.CreateDirectoryW.argtypes = [wt.LPCWSTR, ctypes.POINTER(SecurityAttributes)]
    k32.CreateDirectoryW.restype = wt.BOOL
    k32.LocalFree.argtypes = [wt.LPVOID]
    k32.LocalFree.restype = wt.LPVOID
    for descriptor in ("D:P(D;;0x4;;;WD)(A;OICI;FA;;;OW)", "D:P(D;CIIO;0x2;;;WD)(A;OICI;FA;;;OW)"):
        sd = wt.LPVOID()
        assert to_descriptor(descriptor, 1, ctypes.byref(sd), None), ctypes.get_last_error()
        try:
            sa = SecurityAttributes(ctypes.sizeof(SecurityAttributes), sd, False)
            assert k32.CreateDirectoryW(str(vault), ctypes.byref(sa)), ctypes.get_last_error()
        finally:
            k32.LocalFree(sd)
        try:
            check(False, "--archive", "v123", digest)
            assert not any(vault.iterdir()) and contents(source) == sample
        finally:
            vault.rmdir()
    name = f"v123-{digest}"
    with ThreadPoolExecutor(max_workers=2) as pool:
        a, b = list(pool.map(lambda _: call("--archive", "v123", digest), range(2)))
    assert sorted((a.returncode, b.returncode)) == [0, 1]
    assert [p.name for p in vault.iterdir()] == [name]
    assert contents(vault / name) == sample
    check(False, "--archive", "v123", digest)
    assert check(True, "--verify", name) == digest
    (vault / name / "0").write_bytes(blob[:-1] + b"x")
    check(False, "--verify", name)
    check(False, "--archive", "v123", digest)
    assert contents(source) == sample and (external / "原始").read_bytes() == b"unchanged"
    assert not any(p.name.startswith(".staging-") for p in vault.iterdir())


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("必须开启断言")
    with tempfile.TemporaryDirectory(prefix="save-archive-test-") as scratch:
        test(Path(scratch))
    print(f"通过：{checked} 次命令行检查与双进程同名竞争。合成副本未改动，没有写入游戏目录。")
