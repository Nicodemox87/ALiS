# SPDX-License-Identifier: GPL-2.0-or-later
"""Detached ALiS job/localhost monitor. No full-cloud native arrays or CC process.

Only a saved, explicitly supplied project can be reopened. Browser requests cannot
choose commands or paths. POST controls require a per-run token and same origin.
"""
import sys, json, traceback
from pathlib import Path
sys.dont_write_bytecode = True
if __name__ == '__main__':
    try:
        from qal_ml.background import main
        raise SystemExit(main())
    except Exception as error:
        # Bootstrap failures must remain visible even if optional imports fail.
        if '--config' in sys.argv:
            root=Path(sys.argv[sys.argv.index('--config')+1]).resolve().parent
            data=dict(status='failed',error=str(error),traceback=traceback.format_exc())
            temp=root/'bootstrap_error.json.tmp';temp.write_text(json.dumps(data,indent=2),encoding='utf8');temp.replace(root/'bootstrap_error.json')
        traceback.print_exc();raise SystemExit(1)
