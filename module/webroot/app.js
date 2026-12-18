(() => {
'use strict';
const api=window.SmartFAS, $=id=>document.getElementById(id);
const put=(id,s)=>{$(id).textContent=s;};
function el(tag,text){const e=document.createElement(tag); e.textContent=text; return e;}
const preview=!api.has(), modeLabel={off:'关闭',observe:'观察',control:'控制'};
let cfg=null,busy=false,opened=false,editing=null,pending=null,logsRequested=false,logText='';
function note(s,error=false){put('linkNote',s);$('linkNote').classList.toggle('error',error);}
function logsNote(s,error=false){put('logsNote',s);$('logsNote').classList.toggle('error',error);}
const styleNames={safe:'保守',balanced:'自适应',sport:'性能优先'};
const styleHelp={safe:'最多下调一档，不救火。',balanced:'最多下调三档，可短时救火。',sport:'最多下调一档，可短时救火。'};
const defaults={auto_low:false,margin_x10:0,trim_pm:0,style:'balanced',power_guard:true};
const featureDraft=()=>Number($('featureAssist').checked)+2*Number($('featureGear').checked)+4*Number($('featureQueue').checked);
const custom=g=>Object.keys(defaults).some(k=>g[k]!==defaults[k]);
function loadOptions(g=defaults){
  $('autoLow').checked=g.auto_low;$('powerGuard').checked=g.power_guard;
  $('margin').value=(g.margin_x10/10).toFixed(1);$('trim').value=g.trim_pm;$('style').value=g.style;
}
function optionsDraft(){
  return {auto_low:$('autoLow').checked,margin_x10:Number($('margin').value)*10,
    trim_pm:$('trim').valueAsNumber,style:$('style').value,power_guard:$('powerGuard').checked};
}
function summarize(){
  const bits=featureDraft(),g=optionsDraft(),preset=cfg?.adaptive_api===1&&custom(g);
  put('featureSummary',(bits?featureText(bits):'关闭')+(preset?(bits&1?' · 已自定义':' · 有动态预设'):''));
  put('advancedSummary',`${styleNames[g.style]||'请选择'} · ${g.auto_low?'自动':'手动'} Low`);
  put('styleHelp',styleHelp[g.style]||'请选择调频风格。');
}
function lock(){
  const no=busy||!cfg||preview, full=cfg&&cfg.games.length===32;
  for(const id of ['pkg','avg','low','objective','mode','replay']) $(id).disabled=busy;
  $('connect').disabled=busy||preview; $('refresh').disabled=busy||!opened||preview;
  $('refreshLogs').disabled=busy||!opened||preview; $('copyLogs').disabled=busy||!logText;
  $('saveGame').disabled=no||(full&&!editing); $('cancelEdit').disabled=busy;
  for(const id of ['featureAssist','featureGear','featureQueue']) $(id).disabled=no||cfg.enhanced_api!==1;
  $('featureGear').disabled=$('featureAssist').disabled||!$('featureAssist').checked;
  const supported=cfg?.adaptive_api===1;
  $('advanced').hidden=!supported;$('adaptiveHint').hidden=supported;
  put('adaptiveHint',!cfg?'连接并读取配置后可查看支持的设置。':cfg.enhanced_api===1?'当前版本不支持动态高级设置。':'当前版本不支持游戏增强。');
  for(const id of ['autoLow','margin','trim','style','powerGuard','resetAdvanced'])$(id).disabled=no||!supported;
  if(cfg&&!supported)loadOptions();
  summarize();
  $('removeYes').disabled=no; $('removeNo').disabled=busy;
  $('saveMode').disabled=no||$('mode').value===cfg?.mode;
  $('saveReplay').disabled=no||$('replay').value===String(cfg?.replay);
  $('cue').disabled=no; $('saveCue').disabled=no||$('cue').checked===cfg?.cue;
  $('hudSettings').hidden=cfg?.hud_api!==1;
  $('hud').disabled=no||cfg.hud_api!==1;
  $('saveHud').disabled=$('hud').disabled||$('hud').checked===cfg?.hud;
  for(const b of $('games').querySelectorAll('button')) b.disabled=no;
}
const maps={state:{not_started:'暂无运行快照',stale:'运行快照已过期',off:'已关闭',observe:'观察中',waiting:'等待游戏或样本',blocked:'条件未满足',tuning:'调校中',hold:'保持候选',released:'已释放',stopped:'已停止',idle:'空闲'},phase:{waiting_driver_events:'等待驱动事件',observation:'观察',baseline:'基线',coarse_down:'粗调上限',fine_up:'细调上限',floor_up:'调整下限',verify:'复核',recover:'恢复',cooldown:'冷却',hold:'保持',restore:'还原'},grade:{none:'尚无结论',fps_feasible:'仅确认帧率达标',measured_among_tested:'已测试候选中有可比的功耗实测'},reason:{no_active_profile:'模式关闭或无游戏配置',no_driver_events:'未取得驱动事件',baseline_fail:'基线未达标',thermal_limit:'达到温控阈值',budget:'已用完测试预算',target_not_confirmed:'尚未确认达标',session_closed:'会话结束'}};
Object.assign(maps.phase,{same_limits_recheck:'保持原频限，重看一窗',floor_reference_a:'A · 回到参考下限',floor_repeat_b:'B · 重复试升同一下限'});
Object.assign(maps.reason,{regular_cadence_below_target:'呈现节奏规则但低于目标，暂不抬频',floor_benefit_unproven:'本轮抬下限的收益未获证实',pacing_changed:'帧节奏或两次对照不一致',sustained_shortfall:'连续两个短窗严重欠帧，已让回',foreground_unproven:'不能确认游戏独占前台',no_fresh_frames:'没有新呈现帧',energy_conditions_changed:'电池测量条件已变，归还原频限'});
Object.assign(maps.reason,{
  not_allowlisted:'前台应用未加入白名单',foreground_overlay:'前台有遮挡，仅观察',layer_unproven:'不能确认游戏呈现层',warmup:'等待连续的新呈现帧',
  ring_discontinuity:'呈现帧序列中断，等待重建样本',system_read_failed:'读取系统前台或帧数据失败',
  too_few_contiguous_frames:'未收集到足够连续的呈现帧',no_snapshot:'暂无守护快照',
  config_invalid:'配置无效，未启用调频',configuration_or_lifecycle_changed:'配置或模块运行状态已改变',
  other_foreground:'游戏已离开前台',foreground_or_driver_lost:'前台或驱动证据中断',
  display_or_layer_changed:'显示刷新条件或游戏呈现层已变化',state_changed:'运行条件已改变',
  platform_changed:'设备运行条件已改变',topology_or_native_opps_missing:'无法确认 CPU 策略或原厂频点',
  cpu_online_changed:'在线 CPU 核心发生变化',thermal:'达到温控阈值',thermal_status_unknown:'无法确认温控状态',
  thermal_band_changed:'温控档位发生变化',battery_temperature_high:'电池温度过高',battery_temperature_drift:'电池温度变化过大',
  external:'检测到外部频限接管',external_policy_change:'外部改变了 CPU 频限，模块让位',
  policy_read_failed:'无法读取 CPU 上下限',policy_write_failed:'写入 CPU 上下限失败',policy_readback_mismatch:'CPU 上下限读回与预期不一致',
  driver_read_failed:'驱动报频中断',outside_snapshot:'候选频限不在原始允许范围内',
  boot_id_unavailable:'无法确认本次开机标识',journal_io:'无法读写频限恢复记录',journal_invalid:'频限恢复记录无效',
  restore_unconfirmed:'无法确认原频限已恢复',bad_present_interval:'呈现帧时间间隔无效',noncontiguous_window:'连续帧样本中断',
  window_overflow:'帧窗样本超出上限',bad_windows:'没有足够的合格窗口',metrics_error:'无法计算帧率指标',
  tuner_init_error:'调校器初始化失败',candidate_error:'无法取得候选频限',candidate_invalid:'候选频限无效',
  tuner_rejected_window:'调校器拒绝了此帧窗',hold_fps_lost:'保持档不能继续满足帧率目标',
  snapshot_stale:'运行快照已过期',status_stale:'运行快照已过期',stale_snapshot:'运行快照已过期',
  service_stopped:'守护进程已停止',session_ended:'本轮会话结束',stopped:'模块已停止',complete:'本轮调校完成'
});
maps.event={service_started:'守护已启动',service_stopped:'守护已停止',mode_changed:'调校模式变更',waiting:'等待运行条件',session_begin:'游戏会话开始',observe_ready:'已进入观察',cpu_applied:'CPU 频限读回确认',window:'帧窗记录',holding:'进入保持阶段',cue:'系统轻提示结果',session_end:'游戏会话结束',recovery:'频限恢复检查',assist:'动态调频辅助',gear:'自动帧率换挡'};
Object.assign(maps.phase,{adaptive:'动态调频'});
Object.assign(maps.event,{tracking:'开始只读跟踪',control_ready:'通过调频前置检查',fast_release:'帧预算告警，已归还自身上限',rebase:'排除外部变化的非主簇',guard:'动态保护检查',rescue:'短时救火评估'});
Object.assign(maps.reason,{guard_blocked:'动态保护条件未满足',node_identity_changed:'频限节点身份已改变',unverified_journal:'频限恢复记录未通过核验'});
maps.guard={ok:'保护条件满足',observe:'仅观察',charging:'正在充电',low_battery:'电量不高于 15%',battery_unknown:'电池状态未知',pressure:'系统压力过高',psi_unknown:'PSI 未确认',thermal:'温控限制',no_evidence:'证据不足',off:'未启用'};
maps.rescue={none:'尚无评估',pending:'等待评估',improved:'观察到改善',neutral:'未见明显改善',unconfirmed:'未确认',suppressed:'已抑制'};
maps.cadence={unknown:'未确认',uniform:'均匀节奏',fractional:'分数节奏'};
Object.assign(maps.reason,{assist_evidence_lost:'动态调频证据中断',adaptive_unavailable:'自动换挡不可用'});
const assistLabels={off:'关闭',observe:'仅观察',replay:'固定回放 · 原搜索',learning:'采集基线',steady:'保持',ease:'下调一档上限',boost:'解除自设上限',rescue:'超大核短时救火',recover:'归还原频限',waiting:'等待有效样本'};
const queueLabels={off:'关闭',waiting:'等待',attached:'已附着',ready:'就绪',stale:'已过期',denied:'被拒绝',unsupported:'不支持',identity_lost:'身份丢失',missing_symbol:'缺少符号',unavailable:'不可用',invalid:'无效',read_error:'读取失败'};
const featureNames={1:'动态调频',2:'自动换挡',4:'提交帧观测'};
maps.cue={none:'未触发',pending:'等待首次调频核验',posted:'已发送',unavailable:'无法发送系统提示',off:'已关闭'};
maps.pacing={unknown:'—',stable:'达标',isolated_tail:'慢帧集中在一段',mixed_tail:'慢帧分散',persistent_late:'持续欠帧或反复慢帧',regular_below_target:'规则低节奏（原因未知）',pacing_shift:'窗内节奏改变'};
maps.response={none:'尚未试升',testing:'正在单簇对照',reproduced:'两次试升均出现帧率改善',not_reproduced:'未复现改善',driver_unconfirmed:'本窗缺目标域报频，不作判断',interrupted:'试验被中断，未作结论'};
const val=v=>typeof v==='string'&&v.length?v.slice(0,280):'—';
const localized=(group,v)=>typeof v==='string'&&Object.prototype.hasOwnProperty.call(maps[group],v)?maps[group][v]:val(v);
const number=(v,d=0)=>typeof v==='number'&&Number.isFinite(v)&&v>=0&&(d||Number.isSafeInteger(v))?String(d?Number(v.toFixed(d)):v):'—';
const objectiveLabel={power:'最低功耗',efficiency:'能效优先'};
const signed=v=>typeof v==='number'&&Number.isFinite(v)&&v>=-1&&v<=1?String(Number(v.toFixed(3))):'—';
const featureText=v=>Number.isSafeInteger(v)&&v>=0&&v<=7?[1,2,4].filter(bit=>v&bit).map(bit=>featureNames[bit]).join('、')||'关闭':'—';
Object.assign(maps.grade,{efficiency_compared:'每帧能量改善已复现'});
maps.energy={none:'—',not_replay:'普通对局，不参与排名',observe_only:'仅观察，不试档',no_comparable_pair:'没有同组的另一合格候选',power_first:'最低功耗候选胜出',efficiency_win:'两轮均减少每帧能量且通过功耗护栏',power_guard:'能效档超功耗护栏，保留低功耗参考',noise_tie:'差异未超噪声或未复现',energy_not_verified:'当前没有可用的复核结论'};
maps.source={none:'—',battery_power_now:'电池 power_now',battery_current_voltage:'电池电流 × 电压',battery_current_voltage_calibrated_ma:'校准为 mA 的电池电流 × 电压'};
function showRows(id,rows){
  const dl=$(id);dl.replaceChildren();
  for(const [label,value] of rows)dl.append(el('dt',label),el('dd',value));
}
function showEnergy(x){
  const source=localized('source',x.window_source);
  const knownSource=source!=='—'&&Object.prototype.hasOwnProperty.call(maps.source,x.window_source);
  const positive=v=>typeof v==='number'&&Number.isFinite(v)&&v>0;
  const obs=v=>knownSource&&positive(v)?number(v,2):'—';
  const verified=v=>positive(v)?number(v,2):'—';
  showRows('energyWindow',[
    ['采样阶段',localized('phase',x.window_phase)],['来源',knownSource?source:'—'],['功耗（mW）',obs(x.window_power_mw)],['总能量（mJ）',obs(x.window_energy_mj)],
    ['每帧（mJ/帧）',obs(x.window_mj_per_frame)],['每焦耳（帧/J）',obs(x.window_frames_per_joule)]
  ]);
  showRows('energyVerified',[
    ['游戏偏好',api.objectiveOK(x.objective)?objectiveLabel[x.objective]:'—'],
    ['判定',localized('energy',x.energy_reason)],['选中档功耗（mW）',verified(x.verified_power_mw)],
    ['同组低功耗参考（mW）',verified(x.reference_power_mw)],
    ['每帧（mJ/帧）',verified(x.verified_mj_per_frame)],['每焦耳（帧/J）',verified(x.verified_frames_per_joule)]
  ]);
}
function reason(v){
  if(v==='none'||v==='ok')return '—';
  if(typeof v==='string'&&v.startsWith('ebpf_attach_failed'))return 'eBPF 附着失败'+val(v.slice('ebpf_attach_failed'.length)).replace(/^—$/,'');
  return localized('reason',v);
}
const staleStatus=s=>[s.state,s.phase,s.reason].some(v=>['stale','snapshot_stale','status_stale','stale_snapshot'].includes(v));
const gateLabel=gate=>{
  if(gate==='overlay')return '有遮挡';
  if(gate==='clear')return '未检测到遮挡';
  if(gate==='unconfirmed')return '未确认';
  return '未知';
};
const hudReasons={
  strict:'严格模式，存在遮挡时仅观察',none:'未发现需要兼容的浮条',eligible:'发现可兼容的浮条，尚未放行',
  verified:'工具层已核验',unknown_layer:'存在未知浮层',geometry:'浮层位置或大小不符合要求',modal:'存在抢焦点或模态窗口',
  identity:'窗口身份无法核实',unstable:'窗口状态不稳定',incomplete:'浮层证据不完整'
};
const waitReasons={
  observe:'当前为观察模式',thermal:'温控限制',pressure:'系统压力过高',charging:'正在充电，仅放电时允许调频',
  low_battery:'电量过低',battery_unknown:'电池状态未确认',psi_unknown:'系统压力（PSI）未确认',no_evidence:'控制证据不足',
  cadence:'呈现节奏尚不满足调频条件',driver:'等待驱动报频',residency:'等待有效的 CPU 驻留样本',tracking:'正在跟踪帧率表现',
  external:'检测到外部频限控制',stabilizing:'等待样本稳定',no_headroom:'当前没有可调频限余量'
};
function freshGate(s){
  return s.service_alive===true&&!staleStatus(s)&&Number.isSafeInteger(s.status_age_ms)&&s.status_age_ms>=0&&s.status_age_ms<=2000&&
    ['waiting','observe','tuning','hold','blocked'].includes(s.state)&&['clear','overlay','unconfirmed'].includes(s.control_gate);
}
function showGate(s){
  const fresh=freshGate(s), clear=fresh&&s.control_gate==='clear';
  const passed=clear&&s.hud_passed===true&&s.hud_enabled!==false;
  const label=s.control_gate==='clear'&&s.hud_passed===true?'未确认':gateLabel(s.control_gate);
  put('controlGate',passed?'已核验的工具层 · 放行':label);
  const details=[];
  if(fresh){
    if(typeof s.hud_enabled==='boolean')details.push('浮条兼容'+(s.hud_enabled?'已开启':'已关闭'));
    if(Number.isSafeInteger(s.hud_layers))details.push(`浮层 ${s.hud_layers} 层`);
    if(passed)details.push('仅通过前台核验，调频另看频限读回');
    else if(s.hud_reason&&s.hud_reason!=='verified')details.push(hudReasons[s.hud_reason]);
    if(s.control_gate==='overlay'&&s.hud_reason==='eligible'&&s.hud_enabled===false&&cfg?.hud_api===1)
      details.push('可在运行设置中手动开启兼容');
  }
  if(fresh&&typeof s.tracking_state==='string'){
    const names={identified:'已识别游戏',tracking:'正在跟踪',control_ready:'控制就绪',effective:'读回已生效',off:'未跟踪'};
    let phase=names[s.tracking_state]||'未确认';
    if(s.tracking_state==='effective'&&!(clear&&s.effective===true&&s.applied_bound_count>0&&['tuning','hold'].includes(s.state)))phase='等待频限读回';
    if(s.tracking_state==='control_ready'&&(!clear||!['tuning','hold'].includes(s.state)))phase='正在跟踪';
    details.push(`接管阶段：${phase}`);
    if(Number.isSafeInteger(s.tracking_intervals)&&s.tracking_intervals>0)details.push(`呈现间隔 ${s.tracking_intervals}`);
    if(s.queue_fresh===true)details.push('有提交活动，不代表实际呈现');
  }
  put('hudNote',details.join(' · '));$('hudNote').hidden=!details.length;
  const wait=clear&&s.effective===false&&s.applied_bound_count===0&&waitReasons[s.control_wait];
  put('controlWait',wait?`前台已通过，尚无差异频限：${wait}。`:'');$('controlWait').hidden=!wait;
}
function liveResult(s){
  if(!s)return ['未确认','尚未取得后端核验结果。'];
  if(s.worker_image==='replaced')return ['旧进程残留','磁盘文件已更新，运行进程仍是旧版。请先完成服务交接。'];
  if(s.service_alive===false)return ['未运行','守护进程当前不在运行；历史快照不能证明调频生效，也不能证明频限已恢复。'];
  if(staleStatus(s))
    return ['证据已过期','运行快照已过期，不能确认 CPU 频限仍由模块控制。请刷新再核验。'];
  if(s.service_alive!==true)return ['未确认','后端未确认守护进程当前在运行。'];
  if(s.state==='not_started')return ['未确认','守护进程已运行，但尚无运行快照。请刷新再核验。'];
  if(s.control_gate==='overlay')return ['仅观察','前台有遮挡，不判为调频生效。'];
  const gateReport=s.hud_passed!==undefined||s.hud_enabled!==undefined||s.hud_reason!==undefined||s.hud_layers!==undefined||s.control_wait!==undefined;
  const confirmed=Number.isSafeInteger(s.applied_bound_count)&&s.applied_bound_count>0&&s.applied_bound_count<=32&&
    ['tuning','hold'].includes(s.state)&&s.control_gate!=='unconfirmed'&&
    (gateReport ? freshGate(s)&&s.control_gate==='clear' : s.status_age_ms===undefined||
      Number.isSafeInteger(s.status_age_ms)&&s.status_age_ms>=0&&s.status_age_ms<=2000);
  if(s.effective===true)return confirmed&&(s.tracking_state===undefined||s.tracking_state==='effective')
    ? ['已生效','读取时已确认模块仍持有与原始值不同的 CPU 频限（下限或上限）。']
    : ['未确认','本次未报告可核验的差异频限项。'];
  if(s.tracking_state==='control_ready'&&s.effective===false&&s.applied_bound_count===0&&freshGate(s)&&s.control_gate==='clear'&&['tuning','hold'].includes(s.state))return ['控制就绪','前置检查已通过，尚无差异频限。'];
  if(s.state==='observe'||s.phase==='observation')return ['仅观察','只采集数据，不调整 CPU 频限。'];
  if(s.state==='off')return ['未启用','模式关闭或没有有效的游戏配置。'];
  if(s.effective!==false)return ['未确认','没有可用的当前频限核验；快照可能已过期或本次读回未获确认。'];
  if(s.state==='released'||s.phase==='restore'||s.phase==='cooldown')return ['已让位','本次未确认持有差异频限。请查看下方原因。'];
  if(s.state==='blocked')return ['条件未满足','本次未确认调频生效。请查看下方原因。'];
  if(s.phase==='baseline')return ['仅基线','正在测量原始档，尚未应用差异频限。'];
  if(s.state==='waiting'||s.phase==='waiting_driver_events')return ['等待条件','在前台、呈现帧及驱动证据满足之前，不会判为生效。'];
  if(s.applied_bound_count!==0)return ['未确认','当前调频证据已过期，或频限读回未获确认。请刷新再核验。'];
  return ['未生效','读取时没有确认模块持有与原始值不同的 CPU 频限。'];
}
const idNames={not_sampled:'未采样',not_target:'当前不是白名单游戏',unknown:'缺少焦点证据',process_unconfirmed:'进程归属未确认'};
const frameNames={ok:'已取得连续呈现帧',not_sampled:'未采样',modal_or_unknown_overlay:'有模态或未确认的遮挡，未采帧'};
const stageName=v=>typeof v!=='string'?'未报告':Object.prototype.hasOwnProperty.call(frameNames,v)?frameNames[v]:Object.prototype.hasOwnProperty.call(maps.reason,v)?maps.reason[v]:'未知阶段';
Object.assign(maps.event,{game_identity:'已识别白名单游戏进程',frame_wait:'游戏帧采样未就绪'});
Object.assign(maps.reason,{modal_or_unknown_overlay:'遮挡类型未确认，暂停采帧'});
function identityConfirmed(s){return s&&s.app_identity==='confirmed'&&s.app_identity_source==='visible_apps_pid'&&api.pkgOK(s.app_identity_package)&&Number.isSafeInteger(s.app_identity_pid)&&s.app_identity_pid>0&&Number.isSafeInteger(s.app_identity_age_ms)&&s.app_identity_age_ms>=0&&s.app_identity_age_ms<=2200;}
function identityText(s){
  if(!s||s.service_alive!==true||staleStatus(s)||s.state==='not_started')return '未报告';
  const fresh=[s.app_identity_age_ms,s.status_age_ms].every(v=>Number.isSafeInteger(v)&&v>=0)&&s.app_identity_age_ms+s.status_age_ms<=2200;
  if(!fresh)return s.app_identity===undefined?'未报告':'未确认';
  if(s.app_identity==='confirmed'&&s.app_identity_source==='visible_apps_pid'&&api.pkgOK(s.app_identity_package)&&cfg?.games.some(g=>g.pkg===s.app_identity_package)&&Number.isSafeInteger(s.app_identity_pid)&&s.app_identity_pid>0)
    return `已识别 ${s.app_identity_package} · PID ${s.app_identity_pid}`;
  return Object.prototype.hasOwnProperty.call(idNames,s.app_identity)?idNames[s.app_identity]:'未确认';
}
function showVisit(s){
  const x=s?.last_game;
  const ok=x&&cfg?.games.some(g=>g.pkg===x.pkg)&&api.pkgOK(x.pkg)&&Number.isSafeInteger(x.pid)&&x.pid>0&&Number.isSafeInteger(x.time_ms)&&x.time_ms>0&&x.time_ms<=8640000000000000&&typeof x.applied_seen==='boolean';
  put('lastGameSummary',ok?x.pkg:(s?.last_game===null?'尚无通过进程核验的白名单游戏记录。':'未提供可核验的历史。'));
  showRows('lastGameDetails',ok?[
    ['最近记录时间',new Date(x.time_ms).toLocaleString('zh-CN',{hour12:false})],['当时的 PID',String(x.pid)],
    ['帧采样',stageName(x.frame_status)],['控制条件',gateLabel(x.control_gate)],['该次是否曾确认改频',x.applied_seen?'是 · 有差异读回':'未记录到差异读回']
  ]:[]);
}
// The daemon retains snapshots for 5 s, but a control proof is valid for at most 2 s.
function currentDynamic(x,features){
  if(!(features&1)||cfg?.adaptive_api!==1||cfg.replay||x.status_age_ms>2000)return false;
  const game=cfg.games.find(g=>g.pkg===x.package);
  if(!game||game.features!==features||x.foreground_recognized!==true||x.frame_status!=='ok')return false;
  if(x.app_identity!==undefined&&(!identityConfirmed(x)||x.app_identity_package!==x.package))return false;
  const control=cfg.mode==='control'&&x.state==='tuning'&&x.phase==='adaptive'&&
    !['off','replay','observe'].includes(x.assist_action);
  const observing=cfg.mode==='observe'&&x.state==='observe'&&x.phase==='observation'&&
    x.assist_action==='observe'&&x.effective===false;
  if(!control&&!observing)return false;
  if(!(x.effective===true&&Number.isSafeInteger(x.applied_bound_count)&&x.applied_bound_count>0||
      x.effective===false&&x.applied_bound_count===0))return false;
  return (x.requested_fps==null||x.requested_fps===game.target)&&
    ['auto_low','style','power_guard'].every(k=>x[k]==null||x[k]===game[k]);
}
function showDynamic(x,features){
  const rows=[];
  if(currentDynamic(x,features)){
    const add=(label,key,format)=>{if(x[key]!=null)rows.push([label,format(x[key])]);};
    add('均帧保护线','working_avg',v=>number(v,2)+' FPS');
    add('1% Low 保护线','working_low',v=>number(v,2)+' FPS');
    add('Low 方式','auto_low',v=>v?'自动推导':'手动目标');
    add('调频风格','style',v=>styleNames[v]);
    add('呈现节奏类型','cadence_kind',v=>localized('cadence',v));
    add('仅放电时调频','power_guard',v=>v?'开启':'关闭');
    add('保护检查','guard_reason',v=>localized('guard',v));
    add('系统压力 PSI','psi_pct',v=>number(v,2)+'%');
    add('救火结果','rescue_result',v=>localized('rescue',v));
    if(x.rescue_evaluated!=null||x.rescue_improved!=null)
      rows.push(['评估 / 改善次数',number(x.rescue_evaluated)+' / '+number(x.rescue_improved)]);
  }
  showRows('adaptiveFacts',rows);$('adaptivePanel').hidden=!rows.length;
}
function showStatus(s,msg){
  const x=s&&s.state!=='not_started'?s:{};
  const [effect,note]=liveResult(s);
  put('identityProof',identityText(s));
  put('frameProof',s?.service_alive===true&&!staleStatus(s)?stageName(x.frame_status):'未报告');
  showVisit(s);
  const foreground=s&&s.service_alive!==false&&!staleStatus(s)?x:{};
  const recognized=foreground.foreground_recognized;
  const gate=foreground.control_gate;
  const overlay=gate==='overlay';
  put('serviceLive',s?.worker_image==='replaced'?'旧进程残留':s?.service_alive===true?'运行中':s?.service_alive===false?'未运行':'未知');
  put('foregroundProof',recognized===true?'已识别':recognized===false?'未识别':'未知');
  showGate(foreground);
  $('foregroundNote').hidden=!overlay;
  put('foregroundNote',overlay?(recognized===true?'游戏前台已识别 · 仅观察。':'前台有遮挡 · 仅观察。')+'可收起 Scene 帧率浮窗或游戏工具面板；如果还有系统遮挡，仍只观察。':'');
  put('effective',effect);put('effectiveNote',note);
  put('snapshot',msg); for(const [id,k] of [['mean','avg_fps'],['tail','low1_fps'],['power','battery_mw']]) put(id,number(x[k],2));
  const state=s?.state==='waiting'&&recognized===true?'等待呈现样本':localized('state',s?.state);
  const liveAssist=s?.service_alive===true&&!staleStatus(x)&&['tuning','hold','observe'].includes(x.state)&&x.control_gate==='clear';
  const features=liveAssist&&Number.isSafeInteger(x.features)?x.features:undefined;
  showDynamic(x,features);
  const facts=[['状态',state],['原因',reason(x.reason)],['游戏包',val(x.package)],['阶段',localized('phase',x.phase)],['证据等级',localized('grade',x.grade)],['帧 / 窗口',number(x.frames)+' / '+number(x.windows)],['eBPF 附着',x.ebpf_attached===true?'已附着':x.ebpf_attached===false?'未附着':'—'],['单调时间（ns）',number(x.monotonic_ns)]];
  facts.unshift(['快照年龄（ms，读取时）',number(s?.status_age_ms,2)],['已核验差异频限项',number(s?.applied_bound_count)],['本会话系统提示',localized('cue',s?.cue)],['会话 ID',typeof s?.session_id==='number'?number(s.session_id):val(s?.session_id)]);
  const observed=typeof x.median_present_ms==='number'&&Number.isFinite(x.median_present_ms);
  facts.push(['呈现节奏',localized('pacing',x.pacing)],['帧间隔中位数（ms）',number(x.median_present_ms,2)],['慢帧分布',observed&&Number.isInteger(x.tail_quarters)&&x.tail_quarters>=0&&x.tail_quarters<=4?`${x.tail_quarters} / 4 段`:'—'],['单簇试升',localized('response',x.floor_response)],['最近试验域',Number.isSafeInteger(x.trial_policy)&&x.trial_policy>=0?'policy'+x.trial_policy:'—'],['试验 / 复现',number(x.floor_trials)+' / '+number(x.floor_reproduced)]);
  if(freshGate(x)&&x.worker_image==='current'&&Number.isSafeInteger(x.worker_pid))facts.unshift(['守护 PID',String(x.worker_pid)]);
  if(freshGate(x)&&x.fast_signal!==undefined&&x.features&1&&x.phase==='adaptive'){
    const label={warming:'预热',single:'单帧超预算',five:'五帧超预算',steady:'未触发'};
    facts.push(['快速反馈',label[x.fast_signal]||'—'],['本批单帧峰值 / 预算',number(x.fast_single_ratio,2)],['本批五帧峰值 / 预算',number(x.fast_five_ratio,2)],['已归还自设上限次数',number(x.fast_releases)]);
  }
  showRows('facts',facts);
  showRows('enhancedFacts',features===undefined?[]:[
    ['本局增强',featureText(features)],['动态调频',assistLabels[x.assist_action]||'—'],
    ['设定均帧目标',number(x.requested_fps,2)],['当前调频目标',number(x.effective_fps,2)],
    ['换挡次数',number(x.gear_changes)],['主簇策略',val(x.main_policy)],['主簇运行占比（%）',number(x.main_share_pct,2)],
    ['超大核策略',val(x.prime_policy)],['PID 输出（-1..1）',signed(x.pid_output)],
    ['救火次数',number(x.rescue_count)],['queueBuffer',queueLabels[x.queue_state]||val(x.queue_state)],
    ['提交尝试 / 秒',number(x.submit_fps,2)],['提交与呈现速率接近',typeof x.submit_match==='boolean'?(x.submit_match?'是':'否'):'—']
  ]);
  showEnergy(x);
  const list=$('policies');list.replaceChildren();const rows=Array.isArray(x.policy_limits_khz)?x.policy_limits_khz:[], events=Array.isArray(x.driver_events_by_policy)?x.driver_events_by_policy:[];
  for(let i=0;i<Math.min(256,Math.max(rows.length,events.length));i++){
    const p=rows[i], id=p?number(p.policy):'—';
    list.append(el('li',`${id==='—'?'策略序号 '+(i+1):'policy'+id} · 下限 ${number(p?.min)} / 上限 ${number(p?.max)} kHz · 驱动事件 ${number(events[i])}`));
  }
  if(!list.children.length)list.append(el('li','尚无策略或驱动事件报告。'));
}
const eventTimeFormat=new Intl.DateTimeFormat('zh-CN',{year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit',hour12:false});
function showLogs(events){
  const list=$('logsList'), fragment=document.createDocumentFragment(), lines=[];
  for(const e of events.slice().reverse()){
    const date=e.time_ms===null?null:new Date(e.time_ms), stamp=date?eventTimeFormat.format(date):'时间未记录';
    const item=el('li',''), head=el('div',''), time=el(date?'time':'span',stamp);
    time.className='timestamp';if(date)time.dateTime=date.toISOString();
    head.className='timeline-head';head.append(el('b',localized('event',e.event)),time);item.append(head);
    const fields=[];
    if(e.package)fields.push(e.package);
    if(e.state)fields.push(localized('state',e.state));
    if(e.phase)fields.push(localized('phase',e.phase));
    const why=reason(e.reason);
    if(why!=='—')fields.push('原因：'+why);
    const readings=[];
    if(e.avg_fps!==null)readings.push(`平均 ${number(e.avg_fps,2)} FPS`);
    if(e.low1_fps!==null)readings.push(`1% Low ${number(e.low1_fps,2)} FPS`);
    if(e.active||e.limit_count>0)readings.push(`频限项 ${number(e.limit_count)}`);
    const detail=typeof e.detail==='string'?e.detail.slice(0,280):'';
    for(const text of [fields.join(' · '),readings.join(' · '),detail])if(text)item.append(el('p',text));
    const timing=date?`${stamp} (${date.toISOString()})`:stamp;
    lines.push([timing,localized('event',e.event),...fields,...readings.filter(v=>!v.startsWith('频限项')),
      `active=${e.active} · 频限项 ${number(e.limit_count)}`,detail].filter(Boolean).join(' · '));
    fragment.append(item);
  }
  list.replaceChildren(fragment);logText=lines.join('\n');$('logText').value=logText;$('manualCopy').hidden=true;
}
async function readLogs(){
  logsRequested=true;$('logsList').setAttribute('aria-busy','true');logsNote('正在读取运行日志…');
  try{
    const result=await api.read('logs');showLogs(result.events);
    if(!result.available)logsNote('设备尚无可用日志。守护进程记录事件后可再刷新。');
    else if(!result.events.length)logsNote('日志可读，暂无事件。');
    else logsNote(`已读取 ${result.events.length} 条事件 · 最新在前`);
  }catch(e){showLogs([]);logsNote('未取得日志：'+errorText(e)+'。可点击“刷新日志”重试。',true);}
  finally{$('logsList').setAttribute('aria-busy','false');}
}
async function refreshLogs(){
  if(busy||!opened||preview)return;
  busy=true;lock();try{await readLogs();}finally{busy=false;lock();}
}
async function copyLogs(){
  if(!logText||busy)return;
  const text=logText;
  try{
    if(navigator.clipboard){await navigator.clipboard.writeText(text);if(text===logText&&!busy)logsNote('日志已复制。');return;}
  }catch{}
  if(text!==logText||busy)return;
  $('manualCopy').hidden=false;$('logText').focus();$('logText').select();
  try{if(document.execCommand('copy')){$('manualCopy').hidden=true;$('copyLogs').focus();logsNote('日志已复制。');return;}}catch{}
  logsNote('无法自动复制，已选中日志文本。请长按或用键盘复制。');
}
function formNote(s,error=false){put('formNote',s);$('formNote').classList.toggle('error',error);}
function clearEditor(){editing=null;$('pkg').readOnly=false;$('editor').reset();$('featureAssist').checked=false;$('featureGear').checked=false;$('featureQueue').checked=false;loadOptions();$('cancelEdit').hidden=true;put('formTitle','添加游戏');put('saveGame','添加游戏');for(const id of ['pkg','avg','low']) $(id).removeAttribute('aria-invalid');formNote('单位 FPS；两项目标均为整数。');}
function closeDelete(){pending=null;$('removeBox').hidden=true;}
function render(){
  const list=$('games');list.replaceChildren();put('count',(cfg?cfg.games.length:'—')+' / 32');
  const hudSaved=cfg?.hud_api===1?` · 浮条兼容${cfg.hud?'已开启':'已关闭'}`:'';
  put('savedSettings',cfg?`设备已保存：${modeLabel[cfg.mode]} · ${cfg.replay?'训练场 / 固定回放':'普通对局'} · 系统轻提示${cfg.cue?'已开启':'已关闭'}${hudSaved}`:'尚未读取设备设置。');
  $('hud').checked=cfg?.hud===true;
  if(!cfg||!cfg.games.length)list.append(el('li',cfg?'白名单为空，可在下方添加首个游戏。':'连接后显示设备白名单。'));
  if(cfg){
    $('mode').value=cfg.mode;$('replay').value=String(cfg.replay);$('cue').checked=cfg.cue;
    for(const g of cfg.games){const item=el('li',''), text=el('div',''), actions=el('div','');item.className='game';actions.className='actions';text.append(el('b',g.pkg),el('small',`目标平均 ${g.target} FPS · 1% Low ${g.low} FPS`),el('small',`达标后 · ${objectiveLabel[g.objective]}`));
      text.append(el('small',`增强 · ${featureText(g.features)}`));
      for(const action of ['修改','删除']){const b=el('button',action);b.type='button';b.setAttribute('aria-label',action+' '+g.pkg);actions.append(b);
        b.onclick=()=>{if(busy||!cfg)return;closeDelete();
          if(action==='删除'){pending=g.pkg;put('removeName','删除 '+g.pkg+'？');$('removeBox').hidden=false;$('removeNo').focus();}
          else{clearEditor();editing=g.pkg;$('pkg').value=g.pkg;$('pkg').readOnly=true;$('avg').value=g.target;$('low').value=g.low;$('objective').value=g.objective;
            $('featureAssist').checked=!!(g.features&1);$('featureGear').checked=!!(g.features&2);$('featureQueue').checked=!!(g.features&4);loadOptions(g);
            $('cancelEdit').hidden=false;put('formTitle','修改游戏设置');put('saveGame','保存修改');lock();$('avg').focus();}
        };
      }item.append(text,actions);list.append(item);
    }
    for(const o of $('mode').options)o.disabled=o.value!=='off'&&!cfg.games.length;
  }
  lock();
}
const errorText=e=>String(e?.message||e||'未知错误').slice(0,160);
async function status(){try{const s=await api.read('status');showStatus(s,'读取于 '+new Date().toLocaleTimeString()+' · 仅代表该次读取');}catch(e){showStatus(null,'未取得状态：'+errorText(e));}}
let keepDraft=false, pendingSettings=null;
function settingsDraft(){
  return {
    mode:$('mode').value!==cfg.mode?$('mode').value:null,
    replay:$('replay').value!==String(cfg.replay)?$('replay').value:null,
    cue:$('cue').checked!==cfg.cue?$('cue').checked:null,
    hud:cfg.hud_api===1&&$('hud').checked!==cfg.hud?$('hud').checked:null
  };
}
function restoreSettings(draft,applied){
  if(applied!=='mode'&&draft.mode&&(draft.mode==='off'||cfg.games.length))$('mode').value=draft.mode;
  if(applied!=='replay'&&draft.replay!==null)$('replay').value=draft.replay;
  if(applied!=='cue'&&draft.cue!==null)$('cue').checked=draft.cue;
  if(applied!=='hud'&&cfg.hud_api===1&&draft.hud!==null)$('hud').checked=draft.hud;
}
async function connect(){if(busy||preview)return;busy=true;opened=true;cfg=null;closeDelete();if(!keepDraft)clearEditor();render();put('linkState','正在读取');note('只读取模块数据。');showStatus(null,'等待读取状态。');
  try{cfg=await api.read('config');put('linkState','已连接管理器');put('connect','重读配置');
    if(keepDraft){
      const p=$('pkg').value;
      editing=cfg.games.some(g=>g.pkg===p)?p:null;
      $('pkg').readOnly=Boolean(editing);$('cancelEdit').hidden=!editing;
      put('formTitle',editing?'修改游戏设置':'添加游戏');put('saveGame',editing?'保存修改':'添加游戏');
      note('设备配置已重读，编辑草稿已保留。');
    }else note('设备配置已读取；更改需单独确认。');
    keepDraft=false;render();
    if(pendingSettings){restoreSettings(pendingSettings);pendingSettings=null;}
    await status();}
  catch(e){put('linkState','配置不可用');note('未取得配置：'+errorText(e)+'。请检查模块后重读。',true);await status();}
  finally{
    try{if(!$('logsPanel').hidden&&(!logsRequested||!$('logsList').hasChildNodes()))await readLogs();}
    finally{busy=false;lock();}
  }
}
async function mutate(op,...args){if(busy||!cfg||preview)return;busy=true;lock();note('正在保存，请稍候…');
  const draft=settingsDraft(),featureBits=featureDraft(),advanced=optionsDraft();
  try{
    if(op==='set' && cfg.adaptive_api===1) args=[args[0],args[1],args[2],args[3],featureBits,advanced.auto_low?1:0,advanced.margin_x10,advanced.trim_pm,advanced.style,advanced.power_guard?1:0];
    else if(op==='set' && cfg.enhanced_api===1) args=[args[0],args[1],args[2],args[3],featureBits];
    cfg=await api.read(op,...args);if(op==='set'||(op==='del'&&editing===args[0]))clearEditor();closeDelete();render();
    restoreSettings(draft,op);
    put('linkState','已连接管理器');
    if(cfg.hud_api===1)showStatus(null,'配置已改变，请刷新状态重新核验。');
    if(op==='hud'){
      note(`浮条兼容已${cfg.hud?'开启':'关闭'}。调校模式和保护值未改变。`);
    }else note(op==='cue'?`系统轻提示已${cfg.cue?'开启':'关闭'}，运行日志不受此设置影响。`:`已保存：${cfg.games.length} 个游戏，${modeLabel[cfg.mode]}模式，${cfg.replay?'训练场 / 固定回放':'普通对局'}。`);
  }catch(e){
    pendingSettings=draft;keepDraft=op==='set'||op==='hud'||editing!==null||Boolean($('pkg').value);
    cfg=null;closeDelete();render();showStatus(null,'写入结果未确认，请重读配置。');
    put('linkState','写入结果未确认');note('请先重读配置，再决定是否重试：'+errorText(e),true);
  }
  finally{busy=false;lock();}
}
$('connect').onclick=connect;$('refresh').onclick=async()=>{if(busy||!opened||preview)return;busy=true;lock();showStatus(null,'正在核验并读取运行快照…');try{await status();}finally{busy=false;lock();}};
$('refreshLogs').onclick=refreshLogs;$('copyLogs').onclick=copyLogs;
$('mode').onchange=lock;$('replay').onchange=lock;$('cue').onchange=lock;
$('featureAssist').onchange=()=>{if(!$('featureAssist').checked)$('featureGear').checked=false;lock();};
$('featureGear').onchange=lock;$('featureQueue').onchange=lock;
$('saveMode').onclick=()=>{if(cfg&&($('mode').value==='off'||cfg.games.length))mutate('mode',$('mode').value);};
$('saveReplay').onclick=()=>{const v=$('replay').value;if(v==='0'||v==='1')mutate('replay',Number(v));};
$('saveCue').onclick=()=>{if(cfg&&$('cue').checked!==cfg.cue)mutate('cue',$('cue').checked?1:0);};
$('hud').onchange=lock;
$('saveHud').onclick=()=>{if(cfg?.hud_api===1&&$('hud').checked!==cfg.hud)mutate('hud',$('hud').checked?1:0);};
$('editor').onsubmit=e=>{e.preventDefault();if(busy||preview||!cfg)return;
  const p=$('pkg').value, a=$('avg').value, l=$('low').value;
  for(const id of ['pkg','avg','low']) $(id).removeAttribute('aria-invalid');
  function fail(id,s){formNote(s,true);$(id).setAttribute('aria-invalid','true');$(id).focus();}
  if(!api.pkgOK(p)||editing&&editing!==p)return fail('pkg','包名须为以点分隔的英文标识；每段以字母开头，只能包含字母、数字或下划线，最长 200 字符。');
  if(!editing&&cfg.games.some(g=>g.pkg===p))return fail('pkg','此游戏已存在，请点列表中的“修改”。');
  if(!editing&&cfg.games.length>=32)return fail('pkg','已到 32 个游戏上限，请先删除一个配置。');
  const digits=v=>v.length>0&&v.length<=3&&!/[^0-9]/.test(v);
  if(!digits(a)||Number(a)<15||Number(a)>240)return fail('avg','目标平均帧率须是 15–240 的整数。');
  if(!digits(l)||!api.goalsOK(Number(a),Number(l)))return fail('low','1% Low 须是 5 至目标平均帧率之间的整数。');
  const preference=$('objective').value;
  if(!api.objectiveOK(preference))return fail('objective','请选择一种有效的选档偏好。');
  if(cfg.adaptive_api===1){const o=optionsDraft();if(!Number.isInteger(o.margin_x10)||o.margin_x10<0||o.margin_x10>30)return fail('margin','余量须为 0.0–3.0 FPS，按 0.1 步进。');if(!Number.isInteger(o.trim_pm)||o.trim_pm<-50||o.trim_pm>10)return fail('trim','微调须为 −50 至 +10 的整数。');}
  mutate('set',p,Number(a),Number(l),preference);
};
$('resetAdvanced').onclick=()=>{loadOptions();summarize();};
$('autoLow').onchange=summarize;$('margin').oninput=summarize;$('trim').oninput=summarize;$('style').onchange=summarize;$('powerGuard').onchange=summarize;
$('cancelEdit').onclick=()=>{clearEditor();lock();$('pkg').focus();};
$('removeYes').onclick=()=>{if(pending&&cfg?.games.some(g=>g.pkg===pending))mutate('del',pending);};
$('removeNo').onclick=()=>{const b=Array.from($('games').querySelectorAll('button')).find(e=>e.getAttribute('aria-label')==='删除 '+pending);closeDelete();b?.focus();};
const panels=[['settingsTab','settings'],['statusTab','runtime'],['logsTab','logsPanel']];
for(const [id,to] of panels)$(id).onclick=()=>{
  for(const [button,panel] of panels){$(panel).hidden=panel!==to;$(button).setAttribute('aria-pressed',String(panel===to));}
  if(to==='logsPanel'&&!logsRequested)refreshLogs();
};
render();showStatus(null,preview?'预览模式：未读取设备，不显示模拟实测值。':'尚未读取设备。');
if(preview){put('linkState','浏览器预览');note('无管理器桥接：不读取设备，也不会保存。');logsNote('浏览器预览未连接管理器，不显示设备日志。');}
})();
