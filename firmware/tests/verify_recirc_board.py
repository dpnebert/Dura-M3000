"""Offline board-only proof. Reuse the unmodified Home/volume host fixture."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / 'scripts'))
from test_home_volume_ui import generate, config_defines, function

board_dir = root / 'components/dura_board'
board = (board_dir / 'dura_board.c').read_text()
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    generate(root, out)
    (out / 'volume_config.h').write_text(config_defines(root))
    # The base fixture extracts the P1 handler; insert its feature-on predicate
    # and append the real P1 edge branch with only its input pin shimmed.
    fixture = out / 'board_home_volume.inc'
    body = function(board, 'handle_external_recirc_press')
    fixture.write_text(fixture.read_text().replace(body, function(board, 'external_recirc_eligible')+'\n'+body))
    task = function(board, 'board_task')
    edge = task[task.rindex('#if', 0, task.index('const bool p1_from_home')):
                task.index('        const int64_t button_sample_us')]
    edge = edge.replace('gpio_get_level(DURA_GPIO_RECIRC_INPUT) == DURA_RECIRC_INPUT_ACTIVE_LEVEL', 'pressed')
    methods = ['remote_recirc_ready', 'start_external_recirc', 'group_after_p1_start']
    (out / 'rg_board_paths.inc').write_text('\n'.join(function(board,n) for n in methods)+
        '\nstatic void physical_tick(bool pressed){ static '+ next(l.strip() for l in task.splitlines() if l.strip().startswith('bool recirc_was_pressed =')) +'\n'+edge+'}\n')
    includes = [out, root/'tests/recipe_ownership/include', board_dir, board_dir/'include',
                root/'components/dura_meter/include', root/'components/dura_recirc/include']
    sources = ['tests/recirc_board_ui.c', 'components/dura_meter/dura_meter.c',
               'components/dura_meter/dura_control_policy.c', 'components/dura_board/dura_lcd_assets.c',
               'components/dura_recirc/rg.c', 'tests/recirc_openssl.c']
    exe = out / 'board_test'
    subprocess.run(['cc','-std=c11','-pthread','-fsanitize=undefined','-Werror=implicit-function-declaration',
                    '-Wno-deprecated-declarations','-DCONFIG_DURA_RECIRC_GROUP=1','-DCONFIG_DURA_BOARD_ENABLE_RECIRC_INPUT=1',
                    '-DCONFIG_DURA_BOARD_ENABLE_EXT_POWER_PRESENT_INPUT=1',
                    *['-I'+str(d) for d in includes],*sources,'-lcrypto','-lm','-o',exe],cwd=root,check=True)
    subprocess.run([exe],cwd=out,check=True)
