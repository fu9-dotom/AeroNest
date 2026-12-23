(() => {
  'use strict';
  const $ = selector => document.querySelector(selector);
  const all = selector => [...document.querySelectorAll(selector)];
  const host = window.chrome && window.chrome.webview;
  const notice = $('#notice'), toast = $('#toast'), dialog = $('#confirm');
  let current, sending = false, toastTimer, savedChoice, desiredStartup;
  const two = n => String(n).padStart(2, '0');

  function renderClock() {
    const now = new Date(), y = now.getFullYear(), m = now.getMonth(), d = now.getDate();
    for (const el of all('.time')) el.textContent = two(now.getHours()) + ':' + two(now.getMinutes());
    $('#demoDate').textContent = (m+1) + ' 月 ' + d + ' 日';
    $('#dayline').style.setProperty('--day', ((now.getHours()*60+now.getMinutes())/14.4)+'%');
    $('#monthTitle').textContent = (m+1) + ' 月';
    const box = $('#dates'), head = (new Date(y,m,1).getDay()+6)%7;
    const days = new Date(y,m+1,0).getDate();
    box.replaceChildren();
    for (let i=1-head; i<=days; ++i) {
      const cell = document.createElement('span');
      cell.textContent = i>0 ? i : '';
      if (i===d) cell.className = 'on';
      box.append(cell);
    }
    setTimeout(renderClock, 60010 - (Date.now()%60000));
  }

  function showError(message) {
    notice.textContent = message;
    notice.hidden = !message;
    if (message) $('main').scrollTo(0,0);
  }
  function saved() {
    clearTimeout(toastTimer);
    toast.textContent='设置已保存';
    toast.hidden=false;
    toastTimer=setTimeout(()=>{ toast.hidden=true; },1150);
  }
  function syncCards(cards) {
    const encoded = JSON.stringify(cards);
    if (encoded===savedChoice) return;
    savedChoice = encoded;
    const select = $('#card'), active = select.value;
    // User-generated titles and city names are plain text, never markup.
    select.replaceChildren();
    for (const card of cards) select.add(new Option(card.label,card.id));
    if (cards.some(card => card.id === active)) select.value=active;
    if (!cards.length) select.add(new Option('暂无卡片',''));
    select.disabled=!cards.length;
    $('[data-op=appearance]').disabled=!cards.length;
  }
  function render(data) {
    current = data;
    document.body.dataset.material=data.material;
    document.body.classList.toggle('still',!data.motion);
    document.body.style.setProperty('--scale',String(data.iconScale/100));
    $('#sky').classList.toggle('nometers',!data.meters);
    $('#version').textContent='AeroNest  ' + data.version;
    $('#onLabel').textContent=data.island?'已开启':'已关闭';
    for (const btn of all('[data-pref]')) {
      const key=btn.dataset.pref;
      btn.setAttribute('aria-checked',String(!!data[key]));
      btn.disabled=key==='startup'?!data.startupManaged:key==='week'?!data.weekWritable:!data.writable;
    }
    for (const btn of all('.segment button')) {
      btn.disabled=!data.writable;
      btn.setAttribute('aria-pressed',String(btn.dataset.value===String(data[btn.parentNode.dataset.key])));
    }
    syncCards(data.cards);
    $('#bootHelp').textContent=data.startupManaged?'使用当前程序和布局启动。':'登录启动项由其他程序或版本管理。';
    $('#cityName').textContent=data.city||'选择城市';
    $('[data-op=city]').disabled=!data.week||!data.weekWritable;
    $('#cityHelp').textContent=data.week
      ?'灵动岛沿用周历的天气数据，不单独请求定位。'
      :'先打开时钟与周历，再选择城市。';
    showError(data.error||(!data.writable?'外观配置无法读取，原文件已保留。':''));
    if (data.reply && sending) {
      if (!data.error && sending.op==='set') saved();
      sending=false;
    }
  }
  function send(message) {
    if (!host||!current||sending) return;
    sending=message;
    host.postMessage(JSON.stringify(message));
  }
  function set(key,value) {
    if (!current||current[key]===value) return;
    send({op:'set',key,value});
  }

  for (const btn of all('nav button')) btn.addEventListener('click',()=>{
    const id=btn.dataset.nav;
    for (const page of all('section')) page.hidden=page.id!==id;
    for (const other of all('nav button')) {
      other.classList.toggle('current',other===btn);
      if (other===btn) other.setAttribute('aria-current','page');
      else other.removeAttribute('aria-current');
    }
    $('main').scrollTo(0,0);
  });
  for (const btn of all('[data-pref]')) btn.addEventListener('click',()=>{
    const key=btn.dataset.pref;
    if (!current||sending) return;
    if (key==='startup') {
      desiredStartup=!current.startup;
      $('#ask').textContent=desiredStartup?'登录时启动 AeroNest？':'关闭登录启动？';
      dialog.showModal();
      $('#cancel').focus();
    } else set(key,!current[key]);
  });
  $('#cancel').addEventListener('click',()=>dialog.close());
  $('#apply').addEventListener('click',()=>{
    dialog.close();
    set('startup',desiredStartup);
  });
  for (const btn of all('.segment button')) btn.addEventListener('click',()=>{
    const key=btn.parentNode.dataset.key;
    set(key,key==='iconScale'?Number(btn.dataset.value):btn.dataset.value);
  });
  for (const btn of all('[data-op]')) btn.addEventListener('click',()=>{
    const op=btn.dataset.op;
    if (op==='appearance') send({op,id:$('#card').value});
    else send({op});
  });
  function toggleDemo(){
    const open=$('#sky').classList.toggle('expanded');
    $('#demoToggle').textContent=open?'收起预览':'展开预览';
    $('#demoToggle').setAttribute('aria-pressed',String(open));
    $('#mini').setAttribute('aria-expanded',String(open));
  }
  $('#mini').addEventListener('click',toggleDemo);
  $('#demoToggle').addEventListener('click',toggleDemo);
  renderClock();
  if (!host) {showError('请在 AeroNest 中打开设置。');return;}
  host.addEventListener('message',e=>{
    if (e.data&&e.data.schema===1&&Array.isArray(e.data.cards)) render(e.data);
  });
  host.postMessage(JSON.stringify({op:'ready'}));
})();
