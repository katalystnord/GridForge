"""A pipe of water started from rest by a constant pressure drop, by OpenFOAM, against
Szymanski's series (1932): what docs/flow-over-time.md was planned from (2026-12-24).
python3 pipe-from-rest.py CASE FLOWRATE: the case folder of a steady solve of examples/pipe-flow
(steps/solve/runs/1/work/case) and its flow rate in mm3/s. Writes t-* beside it. Needs scipy."""
import os, re, shutil, subprocess, sys, numpy as np
from scipy.special import jn_zeros
C=sys.argv[1]; nu=1.005e-6; R=5e-3; U=1e-2
pts=np.array([list(map(float,m.split())) for m in re.findall(r"^\(([-0-9.e+ ]+)\)$",open(C+"/constant/polyMesh/points").read(),re.M)])
L=np.ptp(pts[:,2]); print("length",L,"radius",abs(pts[:,0]).max())
drop=8*nu*U*L/R**2; lam=jn_zeros(0,200)
mean=lambda t: U*(1-32*np.sum(np.exp(-lam**2*nu*t/R**2)/lam**4))
rd=lambda p: open(p).read()
for name,ddt,dt,outer in (("backward0.05","backward",.05,1),("backward0.025","backward",.025,1),("euler0.05","Euler",.05,1)):
    D="t-"+name; shutil.rmtree(D,ignore_errors=True); os.makedirs(D); shutil.copytree(C+"/constant",D+"/constant"); shutil.copytree(C+"/0",D+"/0"); shutil.copytree(C+"/system",D+"/system")
    u=re.sub(r"type\s+flowRateInletVelocity;\s*meanVelocity[^;]*;","type pressureInletOutletVelocity;",rd(D+"/0/U")); open(D+"/0/U","w").write(u)
    p=re.sub(r"Face3\s*\{[^}]*\}","Face3 { type fixedValue; value uniform %.12g; }"%drop,rd(D+"/0/p")); open(D+"/0/p","w").write(p)
    c=rd(D+"/system/controlDict"); c=re.sub(r"endTime         \d+","endTime         10",c); c=re.sub(r"deltaT          1;","deltaT          %g;"%dt,c); c=re.sub(r"writeControl    timeStep;\nwriteInterval   \d+;\npurge","writeControl    runTime;\nwriteInterval   5;\npurge",c); open(D+"/system/controlDict","w").write(c)
    s=rd(D+"/system/fvSchemes").replace("steadyState",ddt).replace("bounded Gauss","Gauss"); open(D+"/system/fvSchemes","w").write(s)
    f=rd(D+"/system/fvSolution"); i=f.index("SIMPLE\n"); f=f[:i]+"PIMPLE\n{\n nOuterCorrectors %d; nCorrectors 2; nNonOrthogonalCorrectors 1;\n}\n"%outer
    f=re.sub(r"\n    p\n",'\n    "p.*"\n',f); f=re.sub(r"\n    U\n",'\n    "U.*"\n',f); f=f.replace("relTol          0.05","relTol 0.01"); open(D+"/system/fvSolution","w").write(f)
    import time; t0=time.time(); log=subprocess.run(["bash","-c","source /opt/openfoam14/etc/bashrc; foamRun -case "+D],capture_output=True,text=True); 
    if log.returncode: print(name,"FAILED",log.stdout[-600:]); continue
    q=np.array([list(map(float,l.split())) for l in rd(D+"/postProcessing/outletFlowRate/0/surfaceFieldValue.dat").splitlines() if l[0]!="#"])
    A=float(sys.argv[2])*1e-9/1e-2; say=[]
    for t in (0.4,0.8,2,4,10):
        g=q[np.argmin(abs(q[:,0]-t)),1]/A; say.append("%gs %.4f/%.4f %+.2f%%"%(t,g*1e3,mean(t)*1e3,100*(g/mean(t)-1)))
    co=re.findall(r"Courant Number mean: \S+ max: (\S+)",log.stdout); print("%-14s %5.1f s Co %s |"%(name,time.time()-t0,co[-1] if co else "?")," | ".join(say),flush=True)
