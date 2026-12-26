# Sandbox only: a test certificate authority with the name of one built into Stremio's core, and a copy of the
# core that trusts it in that one's place.  testca.py core.so out.so
import sys,datetime
from cryptography import x509
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives import hashes,serialization as S
so=bytearray(open(sys.argv[1],'rb').read()); D='out/test/server/'
raw=lambda k:k.public_bytes(S.Encoding.X962,S.PublicFormat.UncompressedPoint)
for c in x509.load_pem_x509_certificates(open('/etc/ssl/certs/ca-certificates.crt','rb').read()):
    k=c.public_key()
    if isinstance(k,ec.EllipticCurvePublicKey) and k.curve.name=='secp384r1' and 'GTS' not in c.subject.rfc4514_string() and so.count(raw(k))==2: break
else: sys.exit('none')
print('in place of',c.subject.rfc4514_string())
ca=ec.generate_private_key(ec.SECP384R1()); leaf=ec.generate_private_key(ec.SECP256R1()); t=datetime.datetime.now()-datetime.timedelta(1); e=t+datetime.timedelta(365)
b=lambda s,i,p:x509.CertificateBuilder().subject_name(s).issuer_name(i).public_key(p).serial_number(x509.random_serial_number()).not_valid_before(t).not_valid_after(e)
cac=b(c.subject,c.subject,ca.public_key()).add_extension(x509.BasicConstraints(True,None),True).sign(ca,hashes.SHA384())
n=x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME,'api.strem.io')])
lc=b(n,c.subject,leaf.public_key()).add_extension(x509.SubjectAlternativeName([x509.DNSName(h) for h in('api.strem.io','link.stremio.com')]),False).add_extension(x509.ExtendedKeyUsage([x509.ExtendedKeyUsageOID.SERVER_AUTH]),False).sign(ca,hashes.SHA384())
open(D+'ca.pem','wb').write(cac.public_bytes(S.Encoding.PEM)); open(D+'s.pem','wb').write(lc.public_bytes(S.Encoding.PEM)); open(D+'s.key','wb').write(leaf.private_bytes(S.Encoding.PEM,S.PrivateFormat.PKCS8,S.NoEncryption()))
so=so.replace(raw(c.public_key()),raw(ca.public_key())); open(sys.argv[2],'wb').write(so)
