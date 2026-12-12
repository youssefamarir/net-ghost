const fs = require('node:fs');
const path = require('node:path');
const http = require('node:http');
const {spawn,execFileSync} = require('node:child_process');
const assert = require('node:assert/strict');

async function main(){
  const root=path.resolve(__dirname,'..');
  const html=fs.readFileSync(path.join(root,'web/index.html'),'utf8');
  fs.writeFileSync(path.join(__dirname,'web-syntax.js'),html.match(/<script>([\s\S]*?)<\/script>/)[1]);
  execFileSync(process.execPath,['--check',path.join(__dirname,'web-syntax.js')]);
  const fixture=JSON.parse(execFileSync(path.join(__dirname,'json-test.exe'),['sensor-valid'],{encoding:'utf8'}));
  fixture.wifi.aps=[{s:'<img src=x onerror="window.injected=true">',b:'02:00:00:00:00:04',r:-55,c:6,a:'WPA2'}];
  const cyber={storage:true,used:1234,total:10000000,survey:false,capture:0,file:'wifi-test.pcap',saved:20,dropped:0,bytes:1234,deauth:0,disassoc:0,probes:1,channel:6,seconds_left:0,message:'Saved',script:'Ready',script_running:false,ble:{busy:false,message:'1 device',devices:[{name:'<svg onload="window.injected=true">',address:'02:00:00:00:00:05',type:1,rssi:-60,seen:3}]}};
  const server=http.createServer((req,res)=>{
    let reply;
    if(req.url==='/api/status') reply=fixture;
    else if(req.url==='/api/cyber')reply=cyber;
    else if(req.url==='/api/files')reply=[{name:'wifi-test.pcap',size:1234,active:false},{name:'wifi-survey.csv',size:100,active:true}];
    else if(req.url==='/api/switch')reply={status:'Ready',connected:false,busy:false};
    else if(req.url.startsWith('/api/'))reply=[];
    if(reply!==undefined){res.setHeader('Content-Type','application/json');res.end(JSON.stringify(reply))}
    else {res.setHeader('Content-Type','text/html');res.end(html)}
  });
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  const profile=fs.mkdtempSync(path.join(__dirname,'edge-'));
  const edge=spawn('C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',['--headless=new','--disable-gpu','--disable-background-networking','--no-first-run','--user-data-dir='+profile,'--remote-debugging-port=0','about:blank'],{stdio:'ignore'});
  let socket;
  try{
    const active=path.join(profile,'DevToolsActivePort');
    for(let i=0;!fs.existsSync(active)&&i<100;i++)await new Promise(r=>setTimeout(r,100));
    const port=fs.readFileSync(active,'utf8').split('\n')[0];
    const targets=await (await fetch('http://127.0.0.1:'+port+'/json/list')).json();
    socket=new WebSocket(targets.find(t=>t.type==='page').webSocketDebuggerUrl);
    await new Promise((resolve,reject)=>{socket.onopen=resolve;socket.onerror=reject});
    let id=0; const pending=new Map(),errors=[];
    socket.onmessage=event=>{const data=JSON.parse(event.data);if(data.id){const p=pending.get(data.id);if(p){pending.delete(data.id);data.error?p.reject(Error(JSON.stringify(data.error))):p.resolve(data.result)}}else if(data.method==='Runtime.exceptionThrown')errors.push(data.params.exceptionDetails.text+JSON.stringify(data.params.exceptionDetails.exception||''))};
    const call=(method,params={})=>new Promise((resolve,reject)=>{const n=++id;pending.set(n,{resolve,reject});socket.send(JSON.stringify({id:n,method,params}))});
    const evaluate=async expression=>{const result=await call('Runtime.evaluate',{expression,awaitPromise:true,returnByValue:true});if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));return result.result.value};
    await call('Runtime.enable');
    await call('Page.navigate',{url:'http://127.0.0.1:'+server.address().port});
    for(let i=0;i<60;i++){if(await evaluate('typeof S!=="undefined"&&!!S.d'))break;await new Promise(r=>setTimeout(r,100))}
    for(const width of [390,1000]){
      await call('Emulation.setDeviceMetricsOverride',{width,height:900,deviceScaleFactor:1,mobile:width===390});
      const count=await evaluate(`(async()=>{const tabs=[...document.querySelectorAll('nav button[data-v]')];for(const tab of tabs){tab.click();render(S.d);if(!document.getElementById('v-'+tab.dataset.v).classList.contains('on'))throw Error('Tab did not open: '+tab.dataset.v)}await pollCyber();await cyberFiles();return tabs.length})()`);
      assert.equal(count,10);
      const result=await evaluate(`({ap:document.getElementById('cy-aps').textContent,ble:document.getElementById('cy-ble-devices').textContent,download:document.querySelector('#cy-files a').getAttribute('href'),active:document.getElementById('cy-files').textContent.includes('Recording'),injected:!!window.injected,temperature:document.getElementById('e-temp').textContent})`);
      assert(result.ap.includes('-55 dBm · ch 6'));assert(result.ble.includes('-60 dBm'));assert.equal(result.injected,false);assert.equal(result.active,true);assert.equal(result.download,'/api/file?name=wifi-test.pcap');assert(result.temperature.includes('76.1'));
      console.log('Web UI '+width+'px: all 10 tabs, sensor units, AP/BLE rendering, file links and hostile labels PASS');
    }
    assert.deepEqual(errors,[]);
    await call('Browser.close');
  }finally{if(socket)socket.close();edge.kill();server.close()}
}
main().catch(error=>{console.error(error);process.exitCode=1});
