from datetime import datetime
from pathlib import Path
import os
import subprocess
import sys

from pack_texture import pack, write_array

game = Path(__file__).resolve().parents[1]
workspace = game.parents[2]
system = workspace / 'deps/pxa-system'
sdk = system / 'sdk/guest-cpp'
library = Path(sys.argv[1]) if len(sys.argv) > 1 else workspace / 'build/simulator/generic/pxa-system/libpxa/libpxa.a'
artifacts = workspace / 'local/artifacts/relic-stride' / datetime.now().strftime('%Y%m%d-%H%M%S')
artifacts.mkdir(parents=True, exist_ok=True)
baker = artifacts / 'bake_stride'
subprocess.run([os.environ.get('CXX', 'clang++'), '-std=c++2c', '-O2', '-DRELIC_BAKE_STRIDE', '-Wno-unknown-attributes',
                '-I', sdk / 'include', '-I', system / 'libpxa/include', game / 'tools/bake_stride.cpp',
                game / 'renderer.cpp', game / 'core.cpp', sdk / 'src/game.cpp', library, '-o', baker], check=True)
frames = subprocess.check_output([baker])
size = 256 * 128
assert len(frames) == 3 * size
with (game / 'stride_data.hpp').open('w') as output:
    output.write('#pragma once\n#include <cstdint>\nnamespace relic::stride {\n')
    for index, name in enumerate(('scout', 'ranger', 'diver')):
        write_array(output, name, pack(frames[index * size:(index + 1) * size]))
    output.write('}\n')
