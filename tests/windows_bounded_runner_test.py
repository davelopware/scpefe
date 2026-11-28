"""Prove native containment before any separately approved Windows Node run."""
import json
import subprocess
import sys

runner = sys.argv[1]
for kind, timeout, expected in [
    ("success", 5000, 0), ("failure", 5000, 17),
    ("hang", 200, 124), ("descendant", 200, 124),
    ("memory", 5000, 125), ("threads", 5000, 126),
]:
    result = subprocess.run(
        [runner, "--timeout-ms", str(timeout), "--", runner, "--native-probe", kind],
        capture_output=True, text=True, timeout=15, check=False,
    )
    assert result.returncode == expected, (kind, result.returncode, result.stderr)
    report = json.loads(result.stderr.strip().splitlines()[-1])
    assert report["active_processes_after_drain"] == 0, (kind, report)
    assert report["hard_commit_bytes"] == 1024**3
    assert report["soft_commit_bytes"] == 768 * 1024**2
    assert report["hard_processes"] == 256
    assert report["swap_limit"] == "unsupported"
    print(kind, json.dumps(report))
