// node --test tests/ui/mock.cjs (jsdom on NODE_PATH or installed for testing only)
const {test}=require('node:test'), assert=require('node:assert/strict');
const {JSDOM}=require('jsdom'),fs=require('node:fs'),path=require('node:path');
const root=path.join(__dirname,'../../module/webroot'), source=f=>fs.readFileSync(path.join(root,f),'utf8');
const bin='/data/adb/modules/ktwo_smartfas/bin/smartfas', tick=()=>new Promise(r=>setTimeout(r,0));
function page(t,kind='modern',games=[]){
  const dom=new JSDOM(source('index.html'),{runScripts:'outside-only'}), w=dom.window;
  t.after(()=>w.close());const calls=[],cfg={mode:'off',replay:false,games};
  const mock={status:{state:'not_started'},logs:{available:false,events:[]}};
  function run(cmd){assert.ok(cmd.startsWith(bin+' '));const s=cmd.slice(bin.length+1);calls.push(s);
    const [op,p,a,l,objective,bits,auto,margin,trim,style,guard]=s.split(' ');let v=cfg;
    if(op==='set'&&bits!==undefined){
      assert.equal(cfg.enhanced_api,1);
      const g=cfg.games.find(g=>g.pkg===p);
      if(g){g.features=Number(bits);if(auto!==undefined)Object.assign(g,{auto_low:auto==='1',margin_x10:+margin,trim_pm:+trim,style,power_guard:guard==='1'});}else cfg.games.push({pkg:p,features:Number(bits)});
    }
    if(op==='mode')cfg.mode=p;else if(op==='replay')cfg.replay=p==='1';
    else if(op==='cue')cfg.cue=p==='1';else if(op==='logs')v=mock.logs;
    else if(op==='hud'){assert.equal(cfg.hud_api,1);assert.match(s,/^hud [01]$/);cfg.hud=p==='1';}
    else if(op==='set'){const g=cfg.games.find(g=>g.pkg===p);if(g)Object.assign(g,{target:+a,low:+l,objective:objective??g.objective});else cfg.games.push({pkg:p,target:+a,low:+l,objective:objective??'power'});}
    else if(op==='del'){cfg.games=cfg.games.filter(g=>g.pkg!==p);if(!cfg.games.length)cfg.mode='off';}
    else if(op==='status')v=mock.status;else assert.equal(op,'config');
    return mock.override||{errno:0,stdout:JSON.stringify(v),stderr:''};
  }
  if(kind==='modern')w.kernelsu={exec:async c=>run(c)};
  if(kind==='old')w.ksu={exec(c,o,k){assert.equal(o,'{}');const r=run(c);w[k](r.errno,r.stdout,r.stderr);}};
  for(const f of ['bridge.js','app.js'])w.eval(source(f));
  const $=id=>w.document.getElementById(id), click=async id=>{$(id).click();await tick();};
  function set(id,v){$(id).value=v;$(id).dispatchEvent(new w.Event('change'));}
  async function submit(p,a,l){set('pkg',p);set('avg',a);set('low',l);$('editor').dispatchEvent(new w.Event('submit',{cancelable:true}));await tick();}
  return {w,$,cfg,calls,mock,click,set,submit};
}
test('无桥接：不显示设备结果，不保存',async t=>{const {$,click,submit}=page(t,'none');await click('statusTab');assert.equal($('runtime').hidden,false);assert.match($('snapshot').textContent,/未读取/);assert.equal($('mean').textContent,'—');assert.match($('linkNote').textContent,/不会保存/);await click('settingsTab');await submit('com.test','60','45');assert.ok($('saveGame').disabled);});
for(const k of ['modern','old'])test(k+'：连接只读，显式增改删、模式及回放',async t=>{
 const {w,$,calls,click,set,submit}=page(t,k);await click('statusTab');await click('settingsTab');assert.deepEqual(calls,[]);await click('connect');assert.deepEqual(calls,['config','status']);assert.equal($('mode').options[1].disabled,true);
 await submit('com.Game_2','60','45');assert.equal(calls.at(-1),'set com.Game_2 60 45 power');
 set('mode','control');set('replay','1');assert.equal(calls.length,3);await click('saveMode');assert.equal(calls.at(-1),'mode control');assert.equal($('replay').value,'1');assert.match($('savedSettings').textContent,/普通对局/);await click('saveReplay');assert.equal(calls.at(-1),'replay 1');
 $('games').querySelector('button').click();assert.ok($('pkg').readOnly);await submit('com.Game_2','120','90');assert.equal(calls.at(-1),'set com.Game_2 120 90 power');
 $('games').querySelectorAll('button')[1].click();await click('removeNo');assert.equal(calls.length,6);$('games').querySelectorAll('button')[1].click();await click('removeYes');assert.equal(calls.at(-1),'del com.Game_2');assert.equal($('mode').value,'off');assert.equal(Object.keys(w).filter(s=>s.startsWith('__sfas_')).length,0);
});
test('参数白名单、边界与数量上限（不能用换行绕过）',async t=>{
 const games=Array.from({length:32},(_,i)=>({pkg:'com.g'+i,target:60,low:30}));const {w,$,calls,click,submit}=page(t,'modern',games);await click('connect');
 for(const p of ['*','abc','com.1bad','com.a\n','com.z;id','com.test:remote','com.a$(x)','com.a\u2028'])await assert.rejects(()=>w.SmartFAS.read('set',p,60,5));
 for(const [a,l] of [[14,5],[241,5],[20,4],[20,21],[59.5,10],[60,'5']])await assert.rejects(()=>w.SmartFAS.read('set','com.game',a,l));
 await assert.rejects(()=>w.SmartFAS.read('run'));await assert.rejects(()=>w.SmartFAS.read('mode','control;id'));await assert.rejects(()=>w.SmartFAS.read('replay','1\n'));
 await submit('com.new','60','5');assert.ok($('saveGame').disabled);assert.deepEqual(calls,['config','status']);
 $('games').querySelector('button').click();await submit('com.g0','15','5');assert.equal(calls.at(-1),'set com.g0 15 5 power');
});
test('实测仅使用有限数值与布尔值；错误文本不成为 DOM',async t=>{
 const {$,calls,click,mock}=page(t);mock.status={state:'observe',reason:'<img src=x onerror=bad()>',ebpf_attached:'true',avg_fps:null,low1_fps:0,battery_mw:'42',frames:0,windows:0,policy_limits_khz:[{policy:4,min:500,max:3000}],driver_events_by_policy:[0]};await click('connect');await click('statusTab');
 assert.equal($('mean').textContent,'—');assert.equal($('tail').textContent,'0');assert.equal($('power').textContent,'—');assert.ok(!$('facts').textContent.includes('已附着'));assert.ok($('facts').textContent.includes('<img'));assert.equal($('facts').querySelector('img'),null);assert.match($('policies').textContent,/policy4.*驱动事件 0/);
 mock.override={errno:1,stdout:'',stderr:'denied'};await click('refresh');assert.match($('snapshot').textContent,/denied/);assert.equal($('tail').textContent,'—');assert.deepEqual(calls,['config','status','status']);
});
test('写入回执损坏时锁定，不将草稿当成已保存',async t=>{
 const {$,click,mock,submit}=page(t);await click('connect');mock.override={code:0,stdout:'{'};await submit('com.game',240,240);assert.match($('linkState').textContent,/未确认/);assert.ok($('saveGame').disabled);assert.equal($('count').textContent,'— / 32');mock.override=null;await click('connect');assert.equal($('count').textContent,'1 / 32');
});
test('不可信配置保持只读，状态仍可重试',async t=>{
 const {$,click,calls,mock}=page(t,'modern',[{pkg:'com.bad\n',target:60,low:30}]);await click('connect');assert.deepEqual(calls,['config','status']);assert.ok($('saveGame').disabled);assert.equal($('refresh').disabled,false);mock.status={state:'observe',avg_fps:59.94};await click('refresh');assert.equal($('mean').textContent,'59.94');assert.equal(calls.at(-1),'status');
});

