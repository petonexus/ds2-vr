'use strict';
const $ = id => document.getElementById(id);
const key = document.querySelector('meta[name=token]').content;
const say = (message, warn=false, lang=document.documentElement.lang) => {
  const box=$('message'), focused=document.activeElement===box;
  box.lang=lang; box.textContent=message;
  box.classList.toggle('warn',warn);
  if (focused && !message && !busy) focusNotice();
};
let state, pt = document.querySelector('meta[name=language]').content === 'pt-BR', busy = false, dirty = false, selected = 'home', loadingGuide = 0;
let needsCheck = false;
const t = (en, br) => pt ? br : en;
let measurePage='', cancelledHere=false, checkCancel=false;
async function streamed(response,update) {
  const reader=response.body.getReader(), decoder=new TextDecoder('utf-8',{fatal:true});
  let pending='', result;
  for (;;) {
    const {value,done}=await reader.read();
    if (done) break;
    const lines=(pending+decoder.decode(value,{stream:true})).split('\n');
    pending=lines.pop();
    for (const line of lines) {
      const item=JSON.parse(line);
      if (result) throw Error('connection');
      if (item.stage) update(item);
      else result=item;
    }
  }
  // A disconnected stream may stop after a perfectly valid progress line, before the result.
  if (pending+decoder.decode() || typeof result?.ok!=='boolean') throw Error('connection');
  return result;
}
async function api(action, args={}, keepalive=false, update=null) {
  const headers={'Content-Type':'application/json','X-DS2VR':key};
  if(update) headers.Accept='application/x-ndjson';
  // Never time out a backup or installation. A lost status or cancellation reply must
  // release the UI even if the server sent headers and then stopped sending the body.
  const bounded=!keepalive && ['busy','state','measure-cancel','measure-pulse'].includes(action);
  const controller=bounded || update ? new AbortController() : null;
  let timer=bounded ? setTimeout(()=>controller.abort(),action==='state'?20000:8000) : null;
  let answer;
  try {
    const response=await fetch('action',{method:'POST',keepalive,headers,signal:controller?.signal,body:JSON.stringify({...args,action})});
    if (!response.ok) throw Error('connection');
    answer=update ? await streamed(response,item=>{
      update(item);
      // Launch comes after backup, verification and the handoff to Windows.
      // Bound only the final state read, never the copying or installation.
      if (item.stage==='launch' && timer===null) timer=setTimeout(()=>controller.abort(),20000);
    }) : await response.json();
  } catch { throw Error('connection'); }
  finally { if(timer!==null) clearTimeout(timer); }
  if (!answer.ok) throw Error(answer.error);
  return answer;
}
function explain(error) {
  const errors = {
    connection:t('Lost contact with the Player. Check again to see the current state. If needed, reopen DS2 VR Player.exe.',
      'Perda de contato com o Player. Confira de novo para ver o estado atual. Se necessário, reabra DS2 VR Player.exe.'),
    occupied:t('A version.dll is already present. Check again to identify it before installing.',
      'Já existe uma version.dll. Confira de novo para identificá-la antes de instalar.'),
    'verify-install':t('Could not confirm the installed DLL. Check the game folder before retrying.',
      'Não foi possível confirmar a DLL instalada. Confira a pasta do jogo antes de tentar de novo.'),
    'verify-remove':t('Could not confirm removal. Wait a moment, then choose Check again.',
      'Não foi possível confirmar a remoção. Aguarde um instante e clique em Conferir de novo.'),
    foreign:t('The DLL could not be verified. Check again. The file was left in place.',
      'Não foi possível confirmar a DLL. Confira de novo. O arquivo foi preservado.'),
    running:t('Could not confirm the game is closed. Check DS2.exe.','Não foi possível confirmar se o jogo fechou. Confira o DS2.exe.'),
    opening:t('A launch was already requested. Check Steam and wait.','Já há um pedido de abertura. Confira o Steam e aguarde.'),
    'launcher-busy':t('Another launcher window is finishing an action. Try again in a moment.','Outra janela do launcher está concluindo uma operação. Tente novamente em instantes.'),
    'launch-state':t('Cannot verify the request to start the game. Check the launcher data folder.','Falha ao conferir o pedido de abertura. Confira a pasta de dados do launcher.'),
    'measure-request':t('The measurement could not be started. Check the launcher data folder.','Falha ao iniciar a medição. Confira a pasta de dados do launcher.'),
    'measure-ended':t('This measurement is no longer active here.','Esta medição não está mais ativa nesta página.'),
    'measure-cancel-failed':t('Could not confirm cancellation. Check progress and retry if still active.',
      'Não foi possível confirmar o cancelamento. Confira o andamento e tente de novo se a medição continuar.'),
    'measure-mode':t('Measurement requires Native Framegen on a GeForce card.','A medição requer Native Framegen em uma GeForce.'),
    'measure-save':t('Choose Play now. After your first save, close the game and return here to calibrate.',
      'Escolha Jogar agora. Depois do primeiro salvamento, feche o jogo e volte aqui para calibrar.'),
    'measure-simulator':t('Calibration is unavailable in the simulator. Use a headset to compare scales.',
      'Calibração indisponível no simulador. Use o visor para comparar as escalas.'),
    'measure-stale':t('The measurement or picture changed. Check again before deciding.',
      'A medição ou a imagem mudou. Confira de novo antes de decidir.'),
    'measure-receipt':t('The suggestion was applied. Could not save the confirmation. Check your settings.',
      'Sugestão aplicada. Falha ao gravar a confirmação. Confira seus ajustes.'),
    version:t('The game version is not supported. Check the folder.','Versão do jogo sem suporte. Confira a pasta.'),
    path:t('Choose a local folder without links.','Escolha uma pasta local sem links.'),
    'steam-location':t('Choose the installation shown in Steam under Installed Files.','Escolha a instalação exibida em Arquivos instalados no Steam.'),
    'game-changed':t('The game folder changed in another tab. Check again and review the location before continuing.',
      'A pasta do jogo mudou em outra aba. Confira de novo e verifique o local antes de continuar.'),
    'missing-documents':t('Cannot verify Documents for this Windows profile. Reopen the Player from the account you use to play.',
      'Falha ao conferir Documentos neste perfil do Windows. Reabra o Player na conta em que você joga.'),
    'report-folder':t('Cannot verify a safe local desktop and data folder. You can save a local report from the VR panel.',
      'Falha ao verificar a área de trabalho local e a pasta de dados. Você pode salvar um relatório local no painel VR.'),
    'report-write':t('Could not save the ZIP. Check free space and desktop permissions before trying again.',
      'Falha ao salvar o ZIP. Confira o espaço em disco e as permissões da área de trabalho antes de tentar de novo.'),
    'saves-unavailable':t('Cannot verify saves. Close the game and wait for Steam to sync. If Documents moved, reopen the launcher.',
      'Falha ao conferir os saves. Feche o jogo e aguarde a sincronização do Steam. Se Documentos mudou de local, reabra o launcher.'),
    'saves-unverified':t('No local progress found. Check Steam sync and your saves in Documents before continuing.','Nenhum progresso local encontrado. Confira a sincronização do Steam e seus saves em Documentos antes de continuar.'),
    'external-frames':t('OFXR is enabled for DS2. Choose Disable in the tray and exit OFXR, or save Native without Framegen under Picture.',
      'OFXR ativado para o DS2. Escolha Disable na bandeja e saia do OFXR ou salve Nativo sem Framegen em Imagem.'),
    backup:t('Backup failed. Check disk space and try again.','Falha na cópia dos saves. Confira o espaço em disco e tente de novo.'),
    changed:t('Saves changed during backup. Wait for Steam and retry.','Os saves mudaram durante a cópia. Aguarde o Steam e tente de novo.'),
    read:t('Cannot read a required file. Check permissions and try again.','Falha ao ler um arquivo necessário. Confira as permissões e tente de novo.'),
    write:t('Cannot save. Check permissions and disk space.','Falha ao gravar. Confira permissões e espaço em disco.'),
    runtime:t('Select an OpenXR runtime in the headset app.','Escolha o OpenXR no aplicativo do visor.'),
    steam:t('Start Steam and try again.','Abra o Steam e tente de novo.'),
    profile:t('Could not read fit.json. Your settings are intact. Check file permissions and reopen the Player.',
      'Falha ao ler fit.json. Seus ajustes foram preservados. Confira as permissões do arquivo e reabra o Player.'),
    choice:t('Check the selected options.','Confira as opções escolhidas.'),
    changedrecord:t('Recording preference changed or could not be read. Check the Problems tab before you play.','A opção de gravação mudou ou não pôde ser lida. Confira a aba Problemas antes de jogar.'),
    changedfit:t('Settings changed in VR. Reload this page before editing.','Os ajustes mudaram no VR. Atualize a página antes de editar.')
  };
  return errors[error.message] || t('Could not finish. Reopen DS2 VR Player.exe and retry.','Não foi possível concluir. Reabra DS2 VR Player.exe e tente de novo.');
}
// A key held across an asynchronous operation must not activate the next button.
document.addEventListener('keydown',event=>{
  if (event.repeat && (event.key==='Enter' || event.key===' ') && event.target instanceof HTMLButtonElement)
    event.preventDefault();
});
// A background refresh may disable or hide the focused control without
// running task(). Let a deliberate move to another control take precedence.
document.addEventListener('focusout',({target,relatedTarget})=>{
  if (busy || relatedTarget || target===document.body) return;
  queueMicrotask(()=>{
    if (!busy && document.activeElement===document.body &&
        (!target.isConnected || target.disabled || !target.getClientRects().length)) restoreFocus(target);
  });
});
function restoreFocus(source) {
  if (document.activeElement!==document.body && document.activeElement!==source) return;
  if (!state || needsCheck) return $('recheck').focus();
  if (!source || source===document.body) return;
  if (source.id==='install' && state.installed===1) return $('calibration-title').focus();
  if (source.isConnected && !source.disabled && source.getClientRects().length) return source.focus();
  // Land on information, never a replacement action such as Play now, Remove or Install.
  focusNotice();
}
function focusNotice() {
  if ($('message').textContent) return $('message').focus();
  if (!$('steam-timeout').hidden) return $('steam-timeout').focus();
  if ($('blocker').textContent) return $('blocker').focus();
  document.querySelector('[data-view][aria-current]')?.focus();
}
async function task(fn) {
  if (busy) return;
  const source=document.activeElement;
  busy = true;
  document.body.classList.add('busy');
  document.querySelector('main').inert=true;
  for(const button of document.querySelectorAll('footer button')) button.disabled=true;
  $('steam-timeout').hidden=true;
  $('blocker').textContent='';
  try { await fn(); }
  catch (error) { say(explain(error),true); }
  finally {
    busy=false;
    document.body.classList.remove('busy');
    document.querySelector('main').inert=!state;
    $('recheck').disabled=false;
    if(state) activity(state);
    else $('recheck').hidden=false;
    restoreFocus(source);
  }
}
function language() {
  document.documentElement.lang = pt ? 'pt-BR' : 'en';
  $('language').value = document.documentElement.lang;
  document.querySelectorAll('[data-pt]').forEach(node=>{
    if (!node.dataset.en) node.dataset.en = node.textContent;
    node.textContent = t(node.dataset.en,node.dataset.pt);
  });
  reportNotice();
}
function edit() { dirty=true; ultraPreview(); closePreview(); say(''); actions(state); measurement(state); }
function select(group,index) {
  [...$(group).children].forEach((button,i)=>{
    button.classList.toggle('on',i===index);
    button.setAttribute('aria-pressed',String(i===index));
  });
  $(group).dataset.value = index;
}
const conflictMessage = () => explain(Error('external-frames'));
const layerWarning = () =>
  t('OFXR may load even if the DS2 profile is off. To use Native Framegen, choose Disable in the tray and exit OFXR.',
    'O OFXR pode carregar mesmo com o perfil do DS2 desligado. Para usar Native Framegen, escolha Disable na bandeja e saia do OFXR.');
