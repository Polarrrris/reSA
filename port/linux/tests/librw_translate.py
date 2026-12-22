"""Use the project's actual generated flag corpus, not a hand-picked subset."""
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
import vkspirv

flags = vkspirv.wanted()
subprocess.run([sys.argv[1]], input=''.join(f'{f:08x}\n' for f in flags), text=True, check=True)