test('P2：策略编号、慢帧分布和试验结果只读显示，不声称 GPU/CPU 瓶颈',async t=>{
  const {$,click,mock,calls}=page(t);mock.status={state:'released',reason:'floor_benefit_unproven',pacing:'mixed_tail',median_present_ms:14.51,tail_quarters:2,trial_policy:6,floor_response:'driver_unconfirmed',floor_trials:1,floor_reproduced:0};await click('connect');await click('statusTab');
  assert.match($('facts').textContent,/policy6/);assert.match($('facts').textContent,/2 \/ 4 段/);assert.match($('facts').textContent,/本窗缺目标域报频/);assert.match($('facts').textContent,/1 \/ 0/);assert.deepEqual(calls,['config','status']);
  mock.status={state:'observe',pacing:'unknown',median_present_ms:null,tail_quarters:0,trial_policy:null};await click('refresh');assert.ok(!$('facts').textContent.includes('policy0'));assert.ok(!$('facts').textContent.includes('0 / 4 段'));
});

test('P3：旧配置缺省、显式启用和切回功耗优先',async t=>{
  const {w,$,calls,cfg,click,set,submit}=page(t,'old',[{pkg:'com.game',target:60,low:50}]);
  await click('connect');$('games').querySelector('button').click();assert.equal($('objective').value,'power');
  set('objective','efficiency');await submit('com.game','60','50');assert.equal(calls.at(-1),'set com.game 60 50 efficiency');
  assert.equal(cfg.games[0].objective,'efficiency');assert.match($('games').textContent,/能效优先/);
  $('games').querySelector('button').click();assert.equal($('objective').value,'efficiency');
  set('objective','power');await submit('com.game','60','50');assert.equal(calls.at(-1),'set com.game 60 50 power');
  assert.equal(cfg.games[0].objective,'power');
  for(const x of ['efficiency;id','power\n','auto',42,{}])await assert.rejects(()=>w.SmartFAS.read('set','com.game',60,50,x));
  assert.equal(calls.length,4);
});
test('P3：电池估算与复核分别渲染，无来源或非数字不显示',async t=>{
  const {$,click,mock,calls}=page(t);mock.status={state:'hold',objective:'efficiency',grade:'efficiency_compared',window_source:'battery_power_now',window_phase:'verify',window_power_mw:2080,window_energy_mj:12480,window_mj_per_frame:26,window_frames_per_joule:38.46,verified_mj_per_frame:26.125,verified_frames_per_joule:38.28,verified_power_mw:2075,reference_power_mw:2000,energy_reason:'efficiency_win'};
  await click('connect');await click('statusTab');
  assert.match($('energyWindow').textContent,/12480/);assert.match($('energyWindow').textContent,/电池 power_now/);
  assert.match($('energyVerified').textContent,/38\.28/);assert.match($('energyVerified').textContent,/2000/);
  assert.match($('energyVerified').textContent,/功耗护栏/);assert.match($('facts').textContent,/每帧能量改善已复现/);
  mock.status={state:'observe',window_source:'none',window_power_mw:999,window_frames_per_joule:'38',verified_mj_per_frame:null,reference_power_mw:'2000',energy_reason:'not_replay'};
  await click('refresh');assert.ok(!$('energyWindow').textContent.includes('999'));assert.ok(!$('energyVerified').textContent.includes('2000'));assert.match($('energyVerified').textContent,/不参与排名/);
  assert.deepEqual(calls,['config','status','status']);
});
test('P3：写入回执不明后重读不丢能效草稿',async t=>{
  const {$,mock,calls,click,set,submit}=page(t);await click('connect');
  set('objective','efficiency');mock.override={errno:1,stderr:'denied',stdout:''};await submit('com.game','64','47');
  assert.equal($('objective').value,'efficiency');assert.equal($('avg').value,'64');assert.ok($('saveGame').disabled);
  mock.override=null;await click('connect');assert.equal($('pkg').value,'com.game');assert.equal($('low').value,'47');
  assert.equal($('objective').value,'efficiency');assert.match($('linkNote').textContent,/草稿已保留/);
  assert.equal(calls.filter(x=>x.startsWith('set ')).length,1);
});

