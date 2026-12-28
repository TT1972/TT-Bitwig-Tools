// Simulated Bitwig: virtual clock, strict markInterested + int checks
const fs=require('fs'),vm=require('vm');
const SRC=fs.readFileSync(require('path').join(__dirname,'../Capture.control.js'),'utf8');
function sim(o={}){
 let T=1e12, q=[], seq=0, rnd=(()=>{let s=o.seed||1;return()=>(s=(s*16807)%2147483647)/2147483647})();
 const at=(t,f)=>{q.push({t,f,i:seq++})};
 const run=(ms)=>{const e=T+ms;for(;;){q.sort((a,b)=>a.t-b.t||a.i-b.i);if(!q.length||q[0].t>e)break;const x=q.shift();T=Math.max(T,x.t);x.f()}T=e};
 const V=(v,name)=>{let m=false,obs=[];return{markInterested(){m=true},get(){if(!m&&!obs.length)throw Error('not interested '+name);return v},getRaw(){return this.get()},
  addValueObserver(f){obs.push(f);at(T,()=>f(v))},addRawValueObserver(f){this.addValueObserver(f)},set(x){if(x!==v){v=x;obs.forEach(f=>f(v))}},setRaw(x){this.set(x)},peek:()=>v}};
 const int=x=>{if(!Number.isInteger(x))throw Error('not int '+x);return x};
 const bpm=V(o.bpm||120,'bpm'),play=V(false,'play'),pp=V(0,'pos'),num=V(o.num||4,'n'),den=V(4,'d');
 let startT=0,startB=0,loop=o.arrLoop;
 const pos=()=>{let b=startB+(T-startT)*bpm.peek()/60000;if(loop&&b>=loop)b=b%loop;return b};
 const lat=()=> (o.lat||0)+(o.jit||0)*rnd();
 function tick(){if(!play.peek())return;const p=pos();at(T+(o.poslat||0),()=>play.peek()&&pp.set(p));at(T+(o.tick||25),tick)}
 const doPlay=()=>{if(play.peek())return;startT=T;startB=0;play.set(true);tick()};
 const tpos=V(0,'tpos'),tname=V('A','tname'),hold=V(true,'hold'),pn=V([],'pn');let sounding={};
 const plug=(on,p,v)=>{if(!o.plugin||!packet)return;const n=[on?1:0,p,v||0,Math.round((T-1e12+777)*1000),play.peek()?1:0,Math.round((play.peek()?pos():0)*1e6),Math.round(bpm.peek()*1e4)];
  const b=[...Buffer.from('CAP1 '+(o.plugin===true?'a1':o.plugin)+' '+n.join(' '))].map(x=>x>127?x-256:x);at(T+3*rnd(),()=>packet(b))};let packet=null;
 const push=()=>{const l=Object.entries(sounding).map(([p,v])=>({pitch:()=>+p,velocity:()=>v}));at(T+lat(),()=>pn.set(l))};
 const noteOn=(p,v,clip)=>{sounding[p]=v;push();if(!(clip&&o.central))plug(1,p,v)},noteOff=(p,clip)=>{delete sounding[p];push();if(!(clip&&o.central))plug(0,p)};
 const slots=[...Array(64)].map((_,i)=>({content:V(i<(o.used||0),'has'),clip:null}));let sel=-1;const sIdx=V(-1,'sidx'),ex=V(false,'ex');
 const sigs={},settings={},pops=[],logs=[];
 const mk=()=>({getSignalSetting:(l,c,a)=>({addSignalObserver:f=>sigs[a]=f}),getEnumSetting:(l,c,op,d)=>settings[l]=V(d,l),getNumberSetting:(l,c,a,b,s,u,d)=>settings[l]=V(d,l),getStringSetting:(l,c,n,d)=>settings[l]=V(d,l)});
 let launched=0,scroll=0;
 const clip={exists:()=>ex,clipLauncherSlot:()=>({sceneIndex:()=>sIdx}),setStepSize(s){slots[sel].clip.step=s},scrollToStep(x){int(x);at(T+20,()=>{scroll=x})},clearSteps(){slots[sel].clip.notes=[]},setName(n){slots[sel].clip.name=n},getLoopLength:()=>({set:x=>slots[sel].clip.len=x}),
  setStep(x,y,v,d){int(x);int(y);int(v);if(x<0||x>=2048||d<=0)throw Error('range');const c=slots[sel].clip;c.notes=c.notes.filter(n=>!(n.p===y&&n.b===(x+scroll)*c.step));c.notes.push({b:(x+scroll)*c.step,p:y,v,d})},
  launch(){doPlay();const c=slots[sel].clip,g=++launched;const beat=60000/bpm.peek();const wait=(Math.ceil(pos()/4-1e-9)*4-pos())*beat;
   for(let L=0;L<6;L++)c.notes.forEach(n=>{const t=T+wait+(L*c.len+n.b)*beat;at(t,()=>launched===g&&noteOn(n.p,n.v,1));at(t+n.d*beat,()=>launched===g&&noteOff(n.p,1))})}};
 const track={position:()=>tpos,name:()=>tname,canHoldNoteData:()=>hold,playingNotes:()=>pn,clipLauncherSlotBank:()=>({getItemAt:i=>({hasContent:()=>slots[i].content})}),createLauncherCursorClip:()=>clip,
  createNewLauncherClip(i,l){int(i);int(l);at(T+60,()=>{slots[i].clip={len:l,notes:[]};slots[i].content.set(true);if(!o.nofollow){sel=i;sIdx.set(i);ex.set(true)}})},stop(){launched++}};
 const host={addDatagramPacketObserver:(n,p,f)=>{packet=f;return !o.portUsed},defineController(){},defineMidiPorts(){},createTransport:()=>({tempo:()=>({value:()=>bpm}),timeSignature:()=>({numerator:()=>num,denominator:()=>den}),isPlaying:()=>play,playPosition:()=>pp,play:doPlay,stop:()=>play.set(false)}),
  createCursorTrack:()=>track,getPreferences:mk,getDocumentState:mk,scheduleTask:(f,d)=>at(T+d,f),showPopupNotification:t=>pops.push(t)};
 const ctx=vm.createContext({host,loadAPI(){},println:t=>logs.push(t),Math:Math});vm.runInContext('Date={now:()=>__n()}',Object.assign(ctx,{__n:()=>Math.floor(T)}));
 vm.runInContext(SRC,ctx);ctx.init();run(500);
 return{unplug:()=>{o.plugin=false},clipOn:(p,v)=>noteOn(p,v,1),clipOff:p=>noteOff(p,1),select:i=>sIdx.set(i),inject:(b)=>packet(b),run,at:(d,f)=>at(T+d,f),noteOn,noteOff,doPlay,stop:()=>play.set(false),sigs,settings,pops,slots,tpos,bpm,play,hold}
}
const B=(s,beats,p,d=0.2,v=90)=>{const ms=60000/s.bpm.peek();s.at(beats*ms,()=>s.noteOn(p,v));s.at((beats+d)*ms,()=>s.noteOff(p))};
const show=(t,s,i=0)=>console.log('\n'+t+'\n ',s.pops.at(-1),'\n ',s.slots[i].clip&&'len '+s.slots[i].clip.len+' '+s.slots[i].clip.notes.sort((a,b)=>a.b-b.b).map(n=>n.p+'@'+n.b.toFixed(2)+'/'+n.d.toFixed(2)).join(' '));
let s;
s=sim();[0,1,2.5,3,4].forEach((b,i)=>B(s,b,60+i));s.run(4000);s.sigs.Capture();s.run(2000);show('free, 5 notes',s);
s=sim({lat:10});s.doPlay();[4,5,6,7,8,9.5].forEach((b,i)=>B(s,b,60+i));s.run(6000);s.sigs.Capture();s.run(2000);show('playing, from beat 4',s);
s=sim({arrLoop:8});s.doPlay();for(let b=0;b<24;b++)B(s,b,60+b%8);s.run(12600);s.sigs.Capture();s.run(2000);show('arranger loop, last 4 bars',s);
s=sim({num:7});s.doPlay();for(let b=0;b<14;b++)B(s,b,60);s.run(7600);s.sigs.Capture();s.run(2000);show('7/4, same key',s);
s=sim({used:3});B(s,0,60);s.run(900);s.sigs.Capture();s.run(2000);show('slot 4 (slots 1-3 used)',s,3);
s=sim({nofollow:1});B(s,0,60);s.run(900);s.sigs.Capture();s.run(4000);show('clip does not get selected',s);
s=sim();B(s,0,60);s.run(900);s.tpos.set(2);s.sigs.Capture();s.run(900);show('track change clears',s);
s=sim();s.hold.set(false);B(s,0,60);s.run(900);s.sigs.Capture();s.run(900);show('audio track',s);
for(const o of [{lat:5,jit:0},{lat:20,jit:4},{lat:20,jit:30},{lat:10,jit:10,poslat:15,tick:50},{lat:10,jit:3,bpm:93.7}]){for(const pre of [0,1]){s=sim(o);if(pre){s.doPlay();s.run(1300)}s.sigs['Timing test']();s.run(40000);console.log('\nTest',JSON.stringify(o),pre?'already playing':'from stop','\n ',s.pops.at(-1),'| still playing:',s.play.peek())}}

