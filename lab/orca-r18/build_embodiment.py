"""Build the experimental R18 audition in a NEW detached Windows worktree.
No push, installation, commit, or automatic deletion. Requires Python 3.9+.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import hashlib
from datetime import datetime, timezone

BASE = '9469e11207e1fb79cc0a62b7e8c23473d5a09732'

class Runner:
    def __init__(self, log):
        self.log = log
        self.steps = []
    def run(self, name, args):
        args = list(map(str,args))
        path = self.log / (name + '.log')
        print(name, flush=True)
        with path.open('w', encoding='utf-8') as f:
            f.write(json.dumps(args) + '\n'); f.flush()
            p = subprocess.run(args, stdout=f, stderr=subprocess.STDOUT, check=False)
        self.steps.append({'name':name,'returncode':p.returncode,'log':path.name})
        self.save()
        if p.returncode:
            raise RuntimeError(f'{name} failed ({p.returncode}); see {path}')
    def save(self):
        (self.log/'steps.json').write_text(json.dumps(self.steps,indent=2),encoding='utf-8')

def artifact(build):
    matches = [p for p in build.glob('PRISMVST_artefacts/Release/VST3/*.vst3') if p.is_dir() or p.is_file()]
    if len(matches)!=1:
        raise RuntimeError(f'Expected exactly one Release VST3 bundle, found {len(matches)}')
    return matches[0]

def manifest(bundle):
    paths = [bundle] if bundle.is_file() else sorted(p for p in bundle.rglob('*') if p.is_file())
    if not paths: raise RuntimeError('VST3 bundle is empty')
    return [{'path': str(p.relative_to(bundle.parent)), 'bytes':p.stat().st_size,
             'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p in paths]

def verify_pluginval(logdir):
    logs = sorted(logdir.rglob('*.txt')) + sorted(logdir.rglob('*.log'))
    lines = [line.strip() for path in logs for line in path.read_text(encoding='utf-8',errors='replace').splitlines()]
    if 'SUCCESS' not in lines or any(line in ('FAILURE','FAILED') for line in lines):
        raise RuntimeError('Pluginval log did not establish an unambiguous SUCCESS')

def commands(repo, worktree, package, pluginval, python=sys.executable):
    build = worktree/'build-orca-r18'
    return [
      ('worktree',['git','-C',repo,'-c','core.autocrlf=false','worktree','add','--detach',worktree,BASE]),
      ('overlay_review',[python,package/'apply_overlay.py',worktree]),
      ('overlay_apply',[python,package/'apply_overlay.py',worktree,'--apply']),
      ('diff',['git','-C',worktree,'diff','--stat']),
      ('configure',['cmake','-S',worktree,'-B',build,'-A','x64','-DSCALPEL_ORCA_MODE=AUDITION','-DSCALPEL_ORCA_CONTRACT_TESTS=ON','-DPRISMVST_BUILD_TESTS=ON']),
      ('contract_build',['cmake','--build',build,'--config','Release','--target','orca_r18_observe','orca_r18_audition']),
      ('contract_test',['ctest','--test-dir',build,'-C','Release','-R','^orca_r18_','--no-tests=error','--output-on-failure']),
      ('vst3_build',['cmake','--build',build,'--config','Release','--target','PRISMVST_VST3']),
    ]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--repo',required=True,type=Path)
    p.add_argument('--worktree',required=True,type=Path)
    p.add_argument('--pluginval',required=True,type=Path)
    p.add_argument('--run',action='store_true',help='Actually build; default prints plan')
    a=p.parse_args(); repo=a.repo.resolve(); work=a.worktree.resolve(); pv=a.pluginval.resolve()
    package=Path(__file__).resolve().parent/'r18_package'
    if not (package/'apply_overlay.py').is_file(): p.error('Missing r18_package')
    if work.exists(): p.error('Worktree destination must not already exist')
    if work==repo or repo in work.parents: p.error('Worktree must be outside original checkout')
    if not (repo/'.git').exists(): p.error('Repo is not a Git checkout')
    steps=commands(repo,work,package,pv)
    if not a.run:
        print(json.dumps([(n,list(map(str,c))) for n,c in steps],indent=2)); print('Plan only; no changes. Pluginval runs on the discovered bundle after successful build.');return 0
    if os.name!='nt': p.error('Native Windows runner requires Windows, not WSL/Linux')
    for exe in ('git','cmake','ctest'):
        if not shutil.which(exe): p.error(f'{exe} not found on PATH')
    if not pv.is_file(): p.error('pluginval executable not found')
    log=work.parent/(work.name+'-evidence')
    if log.exists(): p.error('Evidence destination already exists')
    log.mkdir(parents=True)
    runner=Runner(log)
    try:
        for name,args in steps: runner.run(name,args)
        bundle=artifact(work/'build-orca-r18')
        if bundle.name != "SCALPEL + ORCA AUDITION LAB.vst3":
            raise RuntimeError("Unexpected audition identity; refuse validation")
        hashes=manifest(bundle)
        (log/'artifact_manifest.json').write_text(json.dumps(hashes,indent=2),encoding='utf-8')
        validation=log/'validation';validation.mkdir()
        runner.run('pluginval',[pv,'--strictness-level','8','--random-seed','12345','--skip-gui-tests','--output-dir',validation,'--validate',bundle])
        verify_pluginval(validation)
        if hashes != manifest(bundle): raise RuntimeError('Artifact changed during validation')
        status={'status':'BUILD_AND_HEADLESS_VALIDATION_PASSED','base':BASE,'identity':'SCALPEL + ORCA AUDITION LAB / OcA2','bundle':str(bundle),'utc':datetime.now(timezone.utc).isoformat(),'limitations':['No production promotion','No real music or GUI certification','Controlled -4 dBFS input assumption remains unenforced','Inherited native tests not executed by this runner']}
    except Exception as exc:
        status={'status':'FAILED','error':str(exc)}
    (log/'status.json').write_text(json.dumps(status,indent=2),encoding='utf-8')
    print(json.dumps(status,indent=2)); return 0 if status['status'].startswith('BUILD_AND') else 1
if __name__=='__main__':sys.exit(main())
