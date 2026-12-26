# symat.py LIB OFFSET...: the exported function an address is in
import sys,subprocess
S=[]
for l in subprocess.run(['readelf','-sW','--dyn-syms',sys.argv[1]],capture_output=True,text=True).stdout.splitlines():
    f=l.split()
    if len(f)>=8 and f[3]=='FUNC' and int(f[1],16): S.append((int(f[1],16),int(f[2],0),f[7]))
S=sorted(set(S))
for a in sys.argv[2:]:
    a=int(a,16); b=[s for s in S if s[0]<=a]; s=b[-1]; n=subprocess.run(['c++filt',s[2]],capture_output=True,text=True).stdout.strip()
    print(hex(a),n[:200],'+',hex(a-s[0]),'' if a<s[0]+s[1] else '(after its end)')
