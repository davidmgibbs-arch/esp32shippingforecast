"""Read the actual firmware QR bitmap using the system ZBar library on Linux."""
import ctypes as c, ctypes.util, re
from pathlib import Path
from PIL import Image, ImageDraw
hdr=(Path(__file__).resolve().parents[1]/"main/qr.h").read_text()
rows=[int(x,16) for x in re.findall(r"0x[0-9a-f]+",hdr)]
image=Image.new("L",(72,40),0)
d=ImageDraw.Draw(image)
for y in range(29):
    for x in range(29):
        dark = 4<=x<25 and 4<=y<25 and rows[y-4]&(1<<(x-4))
        d.point((21+x,5+y),fill=0 if dark else 255)
image=image.resize((720,400),Image.Resampling.NEAREST)
lib=c.CDLL(ctypes.util.find_library("zbar"))
ptr=c.c_void_p
def fn(name,args,restype):
    f=getattr(lib,"zbar_"+name);f.argtypes=args;f.restype=restype;return f
s=fn("image_scanner_create",[],ptr)();im=fn("image_create",[],ptr)()
fn("image_set_format",[ptr,c.c_ulong],None)(im,int.from_bytes(b"Y800","little"))
fn("image_set_size",[ptr,c.c_uint,c.c_uint],None)(im,*image.size)
buf=c.create_string_buffer(image.tobytes())
fn("image_set_data",[ptr,ptr,c.c_ulong,ptr],None)(im,buf,len(buf)-1,None)
assert fn("scan_image",[ptr,ptr],c.c_int)(s,im)>0
sym=fn("image_first_symbol",[ptr],ptr)(im)
assert fn("symbol_get_data",[ptr],c.c_char_p)(sym)==b"http://cs.local"
fn("image_destroy",[ptr],None)(im);fn("image_scanner_destroy",[ptr],None)(s)
print("PASS decoded compiled bitmap payload: http://cs.local (enlarged digital raster)")