const logEvent=(event,m={})=>({time_ms:null,event,package:'',state:'',phase:'',reason:'',avg_fps:null,low1_fps:null,active:false,limit_count:0,...m});
for(const bridge of ['modern','old'])test(`P4 ${bridge}：日志只读并可复制；提示开关须单独应用`,async t=>{
  const {w,$,calls,click,mock,cfg}=page(t,bridge);
  mock.logs={available:true,events:[logEvent('waiting',{reason:'no_fresh_frames'}),logEvent('cpu_applied',{time_ms:1730000000000,package:'com.game',avg_fps:57.5,active:true,limit_count:2,detail:'<img src=x>'})]};
  await click('connect');assert.equal($('cue').checked,true);assert.equal($('saveCue').disabled,true);
  await click('cue');assert.equal(calls.at(-1),'status');await click('saveCue');assert.equal(calls.at(-1),'cue 0');assert.equal(cfg.cue,false);
  await click('logsTab');assert.equal(calls.at(-1),'logs');assert.equal($('logsPanel').hidden,false);
  const rows=$('logsList').children;assert.equal(rows.length,2);assert.match(rows[0].textContent,/读回确认.*com\.game.*57\.5.*<img/);
  assert.equal(rows[0].querySelector('img'),null);assert.match(rows[1].textContent,/时间未记录.*没有新呈现帧/);
  let copied;Object.defineProperty(w.navigator,'clipboard',{value:{writeText:async s=>{copied=s;}}});
  await click('copyLogs');assert.match(copied,/读回确认.*com\.game/);assert.equal(calls.at(-1),'logs');
  for(const args of [['logs','x'],['logs;id'],['cue','1'],['cue',true],['cue',1,0],['cue',2]])await assert.rejects(()=>w.SmartFAS.read(...args));
  await click('refreshLogs');assert.deepEqual(calls,['config','status','cue 0','logs','logs']);
  await click('settingsTab');await click('cue');await click('saveCue');assert.equal(calls.at(-1),'cue 1');
});

