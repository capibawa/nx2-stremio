# first-server.py CERT KEY FILE [short|wrong|gone|stall]: stands in for Stremio's download server (dl.strem.io) on port 443, for first-start.sh
import http.server,ssl,sys,time,os
cert,key,path=sys.argv[1:4]; how=sys.argv[4] if len(sys.argv)>4 else ''; size=os.path.getsize(path)
class H(http.server.BaseHTTPRequestHandler):
    protocol_version='HTTP/1.1'
    def do_GET(self):
        print(self.headers['Host'],self.path,how,flush=True)
        if how=='gone': self.send_response(404); self.send_header('Content-Length','0'); self.end_headers(); return
        self.send_response(200); self.send_header('Content-Length',str(size)); self.end_headers(); left=size
        with open(path,'rb') as f:
            while left:
                b=f.read(1<<16); left-=len(b)
                if how=='short' and left<size//2: self.close_connection=True; return
                if how=='stall' and left<size//2: time.sleep(99); return
                if how=='wrong' and left<1<<16: b=b[:-1]+b'x'
                self.wfile.write(b)
        print('sent',flush=True)
s=http.server.ThreadingHTTPServer(('127.0.0.1',443),H); c=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(cert,key); s.socket=c.wrap_socket(s.socket,server_side=True); s.serve_forever()