const scaleKey = () => $('frames').value==='0'?'own_scale':'other_scale';
const recording = data => data.record_unavailable?'unknown':data.always?'2':data.record?'1':'0';
// In the same order as the Player's graphics array. Keep the choices when Ultra is off.
const graphicsFields=[...document.querySelectorAll('#graphics-fields [data-graphic]')];
for (const field of graphicsFields) {
  if (!field.options.length) for (const level of $('graphics-level').options) {
    if (!level.disabled) field.add(level.cloneNode(true));
  }
  field.onchange=()=>{graphicsSummary();edit();};
}
function graphicsSummary() {
  const level=$('graphics-level'), first=graphicsFields[0].value;
  level.value=graphicsFields.every(field=>field.value===first) ? first : 'custom';
}
function graphicsValues(values) {
  graphicsFields.forEach((field,index)=>field.value=String(values?.[index]??0));
  graphicsSummary();
}
$('graphics-level').onchange=()=>{
  graphicsValues(graphicsFields.map(()=>$('graphics-level').value));
  edit();
};
function vrChoices() {
  return {frames:+$('frames').value,picture:+$('forms').dataset.value,quality:+$('quality').dataset.value,
    ...scales,preferred_hz:+$('preferred-hz').value,triple:$('triple').checked,quad80:$('quad80').checked};
}
// The map indexes the physical sources for the 13 actions, in the same order as core.
// The right Index trackpad is an optional eighth button, not an extra action.
const controlKeys=['L_MenuButton','L_ThumbstickClick','R_ThumbstickClick','R_PrimaryButton','R_SecondaryButton',
  'L_PrimaryButton','L_SecondaryButton','L_Trigger','R_Trigger','L_Squeeze','R_Squeeze','L_Thumbstick','R_Thumbstick'];
const controlProfiles=['/interaction_profiles/oculus/touch_controller','/interaction_profiles/valve/index_controller'];
const controlGroup=i=>i<7 || i===13?0:i<11?1:2;
const originalControls=()=>controlKeys.map((_,i)=>i);
const controlLabels=()=>[
  t('VR panel / game menu','Painel VR / menu do jogo'),t('Sprint','Correr'),t('Jump','Pular'),
  t('Confirm / pick up','Confirmar / pegar'),t('Back / cancel','Voltar / cancelar'),t('Interact','Interagir'),
  t('Draw / holster weapon','Sacar / guardar arma'),t('Aim / brake','Mirar / frear'),t('Fire / accelerate','Disparar / acelerar'),
  t('Hold with left hand','Segurar com a mão esquerda'),t('Hold with right hand','Segurar com a mão direita'),
  t('Walk / navigate','Andar / navegar'),t('Turn / crouch','Girar / agachar')];
let lastInputs=-1;
const inputMask=profile=>lastInputs>=0 && ((lastInputs>>14)&1)===profile?lastInputs:-1;
const touchFallback=profile=>profile && inputMask(profile)>=0 && !(lastInputs&32768);
function controlSources(index) {
  const touch=!index || touchFallback(index);
  return [
    touch?t('Left Menu','Menu esquerdo'):t('Press left trackpad','Pressão no trackpad esquerdo'),
    t('Left stick click (L3)','L3 · Clique no analógico esquerdo'),t('Right stick click (R3)','R3 · Clique no analógico direito'),
    t('Right A','A direito'),t('Right B','B direito'),
    touch?t('Left X','X esquerdo'):t('Left A','A esquerdo'),touch?t('Left Y','Y esquerdo'):t('Left B','B esquerdo'),
    t('Left trigger','Gatilho esquerdo'),t('Right trigger','Gatilho direito'),
    t('Left Grip','Grip esquerdo'),t('Right Grip','Grip direito'),
    t('Left stick','Analógico esquerdo'),t('Right stick','Analógico direito'),
    ...(index?[t('Press right trackpad','Pressão no trackpad direito')]:[])];
}
function validControls(map,profile) {
  return Array.isArray(map) && map.length===controlKeys.length && new Set(map).size===map.length &&
    controlKeys.every((_,i)=>Number.isInteger(map[i]) && map[i]>=0 && map[i]<13+profile && controlGroup(i)===controlGroup(map[i]));
}
function swapControl(map,i,source) {
  const next=map.slice(), other=map.indexOf(source);
  if (other>=0) next[other]=map[i];
  next[i]=source;
  return next;
}
function controlPaths(index) {
  const path=(side,key)=>'/user/hand/'+side+'/input/'+key;
  const left=key=>path('left',key), right=key=>path('right',key);
  return [left(index?'trackpad/force':'menu/click'),left('thumbstick/click'),right('thumbstick/click'),
    right('a/click'),right('b/click'),left(index?'a/click':'x/click'),left(index?'b/click':'y/click'),
    left('trigger/value'),right('trigger/value'),left('squeeze/value'),right('squeeze/value'),left('thumbstick'),right('thumbstick'),
    ...(index?[right('trackpad/force')]:[])];
}
function decodeControls(text) {
  const data=JSON.parse(text), profile=controlProfiles.indexOf(data?.profile), bindings=data?.bindings;
  if (profile<0 || !['ds2vr.controls.v1','ds2vr.controls.preview.v1'].includes(data.schema) ||
      !bindings || Object.keys(bindings).length!==controlKeys.length) throw Error('profile');
  const paths=controlPaths(profile), map=controlKeys.map(key=>paths.indexOf(bindings[key]));
  if (!validControls(map,profile)) throw Error('bindings');
  return {profile,map};
}
function encodeControls(profile,map) {
  const paths=controlPaths(profile);
  return JSON.stringify({schema:'ds2vr.controls.v1',profile:controlProfiles[profile],
    bindings:Object.fromEntries(controlKeys.map((key,i)=>[key,paths[map[i]]]))},null,2)+'\n';
}
let controls={profile:0,maps:[originalControls(),originalControls()]};
const controlHistory=[];
function suggestRecovery(mask,map,names) {
  // Never take an input from another essential action. Try an unused Index pad first.
  const button=$('control-recover');
  button.hidden=true;
  button.onclick=null;
  $('control-effect').textContent='';
  if (mask<0) return;
  const available=i=>!!(mask & (1<<i));
  const target=[0,3,4].find(i=>!available(map[i]));
  if (target===undefined) return;
  const spare=names.findIndex((_,i)=>controlGroup(i)===0 && available(i) && !map.includes(i));
  const donor=[1,2].find(i=>available(map[i]));
  if (spare<0 && donor===undefined) return;
  const source=spare<0?map[donor]:spare;
  const input=source===1?'L3':source===2?'R3':names[source];
  const action=target===0?'Menu':target===3?t('Confirm','Confirmar'):t('Back','Voltar');
  button.textContent=t('Try ','Usar ')+input+t(' for ',' para ')+action;
  $('control-effect').textContent=spare>=0?t('This input is free.','Essa entrada está livre.'):
    donor===1?t('Swing both arms to sprint. The vehicle dismantling shortcut will be unavailable.',
      'Para correr, balance os dois braços. O atalho para desmontar veículos ficará indisponível.'):
      t('Raise both arms to jump. The vehicle dismantling shortcut will be unavailable.',
      'Para pular, levante os dois braços. O atalho para desmontar veículos ficará indisponível.');
  button.onclick=()=>{assignControl(target,source);$('bind-'+target).focus?.();};
  button.hidden=false;
}
function controlFields() {
  const {profile,maps}=controls, map=maps[profile];
  return {control_profile:profile,control_map:map,control_other:maps[1-profile],menu_button:map[0]<=2?map[0]:0};
}
function refreshControls(note='') {
  const {profile,maps}=controls, map=maps[profile], names=controlSources(profile), labels=controlLabels();
  const custom=map.some((v,i)=>v!==i);
  $('control-profile').value=String(profile);
  $('control-summary').textContent=(custom?t('Custom','Personalizado'):t('Preset','Perfil original'))+
    ' · '+(profile?'Valve Index':'Meta Quest');
  $('control-advice').textContent=profile?
    t('For Valve Index controllers, including with a Pimax headset. Press the trackpad firmly. If OpenXR only exposes Touch inputs, select Meta Quest.',
      'Use com controles Index, inclusive em um visor Pimax. Pressione o trackpad com firmeza. Se o OpenXR só reconhecer entradas Touch, escolha Meta Quest.'):
    t('Use for Touch controllers or Touch emulation on other headsets. If your buttons have different names, check their OpenXR bindings. If Menu is reserved, try L3 or R3.',
      'Use com controles Touch ou com a emulação de Touch em outros visores. Se os botões tiverem outros nomes, confira o mapeamento no OpenXR. Se o sistema reservar o Menu, experimente L3 ou R3.');
  $('control-undo').disabled=!controlHistory.length;
  $('control-reset').disabled=!custom;
  const mask=inputMask(profile), missing=[];
  map.forEach((source,i)=>{
    const field=$('bind-'+i);
    field.replaceChildren(...names.flatMap((name,j)=>controlGroup(i)===controlGroup(j)?[new Option(name,String(j))]:[]));
    field.value=String(source);
    $('bind-name-'+i).textContent=labels[i];
    $('bind-row-'+i).dataset.changed=String(source!==i);
    const absent=mask>=0 && !(mask & (1<<source));
    $('bind-row-'+i).dataset.missing=String(absent);
    if (absent) missing.push(names[source]+' → '+labels[i]);
  });
  const fallback=touchFallback(profile);
  suggestRecovery(mask,map,names);
  $('control-live').className=fallback || missing.length?'small warn':'small';
  $('control-live').textContent=mask<0?'':t('Last OpenXR session · ','Última sessão OpenXR · ')+
    (fallback?t('Left trackpad unavailable. Try Meta Quest (Touch). ','Trackpad esquerdo indisponível. Experimente Meta Quest (Touch). '):'')+
    (missing.length?t('Inputs unavailable · ','Entradas indisponíveis · ')+missing.join(' / '):
      t('All assigned inputs were available. Presses were not tested.','Todas as entradas escolhidas estavam disponíveis. Os cliques não foram testados.'));
  // Keep the Home shortcut in sync even if a custom assignment uses a fourth button.
  const menu=$('menu-button');
  menu.replaceChildren(...[0,1,2,...(map[0]>2?[map[0]]:[])].map(i=>new Option(names[i],String(i))));
  menu.value=String(map[0]);
  const reserved=map.indexOf(0);
  const risk=(profile && !fallback) || reserved<=0 || (mask>=0 && !(mask&1))?'':t('If your headset reserves Left Menu, you cannot use this shortcut for “',
      'Se o visor reservar o Menu esquerdo, você perde o atalho para “')+labels[reserved]+'”. '+
    ([1,2].includes(reserved)?t('Gestures still work, but taking vehicles apart requires both buttons. ',
      'Os gestos continuam disponíveis, mas desmontar veículos exige os dois botões. '):'');
  $('menu-button-help').textContent=risk+t('Tap for the VR panel or hold for the game menu on foot. Save and restart the game.',
    'A pé, toque para abrir o painel VR ou segure para o menu do jogo. Salve e reabra o jogo.');
  const lost=mask>=0 && [1,2].some(i=>!(mask & (1<<map[i])));
  $('control-warning').className=$('menu-button-help').className=risk || lost?'small warn':'small';
  $('control-warning').textContent=lost?t('You can still sprint and jump with gestures. The vehicle dismantling shortcut is unavailable.',
    'Você ainda pode correr e pular por gestos. O atalho para desmontar veículos fica indisponível.'):
    risk+t('Take vehicles apart · ','Desmontar veículos · ')+names[map[1]]+' + '+names[map[2]];
  if (missing.length) $('menu-button-help').textContent+=t(' Check unavailable inputs under Controls.',' Confira as entradas indisponíveis em Controles.');
  $('control-status').textContent=note;
}
function changeControls(profile,map,note) {
  if (!validControls(map,profile)) return;
  if (profile!==controls.profile || map.some((v,i)=>controls.maps[profile][i]!==v)) {
    controlHistory.push(controls);
    if (controlHistory.length>50) controlHistory.shift();
    const maps=controls.maps.slice();
    maps[profile]=map;
    controls={profile,maps};
    edit();
  }
  refreshControls(note);
}
function assignControl(i,source) {
  const {profile,maps}=controls, map=maps[profile], other=map.indexOf(source);
  const names=controlSources(profile), labels=controlLabels();
  const note=labels[i]+' → '+names[source]+(other>=0?' · '+labels[other]+' → '+names[map[i]]:'');
  changeControls(profile,swapControl(map,i,source),note);
}
function setControllerChoices(data) {
  $('vr-controller-compatibility').checked=!!data.vr_controller_compatibility;
  lastInputs=Number.isInteger(data.control_inputs)?data.control_inputs:-1;
  const profile=data.control_profile===1?1:0, maps=[originalControls(),originalControls()];
  if (validControls(data.control_map,profile)) maps[profile]=data.control_map.slice();
  else if ([1,2].includes(data.menu_button)) maps[profile]=swapControl(maps[profile],0,data.menu_button);
  if (validControls(data.control_other,1-profile)) maps[1-profile]=data.control_other.slice();
  controls={profile,maps};
  controlHistory.length=0;
  refreshControls();
  // The Guide describes saved choices until the Player confirms a save.
  $('guide-menu-button').textContent=t('Menu button · ','Botão Menu · ')+controlSources(profile)[maps[profile][0]];
  bindGuide(profile,maps[profile]);
}
function bindGuide(profile,map) {
  // language() restores each original paragraph first. Substitute all labels in one pass
  // so a swap cannot replace text that came from another control.
  if (!profile && map.every((v,i)=>v===i)) return;
  const sources=controlSources(profile);
  const tokens=pt?{'gatilho direito':8,'B':4,'Menu':0,'analógico direito':12,'Grip direito':10,'Y':6,'X':5,
    'Grip esquerdo':9,'analógico esquerdo':11,'A no controle direito':3}:
    {'right trigger':8,'B':4,'Menu':0,'right stick':12,'right Grip':10,'Y':6,'X':5,
      'left Grip':9,'left stick':11,'A on the right controller':3};
  const labels=new RegExp('\\b('+Object.keys(tokens).join('|')+')\\b','g');
  for (const p of document.querySelectorAll('#guide .first-steps p[data-pt],#guide .menu-tip p[data-pt],#guide .guide-tips p[data-pt],#pod-guide p[data-pt]')) {
    const text=t(p.dataset.en,p.dataset.pt);
    const moved=map[11]!==11;
    if (p.previousElementSibling?.id==='guide-menu-button') {
      p.textContent=t('On foot, tap the button above for the VR panel or hold it for the game menu. In menus or while interacting in your room, hold for 1 s for the VR panel. In a cutscene the button goes to the game.',
        'A pé, toque no botão acima para abrir o painel VR ou segure para abrir o menu do jogo. Nos menus ou ao interagir no quarto, segure por 1 s para o painel VR. Em cena, o botão fica com o jogo.');
    } else if (moved && p.previousElementSibling?.id==='choice-title') {
      p.textContent=t('Face forward and center both sticks. Hold your left hand by your left ear without Grip. When the full picture is readable, move the right stick. Center it before lowering your hand.',
        'Olhe para a frente e centralize os dois analógicos. Mantenha a mão esquerda junto à orelha esquerda sem apertar o Grip. Quando conseguir ler a imagem inteira, mova o analógico direito. Solte-o antes de abaixar a mão.');
    } else if (moved && text.includes('D-pad')) {
      p.textContent=t('For the D-pad, center both sticks. Hold your left hand by your left ear and move the right stick. For your right ear use the left stick. No Grip needed.',
        'Para usar o direcional, centralize os dois analógicos. Mantenha a mão esquerda junto à orelha esquerda e mova o analógico direito. Na orelha direita, use o analógico esquerdo. Não precisa apertar o Grip.');
    } else {
      p.textContent=text.replace(labels,token=>{
        const i=tokens[token];
        if (i===map[i] && !(profile && [0,4,5,6].includes(i))) return token;
        const source=map[i];
        if (source===0 && profile && !touchFallback(profile)) return t('the left trackpad','o trackpad esquerdo');
        if (source===13) return t('the right trackpad','o trackpad direito');
        return source===1?'L3':source===2?'R3':sources[source];
      }).replaceAll('em o trackpad','no trackpad');
    }
  }
}
function setVrChoices(data) {
  $('frames').value=String(data.frames);
  scales={own_scale:data.own_scale,other_scale:data.other_scale};
  $('scale').value=scales[scaleKey()];
  $('triple').checked=data.triple;
  $('quad80').checked=!!data.quad80;
  $('preferred-hz').value=String(data.preferred_hz||0);
  select('forms',data.picture);
  select('quality',data.quality);
}
// A preset only owns the choices it changes. Keep the other frame mode's scale,
// Radeon's hidden preferences and the independent 72/80 Hz switches at 90 Hz.
const economy={vr:{frames:0,quality:0,preferred_hz:72,triple:true,quad80:true},scale:80,graphics:Array(8).fill(0)};
const intermediate={vr:{frames:0,quality:2,preferred_hz:90},scale:100,graphics:[2,1,2,0,2,1,0,1]};
function presetVr(preset) {
  return state.amd ? preset.vr : {...preset.vr,picture:0,own_scale:preset.scale};
}
function ultraPreview() {
  const active=$('ultra').checked, vr=vrChoices();
  $('graphics-advanced').hidden=!active;
  const match=active ? [economy,intermediate].findIndex(preset=>
    Object.entries(presetVr(preset)).every(([key,value])=>vr[key]===value) &&
    graphicsFields.every((field,index)=>+field.value===preset.graphics[index])) : -1;
  select('picture-presets',match);
  $('graphics-summary').textContent=match===1 ? t('Intermediate','Intermediário') : $('graphics-level').selectedOptions[0].textContent;
}
let beforeUltra;
function pictureSettings(data) {
  beforeUltra=null;
  $('ultra').checked=!!data.ultra;
  graphicsValues(data.graphics);
  setVrChoices(data);
  const describe=(preset,size)=>(data.amd?'AMD FSR':'Balanced')+' · '+size+' · '+
    (data.amd?80:preset.scale)+'% · '+preset.vr.preferred_hz+' Hz × 3';
  $('economy-settings').textContent=describe(economy,t('Light','Leve'));
  $('intermediate-settings').textContent=describe(intermediate,t('Detail','Detalhe'));
  ultraPreview();
}
function applyPreset(preset) {
  if (!$('ultra').checked && !state.ultra) beforeUltra=vrChoices();
  $('ultra').checked=true;
  setVrChoices({...vrChoices(),...presetVr(preset)});
  graphicsValues(preset.graphics);
  image();edit();
}
$('ultra-reset').onclick=()=>applyPreset(economy);
$('intermediate').onclick=()=>applyPreset(intermediate);
$('ultra').onchange=()=>{
  if ($('ultra').checked && !state.ultra) {
    beforeUltra=vrChoices();
    setVrChoices({...beforeUltra,...presetVr(economy)});
  } else if (!$('ultra').checked && beforeUltra) {
    setVrChoices(beforeUltra);
    beforeUltra=null;
  }
  image();edit();
};
// The help rows also supply the supported choices in Picture. A preferred rate
// is a reminder, never a request to change OpenXR or a claim about live FPS.
const rates=[...document.querySelectorAll('#rate-help [data-hz]')].map(row=>({
  row, hz:+row.dataset.hz, factor:+row.dataset.factor
}));
for (const hz of [...new Set(rates.map(rate=>rate.hz))].sort((a,b)=>a-b))
  $('preferred-hz').add(new Option(hz+' Hz',String(hz)));
