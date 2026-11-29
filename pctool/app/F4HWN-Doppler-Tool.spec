# -*- mode: python ; coding: utf-8 -*-
# 路径全部相对本 spec 所在目录（pctool/app）算，搬工作区不用改这里。
import os

APP = os.path.abspath(SPECPATH)                        # doppler/pctool/app
ROOT = os.path.normpath(os.path.join(APP, os.pardir, os.pardir))   # doppler/

a = Analysis(
    [os.path.join(APP, 'doppler_tool.py')],
    pathex=[APP],
    binaries=[],
    datas=[(os.path.join(APP, 'sat_pics'), 'sat_pics'),
           (os.path.join(APP, 'app.ico'), '.'),
           (os.path.join(APP, 'ico'), 'ico'),
           (os.path.join(APP, 'lang_en.json'), '.'),
           (os.path.join(APP, 'builtin_tle.json'), '.'),
           # 默认视图那道"只显示业余星"的闸门读这份名单；不带进包，exe 里就
           # 只能退回频点表那 106 颗，搜得到但摆不出来。
           (os.path.join(ROOT, 'data', 'amateur_allow.json'), '.')],
    hiddenimports=['sgp4.api', 'serial', 'serial.tools.list_ports', 'qt_widgets'],
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    excludes=['tkinter', '_tkinter', 'PyQt6', 'PyQt5', 'matplotlib', 'scipy', 'pandas'],
    noarchive=False,
    optimize=0,
)
pyz = PYZ(a.pure)

exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.datas,
    [],
    name='F4HWN-Doppler-Tool',
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=True,
    upx_exclude=[],
    runtime_tmpdir=None,
    console=False,
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
    icon=os.path.join(APP, 'app.ico'),
)
