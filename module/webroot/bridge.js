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
    'observe_ready','cpu_applied','window','holding','cue','session_end','recovery','game_identity','frame_wait','assist','gear'];
  function config(c) {
    if (!object(c) || !modes.includes(c.mode) || ![true,false,0,1].includes(c.replay) ||
        (c.cue !== undefined && typeof c.cue !== 'boolean') || !Array.isArray(c.games) ||
        (c.enhanced_api !== undefined && c.enhanced_api !== 1) ||
        c.games.length > 32 || (!c.games.length && c.mode !== 'off') ||
        c.games.some(g => !object(g) || !pkgOK(g.pkg) || !goalsOK(g.target,g.low) ||
          (g.objective!==undefined && !objectiveOK(g.objective)) ||
          (c.enhanced_api===1 ? !featureOK(g.features) : g.features!==undefined) ||
          (g.features!==undefined && (g.features & 2) && !(g.features & 1))) ||
        new Set(c.games.map(g => g.pkg)).size !== c.games.length) throw Error('配置返回格式不符');
    const games=c.games.map(({pkg,target,low,objective='power',features=0}) => ({pkg,target,low,objective,features}));
    return {enhanced_api:c.enhanced_api===1?1:0,mode:c.mode,replay:Number(c.replay),cue:c.cue ?? true,games};
  }
  const countOK = v => Number.isSafeInteger(v) && v >= 0;
  const fpsOK = v => v === null || (typeof v === 'number' && Number.isFinite(v) && v >= 0);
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
    const [p,a,l,pref,features]=args;
    if(op==='set' && pkgOK(p) && goalsOK(a,l)) {
      if(args.length===3)return `${bin} set ${p} ${a} ${l}`;
      if(args.length===4 && objectiveOK(pref))return `${bin} set ${p} ${a} ${l} ${pref}`;
      // Enhanced API is explicit: one atomic write, never sent to a legacy backend.
      if(args.length===5 && apiVersionOK() && objectiveOK(pref) && featureOK(features) && (!(features&2) || !!(features&1)))
        return `${bin} set ${p} ${a} ${l} ${pref} ${features}`;
    }
    if (op === 'del' && args.length === 1 && pkgOK(p)) return bin+' del '+p;
    if (op === 'mode' && args.length === 1 && modes.includes(p)) return bin+' mode '+p;
    if (op === 'replay' && args.length === 1 && [0,1].includes(p)) return bin+' replay '+p;
    if (op === 'cue' && args.length === 1 && [0,1].includes(p)) return p === 1 ? bin+' cue 1' : bin+' cue 0';
    throw Error('无效的命令参数');
  }
  const has = () => typeof window.kernelsu?.exec === 'function' || typeof window.ksu?.exec === 'function';
  let enhancedApi = false;
  const apiVersionOK = () => enhancedApi;
  let seq = 0;
  async function read(op,...args) {
    const cmd = command(op,args);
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
      const parsed=config(v); enhancedApi=parsed.enhanced_api===1; return parsed;
    }
    if (op !== 'status') {
      const parsed=config(v);
      if(op==='set' && args.length===5){
        const [p,a,l,obj,mask]=args,g=parsed.games.find(it=>it.pkg===p);
        if(parsed.enhanced_api!==1||!g||g.target!==a||g.low!==l||g.objective!==obj||g.features!==mask)
          throw Error('游戏设置与保存回执不一致，请重新读取');
      }
      return parsed;
    }
    if (!object(v) || typeof v.state !== 'string' || !v.state.length) throw Error('状态返回格式不符');
    // Enhanced status fields are optional for old daemons; validate only when present.
    if (v.features !== undefined && !featureOK(v.features)) throw Error('状态返回格式不符');
    if (v.pid_output != null && !(typeof v.pid_output==='number' && Number.isFinite(v.pid_output) && v.pid_output>=-1 && v.pid_output<=1)) throw Error('状态返回格式不符');
    if (v.submit_match != null && typeof v.submit_match!=='boolean') throw Error('状态返回格式不符');
    if (v.queue_state != null && typeof v.queue_state!=='string') throw Error('状态返回格式不符');
    return v;
  }
  window.SmartFAS=Object.freeze({has,read,pkgOK,goalsOK,objectiveOK});
})();
