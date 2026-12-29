// 가짜 제미나이: 글(helium 등)과 목소리(interactions, streamGenerateContent). 목소리마다 다른 높이의 떨리는 소리.
import http from 'http'; import fs from 'fs';
let mode='ok',tm='ok'; const F=process.argv[2]; const log=t=>fs.appendFileSync(F,`${Date.now()} ${t}\n`); const zz=m=>new Promise(z=>setTimeout(z,m));
const HZ={Leda:880,Algieba:220,Zephyr:660,Charon:150,Achernar:520,Puck:330,Kore:440};
const pcm=(v,sec)=>{const n=24000*sec|0,b=Buffer.alloc(n*2);for(let i=0;i<n;i++)b.writeInt16LE(Math.sin(i*2*Math.PI*HZ[v]/24000)*9000*(0.5+0.5*Math.sin(i/24000*2*Math.PI*4))|0,i*2);return b};
let busy=0;
http.createServer((q,r)=>{let b=[];q.on('data',d=>b.push(d));q.on('end',async()=>{b=Buffer.concat(b);
 if(q.url.startsWith('/mode/')){mode=q.url.slice(6);return r.end('ok')} if(q.url.startsWith('/tts/')){tm=q.url.slice(5);return r.end('ok')}
 if(q.method==='GET')return r.writeHead(404).end();
 let j;try{j=JSON.parse(b)}catch(e){log('BAD '+e+b);return r.writeHead(400).end('{}')}
 const one=q.url==='/v1beta/interactions',two=q.url.includes('-tts:streamGenerateContent');
 if(one||two){const v=one?j.generation_config.speech_config[0].voice:j.generationConfig.speechConfig.voiceConfig.prebuiltVoiceConfig.voiceName;const p=one?j.input[0]:j.contents[0].parts[0];
  busy++;log(`TTS ${tm} ${one?'one':'two'} ${j.model||''} ${v} key=${!!q.headers['x-goog-api-key']} rev=${q.headers['api-revision']} busy=${busy} style=${((p.annotations?.[0]||p.speechMetadata).style).slice(0,25)} text=${p.text}`);
  const end=()=>{busy--};
  if(tm==='429'){end();return r.writeHead(429).end('{"error":{"message":"quota"}}')}
  if(tm==='old'&&one){end();return r.writeHead(400).end('{"error":{"message":"bad"}}')}
  if(tm==='hang'){end();return}
  const all=pcm(v,Math.max(1,[...p.text].length*0.13));await zz(1200);r.writeHead(200,{'content-type':'text/event-stream'});
  if(one)r.write('event: interaction.created\ndata: {"event_type":"interaction.created","interaction":{"id":"x"}}\n\n');
  const S=24002; for(let i=0,k=0;i<all.length;i+=S,k++){if(tm==='cut'&&k===3){r.destroy();return end()}
   const d=all.subarray(i,i+S).toString('base64');const o=one?{index:0,delta:{data:d,mime_type:'audio/l16',sample_rate:24000,type:'audio'},event_type:'step.delta'}:{candidates:[{content:{parts:[{inlineData:{mimeType:'audio/L16;codec=pcm;rate=24000',data:d}}]}}]};
   const t=(one?'event: step.delta\n':'')+'data: '+JSON.stringify(o)+'\n\n';const h=t.length*0.6|0;r.write(t.slice(0,h));await zz(20);r.write(t.slice(h));await zz(130)}
  if(one)r.write('data: {"event_type":"interaction.completed","interaction":{"id":"x"}}\n\n');end();return r.end()}
 log(`TEXT ${mode} ${q.url}`);
 if(mode==='403')return r.writeHead(403).end('{"error":{"message":"Generative Language API has not been used in project"}}');
 const t=JSON.stringify({heard:'',reply:'김치찌개 어때? 추운 날엔 국물이 최고야. 두부도 꼭 넣어. 밥은 고슬고슬하게 짓자.',act:'dance'});
 if(!q.url.includes('stream')){await zz(500);return r.end(JSON.stringify({candidates:[{content:{parts:[{text:t}]}}]}))}
 r.writeHead(200,{'content-type':'text/event-stream'});await zz(400);
 for(let i=0;i<t.length;i+=9){r.write('data: '+JSON.stringify({candidates:[{content:{parts:[{text:t.slice(i,i+9)}]}}]})+'\r\n\r\n');await zz(200)}
 r.end();
})}).listen(8099);
