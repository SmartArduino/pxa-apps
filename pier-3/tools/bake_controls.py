"""Compile the shared Harbour3D icon sheet used by controls and navigation."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parent / 'harbour3d' / 'tools'))
from harbour.icons import main

if __name__ == '__main__':
    main([str(root / 'art/hud-icons.json'), str(root / 'generated/controls.inc'), *sys.argv[1:]])
