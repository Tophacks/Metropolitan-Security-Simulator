# SPDX-License-Identifier: Apache-2.0
"""Resolve the exact public CARLA image, and identify its own debug symbols.

The runtime is a fresh, isolated official CARLA container created by CI.
Only the two named reflection symbols from its own ELF/debug files are used.
No scanning or alteration of other processes, no keys, no raw dumps published.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import urllib.parse
import urllib.request

CONTENT = 'sha256:fe7029fbc9e0563489cc94d7db43ac6eb90e53bb86c324eadcd27f51bb483b37'
CONFIG = 'sha256:7931384478073bf90a3a762bb7ef5abad4e8faccb854e4947d2b129bb40eee48'
CONTAINER = 'metrosim-carlasim-mapping'


def official_image():
    q = urllib.parse.urlencode({'service':'registry.docker.io','scope':'repository:carlasim/carla:pull'})
    with urllib.request.urlopen('https://auth.docker.io/token?'+q, timeout=45) as r:
        token=json.load(r)['token']
    req = urllib.request.Request('https://registry-1.docker.io/v2/carlasim/carla/manifests/1.0',
        headers={'Accept':'application/vnd.docker.distribution.manifest.v2+json'})
    req.add_unredirected_header('Authorization','Bearer '+token)
    with urllib.request.urlopen(req,timeout=45) as r:
        data=r.read(1024*1024)
        digest=r.headers['Docker-Content-Digest']
    if 'sha256:'+hashlib.sha256(data).hexdigest()!=digest:
        raise ValueError('manifest checksum mismatch')
    m=json.loads(data)
    if m['config']['digest']!=CONFIG or not any(x['digest']==CONTENT for x in m['layers']):
        raise ValueError('official tag changed: previous exact source audit no longer applies')
    return 'carlasim/carla@'+digest


def elf_bias_from_header(file, start):
    with open(file,'rb') as f:
        h=f.read(64)
        if len(h)!=64 or h[:6]!=b'\x7fELF\x02\x01':
            raise ValueError('64-bit little-endian Linux ELF required')
        etype=struct.unpack_from('<H',h,16)[0]
        if etype==2:
            return 0
        if etype!=3: raise ValueError('unsupported executable ELF type')
        off=struct.unpack_from('<Q',h,32)[0]
        size,num=struct.unpack_from('<HH',h,54)
        if size<56 or num>1024: raise ValueError('invalid ELF program header')
        f.seek(off)
        for _ in range(num):
            p=f.read(size)
            typ,flags,offset,vaddr=struct.unpack_from('<IIQQ',p)
            if typ==1 and offset==0:
                return start-(vaddr & ~4095)
        raise ValueError('ELF lacks file-offset-zero LOAD segment')


def names_from_nm(file, dynamic=False):
    if not file.exists(): return {}
    command=['nm','-anC','--defined-only']
    if dynamic: command.append('-D')
    vals={'GUObjectArray':set(),'NamePoolData':set()}
    with subprocess.Popen(command+[str(file)],stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,errors='replace') as p:
        for line in p.stdout:
            match=re.match(r'^([0-9a-fA-F]+)\s+[bBdDrRsS]\s+(GUObjectArray|NamePoolData)(?:\s*)$',line)
            if match: vals[match[2]].add(int(match[1],16))
    return {k:next(iter(v)) for k,v in vals.items() if len(v)==1}


def carla_pid():
    # Docker top is scoped to the dedicated test container, never host search.
    lines=subprocess.check_output(['docker','top',CONTAINER,'-eo','pid,args'],text=True).splitlines()[1:]
    pids=[]
    for line in lines:
        pid=int(line.strip().split(None,1)[0])
        try: name=os.readlink(f'/proc/{pid}/exe')
        except (FileNotFoundError,PermissionError): continue
        if re.fullmatch(r'/workspace/CarlaUnreal/Binaries/Linux/CarlaUnreal(?:-Linux-[A-Za-z]+)?',name):
            pids.append(pid)
    if len(pids)!=1:
        raise ValueError(f'expected one owned CARLA runtime, found {len(pids)}')
    return pids[0]


def symbols():
    pid=carla_pid()
    exe=Path(f'/proc/{pid}/exe')
    name=os.readlink(exe)
    root=Path(f'/proc/{pid}/root')
    sibling=root/name.lstrip('/')
    possibilities=[(exe,False),(Path(str(sibling)+'.debug'),False),(sibling.with_suffix('.debug'),False),(exe,True)]
    found={}
    for path,dyn in possibilities:
        values=names_from_nm(path,dyn)
        for k,v in values.items():
            if k in found and found[k]!=v: raise ValueError(f'conflicting symbol values for {k}')
            found[k]=v
        if set(found)=={'GUObjectArray','NamePoolData'}: break
    if set(found)!={'GUObjectArray','NamePoolData'}:
        raise ValueError(f'official executable/debug file missing exact reflection symbols: {sorted(found)}')
    starts=[]
    for line in Path(f'/proc/{pid}/maps').read_text().splitlines():
        parts=line.split(None,5)
        if len(parts)==6 and parts[5]==name and int(parts[2],16)==0:
            starts.append(int(parts[0].split('-')[0],16))
    if not starts: raise ValueError('cannot verify executable load address')
    start=min(starts)
    bias=elf_bias_from_header(exe,start)
    return {'pid':pid,'name_pool':hex(found['NamePoolData']+bias),
            'object_array':hex(found['GUObjectArray']+bias),'image_base':hex(start),'exe':name}

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('mode',choices=['image','symbols','pid'])
    args=p.parse_args()
    if args.mode=='image': print(official_image())
    elif args.mode=='pid': print(carla_pid())
    else: print(json.dumps(symbols()))
