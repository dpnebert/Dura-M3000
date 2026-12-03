"""Build the production service/core against in-process IDF doubles (no radio)."""
from pathlib import Path
import subprocess, tempfile, sys

here = Path(__file__).resolve().parent
component = here.parents[1] / 'components/dura_recirc'
backend = here.parents[2] / 'validation/group_host_crypto.c'
with tempfile.TemporaryDirectory() as directory:
    out = Path(directory)
    for header in ('esp_err.h', 'esp_now.h', 'esp_mac.h', 'esp_timer.h', 'nvs.h',
                   'freertos/queue.h', 'freertos/FreeRTOS.h'):
        h = out / header
        h.parent.mkdir(exist_ok=True)
        h.write_text('#include "sdk.h"\n')
    exe = out / 'test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-g',
                    '-fsanitize=undefined', '-fno-sanitize-recover=all', '-I', out,
                    '-I', here, '-I', component/'include', component/'rg_service.c',
                    component/'rg.c', here/'test.c', backend, '-l:libcrypto.so.3', '-o', exe], check=True)
    cases = sys.argv[1:] or ['normal', 'corrupt', 'read-error', 'lost-member', 'commit',
                             'interlock', 'suspend', 'queue-age', 'wrong-group', 'lost-record']
    results = [subprocess.run([exe, case], cwd=out, timeout=10).returncode for case in cases]
    sys.exit(any(results))
