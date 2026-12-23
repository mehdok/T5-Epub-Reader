// Exercise the real embedded page and C decoder over a loopback-only server.
const {chromium}=require('playwright-core');
const fs=require('node:fs'), http=require('node:http'), path=require('node:path');
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'../components/web_ui/www');
const assets={'/':'index.html','/prepare.js':'prepare.js','/pdf.mjs':'pdfjs/pdf.min.mjs.gz',
  '/pdf.worker.mjs':'pdfjs/pdf.worker.min.mjs.gz'};
let uploaded=false, failure;
const server=http.createServer(async(req,res)=>{
  try{
    if(req.url==='/books')return res.end('');
    if(req.url==='/upload'){
      const chunks=[];
      for await(const part of req)chunks.push(part);
      const data=Buffer.concat(chunks);
      assert.equal(req.headers['x-reader'],'1');
      assert.match(decodeURIComponent(req.headers['x-book']),/\.epb$/);
      const file=process.env.PDF_TEST+'.epb';
      fs.writeFileSync(file,data);
      const result=spawnSync(process.env.PDF_TEST,[file],{encoding:'utf8'});
      fs.unlinkSync(file);
      assert.equal(result.status,0,result.stderr);
      console.log(data.subarray(0,4).toString(),data.length,result.stdout.trim());
      uploaded=true;
      return res.end('Saved');
    }
    if(!Object.hasOwn(assets,req.url)){res.writeHead(404);return res.end();}
    res.setHeader('Content-Type',req.url==='/'?'text/html':'text/javascript');
    if(req.url.endsWith('.mjs'))res.setHeader('Content-Encoding','gzip');
    res.end(fs.readFileSync(path.join(root,assets[req.url])));
  }catch(e){failure=e;res.writeHead(400);res.end('test failed');}
});
(async()=>{
  let browser;
  try{
    await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
    browser=await chromium.launch({executablePath:process.env.CHROME});
    const page=await browser.newPage();
    for(const file of process.argv.slice(2)){
      for(const mode of ['wide','jpeg','packed']){
        uploaded=false;
        await page.goto('http://127.0.0.1:'+server.address().port);
        await page.waitForFunction(()=>ready && !busy);
        await page.locator('summary').click();
        await page.selectOption('#pdfMode',mode);
        await page.setInputFiles('#files',file);
        await page.waitForFunction(()=>!busy,null,{timeout:300000});
        if(failure)throw failure;
        assert.ok(uploaded,await page.textContent('#notice'));
      }
    }
  }finally{server.close();server.closeAllConnections();if(browser)await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
