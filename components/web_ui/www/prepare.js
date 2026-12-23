const width=540, height=960;
function word(value) {
  const b=new Uint8Array(4);
  new DataView(b.buffer).setUint32(0,value,true);
  return b;
}

function pack(rgba) {
  const output=new Uint8Array(width*height/2);
  for(let y=0;y<height;y+=2){
    for(let x=0;x<width;x++){
      const i=4*(y*width+x);
      output[x*(height/2)+(height-2-y)/2]=(rgba[i]&240)|(rgba[i+4*width]>>4);
    }
  }
  return output;
}

async function prepare(file,mode,progress,crop) {
  const pdfjs=await import('/pdf.mjs');
  pdfjs.GlobalWorkerOptions.workerSrc='/pdf.worker.mjs';
  const task=pdfjs.getDocument({data:await file.arrayBuffer(),isEvalSupported:false,
    stopAtErrors:true,useSystemFonts:true});
  const unlocked=new Promise((_,reject)=>{
    task.onPassword=()=>reject(Error('Choose a PDF without a password.'));
  });
  const canvas=document.createElement('canvas');
  canvas.width=width; canvas.height=height;
  const ctx=canvas.getContext('2d',{alpha:false,willReadFrequently:true});
  try {
    const pdf=await Promise.race([task.promise,unlocked]);
    const count=pdf.numPages;
    if(!count||count>8192)throw Error('Choose a document with 1–8192 pages.');
    const lengths=[],payload=[];
    let bytes=8+4*count;
    if(mode==='packed' && bytes+count*259200>128*1024*1024)
      throw Error('Packed book exceeds 128 MiB. Choose JPEG instead.');
    for(let number=1;number<=count;number++){
      progress('Preparing page '+number+' of '+count);
      const page=await pdf.getPage(number);
      const box=page.getViewport({scale:1});
      if(mode==='wide'){
        const data=await widePage(page,box,canvas,ctx,crop);
        bytes+=data.size;
        if(bytes>128*1024*1024)throw Error('Prepared book exceeds 128 MiB.');
        lengths.push(word(data.size));
        payload.push(data);
        page.cleanup();
        continue;
      }
      const viewport=page.getViewport({scale:Math.min(width/box.width,height/box.height)});
      ctx.fillStyle='white';ctx.fillRect(0,0,width,height);
      await page.render({canvasContext:ctx,viewport,background:'white',
        transform:[1,0,0,1,(width-viewport.width)/2,(height-viewport.height)/2]}).promise;
      const image=ctx.getImageData(0,0,width,height), d=image.data;
      for(let i=0;i<d.length;i+=4){
        d[i]=d[i+1]=d[i+2]=(77*d[i]+150*d[i+1]+29*d[i+2]+128)>>8;
      }
      ctx.putImageData(image,0,0);
      {
        const data=mode==='packed'?pack(d):await new Promise(resolve=>canvas.toBlob(resolve,'image/jpeg',0.85));
        if(!data || (mode==='jpeg' && (data.type!=='image/jpeg'||data.size>1048576)))
          throw Error('Browser could not encode JPEG.');
        const length=data.size??data.length;
        bytes+=length;
        if(bytes>128*1024*1024)throw Error('Prepared book exceeds 128 MiB.');
        lengths.push(word(length));
        payload.push(data);
      }
      page.cleanup();
    }
    const magic=mode==='wide'?'JPG3':mode==='jpeg'?'JPG2':'EPD2';
    return new Blob([magic,word(count),...lengths,...payload],{type:'application/octet-stream'});
  } finally {
    await task.destroy();
    canvas.width=canvas.height=0;
  }
}

// Render at final resolution after measuring margins on a smaller preview.
async function widePage(page,box,canvas,ctx,crop){
  const fit=Math.min(960/box.width,2160/box.height);
  let x=0,y=0,w=box.width,h=box.height;
  if(crop){
    const scale=fit/2;
    canvas.width=Math.ceil(w*scale);canvas.height=Math.ceil(h*scale);
    await page.render({canvasContext:ctx,viewport:page.getViewport({scale}),background:'white'}).promise;
    const {width:W,height:H}=canvas, d=ctx.getImageData(0,0,W,H).data;
    let left=W,right=-1,top=H,bottom=-1;
    for(let j=0;j<H;j++)for(let i=0;i<W;i++){
      const k=(j*W+i)*4;
      if(Math.min(d[k],d[k+1],d[k+2])>=244)continue;
      left=Math.min(i,left);right=Math.max(i,right);
      top=Math.min(j,top);bottom=Math.max(j,bottom);
    }
    // Leave sparse title pages and blank pages alone.
    if(right-left>W/2 && bottom-top>H/3){
      x=Math.max(0,left-7)/scale;y=Math.max(0,top-7)/scale;
      w=Math.min(w,(right+8)/scale)-x;h=Math.min(h,(bottom+8)/scale)-y;
    }
  }
  const scale=Math.min(960/w,2160/h);
  canvas.width=960;canvas.height=Math.max(540,Math.min(2160,Math.ceil(h*scale)));
  await page.render({canvasContext:ctx,viewport:page.getViewport({scale}),background:'white',
    transform:[1,0,0,1,(960-w*scale)/2-x*scale,(canvas.height-h*scale)/2-y*scale]}).promise;
  // Rotate each strip so the existing bounded portrait decoder outputs native rows.
  const strip=document.createElement('canvas');
  strip.width=540;strip.height=960;
  const c=strip.getContext('2d',{alpha:false,willReadFrequently:true});
  const parts=[word(canvas.height)];
  for(let off=0;off<canvas.height;off+=540){
    c.setTransform(0,-1,1,0,0,960);
    c.fillStyle='white';c.fillRect(0,0,960,540);
    c.drawImage(canvas,0,-off);
    const image=c.getImageData(0,0,540,960),d=image.data;
    for(let i=0;i<d.length;i+=4)d[i]=d[i+1]=d[i+2]=(77*d[i]+150*d[i+1]+29*d[i+2]+128)>>8;
    c.putImageData(image,0,0);
    const jpeg=await new Promise(resolve=>strip.toBlob(resolve,'image/jpeg',0.85));
    if(!jpeg||jpeg.type!=='image/jpeg'||jpeg.size>1048576)throw Error('Cannot encode landscape strip.');
    parts.push(word(jpeg.size),jpeg);
  }
  return new Blob(parts);
}
