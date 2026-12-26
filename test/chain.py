# Sandbox only: a certificate for the pretend video server, sent the way many real servers do: with the newer
# root signed by an older one that is trusted no more. Only the newer root is trusted (root.pem).  chain.py
import datetime,ipaddress
from cryptography import x509
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives import hashes,serialization as S
D='out/test/server/'; t=datetime.datetime.now()-datetime.timedelta(1); e=t+datetime.timedelta(365)
N=lambda s:x509.Name([x509.NameAttribute(x509.NameOID.ORGANIZATION_NAME,'Test'),x509.NameAttribute(x509.NameOID.COMMON_NAME,s)])
old,root,mid,leaf=(ec.generate_private_key(ec.SECP384R1() if i<2 else ec.SECP256R1()) for i in range(4))
def cert(s,k,i,ik,ca=True,san=None):
    b=x509.CertificateBuilder().subject_name(N(s)).issuer_name(N(i)).public_key(k.public_key()).serial_number(x509.random_serial_number()).not_valid_before(t).not_valid_after(e).add_extension(x509.BasicConstraints(ca,None),True)
    b=b.add_extension(x509.SubjectKeyIdentifier.from_public_key(k.public_key()),False).add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(ik.public_key()),False)
    if san: b=b.add_extension(x509.SubjectAlternativeName([x509.DNSName(san),x509.IPAddress(ipaddress.ip_address('10.0.2.2'))]),False)
    return b.sign(ik,hashes.SHA384()).public_bytes(S.Encoding.PEM)
open(D+'root.pem','wb').write(cert('New Root',root,'New Root',root))
open(D+'chain.pem','wb').write(cert('video.test',leaf,'Middle',mid,False,'video.test')+cert('Middle',mid,'New Root',root)+cert('New Root',root,'Old Root',old))
open(D+'chain.key','wb').write(leaf.private_bytes(S.Encoding.PEM,S.PrivateFormat.PKCS8,S.NoEncryption()))
