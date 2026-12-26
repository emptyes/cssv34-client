"""Exercise the offline runner with a stand-in for the game, without loading DLLs."""

from pathlib import Path
import os
import subprocess
import sys
import tempfile


def mock_game(mode, args):
    tag = args[args.index('-timedemo_comment') + 1]
    models = args[args.index('+r_flashlightmodels') + 1]
    depth = args[args.index('+r_flashlightdepthtexture') + 1]
    assert args[-6:] == ['+timedemo_profile', '1', '+timedemo_runcount', '1', '+timedemoquit', 'heavy01']
    with open('calls.txt', 'a') as calls:
        calls.write(f'{tag} {models} {depth}\n')
    for ext in ('csv', 'txt'):
        if mode != ext:
            with open(f'cstrike/SourceBench.{ext}', 'a') as report:
                report.write(tag + '\n')
    return 1 if mode == 'error' else 0


def check(mode):
    with tempfile.TemporaryDirectory(prefix='heavy01 test ') as folder:
        root = Path(folder)
        for file in ('bin/launcher.dll', 'cstrike/bin/client.dll', 'heavy01_launcher.exe'):
            path = root / file
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        if mode != 'missing':
            (root / 'cstrike/heavy01.dem').touch()
        reports = [root / f'cstrike/SourceBench.{ext}' for ext in ('csv', 'txt')]
        for report in reports:
            report.write_text('prior\n')
        script = Path(__file__).with_name('heavy01.cmd').read_text(encoding='ascii')
        game = f'"{sys.executable}" "{Path(__file__).resolve()}" --mock {mode}'
        (root / 'test.cmd').write_text(script.replace(r'".\heavy01_launcher.exe" -game', game + ' -game'))
        status = subprocess.run(['cmd.exe', '/d', '/c', 'test.cmd'], cwd=root,
                                stdin=subprocess.DEVNULL, timeout=30).returncode
        calls = root / 'calls.txt'
        if mode == 'missing':
            assert status and not calls.exists()
        elif mode == 'ok':
            pairs = ['11', '01', '00', '10']
            expected = [f'light_{i}_m{m}_d{d} {m} {d}' for i, (m, d) in enumerate(pairs + pairs[::-1], 1)]
            assert status == 0 and calls.read_text().splitlines() == expected
            for report in reports:
                assert report.read_text().splitlines() == ['prior'] + [s.split()[0] for s in expected]
        else:
            assert status and len(calls.read_text().splitlines()) == 1


if __name__ == '__main__':
    if sys.argv[1:2] == ['--mock']:
        sys.exit(mock_game(sys.argv[2], sys.argv[3:]))
    if os.name != 'nt':
        sys.exit('Run on Windows with cmd.exe')
    for case in ('missing', 'error', 'csv', 'txt', 'ok'):
        check(case)
    print('heavy01: order, labels, append, missing demo, exit code and stalled reports OK')
