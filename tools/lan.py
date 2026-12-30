"""Two Windows x64 cabinets, one opt-in private TCP connection.

Frames stay inside the emulated network. No raw NIC, packet capture, public
discovery, router changes or external service. Authentication is not encryption.
"""
from contextlib import closing
import ctypes
import hmac
import ipaddress
import mmap
import os
import secrets
import select
import socket
import struct
import threading
import time

PORT=32823
SLOTS=64
STRIDE=1536
MAX_FRAME=1514
NETWORKS=tuple(map(ipaddress.IPv4Network,('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16','127.0.0.0/8')))

def address(text):
    ip=ipaddress.IPv4Address(text)
    if not any(ip in net for net in NETWORKS):
        raise ValueError('Use a private LAN IPv4 address.')
    return str(ip)

def interfaces():
    result=[]
    try:
        for value in socket.gethostbyname_ex(socket.gethostname())[2]:
            try:ip=address(value)
            except ValueError:continue
            if ip not in result and not ip.startswith('127.'):result.append(ip)
    except OSError:pass
    return result+['127.0.0.1']

def check(role,group,ip,code):
    if role not in ('host','join') or group not in ('A','B','C','D'):
        raise ValueError('Choose a server role and a group from A to D.')
    address(ip)
    if len(code)!=20 or not all(c in '0123456789abcdef' for c in code):
        raise ValueError('Copy the 20-character code from the host.')

def read_exact(sock,n):
    data=bytearray()
    while len(data)<n:
        chunk=sock.recv(n-len(data))
        if not chunk:raise ConnectionError('Peer disconnected')
        data.extend(chunk)
    return bytes(data)

def pair(sock,role,group,code):
    # Both sides prove knowledge of a fresh code over fresh challenges.
    sock.settimeout(3)
    our=role.encode()
    other=b'join' if our==b'host' else b'host'
    prefix=b'WAR1'+group.encode()
    challenge=secrets.token_bytes(16)
    sock.sendall(prefix+our+challenge)
    hello=read_exact(sock,25)
    if hello[:9]!=prefix+other:raise ValueError('Check LAN group and role.')
    remote=hello[9:]
    salt=prefix+(challenge+remote if role=='host' else remote+challenge)
    key=hmac.digest(bytes.fromhex(code),salt,'sha256')
    out=hmac.digest(key,our,'sha256')
    incoming=hmac.digest(key,other,'sha256')
    sock.sendall(hmac.digest(out,b'ready','sha256'))
    if not hmac.compare_digest(read_exact(sock,32),hmac.digest(incoming,b'ready','sha256')):
        raise ValueError('Check the LAN code.')
    return out,incoming

class Ring:
    """Aligned length is published last. The native side uses InterlockedExchange."""
    def __init__(self,memory,base):
        self.mem=memory
        self.base=base
        self.index=0

    def offset(self):
        return (self.base+self.index%SLOTS)*STRIDE

    def pop(self):
        offset=self.offset()
        flag=ctypes.c_uint32.from_buffer(self.mem,offset)
        n=flag.value
        if not n:return None
        if not 14<=n<=MAX_FRAME:raise ValueError('Invalid LAN frame size')
        data=self.mem[offset+4:offset+4+n]
        flag.value=0
        self.index+=1
        return data

    def push(self,data):
        if not 14<=len(data)<=MAX_FRAME:raise ValueError('Invalid LAN frame size')
        offset=self.offset()
        flag=ctypes.c_uint32.from_buffer(self.mem,offset)
        if flag.value:return False
        self.mem[offset+4:offset+4+len(data)]=data
        flag.value=len(data)
        self.index+=1
        return True

