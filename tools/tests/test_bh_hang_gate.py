"""The hang gate must recognise the kernel lines of a GPU hang and ignore ordinary ones."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def test_hang_gate_pattern_self_test():
    proc = subprocess.run(['bash', str(ROOT / 'tools/bh-hang-gate.sh'), '--self-test'],
                          capture_output=True, text=True, timeout=30)
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert 'self-test ok' in proc.stdout
