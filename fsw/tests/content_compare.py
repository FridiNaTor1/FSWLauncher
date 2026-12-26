"""The gameplay records of every level on every install named by FSW_TEST_INSTALL, FSW_TEST_PC_INSTALL,
FSW_TEST_PS2_<X>_INSTALL and FSW_TEST_XBOX<X>_INSTALL must be the same. Each mission gets fresh engine singletons. Compare ordered records including duplicates."""
import os
import subprocess
import sys

installs = {key: value for key, value in os.environ.items() if value and
            (key in ('FSW_TEST_INSTALL', 'FSW_TEST_PC_INSTALL')
             or key.startswith(('FSW_TEST_PS2_', 'FSW_TEST_XBOX')) and key.endswith('_INSTALL'))}
if not installs:
    sys.exit(77)

levels = ['training1'] + [f'Chapter{i}_{j}' for i in range(1, 7) for j in (1, 2) if (i, j) != (5, 2)]
for level in levels + ['Epilogue1', 'Epilogue2', 'Epilogue3']:
    reference = None
    for key, folder in sorted(installs.items()):
        if 'XBOX' in key and level.startswith('Epilogue'):
            continue
        if level == 'Epilogue3' and key == 'FSW_TEST_PC_INSTALL':
            continue
        print(level, key, flush=True)
        records = subprocess.check_output([sys.argv[1], folder, level])
        if reference is None:
            reference = records
        elif reference != records:
            for a, b in zip(reference.split(b'\n@'), records.split(b'\n@')):
                if a != b:
                    sys.exit(f'{level} {key} differs in {a.splitlines()[0].decode()}')
            sys.exit(f'{level} {key} differs in table count')