class Link:
    def __init__(self,role,group,ip,code,notify,port=PORT):
        check(role,group,ip,code)
        self.role,self.group,self.ip,self.code=role,group,ip,code
        self.notify,self.port=notify,port
        self.stop=threading.Event()
        self.connected=threading.Event()
        self.stats=dict(group=group,role=role,connections=0,sent=0,received=0,dropped=0)
        self.peer=None
        self.listener=None
        self.thread=None
        self.name='Local\\WAR-LAN-'+secrets.token_hex(16)
        self.memory=mmap.mmap(-1,2*SLOTS*STRIDE,**({'tagname':self.name} if os.name=='nt' else {}))
        self.tx=Ring(self.memory,0)
        self.rx=Ring(self.memory,SLOTS)

    def __enter__(self):
        try:
            if self.role=='host':
                self.listener=socket.socket(socket.AF_INET,socket.SOCK_STREAM)
                if hasattr(socket,'SO_EXCLUSIVEADDRUSE'):
                    self.listener.setsockopt(socket.SOL_SOCKET,socket.SO_EXCLUSIVEADDRUSE,1)
                self.listener.bind((self.ip,self.port))
                self.port=self.listener.getsockname()[1]
                self.listener.listen(1)
                self.listener.settimeout(.2)
                self.notify('Hosting on '+self.ip+'  /  Group '+self.group+'  /  Waiting for a second PC')
            else:
                self.notify('Joining '+self.ip+'  /  Group '+self.group)
            self.thread=threading.Thread(target=self.run,daemon=True)
            self.thread.start()
            return self
        except BaseException:
            if self.listener:self.listener.close()
            self.memory.close()
            raise

    def __exit__(self,*exc):
        self.stop.set()
        if self.listener:self.listener.close()
        peer=self.peer
        if peer is not None:
            try:peer.shutdown(socket.SHUT_RDWR)
            except OSError:pass
        self.thread.join()
        self.memory.close()

    def connect(self):
        if self.listener:
            while not self.stop.is_set():
                try:return self.listener.accept()[0]
                except socket.timeout:continue
            raise ConnectionError()
        return socket.create_connection((self.ip,self.port),timeout=2)

    def drain(self):
        # Never replay discovery traffic queued before a new link.
        for _ in range(SLOTS):
            if self.tx.pop() is None:break

    def run(self):
        last=''
        while not self.stop.is_set():
            try:
                with closing(self.connect()) as sock:
                    self.peer=sock
                    if self.stop.is_set():break
                    address(sock.getpeername()[0])
                    sock.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
                    keys=pair(sock,self.role,self.group,self.code)
                    self.drain()
                    self.stats['connections']+=1
                    self.connected.set()
                    last=''
                    self.notify('Connected  /  Group '+self.group+'  /  Check the cabinet Network Test')
                    self.exchange(sock,*keys)
            except (OSError,ValueError) as exc:
                if self.stop.is_set():break
                note=str(exc) if isinstance(exc,ValueError) else 'Link unavailable. Check the host IP and private network access.'
                if note!=last:self.notify(note+' Retrying...')
                last=note
            finally:
                self.peer=None
                self.connected.clear()
            self.stop.wait(.8)

    def exchange(self,sock,out,incoming):
        sent=received=0
        last_write=last_read=time.monotonic()
        while not self.stop.is_set():
            now=time.monotonic()
            frame=self.tx.pop()
            if frame or now-last_write>=1:
                payload=frame or b''
                header=struct.pack('!QH',sent,len(payload))
                sock.sendall(header+payload+hmac.digest(out,header+payload,'sha256'))
                if frame:self.stats['sent']+=1
                sent+=1
                last_write=now
            if select.select([sock],[],[],0 if frame else .002)[0]:
                header=read_exact(sock,10)
                seq,n=struct.unpack('!QH',header)
                if seq!=received or (n and not 14<=n<=MAX_FRAME):raise ValueError('Invalid LAN frame')
                data=read_exact(sock,n)
                if not hmac.compare_digest(read_exact(sock,32),hmac.digest(incoming,header+data,'sha256')):
                    raise ValueError('Invalid LAN message')
                if data:self.stats['received' if self.rx.push(data) else 'dropped']+=1
                received+=1
                last_read=time.monotonic()
            elif now-last_read>6:
                raise ConnectionError('Peer timed out')
