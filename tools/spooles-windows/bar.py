# A bar of N bricks in a row, pulled: cheap to solve, yet its matrix falls
# into more than 46,341 pieces, where SPOOLES's whole numbers run over.
import sys
n=int(sys.argv[1]); w=open(sys.argv[2],'w').write
w('*NODE,NSET=ALL\n')
for i in range(n+1):
    for j,(y,z) in enumerate(((0,0),(1,0),(1,1),(0,1))): w(f'{4*i+j+1},{i},{y},{z}\n')
w('*ELEMENT,TYPE=C3D8,ELSET=E\n')
for i in range(n):
    a=4*i+1; w(','.join(map(str,[i+1,a,a+1,a+2,a+3,a+4,a+5,a+6,a+7]))+'\n')
e=4*n
w(f'''*MATERIAL,NAME=M
*ELASTIC
200000,0
*SOLID SECTION,ELSET=E,MATERIAL=M
*BOUNDARY
1,1,3
2,1,1
2,3,3
3,1,1
4,1,1
*NSET,NSET=TIP
{e+1},{e+2},{e+3},{e+4}
*STEP
*STATIC,SOLVER=SPOOLES
*CLOAD
TIP,1,0.5
*NODE PRINT,NSET=TIP
U
*END STEP
''')