test('P4：守护状态和读回核验分开；无报告不冒充为零',async t=>{
  const {$,click,mock}=page(t);await click('connect');await click('statusTab');
  const current={state:'tuning',service_alive:true,effective:false,status_age_ms:24,applied_bound_count:0};
  async function check(extra,expected){mock.status={...current,...extra};await click('refresh');assert.equal($('effective').textContent,expected);}
  await check({phase:'baseline'},'仅基线');assert.equal($('serviceLive').textContent,'运行中');
  await check({phase:'waiting_driver_events'},'等待条件');await check({state:'observe'},'仅观察');await check({state:'released'},'已让位');
  await check({effective:true,applied_bound_count:2,cue:'posted',session_id:'s1'},'已生效');assert.match($('facts').textContent,/已发送.*s1/);
  await check({effective:true,applied_bound_count:null},'未确认');
  await check({service_alive:false,effective:true,applied_bound_count:2},'未运行');assert.equal($('serviceLive').textContent,'未运行');
  await check({state:'stale',effective:null,applied_bound_count:null},'证据已过期');assert.match($('facts').textContent,/已核验差异频限项—/);
  await check({state:'hold',effective:false,applied_bound_count:null},'未确认');assert.match($('effectiveNote').textContent,/证据已过期.*读回未获确认/);
  await check({state:'not_started',status_age_ms:null,applied_bound_count:null},'未确认');
  await check({effective:null,phase:'baseline',applied_bound_count:null,status_age_ms:null},'未确认');
});

test('P4：日志缺失、空、错误与无系统剪贴板各有提示',async t=>{
  const {$,click,mock}=page(t);await click('logsTab');await click('connect');assert.match($('logsNote').textContent,/尚无可用日志/);
  mock.logs={available:true,events:[]};await click('refreshLogs');assert.match($('logsNote').textContent,/暂无事件/);
  mock.logs.events=[logEvent('service_started')];await click('refreshLogs');await click('copyLogs');assert.equal($('manualCopy').hidden,false);assert.match($('logText').value,/守护已启动/);
  mock.logs.events=[logEvent('waiting',{package:'com.a\n'})];await click('refreshLogs');assert.match($('logsNote').textContent,/格式不符/);assert.equal($('copyLogs').disabled,true);
});

test('P5：遮挡时报告 WMS 已识别、只观察，仍显示有效采样',async t=>{
  const {$,calls,click,mock}=page(t);
  mock.status={state:'observe',phase:'observation',reason:'foreground_overlay',package:'com.game',
    foreground_recognized:true,control_gate:'overlay',service_alive:true,effective:false,applied_bound_count:0,
    avg_fps:59.94,low1_fps:48.5,battery_mw:1620,frames:120,windows:2};
  await click('connect');await click('statusTab');
  assert.equal($('serviceLive').textContent,'运行中');
  assert.equal($('foregroundProof').textContent,'已识别');
  assert.equal($('controlGate').textContent,'有遮挡');
  assert.equal($('effective').textContent,'仅观察');
  assert.equal($('foregroundNote').hidden,false);
  assert.match($('foregroundNote').textContent,/游戏前台已识别 · 仅观察.*收起 Scene 帧率浮窗或游戏工具面板；如果还有系统遮挡，仍只观察/);
  assert.match($('facts').textContent,/原因前台有遮挡/);
  assert.match($('facts').textContent,/游戏包com\.game.*帧 \/ 窗口120 \/ 2/);
  assert.deepEqual(['mean','tail','power'].map(id=>$(id).textContent),['59.94','48.5','1620']);
  mock.status={...mock.status,effective:true,applied_bound_count:2};await click('refresh');
  assert.equal($('effective').textContent,'仅观察');
  assert.deepEqual(calls,['config','status','status']);
});

