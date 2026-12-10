import socket,struct
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);s.bind(("10.99.0.1",53))
while True:
    q,a=s.recvfrom(512)
    i=12;labels=[]
    while q[i]:labels.append(q[i+1:i+1+q[i]].decode());i+=1+q[i]
    name=".".join(labels);qend=i+5
    if name=="pont-b.lan":
        r=q[:2]+b"\x81\x80"+q[4:6]+b"\x00\x02\x00\x00\x00\x00"+q[12:qend]
        r+=b"\xc0\x0c\x00\x05\x00\x01\x00\x00\x00\x3c\x00\x02\xc0\x0c"   # junk CNAME-like record first
        r+=b"\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x3c\x00\x04"+bytes([10,99,0,3])
    else:
        r=q[:2]+b"\x81\x83"+q[4:6]+b"\x00\x00\x00\x00\x00\x00"+q[12:qend]
    s.sendto(r,a)
