/* Offline controls test with lightweight element stubs, no actual display or disk downloads. */
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const assert=require("node:assert/strict");
const root=path.resolve(__dirname,"../editor");
const html=fs.readFileSync(path.join(root,"index.html"),"utf8");
const elements={};
class Item {
  constructor(){this.dataset={};this.children=[]}
  setAttribute(k,v){this[k]=v}
  append(v){this.children.push(v)}
  click(){if(this.onclick)this.onclick({detail:0})}
}
for (const m of html.matchAll(/id="(\w+)"/g))elements[m[1]]=new Item();
let saved=null;
const c=vm.createContext({document:{getElementById:id=>elements[id],createElement:()=>new Item()},
 window:{},URL:{createObjectURL:b=>{saved=b;return "mock"},revokeObjectURL:()=>{}},Blob,setTimeout:()=>{}});
vm.runInContext(fs.readFileSync(path.join(root,"layout.js"),"utf8"),c);
vm.runInContext(html.split("<script>")[1].split("</script>")[0],c);
const e=elements;
(async()=>{
 assert.equal(e.grid.children.length,384);assert.equal(e.msg.className,"good");
 e.seats.onchange({target:{value:"4"}});assert.equal(e.msg.className,"");
 e.reset.click();assert.equal(e.msg.className,"good");
 e.tools.children[3].click();e.grid.children[50].click();
 assert.match(e.msg.textContent,/exactly 4/);
 e.undo.click();assert.equal(e.msg.className,"good");
 e.save.click();assert.equal(JSON.parse(await saved.text()).seats,4);
 e.seats.onchange({target:{value:"8"}});
 await e.file.onchange({target:{files:[saved]}});assert.equal(e.seats.value,4);
 await e.file.onchange({target:{files:[new Blob(["{}"])]}});assert.match(e.msg.textContent,/unchanged/);
 assert.equal(e.seats.value,4);
 console.log("Editor controls passed with stubbed elements");
})().catch(err=>{console.error(err);process.exitCode=1});