test('P5：等待呈现样本不抹掉前台证据，无遮挡也不等于调频生效',async t=>{
  const {$,click,mock}=page(t,'old');await click('connect');await click('statusTab');
  const waiting={state:'waiting',reason:'no_fresh_frames',foreground_recognized:true,service_alive:true,effective:false,applied_bound_count:0};
  for(const gate of ['overlay','clear']){
    mock.status={...waiting,control_gate:gate};await click('refresh');
    assert.equal($('foregroundProof').textContent,'已识别');
    assert.match($('facts').textContent,/状态等待呈现样本/);
    assert.equal($('mean').textContent,'—');
    assert.equal($('foregroundNote').hidden,gate==='clear');
    assert.equal($('controlGate').textContent,gate==='overlay'?'有遮挡':'未检测到遮挡');
    assert.equal($('effective').textContent,gate==='overlay'?'仅观察':'等待条件');
  }
  mock.status={...waiting,state:'tuning',reason:'none',control_gate:'clear',effective:true,applied_bound_count:2};await click('refresh');
  assert.equal($('effective').textContent,'已生效');
});

test('P5：旧快照和无效字段不冒充新证据，布尔假和未知分开',async t=>{
  const {$,click,mock}=page(t);await click('connect');await click('statusTab');
  const legacy={state:'tuning',package:'com.game',service_alive:true,effective:true,applied_bound_count:2};
  for(const extra of [{},{foreground_recognized:'true',control_gate:['overlay']},{foreground_recognized:null,control_gate:'other'}]){
    mock.status={...legacy,...extra};await click('refresh');
    assert.equal($('foregroundProof').textContent,'未知');
    assert.equal($('controlGate').textContent,'未知');
    assert.equal($('foregroundNote').hidden,true);
    assert.equal($('effective').textContent,'已生效');
  }
  mock.status={state:'waiting',foreground_recognized:false,control_gate:'unconfirmed'};await click('refresh');
  assert.equal($('foregroundProof').textContent,'未识别');
  assert.equal($('controlGate').textContent,'未确认');
  assert.equal($('serviceLive').textContent,'未知');
  assert.equal($('effective').textContent,'未确认');
  mock.status={...legacy,state:'stale',foreground_recognized:true,control_gate:'overlay'};await click('refresh');
  assert.equal($('foregroundProof').textContent,'未知');
  assert.equal($('foregroundNote').hidden,true);
  assert.equal($('effective').textContent,'证据已过期');
});

test('P6：进程身份、SF 失败和 CPU 生效是不同证据',async t=>{
 const {$,click,mock,calls}=page(t,'modern',[{pkg:'com.test.game',target:90,low:72}]);
 mock.status={state:'waiting',service_alive:true,status_age_ms:80,effective:false,applied_bound_count:0,foreground_recognized:true,control_gate:'overlay',reason:'foreground_overlay',frame_status:'layer_unproven',app_identity:'confirmed',app_identity_source:'visible_apps_pid',app_identity_package:'com.test.game',app_identity_pid:7293,app_identity_age_ms:200,last_game:null};
 await click('connect');await click('statusTab');assert.match($('identityProof').textContent,/com.test.game · PID 7293/);assert.match($('frameProof').textContent,/呈现层/);assert.equal($('effective').textContent,'仅观察');assert.deepEqual(calls,['config','status']);
 mock.status.app_identity_age_ms=2200;await click('refresh');assert.equal($('identityProof').textContent,'未确认');
 mock.status.app_identity_age_ms=0;mock.status.app_identity_package='com.other.private';await click('refresh');assert.ok(!$('identityProof').textContent.includes('com.other.private'));
});
test('P6：非游戏或守护过期仍能明确区分上一局的历史',async t=>{
 const {$,click,mock}=page(t,'old',[{pkg:'com.test.game',target:60,low:50}]);
 mock.status={state:'waiting',service_alive:true,status_age_ms:11,app_identity:'not_target',app_identity_age_ms:1,frame_status:'not_sampled',effective:false,applied_bound_count:0,last_game:{pkg:'com.test.game',time_ms:1761400000000,pid:321,frame_status:'modal_or_unknown_overlay',control_gate:'overlay',applied_seen:false}};
 await click('connect');await click('statusTab');assert.match($('identityProof').textContent,/不是白名单/);assert.equal($('lastGameSummary').textContent,'com.test.game');assert.match($('lastGameDetails').textContent,/未记录到差异读回/);assert.match($('lastGameDetails').textContent,/未采帧/);
 mock.status.service_alive=false;mock.status.last_game.applied_seen=true;await click('refresh');assert.equal($('identityProof').textContent,'未报告');assert.match($('lastGameDetails').textContent,/有差异读回/);assert.equal($('effective').textContent,'未运行');
 mock.status.last_game.pkg='com.other.private';await click('refresh');assert.equal($('lastGameDetails').textContent,'');
});

