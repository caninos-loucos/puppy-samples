'use strict';
const assert=require('node:assert/strict'), fs=require('node:fs'), vm=require('node:vm');
const {TP,packet,u32}=require('../tools/throughput_peer.js');
const elements={connect:{},disconnect:{},output:{textContent:''}};
let notify,clock=0;
const writes=[];
const rx={writeValueWithResponse:async p=>{writes.push(p.slice());}};
const tx={addEventListener:(name,cb)=>{notify=cb;}, startNotifications:async()=>{}};
const device={name:'PoodleToy',addEventListener:()=>{},gatt:{connected:true,
 connect:async()=>({getPrimaryService:async()=>({getCharacteristic:async id=>id.startsWith('7b3e0002')?rx:tx})}),disconnect:()=>{}}};
const sandbox={Uint8Array,DataView,Date,Math,Error,Promise,console,
 isSecureContext:true,navigator:{bluetooth:{requestDevice:async()=>device}},performance:{now:()=>++clock},
 document:{getElementById:id=>elements[id],addEventListener:()=>{}}};
vm.createContext(sandbox);
vm.runInContext(fs.readFileSync(require.resolve('../tools/throughput_peer.js'),'utf8'),sandbox);
const receive=p=>notify({target:{value:new DataView(p.buffer,p.byteOffset,p.byteLength)}});
async function until(test) {
 for(let i=0;i<200;i++){if(test())return; await new Promise(resolve=>setImmediate(resolve));}
 throw Error('peer test timed out');
}
(async()=>{
 await elements.connect.onclick();
 receive(packet(20,TP.START,42,1,1000,20));
 await until(()=>writes.length===1);
 for(let seq=0;seq<10;seq++) receive(packet(20,TP.DATA,42,seq));
 receive(packet(20,TP.END,42,10,1000,20));
 await until(()=>writes.length===3 && elements.output.textContent.includes('PASS recebido=10/10'));
 assert.equal(writes[1][3],TP.REPORT);assert.equal(u32(writes[1],8),10);assert.equal(u32(writes[1],16),10);
 receive(packet(20,TP.START,43,2,1000,20));
 await until(()=>writes.length===4);
 receive(packet(20,TP.GO,43,0,1000,20));
 await until(()=>writes.at(-1)[3]===TP.END);
 const end=writes.at(-1), count=u32(end,8);
 const data=writes.filter(p=>p[3]===TP.DATA);
 assert(count>0);assert.equal(count,data.length);
 data.forEach((p,i)=>assert.equal(u32(p,8),i));
 receive(packet(20,TP.REPORT,43,count,1000,count));
 receive(packet(20,TP.ERRORS,43,0,0,0));
 await until(()=>elements.output.textContent.includes(`PASS Puppy confirmou=${count}/${count}`));
 receive(packet(20,TP.START,44,1,1000,20));
 await until(()=>writes.at(-1)[3]===TP.READY && u32(writes.at(-1),4)===44);
 receive(packet(20,TP.END,44,1,1000,20));
 await until(()=>elements.output.textContent.includes('FAIL recebido=0/1'));
 console.log('PASS: mocked browser/GATT handshake, notifications, Write Requests, both reports, remote loss rejection');
})().catch(e=>{console.error(e);process.exitCode=1;});
