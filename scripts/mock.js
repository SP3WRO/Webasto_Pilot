// Atrapa płytki do pracy nad panelem: node scripts/mock.js, potem http://localhost:8090
const http=require("http"),fs=require("fs"),path=require("path");
let st={age:1,s:0,on:false,stopping:false,err:0,errTxt:"",rssi:-61,volt:12.7,amb:6,case:7,auto:true,set:21,pump:2.2};
let g={paired:process.env.UNPAIRED?false:true,link:true,goal:-1,busy:false,cool:false,end:0,msg:"",mqtt:0,pair:{active:false,done:false,ok:false,ver:false,stage:0,pct:0,list:[]}};
let tim=[{en:true,days:31,start:390,run:60,mode:1,value:21},{en:false,days:96,start:480,run:120,mode:0,value:0}],cfg={nets:[{ssid:"Dom",has:true},{ssid:"",has:false},{ssid:"",has:false}],apAlways:false,apPass:"48201957",host:"webasto",hasAdmin:false,proto:2,addr:"CA00445B",freq:433937000,dbm:10,minStartV:0,lowV:0,maxRun:0,mqtt:{on:false,host:"",port:1883,user:"",has:false,topic:"webasto",ha:true}};
const N={0:"Wyłączony",1:"Rozruch",2:"Rozgrzewanie świecy",5:"Grzeje",6:"Zatrzymywanie",8:"Wychładzanie"};let reqs=[];
const later=(f,t)=>setTimeout(()=>{g.busy=false;f()},t);
const set=s=>{st.s=s;st.on=s>0&&s<6;st.stopping=s>5;st.case=s==5?168:s?60:7};if(process.env.ON){set(5);g.end=Date.now()+47*6e4}
const hist=Array.from({length:180},(_,i)=>{const on=i>40&&i<150;return[Math.round(on?5+Math.min(16,(i-40)*.3):5),Math.round(on?Math.min(170,20+(i-40)*8)+3*Math.sin(i):Math.max(8,i>=150?170-(i-150)*8:8)),on?(i<46?116:126+i%2):128,on?5:0]});
http.createServer((q,r)=>{const J=(o,c=200)=>{r.writeHead(c,{"Content-Type":"application/json"});r.end(JSON.stringify(o))};let b="";q.on("data",d=>b+=d);q.on("end",()=>{
 const u=q.url;if(u=="/"){r.writeHead(200,{"Content-Type":"text/html; charset=utf-8"});return r.end(fs.readFileSync(path.join(__dirname,"../web/index.html")))}
 if(q.method=="POST"){if(!q.headers["x-webasto"])return J({error:"403"},403);const j=JSON.parse(b||"{}");reqs.push([u,j]);
  if(u=="/api/cmd"){const a=j.a;if(a=="on"){g.goal=1;g.busy=true;later(()=>{if(g.goal!=1)return;g.goal=-1;set(1);g.end=j.min?Date.now()+j.min*6e4:0;setTimeout(()=>st.on&&set(5),2500)},1500)}if(a=="off"){g.goal=0;g.busy=true;later(()=>{g.goal=-1;g.end=0;if(st.on)set(8);setTimeout(()=>st.stopping&&set(0),4000)},1200)}if(a=="mode"){g.busy=true;later(()=>st.auto=j.auto,700)}if(a=="temp"){g.busy=true;later(()=>st.set=j.v,900)}if(a=="pump"){g.busy=true;later(()=>st.pump=j.v,900)}if(a=="run")g.end=j.min?Date.now()+j.min*6e4:0;if(a=="ack")g.msg=""}
  if(u=="/api/pair"){if(j.a=="start"){g.pair={active:true,stage:1,pct:22,list:[{addr:"CA00445B",freq:433937000,rssi:-58,kind:1,n:3}]}}if(j.a=="pick"){g.pair.stage=2;g.pair.pct=60;setTimeout(()=>{g.pair={active:false,done:true,ok:true,ver:true,list:[]};g.paired=true},1200)}if(j.a=="cancel")g.pair={active:false}}
  if(u=="/api/timers")tim=j.timers;return J({ok:true})}
 st.name=N[st.s];if(u=="/api/state")return J({fw:"1.2.0",up:99,time:Date.now()/1e3|0,proto:2,paired:g.paired,link:g.link,st:g.paired?st:undefined,goal:g.goal,busy:g.busy,cool:g.cool,remain:g.end?Math.max(1,(g.end-Date.now())/1e3|0):0,run:0,msg:g.msg,radio:{ok:true,code:0,tx:120,good:340,bad:3,freq:433937000},net:{sta:true,ap:false,ip:"192.168.1.57",ssid:"Dom",rssi:-60,host:"webasto"},mqtt:g.mqtt,pair:g.pair});
 if(u=="/api/timers")return J(tim);if(u=="/api/config")return J(cfg);if(u=="/api/history")return J(hist);if(u=="/api/_reqs")return J(reqs);if(u=="/api/_set"){return J({})}
 if(u=="/api/diag")return J({log:[{t:Date.now()/1e3|0,up:9,s:"Stan: Grzeje"}],raw:[{ok:true,n:12,rssi:-61,freq:433937000,hex:"1700CA00445B050100830A00981ECD1A0000E29C443EAE00ED3F"}]});J({error:"brak"},404)})}).listen(process.env.PORT||8090);
