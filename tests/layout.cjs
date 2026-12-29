const assert=require('node:assert/strict'),api=require('../editor/layout.js');
for(const n of [4,8]){
  const m=api.sample(n);assert.ok(api.check(JSON.parse(JSON.stringify(m))).valid);
  assert.throws(()=>api.check({...m,path:'unexpected'}));
  assert.throws(()=>api.check({...m,seats:5}));
  const bad=api.sample(n);bad.grid[0]='invalid';assert.throws(()=>api.check(bad));
  const cut=api.sample(n);cut.grid[7]='#'.repeat(24);assert.ok(api.check(cut).unreachable>0);
  const empty=api.sample(n);empty.grid=empty.grid.map(s=>s.replaceAll('S','.'));assert.equal(api.check(empty).valid,false);
}
console.log("12 layout checks passed");
