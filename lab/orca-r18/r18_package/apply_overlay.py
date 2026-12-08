"""Local-only, default dry run. Apply only to disposable pinned checkout."""
from pathlib import Path
import argparse, hashlib, subprocess
BASE='9469e11207e1fb79cc0a62b7e8c23473d5a09732'
EXPECTED={
 'CMakeLists.txt':'a67c57d2dba3d74af0118de7d82232439b8dfc19',
 'Source/Experimental/ScalpelNativeTrack.h':'961c02dbf73a572fa1af355c8d1c479ad981861d',
 'Source/Experimental/ScalpelTrackWorkerOwner.h':'5fbff9fb94b002e9b27c141d6ef26825d4cd1bbc',
 'Source/RootsAudioEngine.h':'d58b596e73d8a073c3e7b3171a1637f0988f346c',
 'Source/PluginProcessor.h':'51f7c8aaa58b7583c30e9fd8c9e4cc2194ebc41a',
 'Source/PluginProcessor.cpp':'8c4d7a53c96a0946c65cc95b0fd82f710c566a42',
}
def blob(data): return hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()
def wrap(data):
 marker=b'#pragma once\n'
 if not data.startswith(marker): raise ValueError('native header anchor missing')
 return marker+b'#if defined(SCALPEL_ORCA_EXPERIMENTAL) && SCALPEL_ORCA_EXPERIMENTAL\n#include "Orca/native_adapter.h"\n#else\n'+data[len(marker):]+b'#endif // SCALPEL_ORCA_EXPERIMENTAL\n'
def cmake(data):
 anchor=b'juce_add_plugin(PRISMVST\n'
 if data.count(anchor)!=1: raise ValueError('plugin target anchor missing or ambiguous')
 # Define identity BEFORE JUCE generates metadata. R14 remains identical.
 prefix=b'''# R18.2 isolated experimental identity
set(SCALPEL_ORCA_MODE "R14" CACHE STRING "TRACK engine mode")
if(NOT SCALPEL_ORCA_MODE MATCHES "^(R14|OBSERVE|AUDITION)$")
  message(FATAL_ERROR "Invalid SCALPEL_ORCA_MODE")
endif()
set(SCALPEL_ORCA_NAME "SCALPEL +")
set(SCALPEL_ORCA_CODE ScE1)
set(SCALPEL_ORCA_BUNDLE "com.spiraletech.scalpeleq")
if(SCALPEL_ORCA_MODE STREQUAL "OBSERVE")
  set(SCALPEL_ORCA_NAME "SCALPEL + ORCA OBSERVE LAB")
  set(SCALPEL_ORCA_CODE OcO2)
  set(SCALPEL_ORCA_BUNDLE "com.spiraletech.scalpeleq.orca.observe")
elseif(SCALPEL_ORCA_MODE STREQUAL "AUDITION")
  set(SCALPEL_ORCA_NAME "SCALPEL + ORCA AUDITION LAB")
  set(SCALPEL_ORCA_CODE OcA2)
  set(SCALPEL_ORCA_BUNDLE "com.spiraletech.scalpeleq.orca.audition")
endif()
'''
 data=data.replace(anchor,prefix+anchor,1)
 for old,new in [(b'  PRODUCT_NAME "SCALPEL +"',b'  PRODUCT_NAME "${SCALPEL_ORCA_NAME}"'),(b'  PLUGIN_CODE ScE1',b'  PLUGIN_CODE ${SCALPEL_ORCA_CODE}'),(b'  BUNDLE_ID "com.spiraletech.scalpeleq"',b'  BUNDLE_ID "${SCALPEL_ORCA_BUNDLE}"')]:
  if data.count(old)!=1: raise ValueError('identity anchor missing or ambiguous')
  data=data.replace(old,new,1)
 return data+b'\n# R18 opt-in listening candidate\ninclude(cmake/OrcaR18.cmake)\n'
def main():
 p=argparse.ArgumentParser();p.add_argument('root',type=Path);p.add_argument('--apply',action='store_true');a=p.parse_args();r=a.root.resolve();here=Path(__file__).resolve().parent
 def git(*args):return subprocess.check_output(['git','-C',str(r),*args],text=True).strip()
 if git('rev-parse','HEAD')!=BASE:raise SystemExit('STOP: wrong checkout commit')
 if git('status','--porcelain'):raise SystemExit('STOP: checkout is not clean')
 for f,h in EXPECTED.items():
  data=(r/f).read_bytes().replace(b'\r\n',b'\n')
  if blob(data)!=h:raise SystemExit('STOP: pinned blob mismatch: '+f)
 changes={r/'CMakeLists.txt':cmake((r/'CMakeLists.txt').read_bytes().replace(b'\r\n',b'\n')),r/'Source/Experimental/ScalpelNativeTrack.h':wrap((r/'Source/Experimental/ScalpelNativeTrack.h').read_bytes().replace(b'\r\n',b'\n'))}
 for src in (here/'overlay').rglob('*'):
  if src.is_file():
   dest=r/src.relative_to(here/'overlay')
   if dest.exists():raise SystemExit('STOP: new file collision: '+str(dest))
   changes[dest]=src.read_bytes()
 print(f'Verified pinned commit and {len(EXPECTED)} blobs; {len(changes)} planned file writes.')
 if not a.apply: print('Dry run only. No changes.');return
 for dest,data in changes.items():dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes(data)
 print('Local overlay applied; no commit, build or push.')
if __name__=='__main__':main()