// With the plugin: the report from Bitwig is coarse (up to 45 ms), the clip has to be exact anyway
const off=(s,i=0)=>'largest distance from 1/4 grid: '+Math.max(...s.slots[i].clip.notes.map(n=>Math.abs(n.b*4-Math.round(n.b*4))/4)).toFixed(4)+' beats';
const P={plugin:true,lat:5,jit:45};
s=sim(P);[0,1,2.5,3,4].forEach((b,i)=>B(s,b,60+i));s.run(4000);s.sigs.Capture();s.run(2000);show('Plugin, played freely',s);console.log(' ',off(s));
s=sim(P);s.doPlay();[4,5,6,7,8,9.5].forEach((b,i)=>B(s,b,60+i));s.run(6000);s.sigs.Capture();s.run(2000);show('Plugin, transport running',s);console.log(' ',off(s));
s=sim({...P,arrLoop:8});s.doPlay();for(let b=0;b<24;b++)B(s,b,60+b%8);s.run(12600);s.sigs.Capture();s.run(2000);show('Plugin, arranger loop, last 4 bars',s);console.log(' ',off(s));
s=sim(P);B(s,0,60);s.run(900);s.tpos.set(2);s.run(100);s.sigs.Capture();s.run(900);show('Plugin sits on another track',s);
s.tpos.set(0);s.run(100);s.sigs.Capture();s.run(900);show('... and back: the buffer is still there',s);
s=sim(P);s.doPlay();B(s,0,60);s.run(900);s.stop();s.run(100);B(s,0,62);s.run(900);s.sigs.Capture();s.run(900);show('Plugin, only the section after the stop',s);
s=sim({...P,portUsed:1});console.log('\nPort in use\n ',s.pops.at(-1));
for(const pre of [0,1]){s=sim(P);if(pre){s.doPlay();s.run(1300)}s.sigs['Timing test']();s.run(40000);console.log('\nTiming test with plugin',pre?'already playing':'from stop','\n ',s.pops.at(-1))}
// Earlier and Less: 40 bars, one note per beat (velocity 90) and every second bar one on the offbeat
const line=(t,s,i=0)=>{const c=s.slots[i].clip,l=c.notes.sort((a,b)=>a.b-b.b);console.log(' ',t.padEnd(9),s.pops.at(-1).padEnd(45),'len',c.len,'notes',l.length,'first',l[0].p+'@'+l[0].b,'last',l.at(-1).p+'@'+l.at(-1).b,off(s,i))};
s=sim(P);s.doPlay();for(let b=0;b<160;b++)B(s,b,40+b%64);s.run(79950);s.settings.Bars.set('2');console.log('\nEarlier / Less, 40 bars played');s.sigs.Capture();s.run(3000);line('Capture',s);
for(const x of ['Earlier','Earlier','Earlier','Less','Less','Less','Less'])s.sigs[x](),s.run(3000),line(x,s);
for(let i=0;i<39;i++)s.sigs.Earlier(),s.run(3000);line('40x',s);s.sigs.Earlier();s.run(3000);line('Earlier',s);
{const l=s.slots[0].clip.notes;console.log('  all notes in place:',l.length===160&&l.every((n,i)=>n.b===i&&n.p===40+i%64))}
s.select(5);s.sigs.Less();s.run(1000);line('other clip',s);
s=sim(P);s.sigs.Earlier();console.log('  before any capture:',s.pops.at(-1));
s=sim(P);[0,1,2,14,15,30,31].forEach((b,i)=>B(s,b,60+i));s.run(17000);s.settings.Bars.set('1');console.log('\nEarlier, played freely with gaps');s.sigs.Capture();s.run(3000);line('Capture',s);
for(const x of ['Earlier','Earlier','Earlier','Less'])s.sigs[x](),s.run(3000),line(x,s);
// One central plugin that hears the keyboard, whatever track is selected, but no clips
const C={...P,central:true},K=(s,b,p)=>{const ms=60000/s.bpm.peek();s.at(b*ms,()=>s.clipOn(p,80));s.at((b+.2)*ms,()=>s.clipOff(p))};
console.log('\nCentral plugin');
s=sim(C);s.doPlay();[0,1,2,3].forEach((b,i)=>B(s,b,60+i));s.run(2100);s.tpos.set(1);[.8,1.8,2.8,3.8].forEach((b,i)=>B(s,b,40+i));s.run(2400);
s.settings.Bars.set('8');s.sigs.Capture();s.run(1500);line('track 2',s);s.tpos.set(0);s.run(200);s.sigs.Capture();s.run(1500);line('track 1',s,1);
s=sim(C);s.doPlay();for(let b=0;b<24;b++)K(s,b+.5,80);[4,5,6,7,8,9,10,11].forEach((b,i)=>B(s,b,60+i));s.run(10000);s.sigs.Capture();s.run(1500);line('clip runs',s);
s=sim(C);s.doPlay();B(s,1,60);s.run(1500);s.stop();s.tpos.set(1);s.run(100);B(s,0,40);s.run(500);s.tpos.set(0);s.run(100);s.doPlay();s.run(400);B(s,.3,62);s.run(1500);s.sigs.Capture();s.run(1500);show('new section after a stop in between',s);
s=sim(C);s.sigs['Timing test']();s.run(40000);console.log('  Timing test:',s.pops.at(-1));
s=sim(P);B(s,0,60);s.run(900);s.unplug();[0,1].forEach(b=>B(s,b,70));s.run(1500);s.sigs.Capture();s.run(1500);show('Plugin removed, then played on',s);
// Packets recorded from the real plugin (test/host.cpp): node sim.js packets.txt
if(process.argv[2]){const L=fs.readFileSync(process.argv[2],'utf8').split('\n');s=sim();s.doPlay();
 L.forEach(l=>{const f=l.split(' '),t=+f[5]/1000;s.at(t,()=>{s.inject([...Buffer.from(l)]);f[2]==='1'?s.noteOn(+f[3],+f[4]):s.noteOff(+f[3])})});
 s.run(8100);s.sigs.Capture();s.run(2000);show('Packets from the real plugin',s);console.log(' ',off(s))}
