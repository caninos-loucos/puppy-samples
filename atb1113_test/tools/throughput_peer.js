'use strict';
// Same application payload as atb_tput_model.h; no changes to the UART protocol.
const TP = {START:1, READY:2, GO:3, DATA:4, END:5, REPORT:6, ERRORS:7};
function u32(p, offset) { return new DataView(p.buffer,p.byteOffset,p.byteLength).getUint32(offset,true); }
function packet(size,kind,run,seq,a=0,b=0) {
  const p=new Uint8Array(size), d=new DataView(p.buffer);
  p.set([80,84,1,kind]); d.setUint32(4,run,true); d.setUint32(8,seq,true);
  for(let i=12;i<size;i++) p[i]=(seq+i)&255;
  if(kind!==TP.DATA) { if(size!==20) throw Error('control size'); d.setUint32(12,a,true); d.setUint32(16,b,true); }
  return p;
}
function matches(p,run) { return p.length>=12 && p[0]===80 && p[1]===84 && p[2]===1 && u32(p,4)===run; }
class Counter {
  constructor(run,size) { Object.assign(this,{run,size,unique:0,duplicates:0,invalid:0,reordered:0,highest:0}); this.seen=new Uint8Array(8192); }
  receive(p) {
    if(!matches(p,this.run) || p[3]!==TP.DATA || p.length!==this.size) { this.invalid++; return; }
    const seq=u32(p,8);
    if(seq>=65535) { this.invalid++; return; }
    for(let i=12;i<p.length;i++) if(p[i]!==((seq+i)&255)) { this.invalid++; return; }
    const mask=1<<(seq%8), index=Math.floor(seq/8);
    if(this.seen[index]&mask) { this.duplicates++; return; }
    this.seen[index]|=mask;
    if(this.unique && seq<this.highest) this.reordered++;
    this.highest=Math.max(seq,this.highest); this.unique++;
  }
  missing(expected) {
    let present=0;
    if(expected>65535) throw Error('sequence range');
    for(let i=0;i<expected;i++) present+=(this.seen[Math.floor(i/8)]>>(i%8))&1;
    return expected-present;
  }
}
if(typeof module!=='undefined') module.exports={TP,packet,matches,u32,Counter};
if(typeof document!=='undefined') {
  const UUID='7b3e0001-6a7b-4a1f-9e1b-5c9a21d01000';
  const RX='7b3e0002-6a7b-4a1f-9e1b-5c9a21d01000', TX='7b3e0003-6a7b-4a1f-9e1b-5c9a21d01000';
  const output=document.getElementById('output');
  let device, rx, run, serial=Promise.resolve();
  const log=text=>{output.textContent+=`${new Date().toISOString()} ${text}\n`;};
  const fail=error=>{if(run) run.failed=true; log(`FAIL: ${error.message||error}`);};
  const write=p=>rx.writeValueWithResponse(p);
  async function handle(p) {
    if(p.length===20 && p[0]===80 && p[1]===84 && p[2]===1 && p[3]===TP.START) {
      if(run && !run.finished && !run.failed) throw Error('previous run still active');
      const id=u32(p,4), direction=u32(p,8), ms=u32(p,12), size=u32(p,16);
      if(!id || ![1,2].includes(direction) || ms<1000 || ms>120000 || size<13 || size>62) throw Error('invalid START');
      run={id,direction,ms,size,start:performance.now(),finished:false,failed:false,counter:new Counter(id,size),report:null,errors:null};
      log(`START ${direction===1?'Puppy -> celular':'celular -> Puppy'} run=${id.toString(16)} size=${size} duration=${ms}ms`);
      await write(packet(20,TP.READY,id,0));
      return;
    }
    if(!run || !matches(p,run.id)) { log('Frame alheio ignorado'); return; }
    if(run.failed) return;
    if(p[3]===TP.DATA && run.direction===1 && !run.finished) { run.counter.receive(p); return; }
    if(p.length!==20) throw Error('invalid control frame');
    if(p[3]===TP.END && run.direction===1 && !run.finished) {
      const expected=u32(p,8), ms=Math.max(1,Math.round(performance.now()-run.start));
      if(expected>65535 || u32(p,16)!==run.size) throw Error('invalid END');
      const c=run.counter;
      if(c.unique && c.highest>=expected) c.invalid++;
      const lost=c.missing(expected);
      await write(packet(20,TP.REPORT,run.id,c.unique,ms,expected));
      await write(packet(20,TP.ERRORS,run.id,c.duplicates,c.invalid,c.reordered));
      run.finished=true;
      log(`${lost||c.invalid||c.duplicates||c.reordered||!c.unique?'FAIL':'PASS'} recebido=${c.unique}/${expected} ausentes=${lost} duplicados=${c.duplicates} invalidos=${c.invalid} fora_ordem=${c.reordered}`);
      log(`Recepcao celular: ${(c.unique*run.size*1000/ms).toFixed(1)} B/s; ${(c.unique*run.size*8/ms).toFixed(3)} kbit/s; janela READY->END=${ms}ms`);
    } else if(p[3]===TP.GO && run.direction===2 && !run.sent) {
      run.sent=true;
      const current=run, started=performance.now(); let count=0;
      while(!current.failed && device.gatt.connected && performance.now()-started<current.ms && count<65535) {
        await write(packet(current.size,TP.DATA,current.id,count)); count++;
      }
      if(current.failed || !device.gatt.connected) throw Error('transmission interrupted');
      const elapsed=Math.max(1,Math.round(performance.now()-started));
      current.count=count;
      await write(packet(20,TP.END,current.id,count,elapsed,current.size));
      log(`Writes ATT aceitos=${count}, tempo=${elapsed}ms; aguardando confirmacao Puppy`);
    } else if((p[3]===TP.REPORT || p[3]===TP.ERRORS) && run.direction===2 && run.sent) {
      const key=p[3]===TP.REPORT?'report':'errors';
      if(run[key]) throw Error('duplicate report');
      run[key]=[u32(p,8),u32(p,12),u32(p,16)];
      if(run.report && run.errors) {
        const [unique,ms,expected]=run.report, [dup,bad,order]=run.errors;
        const ok=unique===run.count && expected===run.count && ms>0 && unique>0 && !dup && !bad && !order;
        run.finished=true;
        log(`${ok?'PASS':'FAIL'} Puppy confirmou=${unique}/${run.count}, duplicados=${dup} invalidos=${bad} fora_ordem=${order}`);
        if(ms) log(`Recepcao Puppy: ${(unique*run.size*1000/ms).toFixed(1)} B/s; ${(unique*run.size*8/ms).toFixed(3)} kbit/s; janela GO->END=${ms}ms`);
      }
    } else throw Error('unexpected test phase');
  }
  document.getElementById('connect').onclick=async()=>{
    try {
      if(!globalThis.isSecureContext || !navigator.bluetooth) throw Error('Requer contexto seguro (HTTPS/localhost) e navegador com Web Bluetooth');
      if(device?.gatt.connected) throw Error('Ja conectado');
      device=await navigator.bluetooth.requestDevice({acceptAllDevices:true,optionalServices:[UUID]});
      device.addEventListener('gattserverdisconnected',()=>{if(run&&!run.finished) run.failed=true; log('DESCONECTADO');});
      const server=await device.gatt.connect(), service=await server.getPrimaryService(UUID);
      rx=await service.getCharacteristic(RX);
      const tx=await service.getCharacteristic(TX);
      if(!rx.writeValueWithResponse) throw Error('Write Request indisponivel neste navegador');
      run=null; serial=Promise.resolve();
      tx.addEventListener('characteristicvaluechanged',event=>{
        const view=event.target.value;
        const p=new Uint8Array(view.buffer,view.byteOffset,view.byteLength).slice();
        serial=serial.then(()=>handle(p)).catch(fail);
      });
      await tx.startNotifications();
      log(`Conectado: ${device.name||'ATB'}. Notify habilitado. Selecione opcao 18 ou 19 no Puppy.`);
    } catch(e) { fail(e); }
  };
  document.getElementById('disconnect').onclick=()=>{if(run) run.failed=true; device?.gatt.disconnect();};
  document.addEventListener('visibilitychange',()=>{
    if(document.hidden && run&&!run.finished) { run.failed=true; log('FAIL: pagina foi para segundo plano; repetir teste em primeiro plano'); }
  });
}
