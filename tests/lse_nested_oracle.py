"""Independent canonical nested LSE fixture oracle (no compiler dependency)."""
import hashlib
import hmac
import struct
key=bytes(32)
# Canonical paths include owning field and the child type's base name,
# preserving two occurrences of the same leaf as distinct state.
MASK=(1<<64)-1
def step(h,v):
    return ((h+v+0x9e3779b97f4a7c15)*1099511628211)&MASK
def ident(s):
    h=14695981039346656037
    for c in s.encode(): h=step(h,c)
    return h
def child(parent,field,type_name):
    return step(step(step(parent,MASK-2),ident(field)),ident(type_name))
pair=child(0,"profile","Pair")
left=child(pair,"left","Inner")
right=child(pair,"right","Inner")
extra=child(pair,"added","Extra")
def nested_envelope(version,generation,fields,payload):
    h=14695981039346656037
    for value in (ident("State"),version): h=step(h,value)
    for name,path,tc,width,count,default in fields:
        values=[ident(name),tc,width*(count or 1),width,int(default is not None)]
        if default is not None: values.append(default)
        if count: values.extend([MASK,count])
        if path: values.extend([MASK-1,path])
        for value in values: h=step(h,value)
    body=b"NQLSE1\0\1"+struct.pack("<QQQQQ",ident("State"),version,h,generation,len(payload))+payload
    return body+hmac.new(key,body,hashlib.sha256).digest()
nested_old=nested_envelope(1,1,[("root",0,7,1,0,None),("x",left,6,1,0,None),("ok",left,2,1,0,None),("x",right,6,1,0,None),("ok",right,2,1,0,None)],bytes([42,254,1,7,0]))
nested_new=nested_envelope(2,2,[("x",right,8,2,0,None),("ok",right,2,1,0,None),("level",right,7,1,0,7),("x",left,8,2,0,None),("ok",left,2,1,0,None),("level",left,7,1,0,7),("flags",extra,7,1,2,9),("root",0,9,2,0,None)],bytes([7,0,0,7,254,255,1,7,9,9,42,0]))
