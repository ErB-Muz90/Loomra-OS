#!/usr/bin/env python3
"""Review changes before accepting a fresh baseline. No Git dependency."""
import hashlib, json, os, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
LOCK=ROOT/'security/identity-manifest.json'
def records(root,extras):
    paths=set(extras)
    for start in ['packages','branding/logo']:
        for base,dirs,files in os.walk(root/start):
            dirs[:]=[x for x in dirs if x not in ('.git','.build','out','__pycache__','.debhelper','.pc')]
            rel=Path(base).relative_to(root).as_posix()
            if '/debian/' in rel:
                dirs.clear()
                continue
            for f in files:
                p=rel+'/'+f
                if (start=='branding/logo' or f=='metadata.json' or
                    '/files/plymouth/' in p or '/files/look-and-feel/' in p or
                    ('/calamares/branding/' in p and f.endswith(('.png','.svg','.desc','.qml')))):
                    paths.add(p)
    result={}
    for p in sorted(paths):
        f=root/p
        if f.is_symlink():
            data=b'link:'+os.fsencode(os.readlink(f))
        elif f.is_file():
            data=b'file:'+f.read_bytes()
        else:
            raise SystemExit('Missing required file: '+p)
        result[p]=hashlib.sha256(data).hexdigest()
    return result
if __name__=='__main__':
    if sys.argv[1:]!=['check']: raise SystemExit('Usage: LoomraGuard.py check')
    old=json.loads(LOCK.read_text())
    now=records(ROOT,old['required'])
    saved=old['sha256']
    changed=sorted(p for p in now.keys()|saved.keys() if now.get(p)!=saved.get(p))
    if changed: raise SystemExit('Build stopped. Review changes:\n'+'\n'.join(changed))
    print('Loomra identity and update policy verified:',len(now),'paths')