test('P9：旧版禁用新开关，新版单次写入并保留游戏特性',async t=>{
  const {$,click,cfg,calls,submit}=page(t);await click('connect');
  assert.ok($('featureAssist').disabled&&$('featureQueue').disabled);
  cfg.enhanced_api=1;await click('connect');
  assert.ok(!$('featureAssist').disabled&&$('featureGear').disabled);
  await click('featureAssist');await click('featureGear');await click('featureQueue');
  await submit('com.test.game','165','5');assert.equal(calls.at(-1),'set com.test.game 165 5 power 7');
  assert.match($('games').textContent,/自动换挡/);$('games').querySelector('button').click();
  assert.ok($('featureGear').checked&&$('featureQueue').checked);
  await click('featureAssist');assert.ok($('featureGear').disabled&&!$('featureGear').checked);
  await submit('com.test.game','120','60');assert.equal(calls.at(-1),'set com.test.game 120 60 power 4');
});
test('P9：未握手、畸形位图与读回不符的配置拒绝',async t=>{
  const {w,click,cfg,calls,mock}=page(t);const api=w.SmartFAS;
  const set=x=>api.read('set','com.game',120,60,'power',x);
  await assert.rejects(()=>set(7));cfg.enhanced_api=1;await click('connect');
  for(const v of [2,6,-1,9,'7',3.5,NaN,'7;id'])await assert.rejects(()=>set(v));
  assert.deepEqual(calls,['config','status']);
  mock.override={errno:0,stdout:JSON.stringify({...cfg,games:[{pkg:'com.game',target:120,low:60,features:0}]})};
  await assert.rejects(()=>set(7),/回执/);
  mock.override={errno:0,stdout:JSON.stringify({...cfg,games:[{pkg:'com.game',target:120,low:60,features:6}]})};
  await assert.rejects(()=>api.read('config'));
});
test('P9：提交与呈现分列、不把暂无数据当零、清除过期增强读数',async t=>{
  const {$,click,mock,cfg}=page(t);cfg.enhanced_api=1;
  mock.status={state:'tuning',service_alive:true,status_age_ms:40,control_gate:'clear',features:7,requested_fps:165,effective_fps:60,gear_changes:1,main_policy:'policy6',pid_output:-.32,queue_state:'ready',submit_fps:68,submit_match:false,avg_fps:58};
  await click('connect');await click('statusTab');const facts=()=>$('enhancedFacts').textContent;
  assert.match(facts(),/policy6/);assert.match(facts(),/-0.32/);assert.match(facts(),/68/);assert.equal($('mean').textContent,'58');
  Object.assign(mock.status,{pid_output:null,submit_fps:null,submit_match:null,queue_state:'unsupported'});
  await click('refresh');assert.match(facts(),/不支持/);assert.doesNotMatch(facts(),/-0.32|68/);
  mock.status.state='released';await click('refresh');assert.equal(facts(),'');
});

test('P10：高级设置单次原子保存、读回和旧版本禁用',async t=>{
 const {w,$,cfg,calls,click,submit}=page(t,'modern');await click('connect');
 assert.equal($('advanced').hidden,true);assert.equal($('autoLow').disabled,true);
 cfg.adaptive_api=1;cfg.enhanced_api=1;cfg.games=[{pkg:'com.game',target:165,low:5,objective:'power',features:1,auto_low:false,margin_x10:0,trim_pm:0,style:'balanced',power_guard:true}];await click('connect');
 $('games').querySelector('button').click();$('autoLow').checked=true;$('margin').value='1.2';$('trim').value='5';$('style').value='sport';$('powerGuard').checked=false;
 await submit('com.game','165','5');assert.equal(calls.at(-1),'set com.game 165 5 power 1 1 12 5 sport 0');
});
test('P10：高级设置越界和畸形回执拒绝',async t=>{
 const {w,click,cfg,calls,mock}=page(t);cfg.adaptive_api=1;cfg.enhanced_api=1;cfg.games=[{pkg:'com.game',target:60,low:5,objective:'power',features:1,auto_low:false,margin_x10:0,trim_pm:0,style:'balanced',power_guard:true}];await click('connect');
 for(const x of [31,-1,2.5])await assert.rejects(()=>w.SmartFAS.read('set','com.game',60,5,'power',1,0,x,0,'balanced',1));
 mock.override={errno:0,stdout:JSON.stringify({...cfg,games:[{...cfg.games[0],margin_x10:31}]})};await assert.rejects(()=>w.SmartFAS.read('config'));
});