function ratePreview(own) {
  const preferred=+$('preferred-hz').value, session=state.running || state.opening;
  const measured=session && !state.game_detected ? 0 : state.hz;
  const current=session && measured;
  // Only an explicitly cancelled calibration allows a draft during play. Its
  // preferred rate and multiplier are next-launch settings, separate from OpenXR.
  const draft=session && canPreview(state);
  const hz=draft ? preferred || measured : session ? current : preferred || measured;
  const choices=rates.filter(rate=>rate.hz===hz);
  const economy=rate=>rate===72 ? 'triple' : rate===80 ? 'quad80' : null;
  const field=economy(hz), selected=field && $(field).checked;
  const plan=choices[selected?1:0];
  const liveField=economy(current);
  const live=current && rates.filter(rate=>rate.hz===current)[liveField && state[liveField]?1:0];
  const reading=current ? t('OpenXR now · ','OpenXR agora · ')+current+' Hz' :
    !session && measured ? t('Last Player reading · ','Última leitura do Player · ')+measured+' Hz' :
    t('Waiting for a headset reading','Aguardando uma leitura do visor');
  $('last').textContent=reading;
  const pairs=rate=>rate.hz%rate.factor===0 ? String(rate.hz/rate.factor) :
    '≈ '+(rate.hz/rate.factor).toLocaleString(pt?'pt-BR':'en',{maximumFractionDigits:1});
  const amounts=rate=>pairs(rate)+t(' pairs/s × ',' pares/s × ')+rate.factor;
  for (const rate of rates) {
    rate.row.children[1].textContent=pairs(rate)+' × '+rate.factor;
    rate.row.classList.toggle('current',own && rate===(session?live:plan));
  }
  $('rate-help').hidden=!own;
  const selector=$('multiplier');
  if (selector.dataset.hz!==String(hz) || selector.lang!==document.documentElement.lang) {
    selector.lang=document.documentElement.lang;
    selector.dataset.hz=String(hz);
    selector.replaceChildren(...choices.map(rate=>new Option(rate.factor+'× · '+pairs(rate)+t(' pairs/s',' pares/s'),String(rate.factor))));
    if (!choices.length) selector.add(new Option(t('Automatic','Automático'),'0'));
  }
  selector.disabled=!own || !canPreview(state) || choices.length<2;
  selector.value=String(plan?.factor||0);
  $('rate-advanced').hidden=!!session && !draft;
  $('economy-row').hidden=hz!==72 || $('rate-advanced').open;
  $('economy80-row').hidden=hz!==80 || $('rate-advanced').open;
  $('rate-warning').hidden=!selected;
  const target=plan ? hz+' Hz · '+amounts(plan) : t('Automatic · follow headset','Automático · seguir o visor');
  $('rate-summary').textContent=session ? reading : t('Target · ','Meta · ')+target;
  const goal=current ? (live?t('Saved target · ','Meta salva · ')+amounts(live):'') :
    session ? '' : t('Native Framegen target · ','Meta do Native Framegen · ')+target;
  $('home-rate').textContent=own ? goal :
    t('Native without Framegen','Nativo sem Framegen');
  $('rate-hint').textContent=session ? goal :
    preferred ? (measured && measured!==preferred ? reading+'. ' : '')+
    t('Set ','Escolha ')+preferred+t(' Hz in the headset app. The mod follows the actual rate.',
      ' Hz no aplicativo do visor. O mod usa a frequência real.') :
    plan ? t('Based on the last reading. Change the rate in the headset app.',
      'Com base na última leitura. Mude a frequência no aplicativo do visor.') :
    t('Set the refresh rate in the headset app.','Escolha a frequência no aplicativo do visor.');
}
// The loader records half the viewport width, including for an asymmetric One Eye frame.
function lastResolution(data) {
  const {eye_width:w,eye_height:h,drawn_width:x,drawn_height:y}=data;
  if (!(w && h && x && y)) return data.legacy_ofxr ? '' :
    t('No per-eye measurement from the last session.','Sem medição por olho na última sessão.');
  const limit=data.last_pico_limit===60 ? '\n'+t('Temporary PICO limit 60%','Limite temporário do PICO de 60%') : '';
  return t('Last session · rendered frame ','Última sessão · quadro renderizado ')+(2*x)+' × '+y+
    t(' · output per eye ',' · saída por olho ')+w+' × '+h+limit;
}
let scales;
function image() {
  const own=$('frames').value==='0', amd=state.amd;
  const external=state.external_ofxr, conflict=own && external==='enabled';
  const caution=own && ['registered','disabled'].includes(external);
  $('forms').hidden=amd || !own;
  $('native-rate').hidden=!own;
  $('triple').disabled=$('quad80').disabled=!own || !canPreview(state);
  ratePreview(own);
  $('mode').textContent=own ?
    t('The mod generates extra frames. Turn off other generators.','O mod gera quadros extras. Desligue outros geradores.') :
    t('Stereo with no extra frames from the mod. External OFXR is optional.','Estéreo sem quadros extras do mod. O OFXR externo é opcional.');
  const status={
    off:t('No enabled OFXR layer detected.','Nenhuma camada ativa do OFXR detectada.'),
    registered:t('OFXR layer registered. Check the DS2 profile in the tray.','Camada do OFXR registrada. Confira o perfil do DS2 na bandeja.'),
    disabled:t('The DS2 profile is disabled in OFXR.','O perfil do DS2 está desativado no OFXR.'),
    enabled:t('OFXR is enabled for DS2. Verify generation with F6.','OFXR ativado para o DS2. Confira a geração com F6.')
  };
  $('bridge').textContent=conflict ? conflictMessage() : status[external]+(caution ? ' '+layerWarning() : '');
  $('bridge').classList.toggle('warn',conflict || caution);
  $('scale-row').hidden=amd;
  const scale=amd ? 80 : +$('scale').value;
  $('scale-out').textContent=scale+'%';
  const size=+$('quality').dataset.value;
  const capped=amd || own || external==='enabled', limit=Math.min(size,capped ? 2 : 3);
  // Highlight the effective size without replacing a stored Maximum preference.
  const sizes=$('quality').children;
  sizes[3].hidden=capped;
  for(const index of [2,3]) {
    sizes[index].classList.toggle('on',limit===index);
    sizes[index].setAttribute('aria-pressed',String(limit===index));
  }
  // SnapEyeScale rounds the pair down to 16-pixel blocks, then its proportional height up to 8 lines.
  const [width,height]=[[1280,1440],[1536,1728],[1792,2016],[2048,2304]][limit];
  const drawn=Math.floor(width*scale/800)*8;
  $('drawnpixels').textContent=drawn+' × '+Math.ceil(height*drawn/(width*8))*8;
  $('eyepixels').textContent=width+' × '+height;
  const profiles=['Balanced','Quality','Performance'];
  const name=index=>Number.isInteger(index) && index>=0 && index<profiles.length ?
    profiles[index] : t('Unavailable','Indisponível');
  const profile=amd ? 'AMD FSR' : own ? name(+$('forms').dataset.value) : t('Stereo','Estéreo');
  $('resolution').textContent=profile+t(' · Scale ',' · Escala ')+scale+'%';
  $('wide-note').hidden=profile!=='Performance';
  $('saved-profile').textContent=!amd && !state.legacy_ofxr && state.revision && state.revision!=='absent' ?
    t('Saved profile · ','Perfil salvo · ')+(state.frames===1 ? t('Native without Framegen','Nativo sem Framegen') :
      name(state.picture)) : '';
  $('last-resolution').textContent=lastResolution(state);
  $('size-note').textContent=amd ?
    t('AMD FSR uses a fixed 80% render scale. Maximum is capped at Detail.',
      'No AMD FSR, a escala é fixa em 80%. Máxima fica limitada a Detalhe.') :
    own && profile!=='Performance' && scale<55 ?
    t('For extra center sharpness, use at least 55%.','Para reforçar a nitidez no centro, use pelo menos 55%.') :
    own && profile==='Quality' && scale<75 ?
    t('For extra detail across the whole view in Quality, try 75% or higher.','Para reforçar a nitidez em toda a imagem no Quality, experimente 75% ou mais.') :
    !own && size===3 && (external==='registered' || external==='disabled') ?
    t('If OFXR loads, Maximum is capped at 1792 × 2016 per eye even with the DS2 profile off.',
      'Se o OFXR carregar, Máxima fica limitada a 1792 × 2016 por olho mesmo com o perfil do DS2 desligado.') :
    limit!==size ?
    t('Detail is the limit here. Your Maximum preference is kept for compatible modes.',
      'Detalhe é o limite aqui. Máxima continua salva para modos compatíveis.') :
    t('The headset may request less. Each mode saves its own render scale before upscaling.',
      'O visor pode pedir menos. Cada modo guarda sua escala de renderização antes da ampliação.');
}
function blocked(data) { return data.running || data.opening || data.launch_unavailable; }
// A local draft after cancellation is safe. Saving still needs an idle game and
// the same profile revision, and Steam may finish a launch after we stop measuring.
function canPreview(data) {
  return !!data.revision && !needsCheck && !data.launch_unavailable && (!blocked(data) || cancelledHere);
}
function calibrationReason(data) {
  if (data.measure_simulator) return explain(Error('measure-simulator'));
  if (!data.geforce) return explain(Error('measure-mode'));
  if (data.frames) return t('Choose Native Framegen under Picture and save to calibrate.',
    'Para calibrar, escolha Native Framegen em Imagem e salve.');
  if (data.game_detected) return t('Close the game before starting a new calibration.',
    'Feche o jogo antes de iniciar outra calibração.');
  if (blocker(data)) return blocker(data);
  if (!data.measure_save) return explain(Error('measure-save'));
  return '';
}
function measurement(data) {
  const trial=data.measure||{}, result=trial.result, phase=trial.phase, decision=data.advice.state;
  const active=['queued','waiting','warming','measuring'].includes(phase);
  $('calibration').hidden=data.installed!==1 && !active;
  const ready=phase==='complete' && decision==='ready' && !data.measure_simulator;
  const close=data.game_detected ? t('Close the game to review the result here.','Feche o jogo para conferir o resultado aqui.') :
    blocker(data);
  const reason=calibrationReason(data);
  const guide=t('Keep this tab open. Continue a save and walk slowly on the same stretch with menus closed. Scale alternates between 80% and 100% for about 3 min. Opening the VR panel stops the measurement.',
    'Deixe esta aba aberta. Continue um save e caminhe devagar no mesmo trecho, com os menus fechados. A escala alterna entre 80% e 100% por cerca de 3 min. Abrir o painel de VR interrompe a medição.');
  const profile=['Balanced','Quality','Performance'][data.picture];
  $('measure-current').textContent=data.geforce && !data.frames && data.revision ?
    t('Saved · ','Salvo · ')+profile+' · '+data.own_scale+'%':'';
  $('measure-hint').textContent=active ? guide : ready ?
    blocked(data) ? close : dirty ? reason :
    t('Only the settings in this suggestion will change.','Só os ajustes da sugestão serão alterados.') :
    reason || t('Starts the game. Keep this tab open and walk for 3 min with menus and the VR panel closed.',
      'Abre o jogo. Mantenha esta aba aberta e caminhe por 3 min com os menus e o painel de VR fechados.');
  $('measure').hidden=active || ready;
  $('measure').disabled=!!reason || $('play').disabled;
  $('measure-cancel').hidden=!active || !measurePage;
  for(const id of ['measure-apply','measure-keep']){
    $(id).hidden=!ready;
    $(id).disabled=blocked(data) || dirty || busy || needsCheck;
  }
  const seconds=Number.isFinite(trial.seconds) ? trial.seconds : 0;
  const bar=$('measure-progress');
  bar.hidden=!active;
  if(phase==='warming'||phase==='measuring') bar.value=seconds;
  else bar.removeAttribute('value');
  const pairs=number=>Number(number).toLocaleString(pt?'pt-BR':'en',{maximumFractionDigits:1});
  const stopped={
    cancelled:t('Measurement cancelled.','Medição cancelada.'),
    'measurement-error':t('Could not finish measuring.','Falha ao concluir a medição.'),
    'measure-mode':explain(Error('measure-mode')),
    'whole-refused':t('Measurement stopped. The game could not keep the full image at the chosen sharpness.',
                      'Medição interrompida. O jogo não conseguiu manter a nitidez escolhida na imagem inteira.'),
    'write-error':t('Measurement stopped. Unable to save progress.','Medição interrompida. Falha ao salvar o andamento.'),
    'view-changed':t('Measurement stopped after the view or settings changed.','Medição interrompida após mudança na visão ou nos ajustes.'),
    'view-count':t('Could not confirm the expected number of views for this profile.',
      'Não foi possível confirmar o número de vistas desenhadas para este perfil.'),
    'scale-unconfirmed':t('The game did not keep the measured render size.','O jogo não manteve o tamanho de renderização da medição.'),
    'sample-gap':t('VR stopped reporting frames during the check.','O VR deixou de informar quadros durante a medição.'),
    'too-few-samples':t('Too few readings to compare render scales.','Poucas leituras para comparar as escalas de renderização.'),
    'game-fault':t('The mod reported a fault during measurement.','O mod registrou uma falha durante a medição.'),
    'page-closed':t('Lost contact with the launcher. Retry with this tab open and awake.','A medição parou ao perder contato com o launcher. Tente de novo com esta aba aberta e sem suspensão.'),
    'waiting-timeout':t('The game did not reach a stable VR view in time.','O jogo não chegou a uma visão estável em VR a tempo.'),
    'launch-timeout':t('Calibration did not start in time. ','A calibração não começou a tempo. ')+
      (data.game_detected?t('Close the game before retrying.','Feche o jogo antes de tentar de novo.'):
        t('If the game opens later, close it before trying again.','Se o jogo abrir mais tarde, feche-o antes de tentar de novo.')),
    'game-closed':t('Game not detected for measurement.','Jogo não detectado para a medição.')
  };
  let summary='';
  if (phase==='queued') summary=data.launch_ended || data.launch_timeout ?
    t('Waiting for the game. Check Steam.','Aguardando o jogo. Confira o Steam.') :
    t('When the game opens, choose Continue.','Quando o jogo abrir, escolha Continuar.');
  if (phase==='waiting') summary=t('Waiting for stable first-person VR · ','Aguardando VR estável em primeira pessoa · ')+seconds+'/120 s';
  if (phase==='warming') summary=t('Warming up · ','Estabilizando a imagem · ')+seconds+'/30 s';
  if (phase==='measuring') summary=t('Pass ','Passagem ')+trial.visit+'/4 · '+trial.scale+'% · '+seconds+'/170 s';
  if (phase==='stopped') summary=(seconds ? seconds+' s · ' : '')+
    (stopped[trial.why]||t('Measurement stopped.','Medição interrompida.'))+
    t(' Your saved settings are unchanged.',' Seus ajustes salvos foram preservados.');
  if (phase==='complete') {
    if (trial.simulator || data.measure_simulator) summary=t('Simulator result. No settings changed.',
      'Resultado do simulador. Nenhum ajuste foi alterado.');
    else if (!result?.comparable) summary=t('The readings varied too much. Your settings are unchanged.',
      'As leituras variaram demais. Seus ajustes foram preservados.');
    else if (!result.scale) summary=t('No reliable suggestion. Your settings are unchanged.',
      'Sem sugestão confiável. Seus ajustes foram preservados.');
    else if (ready) summary=t('Suggested render scale · ','Escala sugerida · ')+result.scale+'%'+(result.triple72?' · 72 Hz ×3':'');
    else if (decision==='kept') summary=t('You kept your settings.','Você manteve os ajustes.');
    else if (decision==='applied') summary=t('Suggestion applied.','Sugestão aplicada.');
    else if (data.running || data.opening) summary=close;
    else summary=t('A previous result no longer applies. Your settings are unchanged.',
      'O resultado anterior perdeu a validade. Seus ajustes foram preservados.');
    if (result?.comparable && !trial.simulator && !data.measure_simulator &&
        [result.hz,result.low_pairs,result.high_pairs].every(Number.isFinite)) {
      summary+=' '+result.hz+' Hz · '+t('Lower rates','Ritmos mais baixos')+' · 80% '+pairs(result.low_pairs)+
        t(' pairs/s · 100% ',' pares/s · 100% ')+pairs(result.high_pairs)+t(' pairs/s.',' pares/s.');
    }
  }
  if ($('measure-status').textContent!==summary) $('measure-status').textContent=summary;
}
function saveIssue(data) {
  return explain(Error(data.missing_documents?'missing-documents':data.unverified_saves?'saves-unverified':'saves-unavailable'));
}
function blocker(data) {
  if (needsCheck) return t('Check the current state before retrying.','Confira o estado atual antes de tentar de novo.');
  if (data.game_detected) return t('Game detected in this folder. Check VR in the headset.',
    'Jogo detectado nesta pasta. Confira o VR no visor.');
  if (data.running) return explain(Error('running'));
  if (data.launch_ended) return t('The game was detected and closed. Wait before retrying.',
    'O jogo foi detectado e fechou. Aguarde antes de tentar de novo.');
  if (data.opening) return t('Request sent to Windows. Check Steam for sign-in or updates.',
    'Pedido enviado ao Windows. Confira o login e as atualizações no Steam.');
  if (data.launch_unavailable) return explain(Error('launch-state'));
  const installed=data.installed===1;
  if (dirty) return installed ? t('Save settings before playing.','Salve os ajustes antes de jogar.') :
    t('Save settings before installing.','Salve os ajustes antes de instalar.');
  if (data.installed===2) return t('Unrecognized version.dll. Check which mod installed it. Leave the file in place.',
    'A version.dll não foi reconhecida. Confira qual mod a instalou. Mantenha o arquivo na pasta.');
  if (data.installed===3) return data.registered && data.version ?
    t('To update, choose Remove, then Install.','Para atualizar, clique em Remover e depois em Instalar.') :
    t('You can remove this version. Check the Steam folder and game version before installing.',
      'Você pode remover esta versão. Confira a pasta do Steam e a versão do jogo antes de instalar.');
  if (!data.registered) return explain(Error('steam-location'));
  if (!data.version) return explain(Error('version'));
  if (!data.saves) return saveIssue(data);
  if (installed && !data.revision) return explain(Error('profile'));
  if (installed && !data.runtime) return explain(Error('runtime'));
  if (installed && data.record_unavailable) return explain(Error('changedrecord'));
  if (installed && data.frame_conflict) return conflictMessage();
  return '';
}
function actions(data) {
  const installed=data.installed===1, wait=blocked(data) || busy || needsCheck, reason=blocker(data);
  const focused=document.activeElement;
  $('blocker').textContent=busy?'':reason;
  $('steam-timeout').hidden=!installed || !data.launch_timeout || busy || needsCheck || dirty || data.launch_unavailable;
  if (!busy && ((focused===$('blocker') && !reason) ||
      (focused===$('steam-timeout') && focused.hidden))) focusNotice();
  $('blocker').classList.toggle('warn',needsCheck || !!data.launch_ended || (!data.game_detected && (data.running || !data.opening)));
  $('recheck').hidden=dirty || (!needsCheck && !reason && !data.frame_warning);
  $('language').disabled=wait || dirty || !data.revision;
  $('control-editor').disabled=$('vr-controller-compatibility').disabled=$('menu-button').disabled=wait || !data.revision;
  $('save').hidden=!dirty;
  $('save').disabled=wait || !data.revision;
  $('discard').hidden=!dirty;
  $('discard').disabled=busy;
  const previous=data.installed===3;
  $('remove').hidden=(!installed && !previous) || dirty;
  $('remove').classList.toggle('previous',previous);
  $('remove').disabled=wait || dirty;
  $('migrate').disabled=wait || dirty || !data.revision;
  $('install').hidden=installed || previous || dirty;
  $('install').disabled=wait || !!reason;
  $('play').hidden=!installed || dirty;
  $('play').disabled=$('prepare').disabled=!installed || wait || !!reason;
  presetActions(data);
}
function activity(data) {
  const installed=data.installed===1, other=data.installed===2, known=!!data.version, wait=blocked(data);
  if (!wait) cancelledHere=false;
  const uncertain=data.running && !data.game_detected;
  $('vr').className='big '+(uncertain || data.launch_ended || data.launch_unavailable || other?'warn':installed && known && !data.opening?'on':'');
  $('vr').textContent=data.game_detected?t('Game detected','Jogo detectado'):uncertain?t('Game unconfirmed','Jogo não confirmado'):
    data.launch_ended?t('Game closed','Jogo fechado'):data.opening?t('Waiting for game','Aguardando o jogo'):
    data.installed===3?t('Previous version','Versão anterior'):other?t('Another DLL','Outra DLL'):
    installed?t('Installed','Instalado'):t('Not installed','Não instalado');
  $('why').textContent=data.game_detected?t('Check VR in the headset.','Confira o VR no visor.'):
    uncertain?t('Check DS2.exe.','Confira o DS2.exe.'):data.launch_ended?t('Check Steam.','Confira o Steam.'):data.opening?
    t('Request sent to Windows.','Pedido enviado ao Windows.'):data.launch_unavailable?explain(Error('launch-state')):
    data.installed===3?'DS2 VR '+data.previous_build:
    data.record_unavailable?explain(Error('changedrecord')):data.frame_conflict?t('Check OFXR under Picture.','Confira o OFXR em Imagem.'):t('Steam edition','Versão Steam');
  $('why').classList.toggle('warn',(data.frame_conflict || data.record_unavailable) && !wait);
  document.querySelectorAll('#picture input,#picture button,#picture select,#comfort input,#comfort button,#comfort select')
    .forEach(input=>input.disabled=!canPreview(data));
  for (const id of ['record','browse']) $(id).disabled=wait || needsCheck;
  for (const id of ['dismiss','report','measure-cancel']) $(id).disabled=needsCheck;
  actions(data);
  measurement(data);
  image();
}
function node(name,cls,text) {
  const e = document.createElement(name);
  if (cls) e.className = cls;
  if (text) e.textContent = text;
  return e;
}
function turning(smooth) {
  select('turn',smooth?1:0);
  for(const row of $('turn-settings').children) row.hidden=(row.dataset.turn==='smooth_turn_dps')!==smooth;
}
const presets=document.querySelectorAll('[data-preset]');
const checkedKeys=()=>Array.from($('preset-list').querySelectorAll('input:checked'),input=>input.value);
function closePreview() {
  $('preset-preview').hidden=true;
  $('preset-list').replaceChildren();
  for(const button of presets) button.setAttribute('aria-pressed','false');
}
function presetActions(data) {
  const unavailable=blocked(data) || busy || needsCheck || !data.revision || data.legacy_ofxr || dirty;
  for(const button of presets) button.disabled=unavailable;
  const preview=!$('preset-preview').hidden, count=$('preset-list').childElementCount;
  $('preset-save').hidden=!count;
  $('preset-save').disabled=unavailable || !checkedKeys().length;
  const hint=dirty ? t('Save your edits before previewing a preset.','Salve suas alterações antes de conferir um perfil.') :
    data.legacy_ofxr ? t('Confirm the change to your old profile first.','Confirme primeiro a mudança no perfil antigo.') :
    !preview ? t('Choose a preset to preview changes.','Escolha um perfil para conferir as mudanças.') :
    !count ? t('All these settings already match.','Todos esses ajustes já estão iguais.') :
    t('Current → suggested. Uncheck any changes you want to skip.','Atual → sugerido. Desmarque o que quiser manter como está.');
  if ($('preset-note').textContent!==hint) $('preset-note').textContent=hint;
}
function previewPreset(button) {
  const preset=button.dataset.preset;
  closePreview();
  for (const [key,value] of Object.entries(state.presets[preset])) {
    const field=state.fields.find(row=>row.key===key);
    if(!field || field.value===value) continue;
    const input=document.querySelector('[data-field="'+key+'"]');
    const label=v=>input.type==='checkbox' ? v?t('On','Ligado'):t('Off','Desligado') :
      [...input.options].find(option=>+option.value===v).textContent;
    const row=node('label'), check=node('input'), text=node('span','',field.label);
    Object.assign(check,{type:'checkbox',value:key,checked:true});
    text.append(node('span','small',label(field.value)+' → '+label(value)));
    row.append(check,text);
    $('preset-list').append(row);
  }
  button.setAttribute('aria-pressed','true');
  $('preset-preview').dataset.name=preset;
  $('preset-preview').hidden=false;
  presetActions(state);
}
function settings(fields) {
  // Keep the disclosures in place across refreshes. Unlisted fields remain visible under Basic.
  const groups = new Map();
  for (const group of document.querySelectorAll('#comfort [data-keys],#picture [data-keys]')) {
    group.replaceChildren();
    for (const key of group.dataset.keys.split(' ')) groups.set(key,group);
  }
  $('basic').replaceChildren();
  $('turn-settings').replaceChildren();
  const values = {
    scene_way: [t('Window','Janela'), t('Around you','Em volta')],
    game_notices: [t('Off','Desligado'),t('Important','Importantes'),t('All','Todos')],
    tips: [t('Small','Pequena'),t('Large','Grande')],
    tips_when: [t('Never','Nunca'),t('Until learned','Até aprender'),t('Always','Sempre')]
  };
  fields.forEach(item=>{
    const row = node('label','line'), copy = node('span','words');
    const smooth=item.key==='smooth_turn_dps', angle=item.key==='turn_degrees';
    if(smooth || angle) {
      row.dataset.turn=item.key;
      item=smooth ? {...item,min:item.step,value:item.value||90,label:t('Turn speed','Velocidade de giro'),
        hint:t('With the stick fully tilted','Com o analógico todo inclinado')} :
        {...item,label:t('Angle per push','Ângulo por toque'),hint:t('Each push of the stick','A cada toque no analógico')};
    }
    copy.append(node('span','name',item.label),node('small','small',item.hint));
    row.append(copy);
    const choices = values[item.key];
    const input = node(choices ? 'select' : 'input');
    input.dataset.field = item.key;
    if (choices) {
      choices.forEach((label,i)=>input.add(new Option(label,i+item.min)));
      input.value = item.value;
      row.append(input);
    } else if (item.toggle) {
      input.type='checkbox'; input.checked=!!item.value;
      row.append(input);
    } else {
      const range = node('span','set'), amount = node('output','value');
      Object.assign(input,{type:'range',min:item.min,max:item.max,step:item.step,value:item.value});
      const update=()=>amount.textContent=Number(input.value).toLocaleString(pt?'pt-BR':'en')+' '+item.unit;
      input.oninput=update; update(); range.append(input,amount); row.append(range);
    }
    input.onchange=edit;
    const target = smooth || angle ? $('turn-settings') : groups.get(item.key) || $('basic');
    target.append(row);
  });
  turning(fields.some(item=>item.key==='smooth_turn_dps' && item.value>0));
}
function render(data) {
  // State has no stable session identifier. A fresh snapshot can describe different report data.
  clearReportConsent();
  // A cancel can reach the Player even when its reply is lost. Only a fresh
  // snapshot confirming cancellation can then unlock the local preview.
  if (checkCancel && data.measure?.phase==='stopped' && data.measure.why==='cancelled') {
    measurePage='';
    cancelledHere=true;
  }
  checkCancel=false;
  state=data; pt=data.language==='pt-BR'; dirty=false; needsCheck=false;
  closePreview();
  language();
  const installed=data.installed===1, other=data.installed===2, known=!!data.version;
  $('game').textContent=data.version || (data.game?t('Unknown version','Versão desconhecida'):t('Locate the game','Localize o jogo'));
  $('location').textContent=data.game || t('Choose the folder containing DS2.exe.','Escolha a pasta com DS2.exe.');
  $('path-recovery').hidden=!data.path_recovered;
  $('installation').className=other||!known||!data.registered?'warn':'';
  $('installation').textContent=other?t('Unrecognized version.dll. File preserved.','A version.dll não foi reconhecida e será mantida.'):
    data.installed===3?t('Installed mod · ','Mod instalado · ')+data.previous_build:
    !data.registered?explain(Error('steam-location')):!known?t('Supported version ','Versão compatível ')+data.supported:
    installed?t('The installed DLL matches this package.','A DLL instalada é idêntica à deste pacote.'):t('Version supported.','Versão compatível.');
  $('mixed-profiles').hidden=!data.mixed_profiles;
  $('saves-status').classList.toggle('warn',!data.saves && !data.running);
  $('saves-status').textContent=data.running ? t('Saves are checked with the game closed.','Os saves são conferidos com o jogo fechado.') : data.empty_saves?
    t('No local saves to copy yet.','Ainda não há saves locais para copiar.') : !data.saves?
    saveIssue(data) : data.metadata_only ?
    t('Only local metadata is available for backup. No saved progress found.',
      'Apenas os metadados locais estão disponíveis para cópia. Nenhum progresso salvo foi encontrado.') :
    t('Local saves are available for backup.','Os saves locais estão disponíveis para cópia.');
  $('card').textContent=data.card||t('Unknown GPU','Placa desconhecida');
  $('gpu-memory').textContent=data.card && data.mb ? (data.mb/1024).toLocaleString(pt?'pt-BR':'en',{maximumFractionDigits:1})+' GB' : '';
  const lowMemory=data.mb>0 && data.mb<=12288 && (data.nvidia || data.amd);
  $('capability').classList.toggle('warn',!data.nvidia || !data.mb);
  $('capability').textContent=data.amd?
    t('Radeon hardware is untested. Run the game once without the mod to create its graphics settings.',
      'Ainda não testamos em uma Radeon. Abra o jogo uma vez sem o mod para criar as opções gráficas.'):
    !data.nvidia && !data.card?t('GPU detection failed. VR requires NVIDIA or AMD. Check which GPU the game uses.',
                                  'Falha ao identificar a GPU. O VR requer NVIDIA ou AMD. Confira a placa usada pelo jogo.'):
    !data.nvidia?t('Detected GPU unsupported. VR requires NVIDIA or AMD. Check which GPU the game uses.',
                   'Placa detectada sem suporte. O VR requer NVIDIA ou AMD. Confira a placa usada pelo jogo.'):
    !data.mb?t('Video memory unknown. Start with Light.','Memória de vídeo desconhecida. Comece em Leve.'):
    lowMemory?'':
    t('Tested on an RTX 4080 SUPER 16 GB. No minimum GPU confirmed.','Teste com uma RTX 4080 SUPER de 16 GB. Ainda não há GPU mínima confirmada.');
  if (lowMemory) $('capability').textContent+=(data.ultra ?
    t(' Ultra Performance is selected under Picture.',' Ultra Performance está selecionado em Imagem.') :
    t(' Try Picture → Ultra Performance.',' Experimente Imagem → Ultra Performance.'))+
    t(' No minimum GPU confirmed.',' Ainda não há GPU mínima confirmada.');
  $('fsr').hidden=!data.amd;
  $('layer-warning').hidden=!data.frame_warning;
  $('layer-warning').textContent=layerWarning();
  $('migration').hidden=!data.legacy_ofxr;
  $('dlssrow').hidden=!data.nvidia; $('dlss').textContent=data.dlss||t('Not found','Não encontrado');
  $('runtime').classList.toggle('warn', !data.runtime);
  $('runtime').textContent=data.runtime?t('OpenXR configured','OpenXR configurado'):t('Set up OpenXR','Configure o OpenXR');
  $('controllers').textContent=data.controllers<0?t('Check controller tracking in VR.','Confira o rastreio dos controles em VR.'):
    t('Controllers tracked last session · ','Controles rastreados na última sessão · ')+data.controllers+'/2';
  setControllerChoices(data);
  $('fault').hidden=!data.fault;
  stereoDiagnosis(data);
  $('record').value=recording(data);
  $('profile').hidden=!!data.revision;
  $('profile').textContent=explain(Error('profile'));
  pictureSettings(data);
  settings(data.fields);
  activity(data);
  if (selected==='guide') showGuide();
}
function changes() {
  const data={pt:$('language').value==='pt-BR',...vrChoices(),revision:state.revision,
    vr_controller_compatibility:$('vr-controller-compatibility').checked,
    ...controlFields(),
    ultra:$('ultra').checked,graphics:graphicsFields.map(field=>+field.value)};
  document.querySelectorAll('[data-field]').forEach(x=>data[x.dataset.field]=x.type==='checkbox'?+x.checked:+x.value);
  if ($('turn').dataset.value==='0') data.smooth_turn_dps=0;
  return data;
}
const operations = {
  record:()=>t('Recording preference saved for the next launch.','Opção de gravação salva para a próxima abertura.'),
  preset:()=>t('Selected changes saved.','Mudanças marcadas salvas.'),
  'measure-apply':()=>t('Suggestion applied. Check the result on your next playthrough.',
    'Sugestão aplicada. Confira a imagem na próxima partida.'),
  'measure-keep':()=>t('Current settings kept.','Ajustes atuais mantidos.'),
  migrate:()=>t('Native without Framegen saved. Your render scales are unchanged.','Nativo sem Framegen salvo. Suas escalas foram preservadas.'),
  state:()=>state.installed===1?t('The installed DLL matches this package.','A DLL instalada é idêntica à deste pacote.'):'',
  install:()=>state.copied_metadata_only?t('Installed. Only metadata was found and backed up.','Instalado. Só havia metadados para copiar. Cópia conferida.'):
    state.backed_up?t('Installed. Local saves backed up and verified.','Instalado. Saves locais copiados e conferidos.'):
    t('Installed. There were no local saves to copy.','Instalado. Ainda não havia saves locais para copiar.'),
  remove:params=>params.previous_build && !blocker(state) ?
    t('Previous version removed. Choose Install to update.','Versão anterior removida. Clique em Instalar para atualizar.') :
    t('Removed. Saves, backups and settings kept.','Removido. Saves, backups e ajustes foram mantidos.'),
  play:()=>state.copied_metadata_only?t('Metadata backed up. No saved progress found.','Metadados copiados. Sem progresso salvo.'):
    state.backed_up?t('Local backup verified.','Cópia local conferida.'):
    t('There were no local saves to copy.','Ainda não havia saves locais para copiar.'),
  prepare:()=>t('Once the game opens, let it prepare shaders.','Quando o jogo abrir, aguarde a preparação dos shaders.'),
  save:()=>t('Settings saved.','Ajustes salvos.')
};
function work(action) {
  const labels={
    send:t('Sending request to Player','Enviando pedido ao Player'),
    check:t('Checking Steam and game files','Conferindo o Steam e o jogo'),
    read:t('Reading local saves','Lendo os saves locais'),
    copy:t('Copying local saves','Copiando os saves locais'),
    verify:t('Verifying backup','Conferindo a cópia'),
    install:t('Installing the mod','Instalando o mod'),
    confirm:t('Verifying the installed DLL','Conferindo a DLL instalada'),
    launch:t('Request sent to Windows','Pedido enviado ao Windows')
  };
  const label=$(action).querySelector('[data-pt]'), bar=$('progress'), started=performance.now();
  label.textContent=action==='install'?t('Installing…','Instalando…'):t('Opening…','Abrindo…');
  const tick=()=>{
    const elapsed=Math.floor((performance.now()-started)/1000);
    $('elapsed').textContent=elapsed+' s'+(elapsed>=10?t(' · This may take a few minutes.',' · Pode levar alguns minutos.'):'');
  };
  let launched=false;
  const update=({stage,done,total})=>{
    if(stage==='launch') launched=true;
    if (!labels[stage]) throw Error('connection');
    $('stage').textContent=labels[stage];
    $('count').textContent=total ? done+' / '+total+t(' files',' arquivos') : '';
    if(total) { bar.max=total; bar.value=done; }
    else bar.removeAttribute('value');
  };
  update({stage:'send'});
  tick();
  const timer=setInterval(tick,1000);
  $('work').hidden=false;
  return {update,launched:()=>launched,finish(){
    clearInterval(timer);
    $('work').hidden=true;
    label.textContent=t(label.dataset.en,label.dataset.pt);
  }};
}
function run(action,params={}) {
  return task(async()=>{
    if (dirty && action!=='save') return say(t('Save your changes first.','Salve as mudanças primeiro.'),true);
    const tracked=['install','play','prepare','measure'].includes(action);
    const rechecking=action==='state' && !$('recheck').hidden;
    if (tracked || action==='remove') params.game_revision=state.game_revision;
    say(tracked?'':action==='state'?t('Checking the game and saves…','Conferindo o jogo e os saves…'):t('Please wait…','Aguarde…'));
    if (['play','prepare','measure'].includes(action)) {
      if (state.record_unavailable) return say(explain(Error('changedrecord')),true);
      params.revision=state.revision;
      params.expected_record=Number(recording(state));
      params.mixed_profiles_hidden=$('mixed-profiles').hidden;
    }
    if(action==='measure') {
      const bytes=crypto.getRandomValues(new Uint8Array(16));
      params.page=measurePage=Array.from(bytes,b=>b.toString(16).padStart(2,'0')).join('');
    }
    const progress=tracked ? work(action) : null;
    try { render(await api(action,params,false,progress?.update)); }
    catch(error) {
      // Once the launch is acknowledged, a lost final line must not orphan the
      // active measurement. Its page can still check again and cancel it.
      if(action==='measure' && params.page===measurePage && !progress.launched()) measurePage='';
      if(error.message==='mixed-profiles') {
        state.mixed_profiles=true;
        $('mixed-profiles').hidden=false;
        return say($('mixed-profiles').textContent,true);
      }
      if (!tracked) {
        if (error.message==='game-changed' || ['remove','measure-apply','measure-keep','preset'].includes(action)) needsCheck=true;
        throw error;
      }
      // The action may have finished even if its final line never arrived. A recheck only reads state.
      needsCheck=true;
      return say($('stage').textContent+' · '+explain(error),true);
    } finally { progress?.finish(); }
    if (action==='install') tab('home');
    if (action==='record' && recording(state)!==(params.always?'2':params.on?'1':'0'))
      return say(explain(Error('changedrecord')),true);
    say(rechecking?t('Check complete.','Conferência concluída.'):operations[action]?.(params)||'');
  });
}
$('migrate').onclick=()=>run('migrate',{revision:state.revision});
for(const button of presets) button.onclick=()=>previewPreset(button);
$('preset-list').onchange=()=>presetActions(state);
$('preset-cancel').onclick=()=>{
  const source=document.querySelector('[data-preset][aria-pressed=true]');
  closePreview();
  presetActions(state);
  source?.focus();
};
$('preset-save').onclick=event=>{
  const keys=checkedKeys(), preset=$('preset-preview').dataset.name;
  if (event.detail<2 && keys.length) run('preset',{preset,keys,revision:state.revision});
};
for (const id of ['install','play','browse','measure']) $(id).onclick=event=>{
  if (event.detail<2) run(id);
};
$('recheck').onclick=()=>run('state');
for (const id of ['measure-apply','measure-keep']) $(id).onclick=event=>{
  if (event.detail<2 && state.advice.state==='ready') run(id,{id:state.advice.id,revision:state.revision});
};
$('measure-cancel').onclick=()=>task(async()=>{
  if (!measurePage) return;
  say(t('Cancelling measurement…','Cancelando a medição…'));
  let data;
  try { data=await api('measure-cancel',{page:measurePage}); }
  catch(error) {
    // A missing reply does not prove cancellation. Keep ownership for a retry.
    if (error.message==='connection') checkCancel=needsCheck=true;
    if (error.message==='measure-ended') measurePage='';
    throw error;
  }
  measurePage='';
  cancelledHere=true;
  render(data);
  say(canPreview(data) && blocked(data) ?
    t('Measurement cancelled. You can preview changes. Save once Steam and the game are idle.',
      'Medição cancelada. Você pode editar a prévia. Salve quando o jogo fechar e a espera do Steam terminar.') :
    t('Measurement cancelled.','Medição cancelada.'));
});
// Closing a tab does not close the launcher process. A lost page must also expire without a final message.
window.addEventListener('pagehide',()=>{
  const page=measurePage;
  measurePage='';
  if(page) api('measure-cancel',{page},true).catch(()=>{});
});
setInterval(async()=>{
  const page=measurePage;
  if(!page) return;
  try { await api('measure-pulse',{page}); }
  catch(error) { if(error.message==='measure-ended' && measurePage===page) measurePage=''; }
},5000);
$('prepare').onclick=()=>{if(confirm(t('Launch the game in VR through Steam to prepare shaders?','Abrir o jogo em VR pelo Steam para preparar os shaders?'))) run('prepare');};
$('remove').onclick=()=>{
  const previous_build=state.previous_build;
  const message=previous_build ?
    t('Remove version.dll from DS2 VR ','Remover a version.dll do DS2 VR ')+previous_build+'?' :
    t('Remove this package’s version.dll?','Remover a version.dll deste pacote?');
  const kept=t('Saves, backups and settings will be kept.','Seus saves, backups e ajustes serão mantidos.');
  if(confirm(message+'\n\n'+state.game+'\n\n'+kept)) run('remove',{confirm:true,previous_build});
};
$('save').onclick=()=>{if(dirty) run('save',changes());};
$('discard').onclick=()=>task(async()=>{
  if (!dirty) return;
  say(t('Reading saved settings…','Lendo ajustes salvos…'));
  // Re-read the current profile, including edits made in VR or in another launcher. Never write on discard.
  render(await api('state'));
  say(t('Changes discarded.','Alterações descartadas.'));
});
$('record').onchange=()=>{
  const choice=$('record').value;
  $('record').value=recording(state);
  run('record',{on:choice!=='0',always:choice==='2'});
};
$('dismiss').onclick=()=>run('ack',{fault_id:state.fault_id});
$('language').onchange=({target})=>{
  // Only a confirmed save changes the language. A rejected request must not leak into a later picture edit.
  const lang=target.value, params=changes();
  target.value=state.language;
  if(!state.legacy_ofxr) return !dirty && run('save',params);
  say(lang==='pt-BR'?'No aviso do OFXR, use “Confirm change” e escolha português de novo.':
    'In the OFXR notice, choose “Confirmar mudança”, then select English again.',true,lang);
};
$('scale').oninput=()=>{scales[scaleKey()]=+$('scale').value;image();edit();};
for (const i of controlKeys.keys()) {
  const row=node('label'), name=node('span'), field=node('select');
  row.className='binding';
  row.id='bind-row-'+i;
  name.id='bind-name-'+i;
  field.id='bind-'+i;
  row.htmlFor=field.id;
  row.append(name,field);
  $(['button-fields','pressure-fields','stick-fields'][controlGroup(i)]).append(row);
}
$('triple').onchange=$('quad80').onchange=$('preferred-hz').onchange=()=>{image();edit();};
$('vr-controller-compatibility').onchange=edit;
$('menu-button').onchange=()=>assignControl(0,+$('menu-button').value);
$('control-profile').onchange=()=>{
  const profile=+$('control-profile').value;
  changeControls(profile,controls.maps[profile],t('Each profile keeps its own changes.','Cada perfil mantém suas próprias alterações.'));
};
for (const i of controlKeys.keys()) $('bind-'+i).onchange=()=>assignControl(i,+$('bind-'+i).value);
$('control-reset').onclick=()=>changeControls(controls.profile,originalControls(),t('Profile reset.','Perfil restaurado.'));
$('control-undo').onclick=()=>{
  if (!controlHistory.length) return;
  controls=controlHistory.pop();
  refreshControls(t('Last change undone.','Última mudança desfeita.'));
  edit();
};
$('control-import').onclick=()=>$('control-file').click();
$('control-file').onchange=async()=>{
  const picker=$('control-file'), file=picker.files[0], current=controls;
  picker.value='';
  if (!file) return;
  try {
    if (file.size>16384) throw Error('size');
    const {profile,map}=decodeControls(await file.text());
    if (current!==controls || busy || $('control-editor').disabled) {
      say(t('Settings changed. Import the file again.','Os ajustes mudaram. Importe o arquivo de novo.'),true);
      return;
    }
    changeControls(profile,map,t('Profile loaded. Check the changes before saving.','Perfil carregado. Confira as mudanças antes de salvar.'));
  } catch {
    say(t('Cannot import. Use a DS2 VR control profile with 13 different, compatible inputs.',
      'Falha ao importar. Use um perfil de controles do DS2 VR com 13 entradas distintas e compatíveis.'),true);
  }
};
$('control-export').onclick=()=>{
  const {profile,maps}=controls;
  const file=new Blob([encodeControls(profile,maps[profile])],{type:'application/json'});
  const link=document.createElement('a');
  link.href=URL.createObjectURL(file);
  link.download=profile?'DS2VR-Index.json':'DS2VR-Quest.json';
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(()=>URL.revokeObjectURL(link.href),5000);
};
$('multiplier').onchange=()=>{
  const multiplier=$('multiplier');
  if (multiplier.disabled) return;
  if (multiplier.dataset.hz==='72') $('triple').checked=multiplier.value==='3';
  if (multiplier.dataset.hz==='80') $('quad80').checked=multiplier.value==='4';
  image();edit();
};
$('rate-advanced').ontoggle=()=>{if(state) ratePreview($('frames').value==='0');};
$('frames').onchange=()=>{$('scale').value=scales[scaleKey()];image();edit();};
for (const group of ['forms','quality']) [...$(group).children].forEach((button,index)=>{
  button.onclick=()=>{
    if (group==='quality' && button.getAttribute('aria-pressed')==='true') return;
    select(group,index);image();edit();
  };
});
[...$('turn').children].forEach((button,index)=>{
  button.onclick=()=>{turning(index===1);edit();};
});
function stereoDiagnosis(data) {
  const issue=data.stereo_issue;
  const showSession=!(data.running || data.opening) || data.game_detected;
  $('native-input').hidden=!showSession || data.last_native_input!==true;
  // Only fixed labels and bounded numbers may reach the preview and clipboard.
  const result=issue && showSession && stereoSummary(issue,data);
  const text=result ? result.text : '';
  if (text===stereoText) return;
  stereoText=text;
  $('stereo-text').value=text;
  $('stereo-result').textContent='';
  $('stereo-home').hidden=$('stereo-details').hidden=!result;
  if (!result) {
    $('stereo-preview').open=false;
    return;
  }
  $('stereo-home').className=issue.recovered?'recovered':'';
  $('stereo-summary').textContent=$('stereo-status').textContent=result.summary;
  $('stereo-code').textContent=result.code;
  $('stereo-reason').textContent=result.reason;
  $('stereo-test').hidden=issue.recovered;
  $('stereo-test').textContent=issue.recovered?'':result.test;
}
function stereoSummary({phase,reason,ms,recovered},{game_detected,hz}) {
  if (typeof reason!=='string') return;
  const imageIssue=reason==='shared_dlss', fsr=phase==='fsr';
  if (imageIssue || fsr) {
    if ((imageIssue && phase!=='image') || ms!==0 || recovered!==false) return;
  } else if (!['start','return'].includes(phase) || !Number.isInteger(ms) || ms<0 || ms>86400000 ||
             typeof recovered!=='boolean' || (ms===0 && !(reason==='second_eye' && phase==='start'))) return;
  const secondEye=[t('The mod could not prepare the second eye.',
                     'O mod não conseguiu preparar a imagem do segundo olho.'),
    t('Check the game version on Home against the version supported by this Player.',
      'Confira em Início se a versão do jogo é compatível com este Player.')];
  const help=fsr?{
    second_eye:secondEye,
    adapter:[t('The headset and game used different graphics cards.',
               'O visor e o jogo usaram placas de vídeo diferentes.'),
      t('Check that OpenXR and the game use the same graphics card.',
        'Confira se o OpenXR e o jogo usam a mesma placa de vídeo.')],
    card_lost:[t('The mod lost track of the original graphics card used by AMD FSR.',
                 'O mod perdeu a identificação da placa de vídeo original usada pelo AMD FSR.'),
      t('Check that the original Radeon is available before restarting the game.',
        'Confira se a Radeon usada no início da sessão está disponível antes de reabrir o jogo.')],
    protect:[t('The mod could not protect the original graphics settings.',
               'O mod não conseguiu proteger os ajustes gráficos originais.'),
      t('Start the game without the mod on your monitor and let it create the graphics profile.',
        'Abra o jogo sem o mod no monitor e deixe o jogo criar o perfil gráfico.')],
    setup:[t('The mod could not prepare AMD FSR for VR.',
             'O mod não conseguiu preparar o AMD FSR para VR.'),
      t('Check the game version on Home against the version supported by this Player.',
        'Confira em Início se a versão do jogo é compatível com este Player.')],
    memory:[t('The mod could not confirm enough free video memory for both eyes.',
              'O mod não conseguiu confirmar se havia memória de vídeo livre para os dois olhos.'),
      t('Close other apps that use video memory before restarting the game.',
        'Feche outros aplicativos que usam memória de vídeo antes de reabrir o jogo.')],
    pairs:[t('The mod could not confirm matching images for both eyes.',
             'O mod não conseguiu confirmar um par de imagens para os dois olhos.'),
      t('Restart the game and check whether VR stops at the same point.',
        'Reabra o jogo e veja se o VR para no mesmo ponto.')],
    restore:[t('The mod could not confirm that it restored the original graphics settings.',
               'O mod não conseguiu confirmar a restauração dos ajustes gráficos originais.'),
      t('Check your graphics settings in the game without the mod before trying VR again.',
        'Confira os ajustes gráficos no jogo sem o mod antes de testar o VR de novo.')],
    teardown:[t('The mod could not confirm that AMD FSR shut down.',
                'O mod não conseguiu confirmar o encerramento do AMD FSR.'),
      t('Wait for the game to close completely before restarting from the Player.',
        'Aguarde o jogo fechar por completo antes de reabrir pelo Player.')]
  }:{
    shared_dlss:[t('DLSS processed both eyes together at least once. The log cannot tell whether this affected the picture.',
                   'O DLSS processou os dois olhos juntos pelo menos uma vez. O registro não mostra se isso afetou a imagem.'),
      t('Stand still and look through one eye at a time. Check whether the scene looks distorted or cut off.',
        'Fique parado e olhe com um olho de cada vez. Veja se a cena parece distorcida ou cortada.')],
    dynamic:[t('Dynamic resolution blocked stereo when the mod checked the game.',
               'A resolução dinâmica bloqueou o estéreo quando o mod verificou o jogo.'),
      t('Restart from the Player without changing graphics settings. If this happens again, turn off Dynamic Resolution Scaling in the game without the mod.',
        'Reabra o jogo pelo Player sem mudar os gráficos. Se o problema voltar, desative a resolução dinâmica no jogo sem o mod.')],
    pico_scale:[t('PICO was running at a non-native resolution. The mod could not safely switch to stereo.',
                  'O jogo usou PICO fora da resolução nativa. O mod não conseguiu fazer a troca para estéreo com segurança.'),
      t('Try Native AA (100%) without the mod, then restart in VR. Leave the VR render scale in the Player unchanged.',
        'Teste o antisserrilhamento nativo (100%) sem o mod e depois reabra em VR. Mantenha a escala de VR do Player como está.')],
    input_scale:[t('The game was rendering at a reduced scale that blocked stereo.',
                   'A escala reduzida que o jogo usou impediu o estéreo.'),
      t('Without the mod, turn off upscaling or switch back to a method that worked. Restart in VR. Keep the Player’s VR scale unchanged.',
        'No jogo sem o mod, desligue o upscaling ou volte ao método que funcionava. Reabra em VR. Mantenha a escala de VR do Player como está.')],
    profile:[t('The game used graphics settings that stereo could not accept.',
               'O jogo usou um conjunto de opções gráficas incompatível com o estéreo.'),
      t('Restart the game from the Player and try the same save without changing in-game graphics.',
        'Reabra o jogo pelo Player e teste o mesmo save sem mudar os gráficos dentro do jogo.')],
    viewport:[t('The game’s picture did not fill the expected area or its projection was unstable.',
                'A imagem do jogo não ocupou a área esperada ou a projeção ficou instável.'),
      t('Try the same save without changing the display mode as the game opens.',
        'Teste o mesmo save sem mudar o modo de tela durante a abertura do jogo.')],
    sample:[t('The mod could not get a stable view from the game.',
              'O mod não conseguiu obter uma imagem estável do jogo.'),
      t('Stand still in an open area for 15 seconds with the menus closed.',
        'Fique parado em uma área aberta por 15 segundos com os menus fechados.')],
    stalled:[t('New pictures stopped arriving from the game.',
               'O mod deixou de receber imagens novas do jogo.'),
      t('Check whether the picture on the monitor freezes at the same time.',
        'Confira se a imagem no monitor congela ao mesmo tempo.')],
    waiting:[t('The mod was waiting for a complete pair of images. The cause is unknown.',
               'O mod aguardava um par de imagens completo. A causa ainda é desconhecida.'),
      t('Wait 15 seconds on foot with the menus closed and check whether depth appears.',
        'A pé, espere 15 segundos com os menus fechados e veja se a imagem ganha profundidade.')],
    second_eye:secondEye
  };
  if (!Object.hasOwn(help,reason)) return;
  const [detail,test]=help[reason];
  const session=game_detected?t('Current session','Sessão atual'):t('Last session','Última sessão');
  const event=fsr?t('VR stopped (AMD FSR).','O VR parou (AMD FSR).'):
    imageIssue?t('Check the image in each eye.','Confira a imagem de cada olho.'):phase==='start'?
    (recovered?t('Stereo started after a delay.','O estéreo iniciou com atraso.'):
               t('Stereo did not start when expected.','O estéreo não iniciou quando esperado.')):
    (recovered?t('Stereo returned after a delay.','O estéreo voltou com atraso.'):
               t('Stereo did not return when expected.','O estéreo não voltou quando esperado.'));
  const recovery=fsr?t('game restart required','é preciso reabrir o jogo'):
    recovered?t('recovery confirmed','recuperação confirmada'):t('recovery unconfirmed','recuperação sem confirmação');
  const summary=session+' · '+event;
  const rate=Number.isInteger(hz) && hz>0 && hz<=250?t(' · Last OpenXR reading ',' · Última leitura OpenXR ')+hz+' Hz':'';
  const time=imageIssue || fsr?'':ms?t(' · Detected after ',' · Detecção após ')+ms+' ms':t(' · At startup',' · Na abertura');
  const code=phase+'/'+reason+time+rate+' · '+recovery;
  const prompt=t('Explain this DS2 VR diagnosis using only the evidence below. Separate facts from guesses.',
                 'Explique este diagnóstico do DS2 VR usando só as evidências abaixo. Separe fatos de hipóteses.');
  const action=recovered?t('The picture recovered. Avoid unnecessary changes.','A imagem se recuperou. Evite mudanças desnecessárias.'):
    t('Explain what to look for in the suggested test.','Explique o que observar no teste sugerido.');
  const lines=[prompt+' '+action,summary,code,detail];
  if (!recovered) lines.push(t('Suggested test · ','Teste sugerido · ')+test);
  const text=lines.join('\n');
  return {summary,code,reason:detail,test,text};
}
let stereoText='';
$('stereo-see').onclick=()=>{tab('issues');$('stereo-title').focus();};
$('stereo-copy').onclick=async()=>{
  const text=stereoText;
  if (!text) return;
  try {
    await navigator.clipboard.writeText(text);
    if (text===stereoText) $('stereo-result').textContent=t('Copied.','Copiado.');
  } catch {
    if (text!==stereoText) return;
    $('stereo-preview').open=true;
    $('stereo-result').textContent=t('Press Ctrl+C to copy the selected text.','Use Ctrl+C para copiar o texto selecionado.');
    $('stereo-text').focus();
    $('stereo-text').select();
    $('stereo-text').scrollIntoView({block:'nearest'});
  }
};
function clearReportConsent() {
  $('hands').checked=$('memory').checked=false;
}
// A hidden tab can miss a whole session between status checks.
document.addEventListener('visibilitychange',()=>{if(document.hidden) clearReportConsent();});
let reportResult;
function reportNotice() {
  if (!reportResult) return;
  const failed=reportResult instanceof Error;
  $('saved').classList.toggle('warn',failed);
  $('saved').textContent=failed ? explain(reportResult) : t('On the desktop · ','Na área de trabalho · ')+reportResult.file;
}
async function saveReport() {
  const options={description:$('description').value,hands:$('hands').checked,memory:$('memory').checked};
  clearReportConsent();
  say('');
  $('saved').classList.remove('warn');
  $('saved').textContent=t('Saving…','Salvando…');
  try { reportResult=await api('report',options); }
  catch(error) { reportResult=error; throw error; }
  finally {
    reportNotice();
    $('saved').scrollIntoView({block:'nearest'});
  }
}
$('report').onclick=event=>{if(event.detail<2) task(saveReport);};

