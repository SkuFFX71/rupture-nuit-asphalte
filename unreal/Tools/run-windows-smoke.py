"""Run the packaged game smoke test with a wall-clock timeout. Fail closed."""
import pathlib, subprocess, sys
exe=pathlib.Path(sys.argv[1]).resolve();report=pathlib.Path(sys.argv[2]).resolve()
if not exe.is_file():raise SystemExit('Missing game executable')
if report.exists():report.unlink()
args=[str(exe),'-RuptureSmokeTest','-RuptureSmokeReport='+str(report),'-unattended','-nosound','-nullrhi','-log','-NoSplash']
try:
    result=subprocess.run(args,cwd=exe.parent,timeout=300)
except subprocess.TimeoutExpired:
    raise SystemExit('Runtime smoke test timed out')
if result.returncode or not report.is_file():raise SystemExit(f'Smoke test failed (exit={result.returncode}, report={report.is_file()})')
text=report.read_text(encoding='utf-8-sig').strip()
print(text)
if not text.startswith('RUPTURE_SMOKE_PASS '):raise SystemExit('Runtime validation failed')
