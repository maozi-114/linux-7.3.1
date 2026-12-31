from pathlib import Path
import subprocess
subprocess.run(['python3',str(Path(__file__).resolve().parents[1]/'fix25/build.py')],check=True)