for(const bridge of ['modern','old'])test(`P10 HUD R1 ${bridge}：双字段握手，独立写入不串改其他草稿`,async t=>{
  const {w,$,cfg,calls,click,set,submit}=page(t,bridge,[{pkg:'com.game',target:60,low:45}]);
  const read=(...args)=>w.SmartFAS.read('hud',...args);
  await assert.rejects(()=>read(1));await click('connect');
  assert.ok($('hudSettings').hidden&&$('hud').disabled&&$('saveHud').disabled);
  await assert.rejects(()=>read(1));await click('saveHud');assert.deepEqual(calls,['config','status']);
  Object.assign(cfg,{hud_api:1,hud:false});await click('connect');
  assert.ok(!$('hudSettings').hidden&&!$('hud').checked&&$('saveHud').disabled);
  for(const args of [[],[1,0],['1'],[true],[2],['0;id']])await assert.rejects(()=>read(...args));
  await click('hud');set('mode','control');set('replay','1');await click('cue');
  assert.equal(calls.length,4);assert.match($('savedSettings').textContent,/浮条兼容已关闭/);
  await click('saveCue');assert.equal(calls.at(-1),'cue 0');assert.ok($('hud').checked&&!$('saveHud').disabled);
  await click('cue');$('games').querySelector('button').click();set('avg','90');await click('saveHud');
  assert.deepEqual(calls.slice(4),['cue 0','hud 1']);assert.equal(cfg.hud,true);assert.equal(cfg.mode,'off');
  assert.equal($('mode').value,'control');assert.equal($('replay').value,'1');assert.ok($('cue').checked);
  assert.equal($('avg').value,'90');assert.equal(cfg.games[0].target,60);assert.ok($('saveHud').disabled);
  await submit('com.game','90','45');assert.equal(calls.at(-1),'set com.game 90 45 power');assert.equal(cfg.hud,true);
  await click('hud');await click('saveHud');assert.equal(calls.at(-1),'hud 0');assert.equal(cfg.hud,false);
});
test('P10 HUD R1：拒绝残缺握手、版本漂移和串改游戏的回执',async t=>{
  const {w,cfg,calls,mock}=page(t);const api=w.SmartFAS;
  const reply=extra=>{mock.override={errno:0,stdout:JSON.stringify({...cfg,...extra})};};
  for(const bad of [{hud:true},{hud_api:1},{hud_api:'1',hud:true},{hud_api:1,hud:0}]){
    reply(bad);await assert.rejects(()=>api.read('config'));await assert.rejects(()=>api.read('hud',1));
  }
  for(const bad of [{hud_api:undefined,hud:undefined},{games:[{pkg:'com.game',target:60,low:40}]}]){
    Object.assign(cfg,{hud_api:1,hud:false});mock.override=null;await api.read('config');
    reply({hud:true,...bad});await assert.rejects(()=>api.read('hud',1),/回执/);
    await assert.rejects(()=>api.read('hud',1));
  }
  assert.equal(calls.filter(x=>x==='hud 1').length,2);
});
test('P10 HUD R1：回执值相反时锁定，重读不自动重发也不丢游戏高级草稿',async t=>{
  const {$,cfg,calls,mock,click,set}=page(t);
  Object.assign(cfg,{hud_api:1,hud:false,adaptive_api:1,enhanced_api:1});await click('connect');
  set('pkg','com.test');set('margin','1.2');await click('cue');await click('hud');
  mock.override={errno:0,stdout:JSON.stringify(cfg)};await click('saveHud');
  assert.match($('linkNote').textContent,/重读.*回执/);assert.ok($('saveHud').disabled&&$('saveMode').disabled);
  mock.override=null;cfg.hud=false;await click('connect');
  assert.equal($('margin').value,'1.2');assert.equal($('pkg').value,'com.test');assert.equal($('cue').checked,false);
  assert.match($('savedSettings').textContent,/浮条兼容已关闭/);assert.ok($('hud').checked&&!$('saveHud').disabled);
  assert.deepEqual(calls,['config','status','hud 1','config','status']);
});
test('P10 HUD R1：阻断、工具层放行、差异回读分列，过期清空',async t=>{
  const {$,cfg,mock,click}=page(t);Object.assign(cfg,{hud_api:1,hud:true});
  const current={state:'tuning',service_alive:true,status_age_ms:30,foreground_recognized:true,control_gate:'clear',
    hud_enabled:true,hud_passed:true,hud_layers:2,hud_reason:'verified',control_wait:'pressure',effective:false,applied_bound_count:0};
  await click('connect');await click('statusTab');
  async function check(extra){mock.status={...current,...extra};await click('refresh');}
  await check({control_gate:'overlay',hud_passed:false,hud_reason:'unknown_layer'});
  assert.equal($('effective').textContent,'仅观察');assert.match($('hudNote').textContent,/未知浮层/);assert.ok($('controlWait').hidden);
  await check({});assert.match($('controlGate').textContent,/已核验的工具层/);assert.match($('hudNote').textContent,/浮层 2 层/);
  assert.match($('controlWait').textContent,/系统压力/);assert.equal($('effective').textContent,'未生效');
  await check({effective:true});assert.equal($('effective').textContent,'未确认');
  await check({effective:true,applied_bound_count:2,control_wait:'none'});assert.equal($('effective').textContent,'已生效');assert.ok($('controlWait').hidden);
  for(const extra of [{state:'stale'},{reason:'snapshot_stale'},{service_alive:false},{state:'released'},{status_age_ms:2001},{status_age_ms:null}]){
    await check(extra);assert.equal($('hudNote').textContent,'');assert.equal($('controlWait').textContent,'');
    assert.doesNotMatch($('controlGate').textContent,/工具层/);
  }
  for(const bad of [{hud_enabled:1},{hud_passed:'true'},{hud_reason:'other'},{hud_layers:17},{hud_layers:0.5},{control_wait:'unknown'}]){
    await check(bad);assert.match($('snapshot').textContent,/格式不符/);assert.equal($('effective').textContent,'未确认');
  }
});
test('P10 HUD R1：v6 与高级游戏设置互不夹带，关闭兼容不重置保护值',async t=>{
  const {$,cfg,calls,click,submit}=page(t);
  const game={pkg:'com.game',target:90,low:60,objective:'efficiency',features:3,auto_low:true,margin_x10:12,trim_pm:-4,style:'sport',power_guard:true};
  Object.assign(cfg,{hud_api:1,hud:true,adaptive_api:1,enhanced_api:1,games:[{...game}]});
  await click('connect');assert.ok($('hud').checked&&$('saveHud').disabled);
  $('games').querySelector('button').click();await click('hud');await submit('com.game','90','60');
  assert.equal(calls.at(-1),'set com.game 90 60 efficiency 3 1 12 -4 sport 1');assert.equal(cfg.hud,true);
  assert.ok(!$('hud').checked&&!$('saveHud').disabled);await click('saveHud');
  assert.equal(calls.at(-1),'hud 0');assert.equal(cfg.hud,false);assert.deepEqual(cfg.games,[game]);
});

