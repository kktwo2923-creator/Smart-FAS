(() => {
  'use strict';
  const bin = '/data/adb/modules/ktwo_smartfas/bin/smartfas';
  const modes = ['off', 'observe', 'control'];
  const featureValues = new Set([0, 1, 3, 4, 5, 7]);
  const featureOK = v => Number.isSafeInteger(v) && featureValues.has(v);
  const objectiveOK = p => p==='power'||p==='efficiency';
  const pkgOK = p => typeof p === 'string' && p.length <= 200 && p.includes('.') &&
    p.split('.').every(s => /^[A-Za-z]/.test(s) && !/[^A-Za-z0-9_]/.test(s));
  const goalsOK = (a,l) => Number.isInteger(a) && Number.isInteger(l) && a >= 15 && a <= 240 && l >= 5 && l <= a;
  const object = o => o !== null && typeof o === 'object' && !Array.isArray(o);
  const eventNames = ['service_started','service_stopped','mode_changed','waiting','session_begin',
    'observe_ready','cpu_applied','window','holding','cue','session_end','recovery','game_identity','frame_wait','assist','gear','guard','rescue','tracking','control_ready','fast_release','rebase'];
  const styleOK = v => ['safe','balanced','sport'].includes(v);
  const tuningOK = (margin,trim,style) => Number.isInteger(margin) && margin>=0 && margin<=30 &&
    Number.isInteger(trim) && trim>=-50 && trim<=10 && styleOK(style);
  const optionKeys = ['auto_low','margin_x10','trim_pm','style','power_guard'];
  function optionsOK(g,adaptive) {
    if (!adaptive) return optionKeys.every(key=>g[key]===undefined);
    return typeof g.auto_low==='boolean' && typeof g.power_guard==='boolean' &&
      tuningOK(g.margin_x10,g.trim_pm,g.style);
  }
  function config(c) {
    if (!object(c) || !modes.includes(c.mode) || ![true,false,0,1].includes(c.replay) ||
        (c.cue !== undefined && typeof c.cue !== 'boolean') || !Array.isArray(c.games) ||
        (c.hud_api === undefined ? c.hud !== undefined : c.hud_api !== 1 || typeof c.hud !== 'boolean') ||
        (c.enhanced_api !== undefined && c.enhanced_api !== 1) ||
        (c.adaptive_api !== undefined && (c.adaptive_api !== 1 || c.enhanced_api !== 1)) ||
        c.games.length > 32 || (!c.games.length && c.mode !== 'off') ||
        c.games.some(g => !object(g) || !pkgOK(g.pkg) || !goalsOK(g.target,g.low) ||
          (g.objective!==undefined && !objectiveOK(g.objective)) ||
          (c.enhanced_api===1 ? !featureOK(g.features) : g.features!==undefined) ||
          !optionsOK(g,c.adaptive_api===1)) ||
        new Set(c.games.map(g => g.pkg)).size !== c.games.length) throw Error('配置返回格式不符');
    const games=c.games.map(g => {
      const {pkg,target,low,objective='power',features=0}=g;
      const game={pkg,target,low,objective,features};
      if(c.adaptive_api===1)for(const key of optionKeys)game[key]=g[key];
      return game;
    });
    return {enhanced_api:c.enhanced_api??0,adaptive_api:c.adaptive_api??0,hud_api:c.hud_api??0,
      mode:c.mode,replay:Number(c.replay),cue:c.cue ?? true,hud:c.hud??false,games};
  }
  const countOK = v => Number.isSafeInteger(v) && v >= 0;
  const fpsOK = v => v === null || (typeof v === 'number' && Number.isFinite(v) && v >= 0);
  const trackingFields = {
    tracking_state:v=>['off','identified','tracking','control_ready','effective'].includes(v),
    tracking_reason:v=>typeof v==='string'&&v.length<=80,
    fast_signal:v=>['warming','steady','single','five'].includes(v),fast_releases:countOK,
    fast_single_ratio:fpsOK,fast_five_ratio:fpsOK,
    worker_image:v=>['replaced','current','unknown'].includes(v),
    worker_pid:v=>v===null||(Number.isSafeInteger(v)&&v>1&&v<=2147483647),
    tracking_intervals:countOK, queue_fresh:v=>typeof v==='boolean', present_fresh:v=>typeof v==='boolean'
  };
  const gateFields = {
    hud_enabled: v=>typeof v==='boolean', hud_passed: v=>typeof v==='boolean',
    hud_layers: v=>countOK(v)&&v<=16,
    hud_reason: v=>['strict','none','eligible','verified','unknown_layer','geometry','modal','identity','unstable','incomplete'].includes(v),
    control_wait: v=>['observe','thermal','pressure','charging','low_battery','battery_unknown','psi_unknown','no_evidence',
      'cadence','driver','residency','tracking','external','none','stabilizing','no_headroom'].includes(v)
  };
  const adaptiveFields = {
    working_avg: v=>fpsOK(v)&&v>0, working_low: v=>fpsOK(v)&&v>0,
    auto_low: v=>typeof v==='boolean', style:styleOK, power_guard: v=>typeof v==='boolean',
    guard_reason: v=>['ok','observe','charging','low_battery','battery_unknown','pressure','psi_unknown','thermal','no_evidence','off'].includes(v),
    psi_pct: v=>fpsOK(v)&&v<=100,
    rescue_result: v=>['none','pending','improved','neutral','unconfirmed','suppressed'].includes(v),
    rescue_evaluated:countOK, rescue_improved:countOK,
    cadence_kind: v=>['unknown','uniform','fractional'].includes(v)
  };
  function logs(v) {
    if (!object(v) || typeof v.available !== 'boolean' || !Array.isArray(v.events) ||
        (!v.available && v.events.length) || v.events.some(e => !object(e) ||
          !eventNames.includes(e.event) || !(e.package === '' || pkgOK(e.package)) ||
          !(e.time_ms === null || (countOK(e.time_ms) && e.time_ms <= 8640000000000000)) ||
          !['state','phase','reason'].every(k => typeof e[k] === 'string') ||
          !fpsOK(e.avg_fps) || !fpsOK(e.low1_fps) || typeof e.active !== 'boolean' || !countOK(e.limit_count) ||
          (e.detail !== undefined && typeof e.detail !== 'string'))) throw Error('日志返回格式不符');
    return v;
  }
  // No generic command endpoint. Each argument is an exact enum, an ASCII package token, or a bounded integer.
  function command(op,args) {
    if (!args.length) {
      if (op === 'config') return bin+' config';
      if (op === 'status') return bin+' status';
      if (op === 'logs') return bin+' logs';
    }
    const [p,a,l,pref,features,auto,margin,trim,style,guard]=args;
    if(op==='set' && pkgOK(p) && goalsOK(a,l)) {
      const base=`${bin} set ${p} ${a} ${l}`;
      if(!adaptiveApi && args.length===3)return base;
      if(objectiveOK(pref)) {
        if(!adaptiveApi && args.length===4)return `${base} ${pref}`;
        if(enhancedApi && featureOK(features)) {
          const enhanced=`${base} ${pref} ${features}`;
          if(!adaptiveApi && args.length===5)return enhanced;
          if(adaptiveApi && args.length===10 && [0,1].includes(auto) && [0,1].includes(guard) && tuningOK(margin,trim,style))
            return `${enhanced} ${auto} ${margin} ${trim} ${style} ${guard}`;
        }
      }
    }
    if (op === 'del' && args.length === 1 && pkgOK(p)) return bin+' del '+p;
    if (op === 'mode' && args.length === 1 && modes.includes(p)) return bin+' mode '+p;
    if (op === 'replay' && args.length === 1 && [0,1].includes(p)) return bin+' replay '+p;
    if (op === 'cue' && args.length === 1 && [0,1].includes(p)) return p === 1 ? bin+' cue 1' : bin+' cue 0';
    if (op === 'hud' && hudConfig && args.length === 1 && [0,1].includes(p)) return p === 1 ? bin+' hud 1' : bin+' hud 0';
    throw Error('无效的命令参数');
  }
  const has = () => typeof window.kernelsu?.exec === 'function' || typeof window.ksu?.exec === 'function';
  let enhancedApi=false, adaptiveApi=false, hudConfig=null, seq=0;
  // Keep a private copy: a HUD write must leave every other setting untouched.
  function hudSnapshot({hud,...rest}) {
    return rest.hud_api===1 ? {hud,signature:JSON.stringify(rest)} : null;
  }
  async function read(op,...args) {
    const cmd = command(op,args), previous=hudConfig;
    if(op!=='status'&&op!=='logs')hudConfig=null; // failed writes require a new config handshake
    if(op==='config')enhancedApi=adaptiveApi=false;
    if (!has()) throw Error('无管理器桥接');
    const raw = await new Promise((resolve,reject) => {
      const key = '__sfas_'+Date.now().toString(36)+'_'+(++seq);
      let done = false;
      function finish(ok,v) {
        if (done) return;
        done = true; clearTimeout(timer); delete window[key];
        if (ok) resolve(v); else reject(v);
      }
      const timer = setTimeout(() => finish(false,Error('管理器响应超时')),15000);
      try {
        if (typeof window.kernelsu?.exec === 'function') Promise.resolve(window.kernelsu.exec(cmd)).then(v => finish(true,v),e => finish(false,e));
        else {
          window[key] = (errno,stdout,stderr) => finish(true,{errno,stdout,stderr});
          window.ksu.exec(cmd,'{}',key);
        }
      } catch (e) { finish(false,e); }
    });
    let out = raw;
    if (object(raw)) {
      const code = raw.errno ?? raw.code;
      if (code !== 0 && code !== '0') throw Error((typeof raw.stderr === 'string' && raw.stderr.trim().slice(0,140)) || '命令未成功');
      out = raw.stdout;
    }
    if (typeof out !== 'string' || out.length > 262144) throw Error('管理器输出无效');
    let v; try { v = JSON.parse(out); } catch { throw Error('管理器输出不是有效 JSON'); }
    if (op === 'logs') return logs(v);
    if (op === 'config') {
      const parsed=config(v);
      enhancedApi=parsed.enhanced_api===1; adaptiveApi=parsed.adaptive_api===1;
      hudConfig=hudSnapshot(parsed);
      return parsed;
    }
    if (op !== 'status') {
      const parsed=config(v), next=hudSnapshot(parsed);
      if ((parsed.adaptive_api===1)!==adaptiveApi || Boolean(previous)!==Boolean(next))throw Error('配置回执版本不符，请重新读取');
      if (op==='hud' ? next.hud!==Boolean(args[0]) || next.signature!==previous.signature : next?.hud!==previous?.hud)
        throw Error('浮条设置与保存回执不一致，请重新读取');
      if(op==='set' && args.length>=5){
        const [p,a,l,obj,mask,auto,margin,trim,style,guard]=args,g=parsed.games.find(it=>it.pkg===p);
        if(parsed.enhanced_api!==1||!g||g.target!==a||g.low!==l||g.objective!==obj||g.features!==mask||
           (args.length===10 && (g.auto_low!==Boolean(auto)||g.margin_x10!==margin||g.trim_pm!==trim||
             g.style!==style||g.power_guard!==Boolean(guard))))
          throw Error('游戏设置与保存回执不一致，请重新读取');
      }
      hudConfig=next;
      return parsed;
    }
    if (!object(v) || typeof v.state !== 'string' || !v.state.length) throw Error('状态返回格式不符');
    for(const [key,valid] of Object.entries(trackingFields)) {
      if(v[key]!==undefined&&!valid(v[key]))throw Error('接管状态返回格式不符：'+key);
    }
    for(const [key,valid] of Object.entries(gateFields)) {
      if(v[key]!==undefined&&!valid(v[key]))throw Error('状态返回格式不符：'+key);
    }
    // Enhanced status fields are optional for old daemons; validate only when present.
    for(const [key,valid] of Object.entries(adaptiveFields)) {
      if(v[key]!=null&&!valid(v[key]))throw Error('动态状态返回格式不符：'+key);
    }
    if (v.features != null && !featureOK(v.features)) throw Error('状态返回格式不符');
    if (v.pid_output != null && !(typeof v.pid_output==='number' && Number.isFinite(v.pid_output) && v.pid_output>=-1 && v.pid_output<=1)) throw Error('状态返回格式不符');
    if (v.submit_match != null && typeof v.submit_match!=='boolean') throw Error('状态返回格式不符');
    if (v.queue_state != null && typeof v.queue_state!=='string') throw Error('状态返回格式不符');
    return v;
  }
  window.SmartFAS=Object.freeze({has,read,pkgOK,goalsOK,objectiveOK});
})();
