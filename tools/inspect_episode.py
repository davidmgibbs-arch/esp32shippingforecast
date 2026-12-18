"""Run on the PC. Requires ffprobe in PATH. Never modifies or transcodes the recording."""
import argparse, hashlib, json, subprocess
from pathlib import Path
ap=argparse.ArgumentParser()
ap.add_argument("recording",type=Path)
args=ap.parse_args()
path=args.recording
data=json.loads(subprocess.check_output(["ffprobe","-v","error","-select_streams","a:0",
    "-show_entries","stream=codec_name,profile,sample_rate,channels,duration","-of","json",str(path)]))
if not data["streams"]:
    raise SystemExit("No audio track")
stream=data["streams"][0]
boxes=[]
with path.open("rb") as f:
    length=path.stat().st_size
    while f.tell()<length:
        at=f.tell();head=f.read(8)
        if len(head)!=8:raise SystemExit("Truncated box header")
        size=int.from_bytes(head[:4],"big");kind=head[4:].decode("ascii","replace");h=8
        if size==1:size=int.from_bytes(f.read(8),"big");h=16
        if size<h or size>length-at:raise SystemExit("Unsupported open-ended or truncated box")
        boxes.append(kind);f.seek(at+size)
with path.open("rb") as f:
    sha=hashlib.file_digest(f,"sha256").hexdigest()
print(json.dumps(dict(file=path.name,bytes=length,sha256=sha,top_level=boxes,**stream),indent=2))
if not ("moov" in boxes and "mdat" in boxes and boxes.index("moov")<boxes.index("mdat")):
    raise SystemExit("Requires moov before mdat")
if stream.get("codec_name")!="aac" or "HE-AAC" not in stream.get("profile",""):
    raise SystemExit("This recording does not establish HE-AAC performance")
