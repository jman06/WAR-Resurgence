"use strict";
// Pure data. A sketch never contains paths, game code or artwork.
const layout = (() => {
  const W=24,H=16, symbols=".#+S";
  function sample(seats=8) {
    const a=Array.from({length:H},()=>Array(W).fill("."));
    for(let i=0;i<W;i++) a[0][i]=a[H-1][i]="#";
    for(let j=0;j<H;j++) a[j][0]=a[j][W-1]="#";
    for(const x of [5,18]) for(let y of [3,4,5,10,11,12]) a[y][x]="#";
    for(let x=8;x<=15;x++)for(const y of [5,10])a[y][x]="#";
    for(const [x,y] of [[2,2],[21,13],[21,2],[2,13],[9,3],[14,12],[9,12],[14,3]].slice(0,seats))a[y][x]="S";
    for(const [x,y] of [[3,7],[20,8],[11,7],[12,8]])a[y][x]="+";
    return {version:1,seats,grid:a.map(r=>r.join(""))};
  }
  function check(m) {
    if(!m || Object.keys(m).sort().join(",")!=="grid,seats,version" || m.version!==1 ||
      ![4,8].includes(m.seats) || !Array.isArray(m.grid) || m.grid.length!==H ||
      !m.grid.every(r=>typeof r==="string" && r.length===W && [...r].every(c=>symbols.includes(c))))throw Error("Invalid layout. Expected a 24 by 16 version 1 sketch.");
    const cells=m.grid.join(""), spawns=[...cells].filter(c=>c==="S").length;
    let queue=[cells.indexOf("S")].filter(i=>i>=0),seen=new Set(queue);
    for(let i=0;i<queue.length;i++) {
      const p=queue[i];
      for(const j of [p-W,p+W,p%W?p-1:-1,p%W<W-1?p+1:-1]){
        if(j>=0 && j<cells.length && !seen.has(j) && cells[j]!=="#"){seen.add(j);queue.push(j)}
      }
    }
    const unreachable=[...cells].filter((c,i)=>(c==="S"||c==="+") && !seen.has(i)).length;
    return {spawns,unreachable,valid:spawns===m.seats && !unreachable};
  }
  return {W,H,check,sample};
})();
if(typeof module!=="undefined")module.exports=layout;