// The same shapes as the controls in VR, in the same 96-unit square.
function draw(shapes) {
  const canvas=node('canvas');
  canvas.width=canvas.height=192; canvas.setAttribute('aria-hidden','true');
  const c=canvas.getContext('2d'); c.scale(2,2); c.lineJoin=c.lineCap='round';
  for (const s of shapes) {
    if (!s.at.length) continue;
    c.beginPath();
    const [x,y]=s.at[0], [a,b]=s.at[1]||[];
    c.fillStyle=c.strokeStyle=['#eaf2f6','#081119','#ffb75b'][s.ink];
    if (s.type<=2) c.arc(x,y,s.size,s.type===2?s.from*Math.PI/180:0,s.type===2?s.to*Math.PI/180:Math.PI*2);
    else if(s.type===5) c.roundRect(x-s.wider,y-s.wider,a-x+s.wider*2,b-y+s.wider*2,s.size+s.wider);
    else {c.moveTo(x,y); for(const point of s.at.slice(1)) c.lineTo(...point); if(s.type===4) c.closePath();}
    if (s.type===0||s.type>=4) c.fill();
    const width=(s.type===4?2*s.size:s.thick)+2*s.wider;
    if(width>0){c.lineWidth=width;c.stroke();}
  }
  return canvas;
}
function searchText(value) {
  // Accept both "D-pad" and "dpad", and Portuguese words typed without accents.
  return value.normalize('NFD').replace(/[\u0300-\u036f]/g,'').toLowerCase().replace(/[\s-]+/g,'');
}
// The wrist gesture, selection and weapon shortcut are separate illustrated controls.
const wheelTerms=new Set(['wheel','radial','radial menu','radial wheel','item wheel','items wheel',
  'weapon wheel','weapons wheel','equipment wheel','roda','menu radial','roda de itens','roda de armas',
  'roda de equipamentos'].map(searchText));