test('P11：旧进程不能冒充运行，提交不等于控制，快环记录只在有效期内显示',async t=>{
  const {$,mock,click}=page(t);await click('connect');await click('statusTab');
  const live={state:'tuning',phase:'adaptive',features:3,tracking_state:'tracking',tracking_intervals:11,queue_fresh:true,present_fresh:true,
    worker_image:'current',worker_pid:81,control_gate:'clear',service_alive:true,status_age_ms:31,applied_bound_count:0,effective:false,
    fast_signal:'five',fast_five_ratio:1.24,fast_single_ratio:1.43,fast_releases:1};
  const check=async extra=>{mock.status={...live,...extra};await click('refresh');};
  await check({worker_image:'replaced',service_alive:false});assert.match($('serviceLive').textContent,/旧进程/);
  await check({control_gate:'overlay'});assert.match($('hudNote').textContent,/正在跟踪/);assert.equal($('effective').textContent,'仅观察');
  await check({tracking_state:'control_ready'});assert.equal($('effective').textContent,'控制就绪');assert.match($('facts').textContent,/五帧超预算/);
  await check({tracking_state:'effective',applied_bound_count:1,effective:true});assert.equal($('effective').textContent,'已生效');
  await check({tracking_state:'tracking',applied_bound_count:1,effective:true});assert.equal($('effective').textContent,'未确认');
  await check({status_age_ms:2001});assert.equal($('hudNote').textContent,'');assert.doesNotMatch($('facts').textContent,/五帧超预算/);
  for(const bad of [{tracking_state:'bad'},{worker_pid:-1},{queue_fresh:0},{fast_releases:-2},{fast_five_ratio:'x'}]){
    await check(bad);assert.match($('snapshot').textContent,/格式不符/);
  }
});
test('P11：日志兼容四类新证据',async t=>{
  const {$,mock,click}=page(t);mock.logs={available:true,events:['tracking','control_ready','fast_release','rebase'].map(v=>logEvent(v))};
  await click('connect');await click('logsTab');await click('refreshLogs');assert.doesNotMatch($('logsNote').textContent,/格式不符/);
  assert.match($('logsPanel').textContent,/通过调频前置检查/);
});
