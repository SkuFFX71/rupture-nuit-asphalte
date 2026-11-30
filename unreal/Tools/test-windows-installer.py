"""Validate the actual release installer on a dedicated clean Windows build runner.

No test is run over an existing user installation. Never run this script on a player's PC.
"""
import pathlib, subprocess, sys, tempfile, winreg, os
installer=pathlib.Path(sys.argv[1]).resolve()
if not installer.is_file():
    raise SystemExit('Installer not found')
key=r'Software\Microsoft\Windows\CurrentVersion\Uninstall\{39CFD1C4-501E-482C-B9F7-8E4194901D06}_is1'
for hive in (winreg.HKEY_CURRENT_USER,winreg.HKEY_LOCAL_MACHINE):
    for view in (winreg.KEY_WOW64_32KEY,winreg.KEY_WOW64_64KEY):
        try:
            with winreg.OpenKey(hive,key,0,winreg.KEY_READ|view):
                raise SystemExit('Existing Rupture installation: refusing installer smoke test')
        except FileNotFoundError:
            pass
report=installer.parent/'RuptureInstalledSmokeResult.txt'
report.unlink(missing_ok=True)
base=pathlib.Path(tempfile.mkdtemp(prefix='rupture-install-test-'))
target=base/'Game'
log=installer.parent/'InstallerTest.log'
try:
    args=[str(installer),'/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/NOICONS',
          '/TASKS=""','/DIR='+str(target),'/LOG='+str(log)]
    subprocess.run(args,check=True,timeout=1800)
    exe=target/'RupturePC.exe'
    if not exe.is_file():
        raise RuntimeError('Installed executable not present')
    subprocess.run([sys.executable,str(pathlib.Path(__file__).with_name('verify-region-runtime.py')),
                    str(target/'RupturePC'/'Content'/'RuptureRegion')],check=True)
    subprocess.run([sys.executable,str(pathlib.Path(__file__).with_name('run-windows-smoke.py')),str(exe),str(report)],check=True)
finally:
    uninstaller=target/'unins000.exe'
    if uninstaller.is_file():
        subprocess.run([str(uninstaller),'/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART'],check=True,timeout=1800)
print('Installer and installed executable validated:',report)
