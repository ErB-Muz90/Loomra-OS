#!/usr/bin/env python3
from pathlib import Path
import sys, os, re, shlex, subprocess
def need(ok,msg):
    if not ok: raise ValueError(msg)
def identity(data):
    fields={}
    for line in data.splitlines():
        key,sep,value=line.partition('=')
        if key in ('NAME','PRETTY_NAME','LOGO','ID'):
            parts=shlex.split(value)
            need(sep and len(parts)==1 and key not in fields,'Missing, malformed or duplicate '+key)
            fields[key]=parts[0]
    need(fields.get('ID') in ('loomra','wildos'),'Expected existing ID=loomra or ID=wildos')
    need(fields.get('NAME')=='Loomra OS' and fields.get('PRETTY_NAME','').startswith('Loomra OS'),'Review NAME and PRETTY_NAME')
    need(fields.get('LOGO') in ('wildos','loomra'),'Review LOGO')
    return fields
def verify_vm(expected):
    """Read only. First refresh APT indexes in the installed test VM."""
    import subprocess
    def run(*args):
        return subprocess.check_output(args,text=True,env=dict(os.environ,LC_ALL='C'))
    def verify(ok,msg):
        if not ok: errors.append(msg)
    errors=[]
    data=Path('/etc/os-release').read_text()
    for k in ('NAME','PRETTY_NAME','ID','LOGO'):
        print(next((l for l in data.splitlines() if l.startswith(k+'=')),k+' missing'))
    for location in ('/etc/os-release','/usr/lib/wildos/os-release'):
        actual=identity(Path(location).read_text())
        for key,val in expected.items():
            verify(actual.get(key)==val,location+' expected '+key+'='+val)
    pref=Path('/etc/apt/preferences.d/wildos.pref').read_text()
    verify('Pin: origin deb.wildos.io\nPin-Priority: -1' in pref,'Review upstream APT pin')
    pkgs=run('dpkg-query','-W','-f','${binary:Package} ${Status}\\n','wildos-base','wildos-branding')
    verify(pkgs.count('install ok installed')==2,'Check base and branding packages')
    verify(Path('/usr/share/icons/hicolor/scalable/apps/loomra.svg').is_file(),'Missing Loomra icon')
    for unit in ('wildos-auto-update.service','wildos-auto-update.timer'):
        path=Path('/etc/systemd/system')/unit
        verify(path.is_symlink() and os.readlink(path)=='/dev/null','Missing mask: '+unit)
    for repo in ('wildos','wildos-apps'):
        p=Path('/etc/apt/sources.list.d')/(repo+'.sources')
        verify(p.is_file() and 'Enabled: no' in p.read_text().splitlines(),'Check '+str(p))
    uris=run('apt-get','-o','Debug::NoLocking=1','--print-uris','update')
    policies=run('apt-cache','policy')
    verify('deb.wildos.io' not in uris+policies and 'dl.wildos.io/apps' not in uris+policies,'Upstream source or cached index found')
    verify('trixie-security' in policies,'Debian trixie-security index missing')
    drivers=run('dpkg-query','-W','-f','${db:Status-Abbrev} ${binary:Package} ${Version}\\n')
    print('NVIDIA:',[x for x in drivers.splitlines() if x.startswith('ii') and 'nvidia' in x.lower()])
    print('Optional vendor NVIDIA feed:', 'dl.wildos.io/nvidia' in uris)
    print(run('apt-cache','policy','wildos-base','wildos-branding'))
    sim=run('apt-get','-s','upgrade')
    for line in sim.splitlines():
        if re.match(r'^(Inst|Remv) wildos-',line): errors.append(line)
    need(not errors,'Review before upgrade:\n'+'\n'.join(errors))
    print('VM checks passed. Upgrade simulated only.')
if __name__=="__main__":
    try: verify_vm({'PRETTY_NAME': 'Loomra OS 0.1', 'NAME': 'Loomra OS', 'ID': 'wildos', 'LOGO': 'loomra'})
    except (ValueError,OSError,subprocess.CalledProcessError) as e: sys.exit(str(e))
