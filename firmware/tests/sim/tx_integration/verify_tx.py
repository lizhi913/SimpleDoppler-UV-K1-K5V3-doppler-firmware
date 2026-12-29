"""Offline TX integration probe. Run from the doppler repository root."""
import json, os, re, shlex, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
FW = ROOT / 'firmware'
SIM = FW / 'tests/sim'
HERE = Path(__file__).resolve().parent
OUT = SIM / 'out/tx-integration'
OUT.mkdir(parents=True, exist_ok=True)
BASE = (HERE / sys.argv[1] / 'firmware') if len(sys.argv)>1 else FW
def src(path):
    return (BASE / path).read_text(encoding='utf-8')
def body(path, name):
    text = src(path)
    m = re.search(r'^(?:static )?void '+name+r'\([^)]*\)\s*\{.*?^\}',text,re.M|re.S)
    if not m: raise ValueError(name)
    return m.group(0)
db = json.loads((FW/'build/Fusion/compile_commands.json').read_text())
line = next(e['command'] for e in db if e['file'].replace('\\','/').endswith('/doppler.c'))
options = [x for x in shlex.split(line) if x.startswith(('-D','-I'))]
cmd=[os.environ['ZIG'],'cc','-std=gnu11','-O1','-Wall','-Wno-unused-parameter','-Wno-unused-but-set-variable','-Wno-date-time',
     '-I'+str(SIM/'include'),'-I'+str(BASE/'App'),*options,'-I'+str(FW)]
hw = src('tests/sim/src/sim_hw.c')
hw = hw[:hw.index('static const uint32_t sim_band_lower')] + hw[hw.index('uint16_t CRC_Calculate('):]
hw = hw[:hw.index('void APP_EndTransmission(')] + hw[hw.index('static void sim_radio_tx_tone('):]
integration = (HERE/'probe_tx.c').read_text(encoding='utf-8')
if 'uint8_t         gRTTECountdown_10ms' in hw:
    integration = integration.replace(', gRTTECountdown_10ms;', ';')
integration = integration.replace('/* PREPARE */',body('App/radio.c','RADIO_SelectCurrentVfo')+'\n'+body('App/radio.c','RADIO_PrepareTX'))
integration = integration.replace('/* RELEASE */',body('App/app/app.c','APP_EndTransmission')+'\n'+body('App/app/app.c','APP_HandleEndTransmission'))
hw = hw.replace(body('tests/sim/src/sim_hw.c','GENERIC_Key_PTT'),integration)
(OUT/'tx_hw.c').write_text(hw,encoding='utf-8')
main = src('tests/sim/src/sim_main.c').replace('int main(int argc, char **argv)','int sim_main(int argc, char **argv)')
(OUT/'tx_main.c').write_text(main+'\n'+(HERE/'checks.c').read_text(encoding='utf-8'),encoding='utf-8')
files = [BASE/'App/app/doppler.c', FW/'App/frequencies.c', FW/'App/font.c', FW/'App/font_alt.c', OUT/'tx_hw.c', OUT/'tx_main.c']
if len(sys.argv)>2:
    files = [files[0],*files[2:4], BASE/'tests/sim/src/sim_hw.c',BASE/'tests/sim/src/sim_main.c']
    cmd.insert(2,'-I'+str(BASE/'tests/sim/include'))
exe = OUT/'tx-check.exe'
rc=subprocess.call([*cmd,*map(str,files),'-o',str(exe)])
if rc: sys.exit(2)
sys.exit(subprocess.call([str(exe),*sys.argv[2:], str(SIM/'data/table_sim.bin')]))
