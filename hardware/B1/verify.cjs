// Run with node verify.cjs. Only supports this generated B1 file format.
const fs = require('node:fs')
const file = name => fs.readFileSync(__dirname+'/'+name,'utf8')
const board = file('Tester-B1.kicad_pcb')
const rows = file('connections.csv').trim().split(/\r?\n/).slice(1)
const ids = {}, links = new Map(), pads = {}, expected = new Map()
for(const row of rows){
  const [ref,pin,n] = row.split(',')
  expected.set(ref+'.'+pin,n)
}
const layers=['F.Cu','In1.Cu','In2.Cu','B.Cu']
function point(x,y,l){return [Math.round(x*8),Math.round(y*8),l].join(':')}
const owner=new Map()
function root(x){
  if(!links.has(x)) links.set(x,x)
  while(links.get(x)!==x) x=links.get(x)
  return x
}
function join(x,y,n){
  for(const t of [x,y]){
    if(owner.has(t)&&owner.get(t)!==n) throw Error('Grid contact '+t)
    owner.set(t,n)
  }
  links.set(root(x),root(y))
}
function drill(x,y,n){
  for(let i=1;i<4;i++) join(point(x,y,0),point(x,y,i),n)
}
let ref,X,Y,dir,count=0,via=0
for(const line of board.split(/\r?\n/)){
  let m
  if(m=line.match(/^\s*\(net (\d+) "([^"]+)"/)) ids[m[1]]=m[2]
  if(m=line.match(/^\(footprint .*\(at (\S+) (\S+) (\d+)\)/)){
    X=+m[1];Y=+m[2];dir=m[3]=='180'?-1:1
  }
  if(m=line.match(/fp_text reference "(.*?)"/)) ref=m[1]
  if(m=line.match(/\(pad (\S+) (\S+) .*?\(at (\S+) ([^ )]+).*\(net (\d+) "([^"]+)"/)){
    const [,pin,type,u,v,id,n]=m, key=ref+'.'+pin
    if(ids[id]!==n||expected.get(key)!==n)throw Error(key)
    const x=X+dir*u,y=Y+dir*v
    ;(pads[n]??=[]).push(point(x,y,0))
    if(type=='thru_hole')drill(x,y,n)
    count++
  }
  if(m=line.match(/^\(via \(at (\S+) ([^)]+).*\(net (\d+)/)){
    drill(+m[1],+m[2],ids[m[3]]);via++
  }
  if(m=line.match(/^\(segment \(start (\S+) ([^)]+)\) \(end (\S+) ([^)]+).*\(layer ([^)]+).*\(net (\d+)/)){
    const [,a,b,c,d,l,id]=m,x=+a,y=+b,u=c-x,v=d-y,z=layers.indexOf(l)
    const steps=8*Math.max(Math.abs(u),Math.abs(v))
    if(z<0||!steps)throw Error(line)
    for(let i=1;i<=steps;i++) join(point(x,y,z),point(x+u*i/steps,y+v*i/steps,z),ids[id])
  }
}
if(count!==rows.length) throw Error('Pad count mismatch')
for(const [n,ps] of Object.entries(pads)){
  if(ps.length<2||new Set(ps.map(root)).size!==1) throw Error('Open '+n)
}
console.log(count+' assigned pads, '+Object.keys(pads).length+' nets, '+via+' vias. Grid connectivity passed. No native DRC.')
