import http from 'http';import fs from 'fs';
http.createServer(async(q,r)=>{let b='';for await(const c of q)b+=c;fs.appendFileSync('srv.log',`${Date.now()} ${q.method} ${q.url} ${b.length} ${b.slice(0,0)}\n`);fs.writeFileSync('last.json',b);
if(!q.url.includes('chat/completions')){r.writeHead(200,{'content-type':'application/json'});return r.end('{"data":[]}')}
r.writeHead(200,{'content-type':'text/event-stream'});const w=['그래, ','반가워. ','오늘은 ','맑아. ','또 ','물어봐!'];
for(const t of w){r.write('data: '+JSON.stringify({id:'x',object:'chat.completion.chunk',created:1,model:'m',choices:[{index:0,delta:{role:'assistant',content:t},finish_reason:null}]})+'\n\n');await new Promise(z=>setTimeout(z,700))}
r.write('data: '+JSON.stringify({id:'x',object:'chat.completion.chunk',created:1,model:'m',choices:[{index:0,delta:{},finish_reason:'stop'}],usage:{prompt_tokens:1,completion_tokens:1,total_tokens:2}})+'\n\ndata: [DONE]\n\n');r.end()}).listen(8123)
