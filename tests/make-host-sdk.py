"""Create the forwarding headers for collapse-host.cpp. usage: make-host-sdk.py SRC OUT"""
from pathlib import Path
import re,sys
src,out=map(Path,sys.argv[1:])
root=Path(__file__).resolve().parents[1]
if not out.resolve().is_relative_to(root/"build"):
    raise ValueError("Choose a host test SDK directory under build")
for name in re.findall(r'#include "((?:ll|mc)/[^"]+)"',(src/"BlockCollapseHost.cpp").read_text(encoding="utf-8")):
    if not re.fullmatch(r"(?:ll|mc)/(?:[a-zA-Z0-9_]+/)*[a-zA-Z0-9_]+\.h",name):
        raise ValueError(name)
    path=out/name
    if not path.resolve().is_relative_to(out.resolve()):
        raise ValueError(name)
    path.parent.mkdir(parents=True,exist_ok=True)
    contents='#include "host_sdk.h"\n'
    if path.exists():
        if path.read_text(encoding="utf-8")!=contents:
            raise FileExistsError(path)
    else:
        with path.open("x",encoding="utf-8") as header:
            header.write(contents)
