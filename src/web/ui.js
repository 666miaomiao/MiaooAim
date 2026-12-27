// Shared browser-only theme and navigation for the embedded MSP pages.
(function () {
  'use strict';
  if (window.MspUI && window.MspUI.sharedShell) return;
// BEGIN GENERATED PANEL CAPABILITIES
const MSP_PANEL_FAMILIES = {"43":"e6","49":"e6","54":"e6","55":"e7","58":"e7"};
// END GENERATED PANEL CAPABILITIES

  window.MspPanels = Object.freeze({family: function (status) {
    var s = status || {};
    if (s.image_profile && s.image_profile.color_type) return s.image_profile.color_type;
    return MSP_PANEL_FAMILIES[Number(s.panel)] ||
      (s.panel_has_yellow ? (s.panel_has_red ? 'bwry' : 'bwy') : s.panel_has_red ? 'bwr' : 'bw');
  }});

  var themes = ['loopy', 'kitty', 'lotso'];
  var routes = [
    ['/', 'upload', '上传'],
    ['/gallery', 'play', '轮播'],
    ['/weather', 'cloud', '天气'],
    ['/clock', 'clock', '时钟'],
    ['/calendar', 'calendar', '日历'],
    ['/timetable', 'table', '课程表'],
    ['/todo', 'check', '待办'],
    ['/countdown', 'timer', '倒计时'],
    ['/message', 'message', '文字留言'],
    ['/board', 'pen', '画布留言'],
    ['/config', 'gear', '设备配置']
  ];

  function normalizeTheme(theme) {
    return themes.indexOf(theme) !== -1 ? theme : 'loopy';
  }

  function storedTheme() {
    try { return normalizeTheme(localStorage.getItem('epd_theme')); }
    catch (_) { return 'loopy'; }
  }

  function applyTheme(theme) {
    theme = normalizeTheme(theme);
    document.documentElement.setAttribute('data-theme', theme);
    document.querySelectorAll('.tsw button[data-t],button.theme-pill[data-t],button[data-t]').forEach(function (button) {
      var selected = button.getAttribute('data-t') === theme;
      button.classList.toggle('on', selected);
      button.setAttribute('aria-pressed', String(selected));
    });
    return theme;
  }

  function setTheme(theme) {
    theme = applyTheme(theme);
    try {
      if (localStorage.getItem('epd_theme') !== theme) localStorage.setItem('epd_theme', theme);
    } catch (_) { /* The current tab still works when storage is unavailable. */ }
    return theme;
  }

  // This file is loaded synchronously in <head> to apply the theme before paint.
  applyTheme(storedTheme());
  window.MspUI = { sharedShell: true, setTheme: setTheme, setDirty: setDirty };
  window.setTheme = setTheme;

  // Shared transport contract: a failed load must never become an empty form.
  function authHeaders() {
    try {
      var user = localStorage.getItem('epd_auth_u'), password = localStorage.getItem('epd_auth_p');
      if (user && password) return { Authorization: 'Basic ' + btoa(unescape(encodeURIComponent(user + ':' + password))) };
    } catch (_) { /* HTTP still reports whether authentication is required. */ }
    return {};
  }
  function fetchOpts(extra) {
    extra = extra || {};
    return Object.assign({}, extra, { headers: Object.assign({}, authHeaders(), extra.headers || {}) });
  }
  function displayError(result, fallback) {
    if (result?.canceled) return '显示已被新操作取代';
    const code = result?.error || result?.err || result?.msg || fallback || '设备未完成显示';
    const failure = result?.busy;
    if (!failure || !Number.isInteger(failure.panel) || !Number.isInteger(failure.pin) ||
        ![0,1].includes(failure.level) || ![0,1].includes(failure.idle) ||
        typeof failure.saw_busy !== 'boolean' || !Number.isInteger(failure.duration_ms) ||
        failure.duration_ms < 0 || typeof failure.stage !== 'string') {
      return code === 'ESP_ERR_TIMEOUT' ? '设备报告显示超时（ESP_ERR_TIMEOUT）' : code;
    }
    const stages = {init:'初始化', reset:'复位', 'soft-reset':'软复位', 'power-on':'上电',
      'power-off':'关电', poweroff:'关电', refresh:'刷新', 'lut-load':'加载波形',
      'waveform-load':'加载波形', 'data-ready':'等待数据', 'data-stop':'结束传输'};
    const phase = stages[failure.stage] || failure.stage;
    const reason = code === 'ESP_ERR_TIMEOUT'
      ? (failure.saw_busy ? '进入忙态后未按时恢复空闲' : '未观察到进入忙态')
      : (failure.saw_busy ? '检测到忙态，等待过程出错' : '等待过程出错，尚未检测到忙态');
    return 'ID' + failure.panel + ' ' + phase + '等待 ' + failure.duration_ms + ' ms，' + reason +
      '（GPIO' + failure.pin + '=' + failure.level + '，空闲=' + failure.idle + '，' + code + '）';
  }
  async function readJSON(response, options) {
    options = options || {};
    var value;
    try { value = await response.json(); }
    catch (_) { throw new Error(response.ok ? '设备回执无法读取' : 'HTTP ' + response.status + '：设备请求失败'); }
    if (!response.ok || (value && value.ok === false)) {
      var message = value && (value.error || value.msg);
      message = typeof message === 'string' ? message : '设备请求失败';
      if (options.display) message = displayError(value, message);
      throw new Error(response.ok ? message : 'HTTP ' + response.status + '：' + message);
    }
    if (!value || typeof value !== 'object') throw new Error('设备返回了无效的数据');
    if (options.requireOk && value.ok !== true) throw new Error('设备未确认操作成功');
    return value;
  }
  async function requestJSON(url, extra, parse) {
    extra = Object.assign({}, extra || {});
    var timeoutMs = extra.timeoutMs === undefined ? 15000 : extra.timeoutMs;
    delete extra.timeoutMs;
    var controller = new AbortController(), callerSignal = extra.signal;
    var forwardAbort = function () { controller.abort(); };
    if (callerSignal) {
      if (callerSignal.aborted) controller.abort();
      else callerSignal.addEventListener('abort', forwardAbort, { once: true });
    }
    extra.signal = controller.signal;
    var timedOut = false;
    var timer = setTimeout(function () { timedOut = true; controller.abort(); }, timeoutMs);
    var received=false;
    try {
      var response=await fetch(url,fetchOpts(extra));
      received=true;
      return await (parse || readJSON)(response);
    }
    catch (error) {
      if (timedOut) {
        var timeout = new Error('请求超时，结果尚未确认，请重新读取状态');
        timeout.name = 'TimeoutError';
        throw timeout;
      }
      if (!received && !controller.signal.aborted && error instanceof TypeError) {
        var writing = extra.method && extra.method.toUpperCase() !== 'GET';
        throw new TypeError((writing ? '操作结果尚未确认。' : '') +
          '暂时无法连接设备，请确认 Wi-Fi 连接，并在设备休眠时按键唤醒。');
      }
      throw error;
    } finally {
      clearTimeout(timer);
      if (callerSignal) callerSignal.removeEventListener('abort', forwardAbort);
    }
  }
  var pendingActions = new Map();
  function guardActions(names) {
    names.forEach(function (name) {
      var original = window[name];
      if (typeof original !== 'function') return;
      window[name] = function () {
        if (pendingActions.has(name)) return pendingActions.get(name);
        var args = arguments, receiver = this;
        var buttons = Array.from(document.querySelectorAll('button[onclick]')).filter(function (button) {
          return button.getAttribute('onclick').trim().startsWith(name + '(') && !button.disabled;
        });
        buttons.forEach(function (button) { button.disabled = true; button.setAttribute('aria-busy', 'true'); });
        var operation = Promise.resolve().then(function () { return original.apply(receiver, args); }).finally(function () {
          pendingActions.delete(name);
          buttons.forEach(function (button) { button.disabled = false; button.removeAttribute('aria-busy'); });
        });
        pendingActions.set(name, operation);
        return operation;
      };
    });
  }
  var loadVersions = new Map(), editVersion = 0;
  document.addEventListener('input', function () { editVersion++; }, true);
  document.addEventListener('change', function () { editVersion++; }, true);
  function beginLoad(key) {
    var version = (loadVersions.get(key) || 0) + 1, edits = editVersion;
    loadVersions.set(key, version);
    return { current: function () { return loadVersions.get(key) === version && editVersion === edits; } };
  }
  function expectFields(value, fields) {
    Object.keys(fields).forEach(function (key) {
      var expected = fields[key], item = value[key];
      var valid = expected === 'array' ? Array.isArray(item) : expected === 'integer' ? Number.isInteger(item) : typeof item === expected;
      if (!valid) throw new Error('设备返回的配置不完整，请重新读取');
    });
    return value;
  }
  window.epdAuthHeaders = authHeaders;
  window.epdFetchOpts = fetchOpts;
  window.epdReadJSON = readJSON;
  async function saveGallerySnapshot(blob) {
    const result = await requestJSON('/gallery_save', {
      method:'POST', headers:{'Content-Type':'image/png'}, body:blob, timeoutMs:120000
    });
    if (result.ok !== true || typeof result.name !== 'string') throw new Error('设备未确认图片已保存');
    return result.name;
  }

  window.MspAPI = { saveGallerySnapshot: saveGallerySnapshot, requestJSON: requestJSON, readJSON: readJSON, displayError: displayError, guardActions: guardActions, beginLoad: beginLoad, expectFields: expectFields };
  // Only todo/countdown opt in. Drafts stay in the page; no content is sent to a cloud service.
  var contentUuid = /^[a-f\d]{8}(?:-[a-f\d]{4}){3}-[a-f\d]{12}$/i;
  function newContentId() {
    var bytes = new Uint8Array(16);
    if (!window.crypto || !window.crypto.getRandomValues) throw new Error('浏览器不支持安全的条目编号生成');
    window.crypto.getRandomValues(bytes); bytes[6] = (bytes[6] & 15) | 64; bytes[8] = (bytes[8] & 63) | 128;
    var s = Array.from(bytes, function (b) { return b.toString(16).padStart(2, '0'); }).join('');
    return s.slice(0,8)+'-'+s.slice(8,12)+'-'+s.slice(12,16)+'-'+s.slice(16,20)+'-'+s.slice(20);
  }
  function validContentDate(y,m,d) {
    if (!Number.isInteger(y) || y < 1 || y > 9999 || !Number.isInteger(m) || m < 1 || m > 12 || !Number.isInteger(d)) return false;
    var days = [31,28+((y%400===0 || (y%4===0 && y%100!==0))?1:0),31,30,31,30,31,31,30,31,30,31];
    return d >= 1 && d <= days[m-1];
  }
  function contentPayload(domain,value,allowEmpty) {
    if (!value || typeof value.enabled !== 'boolean' || !Array.isArray(value.items) || value.items.length > (domain==='todo'?16:3)) throw new Error('条目数量或配置格式无效');
    var ids = new Set();
    return { enabled:value.enabled, items:value.items.map(function (item) {
      if (!item || !contentUuid.test(item.id || '') || ids.has(item.id)) throw new Error('条目编号无效，请重新读取设备内容');
      ids.add(item.id);
      var text = domain==='todo'?item.text:item.title;
      var legacyEmpty = allowEmpty === true || (typeof allowEmpty === 'function' && allowEmpty(item.id,text));
      if (typeof text !== 'string' || (!text.trim() && !legacyEmpty) || /[\x00-\x1f\x7f]/.test(text) || new TextEncoder().encode(text).length > 47) throw new Error('文字不能为空，最多47字节，约15个汉字；不会自动截断');
      if (domain==='todo') {
        if (typeof item.done !== 'boolean' || !Number.isInteger(item.priority) || item.priority < 0 || item.priority > 2) throw new Error('待办状态或优先级无效');
        return { id:item.id, text:text, done:item.done, priority:item.priority };
      }
      if (!validContentDate(item.year,item.month,item.day) || typeof item.active !== 'boolean') throw new Error('请输入有效的完整公历日期');
      return { id:item.id, title:text, year:item.year, month:item.month, day:item.day, active:item.active };
    }) };
  }
  function createContentEditor(options) {
    var revision = null, generation = 0, saved = '', blocked = false, pending = null, wanted = false, closed = false;
    var abort = new AbortController();
    var clean = function (value,allowEmpty) { return contentPayload(options.domain,value,allowEmpty); }, legacyEmpty = new Map();
    var rememberEmpty = function (payload) { legacyEmpty = new Map(payload.items.filter(function (item) { return !(options.domain==='todo'?item.text:item.title).trim(); }).map(function (item) { return [item.id,options.domain==='todo'?item.text:item.title]; })); };
    var state = {
      get generation() { return generation; },
      get revision() { return revision; },
      get pending() { return !!pending; },
      get dirty() { if (revision === null) return generation > 0; try { return JSON.stringify(clean(options.build(),true)) !== saved; } catch (_) { return true; } },
      edit:function () { generation++; },
      loaded:function (value) {
        if (pending) throw new Error('保存仍在进行，请稍后重新读取');
        if (!Number.isInteger(value.revision) || value.revision < 1 || value.revision > 0xffffffff) throw new Error('设备未返回内容版本，请升级固件或重新读取');
        var payload = clean(value,true); revision = value.revision; saved = JSON.stringify(payload); rememberEmpty(payload); blocked = false; generation++;
        return payload;
      },
      save:function () {
        if (closed || revision === null || blocked) {
          options.log('保存失败：请先重新读取设备内容；当前草稿保留。','bad');return Promise.resolve(false);
        }
        wanted = true;
        if (pending) return pending;
        var signal = abort.signal;
        pending = Promise.resolve().then(async function () {
          var completed = false;
          while (wanted && !signal.aborted) {
            wanted = false;var sent = false;
            try {
              var payload = clean(options.build(),function (id,text) { return legacyEmpty.has(id) && legacyEmpty.get(id)===text; }), serialized = JSON.stringify(payload);
              if (completed && serialized === saved) continue;
              var expected = revision; sent = true;
              var result = await requestJSON(options.url,{method:'POST',headers:{'Content-Type':'application/json'},
                body:JSON.stringify(Object.assign({revision:expected},payload)),signal:signal});
              if (result.ok !== true || result.revision !== expected+1) throw new Error('设备未返回可核对的保存版本，请重新读取');
              var confirmed = clean(result,true);
              if (JSON.stringify(confirmed) !== serialized) throw new Error('设备返回内容与提交不一致，请重新读取');
              revision = result.revision; saved = serialized; rememberEmpty(confirmed); completed = true;
              options.log(state.dirty?'本次修改已保存，页面还有新的未保存内容':'保存成功。','ok');
            } catch (error) {
              blocked = sent; wanted = false;
              options.log('保存失败，当前草稿保留：'+error.message,'bad');return false;
            }
          }
          return completed;
        }).finally(function () { pending = null; });
        return pending;
      }
    };
    window.addEventListener('pagehide',function () { closed=true;wanted=false;abort.abort(); });
    window.addEventListener('pageshow',function (event) {
      if (!event.persisted) return;
      abort = new AbortController();
      closed = false;
    });
    return state;
  }
  function backupContent(domain,value) {
    if (!value || !Array.isArray(value.items)) throw new Error('备份内容格式无效');
    return contentPayload(domain,{enabled:value.enabled,items:value.items.map(function (item) {
      return Object.assign(Object.create(null),item,{id:item.id===undefined?newContentId():item.id});
    })},true);
  }
  function restoreContent(domain,value,current) {
    if (!current || !Number.isInteger(current.revision) || current.revision<1 || current.revision>0xffffffff) throw new Error('设备未返回内容版本，未执行恢复');
    var old=contentPayload(domain,current,true), empty=new Map(old.items.filter(function (item) { return !(domain==='todo'?item.text:item.title).trim(); }).map(function (item) { return [item.id,domain==='todo'?item.text:item.title]; }));
    var payload=contentPayload(domain,value,function (id,text) { return empty.has(id) && empty.get(id)===text; });
    return Object.assign({revision:current.revision},payload);
  }
  window.MspContent = { create:createContentEditor, uuid:newContentId, validDate:validContentDate, backup:backupContent, restore:restoreContent };
  window.addEventListener('storage', function (event) {
    if (event.key === 'epd_theme') applyTheme(event.newValue);
    else if (event.key === null) applyTheme(storedTheme());
  });

  // The same shapes are used on every device page, independent of the OS emoji font.
  var icons = {
    upload:'M5 3.5h14a2 2 0 0 1 2 2v13a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-13a2 2 0 0 1 2-2ZM3 16l5-5 4 4 3-3 6 6M16 7.5a1.5 1.5 0 1 0 0 3 1.5 1.5 0 1 0 0-3Z',
    link:'M10 14a5 5 0 0 0 7 .1l3-3a5 5 0 0 0-7-7l-2 2M14 10a5 5 0 0 0-7-.1l-3 3a5 5 0 0 0 7 7l2-2',
    play:'M5 4h14a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2Zm5 4 5 3-5 3ZM7 21h10',
    cloud:'M7 19a4 4 0 1 1 1-7.9 5.6 5.6 0 0 1 10.8 1.2A3.4 3.4 0 0 1 18 19ZM4 8a4.3 4.3 0 0 1 7-3M3 3l1 1M8 1v1',
    clock:'M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0ZM12 7v5l3 2',
    calendar:'M5 5h14a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2ZM8 3v4m8-4v4M3 10h18M8 15h2m4 0h2',
    table:'M4 4h16a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V5a1 1 0 0 1 1-1ZM3 9h18M3 14.5h18M9 9v11m6-11v11',
    check:'M20 11v7a3 3 0 0 1-3 3H6a3 3 0 0 1-3-3V7a3 3 0 0 1 3-3h9M8 11l4 4 9-10',
    timer:'M5 3h14M5 21h14M7 3v3c0 3 2 4 5 6-3 2-5 3-5 6v3M17 3v3c0 3-2 4-5 6 3 2 5 3 5 6v3M9 7h6m-4 10h2',
    message:'M7 4h10a4 4 0 0 1 4 4v6a4 4 0 0 1-4 4h-6l-6 3v-4a4 4 0 0 1-2-3V8a4 4 0 0 1 4-4ZM8 10h8m-8 4h5',
    pen:'M14 5 5 14l-2 7 7-2 9-9ZM14 5l2-2a2 2 0 0 1 3 0l2 2a2 2 0 0 1 0 3l-2 2M5 14l5 5',
    key:'M14 14a6 6 0 1 0-4-4l-7 7v4h4v-3h3v-2l2-2ZM16 7h.01',
    gear:'M10 3h4l1 2 2 1 2-.3 2 3.5-1.6 1.6v2.4l1.6 1.6-2 3.5-2-.3-2 1-1 2h-4l-1-2-2-1-2 .3-2-3.5 1.6-1.6v-2.4L3 9.2l2-3.5L7 6l2-1ZM15 12a3 3 0 1 1-6 0 3 3 0 1 1 6 0Z'
  };
  function iconFor(name) {
    var ns='http://www.w3.org/2000/svg', svg=document.createElementNS(ns,'svg');
    svg.setAttribute('viewBox','0 0 24 24');
    svg.setAttribute('focusable','false');
    svg.setAttribute('aria-hidden','true');
    var path=document.createElementNS(ns,'path');
    path.setAttribute('d',icons[name]);
    svg.appendChild(path);
    return svg;
  }

  var dirty = new Set(), changeBadge;
  function warnOnLeave(event) {
    if (!dirty.size) return;
    event.preventDefault();
    event.returnValue = true;
  }
  function setDirty(key, changed) {
    if (!key) return;
    if (changed) dirty.add(key); else dirty.delete(key);
    if (changeBadge) changeBadge.hidden = !dirty.size;
    if (dirty.size) window.addEventListener('beforeunload',warnOnLeave);
    else window.removeEventListener('beforeunload',warnOnLeave);
  }
  function prepareHeader(nav) {
    var header=nav.previousElementSibling;
    if (!header || !header.matches('.hdr,.topbar')) return;
    header.classList.add('ui-header');
    var identity=header.querySelector('.brand-mark')?.parentElement;
    var title=header.querySelector('h1,.title');
    if (!title) return;
    if (title.tagName!=='H1') {
      title.setAttribute('role','heading');
      title.setAttribute('aria-level','1');
    }
    if (!identity) {
      identity=document.createElement('div');
      var mark=header.querySelector('.mascot,img');
      if (!mark) {
        mark=document.createElement('img');
        mark.src='/miaooaim-mark.png';
        mark.alt='';
        mark.addEventListener('error',function(){mark.hidden=true;});
      }
      var container=title.parentElement===header?null:title.parentElement;
      var detail=container?.querySelector('p.brand')||header.querySelector('#netPill');
      var text=document.createElement('div');
      text.appendChild(title);
      if (detail) text.appendChild(detail);
      identity.append(mark,text);
      if(container&&!container.childElementCount)container.remove();
      header.prepend(identity);
    }
    identity.classList.add('ui-identity');
    changeBadge=document.createElement('span');
    changeBadge.className='ui-changed';
    changeBadge.setAttribute('role','status');
    changeBadge.textContent='未保存';
    changeBadge.hidden=!dirty.size;
    identity.appendChild(changeBadge);
    var picker=header.querySelector('.tsw');
    // The countdown page already has its own pair of quick links.
    if (!picker && !header.querySelector('.pill')) {
      picker=document.createElement('div');
      picker.className='tsw';
      themes.forEach(function(theme,i){
        var button=document.createElement('button');
        button.type='button';
        button.dataset.t=theme;
        button.append(document.createElement('span'),['Loopy','Kitty','草莓熊'][i]);
        picker.appendChild(button);
      });
      header.appendChild(picker);
    }
    if (picker) {
      picker.setAttribute('role','group');
      picker.setAttribute('aria-label','主题');
      picker.querySelectorAll('button[data-t]').forEach(function(button){
        var label=button.textContent.trim();
        button.title=label;
        button.setAttribute('aria-label',label);
      });
      applyTheme(document.documentElement.getAttribute('data-theme'));
    }
  }

  function currentRoute() {
    var path = window.location.pathname.replace(/\/+$/, '') || '/';
    if (path === '/index.html') return '/';
    return path.replace(/\.html$/, '');
  }

  function installPageTools(nav) {
    document.querySelectorAll('.log,.feedback').forEach(function(el){
      if (!el.hasAttribute('role')) el.setAttribute('role','status');
    });
    // Keep long pages navigable without covering the drawing area, keyboard,
    // or a stationary action row. Show the shortcut only on an upward scroll.
    var jump=document.createElement('button');
    jump.type='button';
    jump.className='ui-jump';
    jump.textContent='↑ 导航';
    jump.setAttribute('aria-label','返回页面导航');
    jump.hidden=true;
    document.body.appendChild(jump);
    var lastY=window.scrollY, timer;
    function hide(){jump.hidden=true;clearTimeout(timer);}
    window.addEventListener('scroll',function(){
      var y=window.scrollY;
      if(Math.abs(y-lastY)<6)return;
      var up=y<lastY;
      lastY=y;
      if(!up||y<innerHeight*.7||document.activeElement?.matches('input,textarea,select')||
         document.querySelector('dialog[open],.onboard-overlay')||document.body.style.overflow==='hidden'){
        hide();return;
      }
      clearTimeout(timer);
      jump.hidden=false;
      timer=setTimeout(function(){if(document.activeElement!==jump)hide();},3000);
    },{passive:true});
    document.addEventListener('focusin',function(e){if(e.target.matches('input,textarea,select'))hide();});
    jump.addEventListener('click',function(){
      hide();
      window.scrollTo({top:0,behavior:'instant'});
      nav.querySelector('[aria-current=page]')?.focus({preventScroll:true});
    });
    window.addEventListener('pagehide',hide);
  }

  function buildNavigation() {
    if (document.body.classList.contains('page-board')) {
      document.querySelectorAll('#topbar .back .ni').forEach(function(icon) {
        var link=icon.closest('a'), route=routes.find(function(item){return item[0]===link.getAttribute('href');});
        if (route) {
          icon.setAttribute('aria-hidden','true');
          icon.replaceChildren(iconFor(route[1]));
        }
      });
      return;
    }
    var nav = document.querySelector('nav.ui-nav,.nav');
    if (!nav || nav.getAttribute('data-ui-ready') === 'true') return;
    nav.setAttribute('data-ui-ready', 'true');
    nav.classList.remove('epd-nowrap');
    nav.classList.add('ui-nav', 'ui-nav-expanded');
    nav.setAttribute('aria-label', '页面导航');
    if (nav.tagName !== 'NAV') nav.setAttribute('role', 'navigation');
    prepareHeader(nav);
    installPageTools(nav);
    nav.replaceChildren();

    var selectedRoute = currentRoute();
    routes.forEach(function (route) {
      var link = document.createElement('a');
      link.setAttribute('href', route[0]);
      var icon = document.createElement('span');
      icon.className = 'ni';
      icon.setAttribute('aria-hidden', 'true');
      icon.appendChild(iconFor(route[1]));
      var label = document.createElement('span');
      label.className = 'nav-label';
      label.textContent = route[2];
      link.append(icon, label);
      if (route[0] === selectedRoute) {
        link.classList.add('active');
        link.setAttribute('aria-current', 'page');
      }
      nav.appendChild(link);
      return link;
    });

  }

  function init() {
    applyTheme(document.documentElement.getAttribute('data-theme'));
    buildNavigation();
    document.addEventListener('click', function (event) {
      var button = event.target.closest('button[data-t]');
      // Existing theme buttons use the compatibility setTheme() inline handler.
      if (button && !button.hasAttribute('onclick') && !button.disabled) setTheme(button.getAttribute('data-t'));
    });
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();
})();