const wheelRows=new Set(['Left wrist','Wheel of items','Left Y','Pulso esquerdo','Roda de itens','Y da esquerda']);
function search() {
  const term=searchText($('search').value);
  const wheel=wheelTerms.has(term);
  // In Portuguese a substring search for "pod" also matches "pode".
  const pod=['pod','capsula','bb','bbpod'].includes(term);
  const titles=$('gestures').querySelectorAll('h3');
  $('gestures').querySelectorAll('article').forEach(x=>{
    const related=wheel && (x.dataset?.wheel || wheelRows.has(x.querySelector('strong').textContent));
    x.hidden=pod ? !x.dataset.pod : !related && !searchText(x.textContent).includes(term);
  });
  $('no-match').hidden=!!$('gestures').querySelector('article:not([hidden])');
  for(const title of titles){
    let next=title.nextElementSibling; title.hidden=true;
    while(next && next.tagName!=='H3'){if(!next.hidden) title.hidden=false; next=next.nextElementSibling;}
  }
}
async function showGuide(){
  const id=++loadingGuide;
  try {
    const guide=await api('controls');
    if(id!==loadingGuide) return;
    const list=$('gestures'); list.replaceChildren();
    for(const row of guide.controls){
      if (!row.text) {list.append(node('h3','label',row.title));continue;}
      const item=node('article'), pictures=node('div'), words=node('div');
      if (row.wheel) item.dataset.wheel='1';
      words.append(node('strong','',row.title),node('p','',row.text));
      if(row.menu) words.append(node('p','small',t('In menus · ','Nos menus · ')+row.menu));
      const icons=row.art.map(draw);
      if(row.pod){
        // Keep the gesture in the list and show the two mapped controls beside the grip instructions.
        $('pod-inputs').replaceChildren(...icons.splice(1));
        item.dataset.pod='1';
        const open=node('button','pod-open',t('View hand position','Ver posição das mãos'));
        open.type='button';
        open.ariaHasPopup='dialog';
        open.onclick=()=>$('pod-guide').showModal();
        words.append(open);
      }
      pictures.append(...icons);
      item.append(pictures,words);list.append(item);
    }
    search();
  } catch(error) {say(explain(error),true);}
}
$('search').oninput=search;
$('pod-close').onclick=()=>$('pod-guide').close();
function tab(name) {
  selected=name;
  for(const link of document.querySelectorAll('[data-view]')){
    if(link.dataset.view===name) link.setAttribute('aria-current','page');
    else link.removeAttribute('aria-current');
  }
  for(const page of document.querySelectorAll('.view')) page.hidden=page.id!==name;
  document.querySelector('main').scrollTop=0;
  if(name==='guide') showGuide();
}
document.querySelectorAll('[data-view]').forEach(button=>button.onclick=()=>tab(button.dataset.view));
$('menu-guide').onclick=()=>{tab('guide');$('menu-tip').focus();};
$('customize-controls').onclick=()=>{
  tab('bindings');
  $($('control-editor').disabled?'control-title':'control-profile').focus();
};
$('see').onclick=()=>{tab('issues');$('report-title').focus();};
language();
run('state');
// A slow reply must not override a newer status while we keep a draft in place.
let issuedPoll=0, finishedPoll=0;
setInterval(async()=>{
  if(busy || !state || needsCheck) return;
  const previous=state, poll=++issuedPoll;
  const stale=()=>busy || needsCheck || previous!==state || poll<finishedPoll;
  try {
    const r=await api('busy');
    if(stale()) return;
    stereoDiagnosis(r);
    if (recording(r)!==recording(state)) {
      Object.assign(state,{record_unavailable:r.record_unavailable,record:r.record,always:r.always});
      $('record').value=recording(state);
      activity(state);
      if (!r.running && !r.opening) say(explain(Error('changedrecord')),true);
    }
    state.measure=r.measure;
    measurement(state);
    if (r.running!==state.running || r.opening!==state.opening || r.launch_unavailable!==state.launch_unavailable ||
        r.launch_timeout!==state.launch_timeout || r.game_detected!==state.game_detected || r.launch_ended!==state.launch_ended) {
      clearReportConsent();
      if (dirty) {
        Object.assign(state,r);
        activity(state);
      } else {
        const fresh=await api('state');
        if(!dirty && !stale()) {
          render(fresh);
          say('');
        }
      }
    } else if ((r.running || r.opening) && r.hz!==state.hz) {
      // The first OpenXR reading often arrives after Steam has reported the game.
      // Refresh just the reading, including a lost session, without replacing a local draft.
      state.hz=r.hz||0;
      ratePreview($('frames').value==='0');
    }
  } catch(error) {
    if(stale()) return;
    stereoDiagnosis({});
    clearReportConsent();
    if (state.running || state.opening) state.hz=0;
    ratePreview($('frames').value==='0');
    say(explain(error),true);
    if(!dirty) {
      needsCheck=true;
      activity(state);
    }
  } finally { finishedPoll=Math.max(finishedPoll,poll); }
},5000);
