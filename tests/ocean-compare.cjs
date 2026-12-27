// Independent shader arithmetic check from numeric parameters. No shader text or mod execution.
const fs=require('node:fs'), assert=require('node:assert/strict');
const c=JSON.parse(fs.readFileSync(process.argv[2],'utf8'));
const [columns,...lines]=fs.readFileSync(process.argv[3],'utf8').trim().split(/\r?\n/);
const keys=columns.split(',');
const f=Math.fround, add=(a,b)=>f(a+b), mul=(a,b)=>f(a*b), div=(a,b)=>f(a/b);
const clamp=(x,a,b)=>Math.min(Math.max(x,a),b);
const norm=(x,y,z)=>{const n=Math.hypot(x,y,z);return [x/n,y/n,z/n]};
const smooth=(a,b,x)=>{const t=clamp((x-a)/(b-a),0,1);return t*t*(3-2*t)};
for (const k in c) c[k]=f(c[k]);
function reference(p) {
  const freq=[c.FREQUENCY], speed=[c.SPEED], powers=[1];
  const vertexBands=c.ITERATIONS_OFFSET;
  const end=vertexBands+Math.trunc(mul(35,p.detail));
  const level=mul(mul(13,p.multiplier),p.height);
  const phaseScale=a=>mul(mul(f(a),c.XZ_SCALE),p.scale);
  const uv=[phaseScale(p.x-p.anchor_x),phaseScale(p.z-p.anchor_z)], slope=[0,0];
  const local=Math.max(0,p.weight);
  const clip=f(clamp(2*local,0.1,1));
  let displacement=0,sum=0,amount=0;
  const ripple=p.weight<0 ? 0 : mul(mul(p.ripple,c.RIPPLE_VERTEX_DISPLACEMENT),p.fade);
  function height() {
    return add(mul(add(mul(mul(div(amount,sum),level),local),-mul(mul(level,local),0.5)),p.fade),ripple)
  }
  for(let i=0;i<end;i++) {
    const angle=i*c.ITER_INC;
    const dir=[f(Math.sin(angle)),f(Math.cos(angle))];
    const spatial=add(mul(dir[0],uv[0]),mul(dir[1],uv[1]));
    const arg=add(mul(spatial,freq[i]),mul(mul(f(p.time),c.TIME_MULTIPLICATOR),speed[i]));
    const wave=f(Math.exp(add(f(Math.sin(arg)),-1)));
    sum=add(sum,powers[i]);
    amount=add(amount,mul(wave,powers[i]));
    if(i+1===vertexBands) displacement=height();
    for(let j=0;j<2;j++) {
      const push=mul(mul(mul(wave,f(Math.cos(arg))),powers[i]),dir[j]);
      slope[j]=add(slope[j],div(push,f(powers[i]**c.W_DETAIL)));
      uv[j]=add(uv[j],-mul(mul(push,c.DRAG_MULT),clip));
    }
    freq.push(mul(freq[i],c.FREQUENCY_MULT));
    speed.push(mul(speed[i],c.SPEED_MULT));
    powers.push(mul(powers[i],c.WEIGHT));
  }
  const factor=level/13*Math.max(0.1,p.weight);
  const [sx,sz]=slope.map(n=>-n*factor/Math.pow(sum,1-c.W_DETAIL));
  let [nx,ny,nz]=norm(sx,c.NORMAL_STRENGTH,sz);
  if(p.weight>=0) {
    const total=[p.ripple,p.left,p.right,p.top,p.bottom].reduce((s,v)=>s+Math.abs(v),0);
    const b=smooth(0.006,0.10,total)*c.RIPPLE_NORMAL_MAX_BLEND*c.RIPPLE_NORMAL_STRENGTH/(2*p.step);
    [nx,ny,nz]=norm(nx/Math.max(ny,0.001)+(p.left-p.right)*b,1,nz/Math.max(ny,0.001)+(p.top-p.bottom)*b);
  }
  const n=norm(nx*p.fade,1-p.fade+ny*p.fade,nz*p.fade);
  return {v:displacement,h:height(),n};
}
let mv=0,mh=0,mn=0,sumSq=0;
const groups=new Map();
for(const line of lines) {
  const parts=line.split(',');
  assert.equal(parts.length,keys.length);
  const p=Object.fromEntries(keys.map((key,i)=>[key,i===0?parts[i]:['time','x','z'].includes(key)?Number(parts[i]):f(Number(parts[i]))]));
  const r=reference(p);
  assert.equal(p.dx,0);assert.equal(p.dz,0);
  mv=Math.max(mv,Math.abs(p.dy-r.v));
  mh=Math.max(mh,Math.abs(p.pixel_height-r.h));
  const err=Math.hypot(p.nx-r.n[0],p.ny-r.n[1],p.nz-r.n[2]);
  mn=Math.max(mn,err);sumSq+=err*err;
  if(p.detail===1 && p.time>10) {
    if(!groups.has(p.case))groups.set(p.case,{time:p.time,lo:Infinity,hi:-Infinity,peakX:0,peakZ:0});
    const g=groups.get(p.case);
    g.lo=Math.min(g.lo,p.dy);
    if(p.dy>g.hi) {g.hi=p.dy;g.peakX=p.x;g.peakZ=p.z}
  }
}
const rms=Math.sqrt(sumSq/lines.length);
console.log(JSON.stringify({rows:lines.length,maxVertex:mv,maxPixel:mh,maxNormal:mn,rmsNormal:rms,at12s:Object.fromEntries(groups)},null,2));
assert.equal(lines.length,10548);
assert.ok(mv<0.00005 && mh<0.00005 && mn<0.01 && rms<0.001);
