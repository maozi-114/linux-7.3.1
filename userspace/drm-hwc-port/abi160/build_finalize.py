from pathlib import Path
import subprocess
D=Path(__file__).resolve().parents[1]
subprocess.run(['python3',str(D/'abi160/build_full.py')],check=True)
subprocess.run(['python3',str(D/'abi160/build_check.py')],check=True)
