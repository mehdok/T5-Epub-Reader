// Exercise the embedded page without a browser or an SD card.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const html = fs.readFileSync('components/web_ui/www/index.html', 'utf8');
class Element {
  constructor() {
    this.children = [];
    this.value = '';
    this.classList = {toggle(){},add(){},remove(){}};
  }
  append(...children) {this.children.push(...children)}
  replaceChildren() {this.children = []}
}
const elements = {};
const card = new Map([['One.epub', 876], ['Two & three.epub', 65536]]);
const document = {
  getElementById(id) {return elements[id] ||= new Element()},
  createElement() {return new Element()},
  querySelectorAll() {return Object.values(elements)}
};
let mounted = false;
async function fetch(url, {headers, method}) {
  assert.equal(headers['X-Reader'], '1');
  const name = decodeURIComponent(headers['X-Book']);
  if (url === '/books') {
    if (!mounted) return {ok:false,text:()=> 'microSD unavailable'};
    return {ok:true, text:()=>[...card].map(([n,s])=>s+'\t'+n+'\n').join('')};
  }
  assert.equal(method, 'POST');
  assert(card.has(name));
  if (url === '/rename') card.set(decodeURIComponent(headers['X-New-Name']), card.get(name));
  else assert.equal(url, '/delete');
  card.delete(name);
  return {ok:true};
}
class XMLHttpRequest {
  constructor() {this.upload = {};this.headers = {}}
  open(method,url) {assert.equal(url,'/upload');assert.equal(method,'POST')}
  setRequestHeader(k,v) {this.headers[k] = v}
  send(file) {
    assert.equal(decodeURIComponent(this.headers['X-Book']),file.name);
    card.set(file.name,file.size);
    this.status=200;
    this.onload();
  }
}
let approved = false;
const ctx = vm.createContext({document,fetch,XMLHttpRequest,confirm:()=>approved,prompt:()=> 'Renamed'});
const run = code=>vm.runInContext(code,ctx);
(async()=>{
  await run(html.split('<script>')[1].split('</script>')[0]);
  assert.match(elements.notice.textContent,/microSD unavailable/);
  assert.equal(elements.choose.disabled,true);
  assert.equal(elements.refresh.disabled,false);
  mounted=true;
  await elements.refresh.onclick();
  assert.equal(elements.choose.disabled,false);
  assert.equal(elements.list.children.length,2);
  elements.search.value='three';
  elements.search.oninput();
  assert.equal(elements.list.children.length,1);
  await run("manage('Rename','Two & three.epub')");
  assert(card.has('Renamed.epub'));
  await run("manage('Delete','One.epub')");
  assert(card.has('One.epub'));
  approved=true;
  await run("manage('Delete','One.epub')");
  assert(!card.has('One.epub'));
  run("upload([{name:'Café.epub',size:1024},{name:'Café.epub',size:23},{name:'No.pdf',size:10}])");
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(card.get('Café.epub'),1024);
  assert(!card.has('No.pdf'));
  assert.match(elements.notice.textContent,/1 uploaded/);
  assert.match(elements.notice.textContent,/Already in the library/);
  run("upload([{name:'Manual.epb',size:42000000}])");
  await new Promise(resolve=>setImmediate(resolve));
  assert(card.has('Manual.epb'));
  await run("manage('Rename','Manual.epb')");
  assert(card.has('Renamed.epb'));
  await run("manage('Delete','Renamed.epb')");
  assert(!card.has('Renamed.epb'));
  while(card.size<64) card.set('Book '+card.size+'.epub',1024);
  await elements.refresh.onclick();
  run("upload([{name:'Beyond.epub',size:1024}])");
  await new Promise(resolve=>setImmediate(resolve));
  assert(card.has('Beyond.epub'));
  assert.match(elements.count.textContent,/65 books/);
  console.log('Library page actions passed');
})().catch(err=>{console.error(err);process.exitCode=1});
