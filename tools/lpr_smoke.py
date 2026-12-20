"""Send an existing printer-ready file (PCL/PS/etc.), not a PDF, via RAW or LPR."""
import argparse
import pathlib
import socket
import time

def ack(sock, stage):
    data = sock.recv(1)
    if data != b'\x00':
        raise RuntimeError(f'{stage}: ' + (f'NACK {data.hex()}' if data else 'connection closed'))
    print(f'{stage}: ACK')

def transmit(host, port, queue, payload, transport, timeout):
    started = time.monotonic()
    with socket.create_connection((host, port), timeout=timeout) as sock:
        sock.settimeout(timeout)
        if transport == 'lpr':
            sock.sendall(b'\x02' + queue.encode('ascii') + b'\n')
            ack(sock, 'Receive job')
            name = b'dfA001smoke'
            control = b'Hsmoke\nPtest\nJUSB queue test\n' + b'l'+name+b'\nU'+name+b'\nNtest.prn\n'
            sock.sendall(b'\x02'+str(len(control)).encode()+b' cfA001smoke\n')
            ack(sock, 'Control file header')
            sock.sendall(control+b'\0')
            ack(sock, 'Control file')
            sock.sendall(b'\x03'+str(len(payload)).encode()+b' '+name+b'\n')
            ack(sock, 'Data file header')
        for offset in range(0,len(payload),4096):
            sock.sendall(payload[offset:offset+4096])
        print(f'{len(payload):,} bytes sent in {time.monotonic()-started:.2f} s')
        if transport == 'lpr':
            sock.sendall(b'\0')
            ack(sock, 'Data file / USB queue completion')
        sock.shutdown(socket.SHUT_WR)
        while sock.recv(1024):
            pass
    print(f'Connection closed in {time.monotonic()-started:.2f} s. Not physical print confirmation.')

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('host')
    p.add_argument('file',type=pathlib.Path)
    p.add_argument('--transport',choices=('lpr','raw'),default='lpr')
    p.add_argument('--queue',default='lp')
    p.add_argument('--timeout',type=float,default=120)
    a=p.parse_args()
    if not a.queue or any(not 33<=ord(c)<=126 for c in a.queue):
        p.error('queue must be printable ASCII without spaces')
    payload=a.file.read_bytes()
    if not payload or len(payload)>200*1024*1024 or payload.startswith(b'%PDF-'):
        p.error('use a non-empty printer-ready file, at most 200 MiB (not PDF)')
    transmit(a.host,515 if a.transport=='lpr' else 9100,a.queue,payload,a.transport,a.timeout)

if __name__=='__main__':
    main()
