"use strict";

const $ = (sel) => document.querySelector(sel);
const $$ = (sel) => Array.from(document.querySelectorAll(sel));

const DIFF_LABELS = {
  0: "萌新",
  1: "休闲",
  2: "无限制",
  3: "硬核",
  4: "地狱",
};

const state = {
  busy: false,
  pid: null,
  gameDir: "",
  difficulty: 2,
  aiActive: false,
  lastLaunchPhase: "idle",
  pollTimer: null,
  pollIntervalMs: 2500,
  namesLoaded: false,
  gameplayLoaded: false,
  loginLoaded: false,
  updaterLoaded: false,
  changelogLoaded: false,
  changelogEntries: [],
  activeDocId: "",
  updateUrl: "",
  useMirror: true,
  rollbackAvailable: false,
  versionStr: "2.0.0",
  releasedAt: "2026-12-21",
  baseVersion: "v0.4",
  isModernBase: true,
  opsAtkStrength: 0,
  opsDefStrength: 0,
  hookGroups: [],
  disabledHookGroups: [],
  skipConflicts: true,
  baseCfgLoaded: false,
};

const LAUNCH_WAITING_PHASES = new Set([
  "preparing",
  "launching",
  "waiting_module",
  "injecting",
]);

const LAUNCH_PHASE_LABELS = {
  preparing: "正在准备环境...",
  launching: "正在启动游戏...",
  waiting_module: "等待模块加载...",
  injecting: "正在挂载 AI...",
};

const HELP_CONTENT = {
  difficulty: {
    title: "难度预设说明",
    html: `
      <ul class="modal-list">
        <li><strong>萌新 (SuperNoob)</strong><span>以 1–40 级为主，枪法柔和、反应偏慢，适合轻松休闲</span></li>
        <li><strong>休闲 (Noob)</strong><span>以 1–80 级低中分段为主，对抗压力适中</span></li>
        <li><strong>无限制 (NoLimit · 推荐)</strong><span>1–150 级全分段混合（含高段位 <code>[PRO]</code>），贴近真实野服分布</span></li>
        <li><strong>硬核 (Hard)</strong><span>以 61–150 级中高分段为主，枪法精准、对抗激烈</span></li>
        <li><strong>地狱 (Hell)</strong><span>全员 150 级 <code>[PRO]</code> 顶尖 AI，极限高压体验</span></li>
      </ul>
    `,
  },
  strongWeapons: {
    title: "高段位强势武器",
    html: `<p>高分段 Bot 优先选主流强枪，避开极弱武器。</p>`,
  },
  shotgun: {
    title: "贴脸霰弹额外削弱",
    html: `<p>默认已对霰弹做拟真削弱；开启后 8m 内首枪会额外延迟，使其变得更弱。</p>`,
  },
  humanVeh: {
    title: "部署界面载具礼让",
    html: `<p>选车界面或空车 20 秒内，队友 Bot 不抢车。</p>`,
  },
  seatPriority: {
    title: "载具人机让座",
    html: `<p>1. 玩家首次登上<strong>同队人机</strong>驾驶的载具乘客位时，人机会自动让出驾驶位并挪至空位/炮手位；<br>2. 车内按 <strong>F1–F8</strong> 切往被同队人机占住的任意座位（含从炮手位按 <strong>F1</strong> 切回驾驶位）时，支持同帧自动平移或互换（满员巨兽与飞机保底不强退，绝不踢真人队友或敌方）；<br>3. 玩家离开驾驶位或切去炮手位时，车内同队人机会自动补位防跳车，随时可按 <strong>F1</strong> 切回驾驶位（同时支持本地房主与 <code>-server</code> 独立服）。</p>`,
  },
  artyTruck: {
    title: "孤儿车",
    html: `<p>即《战地 1》中的火炮 / 迫击炮卡车（Artillery Truck，不含俄军突击卡车）。关闭后 Bot 将不再抽取该车型。</p>`,
  },
  behemoth: {
    title: "巨兽",
    html: `<p>控制 Bot 是否进驻并驾驶巨兽（飞艇 / 装甲列车 / 无畏舰 / 夏尔 2C）。开启后允许 Bot 驾驶与操作巨兽；关闭后禁止 Bot 进驻巨兽。</p>`,
  },
  vanilla: {
    title: "回退纯净版 bf1bot",
    html: `<p>还原为原版 bf1bot，保留你的账号和存档。</p>`,
  },
  minimalVehFix: {
    title: "载具极简定点修复",
    html: `<p>仅挂载最小必要载具钩子，尊重底座原生驾驶寻路：<br>1. <strong>防 360° 炮塔穿模</strong>：对固定射界车体施加相对车体射界钳制；<br>2. <strong>机枪拟人平衡</strong>：限制炮塔瞬甩、补齐换靶反应延迟与反步兵最大射程上限（反甲与防空豁免）；<br>3. <strong>固定武器准入（v0.5.1）</strong>：支持局内热开关禁止 AI 使用防空炮（AA）或野战/堡垒炮。</p>`,
  },
};

/* =========================================================================
   API & Feedback Helpers
   ========================================================================= */
async function apiGet(url) {
  const res = await fetch(url, { cache: "no-store" });
  return await res.json();
}

async function apiPost(url, body = {}) {
  const res = await fetch(url, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  return await res.json();
}

function escapeHtml(str) {
  return String(str ?? "")
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function showToast(msg, type = "ok") {
  const box = $("#toastContainer");
  const el = document.createElement("div");
  el.className = `toast ${type}`;
  el.textContent = msg;
  box.appendChild(el);
  setTimeout(() => {
    el.style.opacity = "0";
    el.style.transform = "translateX(14px)";
    el.style.transition = "all 0.2s ease";
    setTimeout(() => el.remove(), 220);
  }, 2800);
}

let modalDismissHandler = null;

function openInfoModal(title, html) {
  modalDismissHandler = null;
  $("#modalTitle").textContent = title;
  $("#modalBody").innerHTML = html;
  $("#modalFooter").innerHTML = `<button class="btn btn-accent btn-sm" id="btnModalOk">知道了</button>`;
  $("#btnModalOk").onclick = closeModal;
  $("#modalBackdrop").classList.remove("hidden");
}

function openConfirmModal(title, html, confirmLabel = "确认", danger = false) {
  return new Promise((resolve) => {
    $("#modalTitle").textContent = title;
    $("#modalBody").innerHTML = html;
    $("#modalFooter").innerHTML = `
      <button class="btn btn-surface btn-sm" id="btnModalCancel">取消</button>
      <button class="btn ${danger ? "btn-danger" : "btn-accent"} btn-sm" id="btnModalConfirm">${confirmLabel}</button>
    `;
    const finish = (ans) => {
      closeModal();
      resolve(ans);
    };
    $("#btnModalCancel").onclick = () => finish(false);
    $("#btnModalConfirm").onclick = () => finish(true);
    modalDismissHandler = () => finish(false);
    $("#modalBackdrop").classList.remove("hidden");
  });
}

function closeModal() {
  $("#modalBackdrop").classList.add("hidden");
  modalDismissHandler = null;
}

/* =========================================================================
   Navigation & Sub-tabs
   ========================================================================= */
function switchPage(pageId) {
  $$(".rail-item").forEach((b) => b.classList.toggle("active", b.dataset.page === pageId));
  $$(".page").forEach((p) => p.classList.toggle("active", p.id === `page-${pageId}`));
  $("#appShell").classList.toggle("is-overview", pageId === "overview");

  if (pageId === "console") {
    if (!state.gameplayLoaded) loadGameplay();
    if (!state.baseCfgLoaded) loadBaseConfig();
  }
  if (pageId === "names" && !state.namesLoaded) loadNames();
  if (pageId === "about") {
    if (!state.updaterLoaded) loadUpdaterStatus();
    if (!state.changelogLoaded) loadChangelog();
  }
}

function switchSubtab(subId) {
  $$(".winui-seg-btn").forEach((b) => b.classList.toggle("active", b.dataset.subtab === subId));
  $$(".subtab-panel").forEach((p) => p.classList.toggle("active", p.id === `subtab-${subId}`));
}

/* =========================================================================
   Wallpaper Picker Modal
   ========================================================================= */
function refreshWallpaperLayer() {
  const layer = $("#wallpaperLayer");
  if (layer) {
    layer.style.backgroundImage = `url("/api/ui/bg?t=${Date.now()}")`;
  }
}

function openWallpaperModal() {
  modalDismissHandler = null;
  $("#modalTitle").textContent = "主页壁纸设置";
  $("#modalBody").innerHTML = `
    <p>可选择本地 JPG / PNG / WEBP 图片作为概览主页背景，或随时恢复内置战地 1 默认壁纸。</p>
    <div class="wallpaper-modal-actions">
      <button class="btn btn-accent btn-block" id="btnPickCustomBg">选择本地图片...</button>
      <button class="btn btn-surface btn-block" id="btnResetDefaultBg">恢复默认壁纸</button>
    </div>
  `;
  $("#modalFooter").innerHTML = `<button class="btn btn-surface btn-sm" id="btnModalOk">关闭</button>`;
  $("#btnModalOk").onclick = closeModal;
  $("#modalBackdrop").classList.remove("hidden");

  $("#btnPickCustomBg").onclick = async () => {
    const res = await apiPost("/api/ui/pick-bg", {});
    if (res.ok && !res.data?.cancelled) {
      refreshWallpaperLayer();
      showToast(res.message || "已更换主页壁纸", "ok");
      closeModal();
    } else if (!res.ok) {
      showToast(res.message || "更换壁纸失败", "err");
    }
  };

  $("#btnResetDefaultBg").onclick = async () => {
    const res = await apiPost("/api/ui/reset-bg", {});
    if (res.ok) {
      refreshWallpaperLayer();
      showToast(res.message || "已恢复默认壁纸", "ok");
      closeModal();
    } else {
      showToast(res.message || "恢复失败", "err");
    }
  };
}

/* =========================================================================
   Status Polling & UI Rendering
   ========================================================================= */
function renderLogs(logs) {
  if (!Array.isArray(logs) || !logs.length) return;
  const body = $("#logDrawerBody");
  const atBottom = body.scrollHeight - body.scrollTop - body.clientHeight < 30;
  body.innerHTML = logs
    .map(
      (item) =>
        `<div class="log-line ${escapeHtml(item.level || "info")}"><span class="log-ts">[${escapeHtml(item.ts)}]</span>${escapeHtml(item.msg)}</div>`
    )
    .join("");
  if (atBottom) body.scrollTop = body.scrollHeight;
  const last = logs[logs.length - 1];
  $("#logLatestPreview").textContent = `[${last.ts}] ${last.msg}`;
}

function setPollInterval(ms) {
  if (state.pollTimer && state.pollIntervalMs === ms) return;
  if (state.pollTimer) clearInterval(state.pollTimer);
  state.pollIntervalMs = ms;
  state.pollTimer = setInterval(refreshStatus, ms);
}

function renderStatus(data) {
  if (!data) return;

  const ver = data.version?.version || "2.0.0";
  state.versionStr = ver;
  $("#overviewVersion").textContent = `v${ver}`;

  if (Array.isArray(data.hook_groups)) {
    state.hookGroups = data.hook_groups;
    state.skipConflicts = data.prefs?.skip_conflicts !== false;
    state.disabledHookGroups = Array.isArray(data.prefs?.disabled_hook_groups)
      ? data.prefs.disabled_hook_groups
      : [];
    renderHookGroups();
  }

  const ls = data.launch_state || { phase: "idle" };
  const phase = ls.phase || "idle";
  const isWaiting = LAUNCH_WAITING_PHASES.has(phase);

  // Adjust polling speed while waiting for game launch & auto-inject
  setPollInterval(isWaiting ? 1200 : 2500);

  // Process indicators (Rail dot + Overview subtitle)
  const pid = data.pid;
  state.pid = pid || null;
  const dot = $("#procDot");
  const statusWrap = $("#procStatusWrap");
  const ovBaseLabel = $("#overviewBaseLabel");
  if (ovBaseLabel) {
    const rawBase = String(data.base_label || data.base_info?.label || "未检测到底座");
    const isDenied = Boolean(data.base_info?.access_denied || data.base_info?.base === "access_denied");
    ovBaseLabel.textContent = (rawBase.startsWith("未检测到") || isDenied) ? rawBase : `当前底座 ${rawBase}`;
    ovBaseLabel.style.color = isDenied ? "#ff6b6b" : "";
  }
  // Auto-refresh base config panel whenever live base DLL path changes (e.g. third-party launcher starts game in subdirectory)
  const curBasePath = String(data.base_info?.dinput8_path || "");
  if (curBasePath && state._lastBasePath !== undefined && state._lastBasePath !== curBasePath) {
    state._lastBasePath = curBasePath;
    loadBaseConfig();
  } else if (state._lastBasePath === undefined) {
    state._lastBasePath = curBasePath;
  }
  const ovGameState = $("#overviewGameState");
  if (pid) {
    dot.className = "proc-dot online";
    statusWrap.setAttribute("data-tip", "游戏运行中");
    ovGameState.textContent = isWaiting ? (LAUNCH_PHASE_LABELS[phase] || "游戏运行中") : "游戏运行中";
    ovGameState.classList.add("online");
  } else {
    dot.className = "proc-dot offline";
    statusWrap.setAttribute("data-tip", isWaiting ? "正在启动游戏" : "游戏未运行");
    ovGameState.textContent = isWaiting ? (LAUNCH_PHASE_LABELS[phase] || "正在启动游戏...") : "等待游戏启动";
    ovGameState.classList.remove("online");
  }

  // Overview Launch Capsule vs Running Capsule
  const aiActive = Boolean(data.ai_active);
  state.aiActive = aiActive;
  const btnInject = $("#btnInjectAI");
  const capsuleText = $("#launchCapsuleText");
  const btnCancel = $("#btnCancelLaunch");

  btnInject.classList.toggle("hidden", aiActive);
  $("#runningCapsule").classList.toggle("hidden", !aiActive);
  $("#btnRollbackAI").classList.toggle("hidden", !aiActive);

  if (aiActive) {
    btnCancel.classList.add("hidden");
    btnInject.classList.remove("waiting");
    if (!state.busy) btnInject.disabled = false;
  } else if (isWaiting) {
    btnInject.disabled = true;
    btnInject.classList.add("waiting");
    capsuleText.textContent = LAUNCH_PHASE_LABELS[phase] || "正在启动游戏...";
    btnCancel.classList.remove("hidden");
  } else {
    btnInject.classList.remove("waiting");
    btnCancel.classList.add("hidden");
    if (!state.busy) {
      btnInject.disabled = false;
      capsuleText.textContent = pid ? "一键启用 AI" : "一键启动游戏";
    }
  }

  // Launch state transition notifications
  const prevPhase = state.lastLaunchPhase;
  if (LAUNCH_WAITING_PHASES.has(prevPhase) && (phase === "done" || (aiActive && !isWaiting))) {
    showToast("AI 已自动挂载就绪", "ok");
  } else if (prevPhase !== "error" && phase === "error") {
    const errText = ls.error || ls.message || "自动启动或挂载 AI 失败，请查看运行日志。";
    showToast(ls.message || "自动启动失败", "err");
    openInfoModal("自动启动 / 挂载失败", `<p>${escapeHtml(errText)}</p>`);
  }
  state.lastLaunchPhase = phase;

  const activeDiff = data.infantry?.running ? data.infantry.difficulty : (data.prefs?.difficulty ?? 2);
  state.difficulty = activeDiff;
  $$("#difficultyGrid .diff-seg-btn").forEach((btn) => {
    btn.classList.toggle("active", Number(btn.dataset.diff) === Number(activeDiff));
  });

  if (aiActive) {
    const label = data.infantry?.difficulty_label || DIFF_LABELS[activeDiff] || "无限制";
    $("#runningCapsuleText").textContent = `AI 运行中 · ${label}`;
  }

  // Game directory
  const prevDir = state.gameDir;
  state.gameDir = data.game_dir || "";
  $("#lblGameDir").textContent = state.gameDir || "未设定游戏目录";
  if (state.gameDir && state.gameDir !== prevDir) {
    loadGameplay();
    loadBaseConfig();
  }

  renderModePage(data);
  renderLogs(data.logs);
}

function renderModePage(data) {
  const mode = data.mode_status?.mode || "UNCONFIGURED";
  const isOffline = mode === "OFFLINE_AI_READY";
  const isOnline = mode === "PURE_ONLINE";

  $("#cardOfflineMode").classList.toggle("active-offline", isOffline);
  $("#tagOfflineActive").classList.toggle("hidden", !isOffline);
  $("#cardOnlineMode").classList.toggle("active-online", isOnline);
  $("#tagOnlineActive").classList.toggle("hidden", !isOnline);

  const hc = data.health;
  const tp = data.thirdparty;
  const stashExists = Boolean(data.thirdparty_stash_exists);

  const badge = $("#healthBadge");
  const dllAlert = $("#dllAlertStrip");
  const conflictAlert = $("#conflictAlertStrip");
  const restoreStrip = $("#restoreStashStrip");

  const hasDllIssue = Boolean(hc && !hc.ok);
  const hasConflict = Boolean(tp && tp.has_conflicts);

  if (!state.gameDir) {
    badge.className = "health-badge warn";
    badge.textContent = "未设定目录";
    dllAlert.classList.add("hidden");
    conflictAlert.classList.add("hidden");
    restoreStrip.classList.add("hidden");
    return;
  }

  if (hasDllIssue) {
    badge.className = "health-badge err";
    badge.textContent = "环境异常";
    $("#dllAlertText").textContent = hc.summary || "bf1bot.dll 缺失或版本不符";
    dllAlert.classList.remove("hidden");
  } else if (hasConflict) {
    badge.className = "health-badge warn";
    badge.textContent = `发现 ${tp.count} 个冲突插件`;
    dllAlert.classList.add("hidden");
  } else {
    badge.className = "health-badge ok";
    badge.textContent = "环境正常";
    dllAlert.classList.add("hidden");
  }

  if (hasConflict) {
    $("#conflictAlertText").textContent = `检测到 ${tp.count} 个可能冲突的第三方插件：`;
    $("#conflictTags").innerHTML = (tp.conflicts || [])
      .map((c) => `<span class="conflict-tag">${escapeHtml(c.rel_path)}</span>`)
      .join("");
    conflictAlert.classList.remove("hidden");
    restoreStrip.classList.add("hidden");
  } else {
    conflictAlert.classList.add("hidden");
    restoreStrip.classList.toggle("hidden", !stashExists);
  }
}

async function refreshStatus(forceRefresh = false) {
  try {
    const res = await apiGet(forceRefresh ? "/api/status?refresh=1" : "/api/status");
    if (res.ok) renderStatus(res.data);
  } catch (_) {}
}

/* =========================================================================
   Page 1 Actions: Inject, Rollback, Difficulty, Login & 409 Modal
   ========================================================================= */
async function onInjectAI() {
  if (state.busy) return;
  state.busy = true;
  const btn = $("#btnInjectAI");
  const label = $("#launchCapsuleText");
  btn.disabled = true;
  label.textContent = state.pid ? "正在启用..." : "正在准备启动...";
  try {
    const res = await apiPost("/api/inject", {
      difficulty: state.difficulty,
      game_dir: state.gameDir,
    });
    if (res.ok) {
      showToast(res.message || (res.data?.launch_pending ? "正在启动游戏..." : "AI 已启用"), "ok");
      if (res.data) renderStatus(res.data);
    } else {
      showToast(res.message || "启动失败", "err");
      openInfoModal("无法启动 / 启用 AI", `<p>${escapeHtml(res.message)}</p>`);
    }
  } catch (err) {
    showToast(`请求失败: ${err.message}`, "err");
  } finally {
    state.busy = false;
    refreshStatus();
  }
}

async function onCancelLaunch() {
  const res = await apiPost("/api/launch/cancel", {});
  showToast(res.message || "已取消等待", res.ok ? "ok" : "err");
  if (res.data) renderStatus(res.data);
  else refreshStatus();
}

async function onRollbackAI() {
  const ok = await openConfirmModal(
    "局内热卸载",
    "<p>将安全卸载运行中的 AI 并恢复游戏原始状态，不会退出游戏。</p>",
    "确认卸载",
    true
  );
  if (!ok) return;
  const res = await apiPost("/api/rollback", {});
  showToast(res.message || (res.ok ? "已卸载" : "卸载失败"), res.ok ? "ok" : "err");
  refreshStatus();
}

async function onSelectDifficulty(val) {
  const res = await apiPost("/api/difficulty", { difficulty: Number(val) });
  if (res.ok) {
    state.difficulty = Number(val);
    $$("#difficultyGrid .diff-seg-btn").forEach((b) =>
      b.classList.toggle("active", Number(b.dataset.diff) === Number(val))
    );
    showToast(res.message, "ok");
  } else {
    showToast(res.message || "切换失败", "err");
  }
  refreshStatus();
}

async function loadLoginInfo() {
  try {
    const res = await apiGet("/api/login/read");
    if (!res.ok || !res.data) return;
    state.loginLoaded = true;
    $("#inpEmail").value = res.data.ea_email || "";
    $("#inpPlayerName").value = res.data.player_name || "";
    $("#inpPassword").value = "";
    $("#inpPassword").placeholder = "EA 密码";
  } catch (_) {}
}

async function onSaveLogin() {
  const res = await apiPost("/api/login/save", {
    game_dir: state.gameDir,
    email: $("#inpEmail").value.trim(),
    password: $("#inpPassword").value,
    player_name: $("#inpPlayerName").value.trim(),
  });
  showToast(res.message || (res.ok ? "已保存" : "保存失败"), res.ok ? "ok" : "err");
  if (res.ok) {
    $("#inpPassword").value = "";
    loadLoginInfo();
  }
}

function buildDiagHtml(d) {
  const procs = (d.residual_processes || []).map((p) => `${p.name} (${p.pid})`).join(", ") || "无";
  const portTxt = d.port_30721?.in_use ? "被占用" : "正常";
  const lcTxt = d.license_cache?.checked
    ? (d.license_cache.exists ? "存在" : "无")
    : "未设定目录";
  const summary = d.has_conflict
    ? `<div style="color:var(--amber);margin-top:4px;">检测到冲突项，建议点击下方「一键修复」。</div>`
    : `<div style="color:var(--green);margin-top:4px;">当前未检测到 409 登录冲突。</div>`;
  return `
    <div class="diag-box">
      <div class="diag-row"><span>残留进程</span><strong>${escapeHtml(procs)}</strong></div>
      <div class="diag-row"><span>本地 30721 端口</span><strong>${escapeHtml(portTxt)}</strong></div>
      <div class="diag-row"><span>授权缓存</span><strong>${escapeHtml(lcTxt)}</strong></div>
      ${summary}
    </div>
  `;
}

async function open409Modal() {
  modalDismissHandler = null;
  $("#modalTitle").textContent = "409 登录故障修复";
  $("#modalBody").innerHTML = `
    <p>清理残留的 EA / Origin / BF1 进程，并备份后清除过期授权缓存，解决启动登录 409 报错。</p>
    <div id="modal409Diag"></div>
  `;
  $("#modalFooter").innerHTML = `
    <button class="btn btn-surface btn-sm" id="btn409Check">检测状态</button>
    <button class="btn btn-accent btn-sm" id="btn409RunFix">一键修复</button>
  `;
  $("#modalBackdrop").classList.remove("hidden");

  const runCheck = async () => {
    const res = await apiGet("/api/login/diagnose");
    if (res.ok && res.data) {
      $("#modal409Diag").innerHTML = buildDiagHtml(res.data);
    }
  };

  $("#btn409Check").onclick = runCheck;
  $("#btn409RunFix").onclick = async () => {
    const res = await apiPost("/api/login/fix409", { game_dir: state.gameDir });
    showToast(res.message || "修复完成", res.ok ? "ok" : "warn");
    if (res.data?.post_diagnosis) {
      $("#modal409Diag").innerHTML = buildDiagHtml(res.data.post_diagnosis);
    }
    refreshStatus();
  };

  runCheck();
}

/* =========================================================================
   Page 2 Actions: Flat Matrix Controls (Auto-save on change)
   ========================================================================= */
function syncAllToggleLabels() {
  $$(".winui-switch").forEach((sw) => {
    const lbl = sw.nextElementSibling;
    if (lbl && lbl.classList.contains("toggle-state")) {
      lbl.textContent = sw.checked ? "开" : "关";
    }
  });
}

function renderHookGroups() {
  const listEl = $("#hookGroupList");
  const summaryEl = $("#lblHookSummary");
  const swSkip = $("#swSkipConflicts");
  if (swSkip) {
    swSkip.checked = state.skipConflicts !== false;
    const lbl = swSkip.nextElementSibling;
    if (lbl && lbl.classList.contains("toggle-state")) lbl.textContent = swSkip.checked ? "开" : "关";
  }
  if (!listEl) return;
  const groups = state.hookGroups || [];
  const enabledCount = groups.filter((g) => g.enabled).length;
  const conflictCount = groups.filter((g) => g.status === "conflict" || g.status === "partial_conflict").length;
  if (summaryEl) {
    summaryEl.textContent = conflictCount > 0
      ? `${enabledCount}/${groups.length} · ${conflictCount} 冲突`
      : `${enabledCount}/${groups.length} 启用`;
    summaryEl.classList.toggle("has-conflict", conflictCount > 0);
  }
  const statusMap = {
    active: { text: "已挂载", cls: "st-active" },
    ready: { text: "待注入", cls: "st-ready" },
    disabled: { text: "已禁用", cls: "st-disabled" },
    conflict: { text: "冲突跳过", cls: "st-conflict" },
    partial_conflict: { text: "部分冲突", cls: "st-conflict" },
  };
  listEl.innerHTML = groups.map((g) => {
    const st = statusMap[g.status] || statusMap.ready;
    const lockAttr = g.required ? "disabled checked" : (g.enabled ? "checked" : "");
    const cTip = (g.conflict_members && g.conflict_members.length)
      ? ` title="冲突项: ${escapeHtml(g.conflict_members.join(", "))}"`
      : "";
    return `
      <div class="hook-row"${cTip}>
        <div class="hook-row-info">
          <div class="hook-row-title">
            <span class="hook-name">${escapeHtml(g.name)}</span>
            <span class="hook-st-badge ${st.cls}">${st.text}</span>
          </div>
          <div class="hook-desc">${escapeHtml(g.desc)}</div>
        </div>
        <label class="toggle-line">
          <input type="checkbox" class="winui-switch hook-group-cb" data-group-id="${escapeHtml(g.id)}" ${lockAttr} />
        </label>
      </div>
    `;
  }).join("");

  $$(".hook-group-cb").forEach((cb) => {
    cb.addEventListener("change", saveHookGroupSelection);
  });
}

async function saveHookGroupSelection() {
  const disabled = [];
  $$(".hook-group-cb").forEach((cb) => {
    if (!cb.disabled && !cb.checked) disabled.push(cb.dataset.groupId);
  });
  const skip = $("#swSkipConflicts") ? $("#swSkipConflicts").checked : true;
  const res = await apiPost("/api/hooks/save", {
    disabled_hook_groups: disabled,
    skip_conflicts: skip,
  });
  if (res.ok) {
    showToast(res.message || "Hook 方案已保存", "ok");
    if (res.data) renderStatus(res.data);
  } else {
    showToast(res.message || "保存失败", "err");
  }
}

function renderOpsStrengthUI(atkVal, defVal) {
  const atk = Number(atkVal) || 0;
  const def = Number(defVal) || 0;
  state.opsAtkStrength = atk;
  state.opsDefStrength = def;
  const lblAtk = $("#lblOpsAtkVal");
  const lblDef = $("#lblOpsDefVal");
  const rngAtk = $("#rngOpsAtk");
  const rngDef = $("#rngOpsDef");
  if (lblAtk) lblAtk.textContent = atk <= 0 ? "自动平衡" : `${atk}%`;
  if (lblDef) lblDef.textContent = def <= 0 ? "自动平衡" : `${def}%`;
  if (rngAtk) rngAtk.value = String(atk <= 0 ? 100 : Math.max(50, Math.min(150, atk)));
  if (rngDef) rngDef.value = String(def <= 0 ? 100 : Math.max(50, Math.min(150, def)));
}

function clampBotCount(val) {
  const n = Math.max(1, Math.min(255, Math.round(Number(val) || 63)));
  const numEl = $("#numBotCount");
  const rngEl = $("#rngBotCount");
  if (numEl) numEl.value = n;
  if (rngEl) rngEl.value = n;
  return n;
}

function applyGameplayToForm(d) {
  if (!d) return;
  const setChk = (id, val, def = true) => {
    const el = $(id);
    if (el) el.checked = val !== undefined ? Boolean(val) : def;
  };
  setChk("#swAllowIncendiary", d.allow_incendiary, true);
  setChk("#swStrongWeapons", d.strong_weapons, true);
  setChk("#swAllowAA", d.allow_aa, true);
  setChk("#swAllowStationaryAll", d.allow_stationary_all, true);
  setChk("#swV05VehicleFix", d.v04_v05_vehicle_fix, true);
  setChk("#swAllowFlash", d.allow_flash, true);
  setChk("#swAllowTripwire", d.allow_tripwire, true);
  setChk("#swAllowMortar", d.allow_mortar, true);
  setChk("#swPreferAmmoCrate", d.prefer_ammo_crate, false);
  setChk("#swSidearmSwap", d.allow_sidearm_swap, true);
  setChk("#swCrouchBipod", d.allow_crouch_bipod, true);
  setChk("#swSmokeSight", d.allow_smoke_sight, true);
  setChk("#swCustomSmoke", d.allow_custom_smoke, true);
  setChk("#swLethalGrenade", d.allow_lethal_grenade, true);
  setChk("#swDynamite", d.allow_dynamite, true);
  setChk("#swFlare", d.allow_flare, true);
  setChk("#swAllowBayonet", d.allow_bayonet, true);
  setChk("#swAllowAssault", d.allow_assault, true);
  setChk("#swAllowMedic", d.allow_medic, true);
  setChk("#swAllowSupport", d.allow_support, true);
  setChk("#swAllowScout", d.allow_scout, true);
  setChk("#swVehTurretArc", d.veh_turret_arc, true);
  setChk("#swVehTurretNerf", d.veh_turret_nerf, true);
  const tierAim = Array.isArray(d.tier_aim_pct) && d.tier_aim_pct.length === 5 ? d.tier_aim_pct : [100, 100, 100, 100, 100];
  const tierReact = Array.isArray(d.tier_react_pct) && d.tier_react_pct.length === 5 ? d.tier_react_pct : [100, 100, 100, 100, 100];
  for (let i = 0; i < 5; i++) {
    const aVal = Math.max(50, Math.min(180, Number(tierAim[i]) || 100));
    const rVal = Math.max(50, Math.min(180, Number(tierReact[i]) || 100));
    const aEl = $(`.tier-aim-rng[data-tier="${i}"]`);
    const rEl = $(`.tier-react-rng[data-tier="${i}"]`);
    if (aEl) aEl.value = String(aVal);
    if (rEl) rEl.value = String(rVal);
    if ($(`#lblTierAim${i}`)) $(`#lblTierAim${i}`).textContent = `${(aVal / 100).toFixed(2)}x`;
    if ($(`#lblTierReact${i}`)) $(`#lblTierReact${i}`).textContent = `${(rVal / 100).toFixed(2)}x`;
  }
  const md = Number(d.veh_max_inf_dist ?? 135);
  if ($("#rngVehMaxDist")) $("#rngVehMaxDist").value = String(md);
  if ($("#lblVehMaxDistVal")) $("#lblVehMaxDistVal").textContent = `${md} m`;
  if ($("#swSeatPriority")) $("#swSeatPriority").checked = d.enable_player_seat_priority !== false;
  const gbc = Math.max(0, Math.min(255, Number(d.global_bot_count ?? 63)));
  if ($("#rngGlobalBotCount")) $("#rngGlobalBotCount").value = String(gbc);
  if ($("#lblGlobalBotCountVal")) $("#lblGlobalBotCountVal").textContent = gbc === 0 ? "0（跟随原生）" : `${gbc} 人`;
  const sd = Math.max(0, Math.min(200, Number(d.smoke_density_pct ?? 100)));
  if ($("#rngSmokeDensity")) $("#rngSmokeDensity").value = String(sd);
  if ($("#lblSmokeDensityVal")) {
    $("#lblSmokeDensityVal").textContent = sd === 0 ? "0%（禁烟）" : (sd === 100 ? "100%（默认自适应）" : `${sd}%`);
  }
  renderOpsStrengthUI(d.ops_atk_strength ?? 0, d.ops_def_strength ?? 0);
  syncAllToggleLabels();
}

function collectGameplayPayload() {
  const getChk = (id, def = true) => ($(id) ? $(id).checked : def);
  const tierAim = [];
  const tierReact = [];
  for (let i = 0; i < 5; i++) {
    tierAim.push(Number($(`.tier-aim-rng[data-tier="${i}"]`)?.value || 100));
    tierReact.push(Number($(`.tier-react-rng[data-tier="${i}"]`)?.value || 100));
  }
  const vehArc = getChk("#swVehTurretArc", true);
  const vehNerf = getChk("#swVehTurretNerf", true);
  const allowAA = getChk("#swAllowAA", true);
  const allowStationaryAll = getChk("#swAllowStationaryAll", true);
  return {
    game_dir: state.gameDir,
    hook_only: true,
    allow_incendiary: getChk("#swAllowIncendiary", true),
    strong_weapons: getChk("#swStrongWeapons", true),
    allow_aa: allowAA,
    allow_stationary_all: allowStationaryAll,
    v04_v05_vehicle_fix: vehArc || vehNerf || !allowAA || !allowStationaryAll,
    allow_flash: getChk("#swAllowFlash", true),
    allow_tripwire: getChk("#swAllowTripwire", true),
    allow_mortar: getChk("#swAllowMortar", true),
    prefer_ammo_crate: getChk("#swPreferAmmoCrate", false),
    allow_sidearm_swap: getChk("#swSidearmSwap", true),
    allow_crouch_bipod: getChk("#swCrouchBipod", true),
    allow_smoke_sight: getChk("#swSmokeSight", true),
    allow_custom_smoke: getChk("#swCustomSmoke", true),
    allow_lethal_grenade: getChk("#swLethalGrenade", true),
    allow_dynamite: getChk("#swDynamite", true),
    allow_flare: getChk("#swFlare", true),
    allow_bayonet: getChk("#swAllowBayonet", true),
    allow_assault: getChk("#swAllowAssault", true),
    allow_medic: getChk("#swAllowMedic", true),
    allow_support: getChk("#swAllowSupport", true),
    allow_scout: getChk("#swAllowScout", true),
    veh_turret_arc: vehArc,
    veh_turret_nerf: vehNerf,
    enable_player_seat_priority: getChk("#swSeatPriority", true),
    tier_aim_pct: tierAim,
    tier_react_pct: tierReact,
    veh_max_inf_dist: Number($("#rngVehMaxDist")?.value || 135),
    global_bot_count: $("#rngGlobalBotCount") ? Number($("#rngGlobalBotCount").value) : 63,
    smoke_density_pct: $("#rngSmokeDensity") ? Number($("#rngSmokeDensity").value) : 100,
    ops_atk_strength: state.opsAtkStrength,
    ops_def_strength: state.opsDefStrength,
  };
}

function applyBaseConfigToForm(d) {
  if (!d) return;
  if ($("#inpBasePlayerName")) $("#inpBasePlayerName").value = d.player_name || "";
  if ($("#selBaseMatchMode")) $("#selBaseMatchMode").value = d.match_mode || "Conquest0";
  clampBotCount(d.bot_count ?? 63);
  if ($("#swBaseUnlockAll")) $("#swBaseUnlockAll").checked = d.unlock_all !== false;
  if ($("#swBase60Hz")) $("#swBase60Hz").checked = Boolean(d.enable_60hz);
  if ($("#swBaseDedicated")) $("#swBaseDedicated").checked = Boolean(d.use_dedicated_server);
  if ($("#inpCustomBaseDll")) $("#inpCustomBaseDll").value = d.custom_base_dll || "";
  if ($("#numOpsTkt1")) $("#numOpsTkt1").value = String(d.ops_initial_tickets ?? -1);
  if ($("#numOpsTkt2")) $("#numOpsTkt2").value = String(d.ops_battalion2_tickets ?? -1);
  if ($("#numOpsTkt3")) $("#numOpsTkt3").value = String(d.ops_battalion3_tickets ?? -1);
  if ($("#numOpsTkt4")) $("#numOpsTkt4").value = String(d.ops_battalion4_tickets ?? -1);
  if ($("#numOpsTktMin")) $("#numOpsTktMin").value = String(d.ops_sector_min_tickets ?? -1);
  if ($("#numOpsTktRet")) $("#numOpsTktRet").value = String(d.ops_retreat_kill_tickets ?? -1);
  if ($("#lblBaseCfgPath")) $("#lblBaseCfgPath").textContent = d.config_path || "未检测到游戏目录";
  syncAllToggleLabels();
}

async function loadBaseConfig() {
  try {
    const res = await apiGet("/api/base-config/read");
    if (res.ok && res.data) {
      state.baseCfgLoaded = true;
      applyBaseConfigToForm(res.data);
    }
  } catch (_) {}
  loadPerfTuning();
}

let _perfCrowdSupported = true;

function updatePerfCrowdWarnUi(csEn, supported) {
  const warnEl = $("#perfCrowdOverrideWarn");
  if (warnEl) {
    warnEl.classList.toggle("hidden", !(csEn && supported));
  }
  const badge = $("#perfCrowdCompatBadge");
  if (badge) {
    if (supported) {
      badge.textContent = csEn ? "当前：省流 2/0/3 · 10Hz" : "当前：已放行 8/4/8 · 30Hz";
      badge.style.color = csEn ? "#fbbf24" : "#34d399";
    } else {
      badge.textContent = "仅 misaka v0.5.1 底座生效";
      badge.style.color = "var(--text-secondary)";
    }
  }
}

function applyPerfTuningToForm(d) {
  if (!d) return;
  const m = Math.max(1, Math.min(8, Number(d.ray_budget_main ?? 8)));
  const s = Math.max(1, Math.min(4, Number(d.ray_budget_sub ?? 4)));
  const a = Math.max(2, Math.min(8, Number(d.ray_budget_aux ?? 8)));
  const cbEn = Boolean(d.ray_cb_enable);
  const cbMs = Math.max(0.30, Math.min(2.00, Number(d.ray_cb_ms ?? 0.50)));
  const csEn = Boolean(d.crowd_schedule);
  const csSup = Boolean(d.crowd_schedule_supported);
  _perfCrowdSupported = csSup;
  if ($("#rngPerfMain")) $("#rngPerfMain").value = String(m);
  if ($("#rngPerfSub")) $("#rngPerfSub").value = String(s);
  if ($("#rngPerfAux")) $("#rngPerfAux").value = String(a);
  if ($("#swPerfRayCb")) $("#swPerfRayCb").checked = cbEn;
  if ($("#swPerfCrowdSchedule")) {
    $("#swPerfCrowdSchedule").checked = csEn;
    $("#swPerfCrowdSchedule").disabled = !csSup;
  }
  if ($("#rngPerfCbMs")) {
    $("#rngPerfCbMs").value = cbMs.toFixed(2);
    $("#rngPerfCbMs").disabled = !cbEn;
  }
  if ($("#lblPerfMain")) $("#lblPerfMain").textContent = `${m} / 8`;
  if ($("#lblPerfSub")) $("#lblPerfSub").textContent = `${s} / 4`;
  if ($("#lblPerfAux")) $("#lblPerfAux").textContent = `${a} / 8`;
  if ($("#lblPerfCbMs")) $("#lblPerfCbMs").textContent = `${cbMs.toFixed(2)} ms`;
  updatePerfCrowdWarnUi(csEn, csSup);
  const stHint = $("#perfTuningStatusHint");
  if (stHint) {
    const liveTag = d.live_injected ? "已挂载 · 热生效" : "待挂载";
    const cbTag = cbEn ? `${cbMs.toFixed(2)}ms 熔断` : "熔断关";
    const csTag = csSup ? (csEn ? " · 节流开(2/0/3)" : " · 节流关") : "";
    stHint.textContent = `${liveTag} · ${m}/${s}/${a} · ${cbTag}${csTag}`;
  }
  syncAllToggleLabels();
}

async function loadPerfTuning() {
  try {
    const res = await apiGet("/api/perf/read");
    if (res.ok && res.data) applyPerfTuningToForm(res.data);
  } catch (_) {}
}

let perfSaveTimer = null;
function schedulePerfTuningSave(immediate = false) {
  const m = Math.max(1, Math.min(8, Number($("#rngPerfMain")?.value || 8)));
  const s = Math.max(1, Math.min(4, Number($("#rngPerfSub")?.value || 1)));
  const a = Math.max(2, Math.min(8, Number($("#rngPerfAux")?.value || 8)));
  const cbEn = $("#swPerfRayCb") ? $("#swPerfRayCb").checked : true;
  const cbMs = Math.max(0.30, Math.min(2.00, Number($("#rngPerfCbMs")?.value || 0.50)));
  const csEn = $("#swPerfCrowdSchedule") ? $("#swPerfCrowdSchedule").checked : false;
  if ($("#lblPerfMain")) $("#lblPerfMain").textContent = `${m} / 8`;
  if ($("#lblPerfSub")) $("#lblPerfSub").textContent = `${s} / 4`;
  if ($("#lblPerfAux")) $("#lblPerfAux").textContent = `${a} / 8`;
  if ($("#lblPerfCbMs")) $("#lblPerfCbMs").textContent = `${cbMs.toFixed(2)} ms`;
  if ($("#rngPerfCbMs")) $("#rngPerfCbMs").disabled = !cbEn;
  updatePerfCrowdWarnUi(csEn, _perfCrowdSupported);
  syncAllToggleLabels();

  clearTimeout(perfSaveTimer);
  perfSaveTimer = setTimeout(async () => {
    try {
      const res = await apiPost("/api/perf/save", {
        ray_budget_main: m,
        ray_budget_sub: s,
        ray_budget_aux: a,
        ray_cb_enable: cbEn,
        ray_cb_ms: cbMs,
        crowd_schedule: csEn,
      });
      if (res.ok) {
        if (res.data) applyPerfTuningToForm(res.data);
        showToast(res.message || "性能调节已保存", "ok");
      } else {
        showToast(res.message || "保存性能调节失败", "err");
      }
    } catch (err) {
      showToast(`保存失败: ${err.message}`, "err");
    }
  }, immediate ? 20 : 180);
}

let baseCfgSaveTimer = null;
function scheduleBaseConfigSave() {
  const hint = $("#consoleSaveHint");
  if (hint) {
    hint.style.color = "";
    hint.textContent = "保存底座配置中...";
  }
  clearTimeout(baseCfgSaveTimer);
  baseCfgSaveTimer = setTimeout(async () => {
    try {
        const readOpsInt = (id) => {
          const s = ($(id)?.value ?? "").trim();
          if (!s) return -1;
          const n = Number(s);
          return Number.isFinite(n) ? Math.trunc(n) : -1;
        };
        const payload = {
        game_dir: state.gameDir,
        player_name: $("#inpBasePlayerName")?.value || "",
        match_mode: $("#selBaseMatchMode")?.value || "Conquest0",
        bot_count: clampBotCount($("#numBotCount")?.value),
        unlock_all: $("#swBaseUnlockAll") ? $("#swBaseUnlockAll").checked : true,
        bayonet_charge: $("#swAllowBayonet") ? $("#swAllowBayonet").checked : true,
        enable_60hz: $("#swBase60Hz") ? $("#swBase60Hz").checked : false,
        use_dedicated_server: $("#swBaseDedicated") ? $("#swBaseDedicated").checked : false,
        ops_initial_tickets: readOpsInt("#numOpsTkt1"),
        ops_battalion2_tickets: readOpsInt("#numOpsTkt2"),
        ops_battalion3_tickets: readOpsInt("#numOpsTkt3"),
        ops_battalion4_tickets: readOpsInt("#numOpsTkt4"),
        ops_sector_min_tickets: readOpsInt("#numOpsTktMin"),
        ops_retreat_kill_tickets: readOpsInt("#numOpsTktRet"),
      };
      const res = await apiPost("/api/base-config/save", payload);
      if (res.ok) {
        if (res.data) applyBaseConfigToForm(res.data);
        if (hint) {
          hint.textContent = "已写入 config.txt（重启游戏生效）";
          hint.style.color = "var(--amber, #f0b429)";
        }
        showToast(res.message || "底座配置已保存", "ok");
      } else {
        showToast(res.message || "保存底座配置失败", "err");
      }
    } catch (err) {
      showToast(`保存失败: ${err.message}`, "err");
    }
  }, 260);
}

async function onRestoreBaseConfig() {
  const ok = await openConfirmModal(
    "一键还原底座默认配置",
    "<p>将还原游戏目录原生 <code>config.txt</code> 至修改前的初始备份状态（若无备份则恢复标准默认值），确定继续吗？</p>",
    "确认还原",
    true
  );
  if (!ok) return;
  const res = await apiPost("/api/base-config/restore", { game_dir: state.gameDir });
  showToast(res.message || (res.ok ? "已还原" : "还原失败"), res.ok ? "ok" : "err");
  if (res.ok && res.data) applyBaseConfigToForm(res.data);
}

async function loadGameplay() {
  try {
    const res = await apiGet("/api/gameplay/read");
    if (res.ok && res.data) {
      state.gameplayLoaded = true;
      applyGameplayToForm(res.data);
    }
  } catch (_) {}
}

let gameplaySaveTimer = null;
let saveHintClearTimer = null;

function scheduleGameplaySave() {
  const hint = $("#consoleSaveHint");
  if (hint) {
    hint.style.color = "";
    hint.textContent = "保存中...";
  }
  clearTimeout(gameplaySaveTimer);
  gameplaySaveTimer = setTimeout(async () => {
    try {
      const res = await apiPost("/api/gameplay/save", collectGameplayPayload());
      if (res.ok) {
        const needsRestart = res.data?.needs_restart === true;
        clearTimeout(saveHintClearTimer);
        if (needsRestart) {
          if (hint) {
            hint.textContent = "已写入配置，彻底重启游戏后生效";
            hint.style.color = "var(--amber, #f0b429)";
          }
          showToast(res.message || "已写入配置，彻底重启游戏后生效", "warn");
          saveHintClearTimer = setTimeout(() => {
            if (hint) {
              hint.textContent = "";
              hint.style.color = "";
            }
          }, 4000);
        } else {
          if (hint) {
            hint.style.color = "";
            hint.textContent = res.message || "已自动保存";
          }
          saveHintClearTimer = setTimeout(() => {
            if (hint) hint.textContent = "";
          }, 2000);
        }
      } else {
        if (hint) {
          hint.textContent = "";
          hint.style.color = "";
        }
        showToast(res.message || "保存失败", "err");
      }
      refreshStatus();
    } catch (err) {
      if (hint) {
        hint.textContent = "";
        hint.style.color = "";
      }
      showToast(`保存失败: ${err.message}`, "err");
    }
  }, 240);
}

async function onApplyRecommended() {
  const res = await apiPost("/api/gameplay/recommended", { game_dir: state.gameDir });
  showToast(res.message || (res.ok ? "已恢复推荐" : "操作失败"), res.ok ? "ok" : "err");
  if (res.ok && res.data) applyGameplayToForm(res.data);
  refreshStatus();
}

/* =========================================================================
   Page 3 Actions: Mode Switcher
   ========================================================================= */
async function onPickDir() {
  const res = await apiPost("/api/mode/pick-dir", {});
  if (res.ok && !res.data?.cancelled) {
    showToast(res.message, "ok");
    if (res.data?.status) renderStatus(res.data.status);
  }
}

async function onDeployOffline() {
  const res = await apiPost("/api/mode/deploy-offline", { game_dir: state.gameDir });
  showToast(res.message || (res.ok ? "部署成功" : "部署失败"), res.ok ? "ok" : "err");
  refreshStatus();
}

async function onSwitchOnline() {
  const ok = await openConfirmModal(
    "切换为在线模式",
    `<p>将暂存离线核心并零残留清理离线文件，完整保留你的 <code>config.txt</code> 与存档，切换后可直接启动正版联机。</p>`,
    "确认切换",
    true
  );
  if (!ok) return;
  const res = await apiPost("/api/mode/switch-online", { game_dir: state.gameDir });
  showToast(res.message, res.ok ? "ok" : "err");
  refreshStatus();
}

async function onSwitchVanilla() {
  const ok = await openConfirmModal(
    "回退纯净版 bf1bot",
    `<p>还原为原版 bf1bot，保留你的账号和存档。</p>`,
    "确认回退"
  );
  if (!ok) return;
  const res = await apiPost("/api/mode/switch-vanilla", { game_dir: state.gameDir });
  showToast(res.message, res.ok ? "ok" : "err");
  refreshStatus();
}

async function onStashThirdparty() {
  const res = await apiPost("/api/mode/stash-thirdparty", { game_dir: state.gameDir });
  showToast(res.message, res.ok ? "ok" : "err");
  refreshStatus();
}

async function onRestoreThirdparty() {
  const res = await apiPost("/api/mode/restore-thirdparty", { game_dir: state.gameDir });
  showToast(res.message, res.ok ? "ok" : "err");
  refreshStatus();
}

/* =========================================================================
   Page 4 Actions: Names Pool
   ========================================================================= */
async function loadNames() {
  try {
    const res = await apiGet("/api/names/read");
    if (res.ok && res.data) {
      state.namesLoaded = true;
      $("#txtNamesEditor").value = res.data.content || "";
      $("#lblNamesCount").textContent = res.data.count ?? 0;
    }
  } catch (_) {}
}

async function onSaveNames() {
  const res = await apiPost("/api/names/save", { content: $("#txtNamesEditor").value });
  showToast(res.message, res.ok ? "ok" : "err");
  if (res.ok && res.data) {
    $("#txtNamesEditor").value = res.data.content;
    $("#lblNamesCount").textContent = res.data.count;
  }
}

let _pickingNames = false;
async function onPickImportNames() {
  if (_pickingNames) return;
  _pickingNames = true;
  const btn = $("#btnImportNames");
  if (btn) btn.disabled = true;
  try {
    const res = await apiPost("/api/names/pick-import", {});
    if (res.ok && res.data?.cancelled) return;
    if (res.ok && res.data) {
      showToast(res.message, "ok");
      $("#txtNamesEditor").value = res.data.content;
      $("#lblNamesCount").textContent = res.data.count;
      return;
    }
    if (res.data?.fallback) {
      $("#fileImportNames").click();
      return;
    }
    showToast(res.message || "导入失败", "err");
  } catch (_) {
    $("#fileImportNames").click();
  } finally {
    _pickingNames = false;
    if (btn) btn.disabled = false;
  }
}

async function onImportNamesFile(file) {
  if (!file) return;
  const text = await file.text();
  const res = await apiPost("/api/names/import", { content: text });
  showToast(res.message, res.ok ? "ok" : "err");
  if (res.ok && res.data) {
    $("#txtNamesEditor").value = res.data.content;
    $("#lblNamesCount").textContent = res.data.count;
  }
}

async function onRestoreNames() {
  const ok = await openConfirmModal(
    "恢复默认名称库",
    "<p>将使用内置默认列表覆盖当前名称库，确定继续吗？</p>",
    "确认恢复"
  );
  if (!ok) return;
  const res = await apiPost("/api/names/restore-default", {});
  showToast(res.message, res.ok ? "ok" : "err");
  if (res.ok && res.data) {
    $("#txtNamesEditor").value = res.data.content;
    $("#lblNamesCount").textContent = res.data.count;
  }
}

async function onApplyNamesLive() {
  const res = await apiPost("/api/names/apply-live", {});
  showToast(res.message, res.ok ? "ok" : "err");
}

/* =========================================================================
   Page 5: Version & About (1:1 FufuLauncher Tree + Reader)
   ========================================================================= */
async function loadUpdaterStatus() {
  try {
    const res = await apiGet("/api/updater/status");
    if (!res.ok || !res.data) return;
    state.updaterLoaded = true;
    const d = res.data;
    state.updateUrl = d.update_url || "";
    state.useMirror = d.use_mirror !== false;
    state.rollbackAvailable = Boolean(d.rollback_available);
    if (d.version) state.versionStr = d.version;
    if (d.released_at) state.releasedAt = d.released_at;
    $("#btnRollbackUpdate").disabled = !state.rollbackAvailable;
  } catch (_) {}
}

function formatChangelogLine(raw) {
  const text = String(raw || "");
  const idx = text.indexOf("：");
  if (idx > 0 && idx <= 26) {
    const lead = text.slice(0, idx);
    const rest = text.slice(idx + 1);
    return `<strong class="cl-lead">${escapeHtml(lead)}</strong>：${escapeHtml(rest)}`;
  }
  return escapeHtml(text);
}

function renderDocsTree(filterText = "") {
  const q = String(filterText || "").trim().toLowerCase();
  const listEl = $("#treeVersionList");
  const aboutBtn = $(`.tree-item[data-doc-id="about-project"]`);

  if (aboutBtn) {
    const showAbout = !q || "关于项目 bf1 bot ai icarusky misaka 枪法 走线 兵种 载具".includes(q);
    aboutBtn.classList.toggle("hidden", !showAbout);
  }

  const matched = state.changelogEntries.filter((entry) => {
    if (!q) return true;
    const hay = [
      entry.version,
      entry.date,
      entry.tag,
      ...(entry.groups || []).flatMap((g) => [g.title, ...(g.items || [])]),
      ...(entry.items || []),
    ]
      .join(" ")
      .toLowerCase();
    return hay.includes(q);
  });

  listEl.innerHTML = matched
    .map((entry, idx) => {
      const id = `ver:${entry.version}`;
      const isActive = state.activeDocId === id;
      const badge = idx === 0 && !q ? `<span class="tree-ver-tag">最新</span>` : "";
      return `
        <button class="tree-item indent ${isActive ? "active" : ""}" data-doc-id="${escapeHtml(id)}">
          <span>${escapeHtml(entry.version)}</span>
          ${badge}
        </button>
      `;
    })
    .join("");

  // Sync active class on About button
  if (aboutBtn) {
    aboutBtn.classList.toggle("active", state.activeDocId === "about-project");
  }

  // Bind clicks on generated version buttons
  $$("#treeVersionList .tree-item").forEach((btn) => {
    btn.addEventListener("click", () => selectDocItem(btn.dataset.docId));
  });
}

function openExternalUrl(url) {
  if (!url) return;
  const api = window.pywebview?.api;
  if (api && typeof api.open_external === "function") {
    api.open_external(url);
  } else {
    window.open(url, "_blank", "noopener,noreferrer");
  }
}

function renderAboutProjectContent() {
  $("#docsReaderTitle").textContent = "关于项目";
  $("#docsAuthor").textContent = "icarusky";
  $("#docsDate").textContent = `v${state.versionStr}`;
  $("#docsReaderBody").innerHTML = `
    <p class="about-lead">
      <strong>BF1 Bot AI</strong> 是面向 <strong>misaka 离线底座</strong>的纯 C++ 独立外置 AI 大脑与轻量化控制台：采用零改盘<strong>纯净热加载架构</strong>，不修改、不覆盖游戏目录任何底座文件，支持实时热切与安全热卸载。
    </p>
    <div class="about-pillars">
      <div class="about-pillar">
        <div class="about-pillar-title"><span>🎯 步兵战斗（VU-Combat 系统）与烟幕感知</span></div>
        <div class="about-pillar-desc">基于自研 <strong>VU-Combat</strong> 拟真战斗系统：实时弹道提前量与重力下坠补偿、5 档等级反应与散布曲线、并发集火防瞬融，以及三态烟幕视线隔绝模型，消除 Bot 隔烟无视遮挡射击。</div>
      </div>
      <div class="about-pillar">
        <div class="about-pillar-title"><span>🧭 战术移动、行动重构与满员换边</span></div>
        <div class="about-pillar-desc">提供三级脱困与友军让路、高点与多干线分流、原生占领区几何进圈、行动模式局内自动动态平衡、反偷家复活分流，以及 32v32 满员无限往返换边。</div>
      </div>
      <div class="about-pillar">
        <div class="about-pillar-title"><span>🚜 载具极简定点修复 Hook</span></div>
        <div class="about-pillar-desc">尊重底座原生载具驾驶寻路，仅对痛点做最小必要修复：钳制固定射界车体防 360° 穿模开火，限制炮塔/机枪反步兵瞬甩与超视距锁定，并支持热调反步兵最大射程。</div>
      </div>
      <div class="about-pillar">
        <div class="about-pillar-title"><span>🛡️ 第三方 MOD / 寒霜启动器兼容说明</span></div>
        <div class="about-pillar-desc"><strong>寒霜（Frosty）MOD</strong>：零改盘原生兼容，先通过 Frosty 启动游戏进主菜单，再点击本启动器「一键纯净注入」即可。<br/><strong>第三方优化器</strong>：支持自动穿透代理链识别真底座，撞车 Hook 自动跳过并标黄，也可在控制台手动指定底座 DLL 路径。</div>
      </div>
    </div>
    <div class="about-credits">
      <span>制作：<strong>icarusky</strong></span>
      <span>·</span>
      <a href="https://space.bilibili.com/443252055" data-external="https://space.bilibili.com/443252055" target="_blank" rel="noopener noreferrer">B站主页</a>
      <span>·</span>
      <a href="https://github.com/Icarusky/bf1-offline-ai-releases" data-external="https://github.com/Icarusky/bf1-offline-ai-releases" target="_blank" rel="noopener noreferrer">GitHub</a>
      <span>·</span>
      <span>致敬 BF1BOT 原作者：<a href="https://space.bilibili.com/519603070" data-external="https://space.bilibili.com/519603070" target="_blank" rel="noopener noreferrer">Misaka_Mikoto_01</a></span>
    </div>
  `;
}

function renderVersionEntry(entry) {
  if (!entry) return;
  $("#docsReaderTitle").textContent = entry.version;
  $("#docsAuthor").textContent = "icarusky";
  $("#docsDate").textContent = entry.date || state.releasedAt || "2026-12-09";

  const groups = Array.isArray(entry.groups) ? entry.groups : [];
  if (groups.length) {
    $("#docsReaderBody").innerHTML = groups
      .map(
        (grp) => `
          <section class="cl-section">
            <h2 class="cl-section-title">${escapeHtml(grp.title)}</h2>
            <ul class="cl-list">
              ${(grp.items || []).map((it) => `<li>${formatChangelogLine(it)}</li>`).join("")}
            </ul>
          </section>
        `
      )
      .join("");
  } else {
    $("#docsReaderBody").innerHTML = `
      <section class="cl-section">
        <ul class="cl-list">
          ${(entry.items || []).map((it) => `<li>${formatChangelogLine(it)}</li>`).join("")}
        </ul>
      </section>
    `;
  }
}

function selectDocItem(docId) {
  state.activeDocId = docId;
  $$("#docsTreeList .tree-item").forEach((b) =>
    b.classList.toggle("active", b.dataset.docId === docId)
  );
  if (docId === "about-project") {
    renderAboutProjectContent();
    return;
  }
  const verName = docId.startsWith("ver:") ? docId.slice(4) : docId;
  const entry = state.changelogEntries.find((e) => e.version === verName) || state.changelogEntries[0];
  if (entry) renderVersionEntry(entry);
}

async function loadChangelog() {
  try {
    const res = await apiGet("/api/changelog");
    if (!res.ok || !res.data) return;
    state.changelogLoaded = true;
    state.changelogEntries = Array.isArray(res.data.entries) ? res.data.entries : [];
    if (!state.activeDocId) {
      state.activeDocId = state.changelogEntries.length
        ? `ver:${state.changelogEntries[0].version}`
        : "about-project";
    }
    renderDocsTree($("#inpDocsSearch")?.value || "");
    selectDocItem(state.activeDocId);
  } catch (_) {}
}

async function onCheckUpdate() {
  const box = $("#remoteResultBox");
  box.classList.remove("hidden");
  box.textContent = "正在检查更新...";
  const res = await apiPost("/api/updater/check", {
    url: state.updateUrl,
    use_mirror: state.useMirror,
  });
  if (!res.ok) {
    box.textContent = res.message || "检查更新失败";
    $("#btnApplyRemote").classList.add("hidden");
    showToast(res.message || "检查更新失败", "warn");
    return;
  }
  const d = res.data;
  if (d.has_update) {
    box.textContent = `发现新版本 v${d.remote_version}\n${d.notes || ""}`.trim();
    $("#btnApplyRemote").classList.remove("hidden");
    showToast(`发现新版本 v${d.remote_version}`, "ok");
  } else {
    box.textContent = `当前已是最新版本 v${d.current_version}`;
    $("#btnApplyRemote").classList.add("hidden");
    showToast("已是最新版本", "ok");
  }
}

async function onApplyRemote() {
  showToast("正在下载并应用补丁...", "ok");
  const res = await apiPost("/api/updater/apply-remote", {
    url: state.updateUrl,
    use_mirror: state.useMirror,
  });
  showToast(res.message, res.ok ? "ok" : "err");
  if (res.ok) {
    $("#btnApplyRemote").classList.add("hidden");
    state.changelogLoaded = false;
    state.activeDocId = "";
    loadUpdaterStatus();
    loadChangelog();
    refreshStatus();
  }
}

async function autoCheckUpdateOnStartup() {
  if (state.autoUpdateChecked || !state.updateUrl) return;
  state.autoUpdateChecked = true;
  try {
    const res = await apiPost("/api/updater/check", {
      url: state.updateUrl,
      use_mirror: state.useMirror,
    });
    if (!res.ok || !res.data || !res.data.has_update) return;
    const d = res.data;
    const box = $("#remoteResultBox");
    if (box) {
      box.classList.remove("hidden");
      box.textContent = `发现新版本 v${d.remote_version}\n${d.notes || ""}`.trim();
    }
    $("#btnApplyRemote")?.classList.remove("hidden");
    const backdrop = $("#modalBackdrop");
    if (backdrop && !backdrop.classList.contains("hidden")) return;
    const notesHtml = d.notes
      ? `<p style="margin-top:8px;white-space:pre-wrap;color:var(--text-muted);">${escapeHtml(d.notes)}</p>`
      : "";
    const ok = await openConfirmModal(
      `发现新版本 v${escapeHtml(d.remote_version)}`,
      `<p>当前版本：<strong>v${escapeHtml(d.current_version)}</strong> → 最新版本：<strong>v${escapeHtml(d.remote_version)}</strong></p>` +
        notesHtml +
        `<p style="margin-top:10px;font-size:12px;color:var(--text-muted);">更新前会自动备份旧文件，如有需要可随时在「更新日志」页一键回滚。</p>`,
      "立即更新",
      false
    );
    if (ok) {
      await onApplyRemote();
    }
  } catch (_) {}
}

async function onApplyLocalZip() {
  const res = await apiPost("/api/updater/apply-local", {});
  if (res.data?.cancelled) return;
  showToast(res.message, res.ok ? "ok" : "err");
  if (res.ok) {
    state.changelogLoaded = false;
    state.activeDocId = "";
    loadUpdaterStatus();
    loadChangelog();
    refreshStatus();
  }
}

async function onRollbackUpdate() {
  const ok = await openConfirmModal(
    "回滚上一版本",
    "<p>将从最近一次更新备份中恢复旧版本文件，确定回滚吗？</p>",
    "确认回滚",
    true
  );
  if (!ok) return;
  const res = await apiPost("/api/updater/rollback", {});
  showToast(res.message, res.ok ? "ok" : "err");
  if (res.ok) {
    state.changelogLoaded = false;
    state.activeDocId = "";
    loadUpdaterStatus();
    loadChangelog();
    refreshStatus();
  }
}

/* =========================================================================
   Event Wiring & Bootstrap
   ========================================================================= */
function bindEvents() {
  // Left 56px Rail navigation
  $$(".rail-item").forEach((btn) =>
    btn.addEventListener("click", () => switchPage(btn.dataset.page))
  );

  // Wallpaper picker
  $("#btnWallpaperMenu").addEventListener("click", openWallpaperModal);

  // Console sub-tabs
  $$(".winui-seg-btn").forEach((btn) =>
    btn.addEventListener("click", () => switchSubtab(btn.dataset.subtab))
  );

  // Help `?` modals
  $$(".help-btn").forEach((btn) => {
    btn.addEventListener("click", (e) => {
      e.preventDefault();
      e.stopPropagation();
      const item = HELP_CONTENT[btn.dataset.help];
      if (item) openInfoModal(item.title, item.html);
    });
  });

  // Modal close
  $("#btnModalClose").addEventListener("click", () => {
    if (modalDismissHandler) modalDismissHandler();
    else closeModal();
  });
  $("#modalBackdrop").addEventListener("click", (e) => {
    if (e.target === $("#modalBackdrop")) {
      if (modalDismissHandler) modalDismissHandler();
      else closeModal();
    }
  });

  // Bottom log drawer
  $("#btnToggleLog").addEventListener("click", () => {
    const drawer = $("#logDrawer");
    const collapsed = drawer.classList.toggle("collapsed");
    $("#logToggleText").textContent = collapsed ? "展开" : "收起";
  });

  // Page 1: Overview
  $("#btnInjectAI")?.addEventListener("click", onInjectAI);
  $("#btnCancelLaunch")?.addEventListener("click", onCancelLaunch);
  $("#btnRollbackAI")?.addEventListener("click", onRollbackAI);
  $$("#difficultyGrid .diff-seg-btn").forEach((btn) =>
    btn.addEventListener("click", () => onSelectDifficulty(btn.dataset.diff))
  );
  $("#btnToggleHookMgr")?.addEventListener("click", () => {
    const body = $("#hookMgrBody");
    const lbl = $("#lblHookExpand");
    if (!body) return;
    const hidden = body.classList.toggle("hidden");
    if (lbl) lbl.textContent = hidden ? "展开" : "收起";
  });
  $("#swSkipConflicts")?.addEventListener("change", () => {
    syncAllToggleLabels();
    saveHookGroupSelection();
  });

  // Page 2: Console Sub-tab A (Hook controls — zero disk writes)
  $$(".hook-ctrl-switch").forEach((sw) => {
    sw.addEventListener("change", () => {
      const classIds = ["#swAllowAssault", "#swAllowMedic", "#swAllowSupport", "#swAllowScout"];
      if (classIds.includes(`#${sw.id}`)) {
        const anyOn = classIds.some((cid) => $(cid)?.checked);
        if (!anyOn) {
          sw.checked = true;
          syncAllToggleLabels();
          showToast("至少保留 1 个允许兵种", "warn");
          return;
        }
      }
      syncAllToggleLabels();
      scheduleGameplaySave();
    });
  });
  $("#btnApplyRecommended")?.addEventListener("click", onApplyRecommended);
  $("#rngOpsAtk")?.addEventListener("input", (e) => {
    const v = Math.max(50, Math.min(150, Number(e.target.value) || 100));
    renderOpsStrengthUI(v, state.opsDefStrength);
  });
  $("#rngOpsAtk")?.addEventListener("change", (e) => {
    const v = Math.max(50, Math.min(150, Number(e.target.value) || 100));
    renderOpsStrengthUI(v, state.opsDefStrength);
    scheduleGameplaySave();
  });
  $("#rngOpsDef")?.addEventListener("input", (e) => {
    const v = Math.max(50, Math.min(150, Number(e.target.value) || 100));
    renderOpsStrengthUI(state.opsAtkStrength, v);
  });
  $("#rngOpsDef")?.addEventListener("change", (e) => {
    const v = Math.max(50, Math.min(150, Number(e.target.value) || 100));
    renderOpsStrengthUI(state.opsAtkStrength, v);
    scheduleGameplaySave();
  });
  $("#btnOpsAutoReset")?.addEventListener("click", () => {
    renderOpsStrengthUI(0, 0);
    scheduleGameplaySave();
  });
  $("#btnToggleAdvHook")?.addEventListener("click", () => {
    const p = $("#advHookPanel");
    if (!p) return;
    const isHidden = p.classList.toggle("hidden");
    $("#btnToggleAdvHook").textContent = isHidden ? "展开" : "收起";
  });
  $$(".tier-aim-rng").forEach((el) => {
    const idx = el.dataset.tier;
    el.addEventListener("input", () => {
      const v = Number(el.value || 100);
      if ($(`#lblTierAim${idx}`)) $(`#lblTierAim${idx}`).textContent = `${(v / 100).toFixed(2)}x`;
    });
    el.addEventListener("change", scheduleGameplaySave);
  });
  $$(".tier-react-rng").forEach((el) => {
    const idx = el.dataset.tier;
    el.addEventListener("input", () => {
      const v = Number(el.value || 100);
      if ($(`#lblTierReact${idx}`)) $(`#lblTierReact${idx}`).textContent = `${(v / 100).toFixed(2)}x`;
    });
    el.addEventListener("change", scheduleGameplaySave);
  });
  $("#btnResetTierTuning")?.addEventListener("click", () => {
    for (let i = 0; i < 5; i++) {
      const aEl = $(`.tier-aim-rng[data-tier="${i}"]`);
      const rEl = $(`.tier-react-rng[data-tier="${i}"]`);
      if (aEl) aEl.value = "100";
      if (rEl) rEl.value = "100";
      if ($(`#lblTierAim${i}`)) $(`#lblTierAim${i}`).textContent = "1.00x";
      if ($(`#lblTierReact${i}`)) $(`#lblTierReact${i}`).textContent = "1.00x";
    }
    scheduleGameplaySave();
    showToast("已恢复五档 Bot 默认枪法与反应", "ok");
  });
  $("#rngVehMaxDist")?.addEventListener("input", (e) => {
    if ($("#lblVehMaxDistVal")) $("#lblVehMaxDistVal").textContent = `${e.target.value} m`;
  });
  $("#rngVehMaxDist")?.addEventListener("change", scheduleGameplaySave);
  $("#rngGlobalBotCount")?.addEventListener("input", (e) => {
    const v = Number(e.target.value);
    if ($("#lblGlobalBotCountVal")) $("#lblGlobalBotCountVal").textContent = v === 0 ? "0（跟随原生）" : `${v} 人`;
  });
  $("#rngGlobalBotCount")?.addEventListener("change", scheduleGameplaySave);
  $("#rngSmokeDensity")?.addEventListener("input", (e) => {
    const v = Number(e.target.value);
    if ($("#lblSmokeDensityVal")) {
      $("#lblSmokeDensityVal").textContent = v === 0 ? "0%（禁烟）" : (v === 100 ? "100%（默认自适应）" : `${v}%`);
    }
  });
  $("#rngSmokeDensity")?.addEventListener("change", scheduleGameplaySave);

  // Page 2: Console Sub-tab B (Native config.txt editor + 1-click restore + custom base DLL)
  $$(".base-cfg-switch").forEach((sw) => {
    sw.addEventListener("change", () => {
      syncAllToggleLabels();
      scheduleBaseConfigSave();
    });
  });
  $("#btnOpenGameDir")?.addEventListener("click", async () => {
    const res = await apiPost("/api/base-config/open-dir", { game_dir: state.gameDir });
    if (!res.ok) showToast(res.message || "打开目录失败", "err");
  });
  $("#btnPickBaseDll")?.addEventListener("click", async () => {
    const res = await apiPost("/api/base-dll/pick", {});
    if (res.ok && res.data && !res.data.cancelled) {
      if ($("#inpCustomBaseDll")) $("#inpCustomBaseDll").value = res.data.custom_base_dll || "";
      showToast(res.message || "已指定底座 DLL", "ok");
      refreshStatus(true);
    }
  });
  $("#btnClearBaseDll")?.addEventListener("click", async () => {
    const res = await apiPost("/api/base-dll/pick", { clear: true });
    if (res.ok) {
      if ($("#inpCustomBaseDll")) $("#inpCustomBaseDll").value = "";
      showToast(res.message || "已恢复自动识别", "ok");
      refreshStatus(true);
    }
  });
  $("#inpBasePlayerName")?.addEventListener("change", scheduleBaseConfigSave);
  $("#selBaseMatchMode")?.addEventListener("change", scheduleBaseConfigSave);
  $("#rngBotCount")?.addEventListener("input", (e) => clampBotCount(e.target.value));
  $("#rngBotCount")?.addEventListener("change", (e) => {
    clampBotCount(e.target.value);
    scheduleBaseConfigSave();
  });
  $("#numBotCount")?.addEventListener("change", (e) => {
    clampBotCount(e.target.value);
    scheduleBaseConfigSave();
  });
  $("#btnBotInc")?.addEventListener("click", () => {
    clampBotCount(Number($("#numBotCount")?.value || 63) + 1);
    scheduleBaseConfigSave();
  });
  $("#btnBotDec")?.addEventListener("click", () => {
    clampBotCount(Number($("#numBotCount")?.value || 63) - 1);
    scheduleBaseConfigSave();
  });
  $("#btnRestoreBaseCfg")?.addEventListener("click", onRestoreBaseConfig);
  $$(".ops-ticket-inp").forEach((el) => el.addEventListener("change", scheduleBaseConfigSave));
  $("#btnOpsTicketsReset")?.addEventListener("click", () => {
    $$(".ops-ticket-inp").forEach((el) => { el.value = "-1"; });
    scheduleBaseConfigSave();
  });

  // Perf Tuning (in Base Config tab bottom)
  $("#swPerfRayCb")?.addEventListener("change", () => schedulePerfTuningSave(true));
  $("#swPerfCrowdSchedule")?.addEventListener("change", () => schedulePerfTuningSave(true));
  ["#rngPerfMain", "#rngPerfSub", "#rngPerfAux", "#rngPerfCbMs"].forEach((sel) => {
    const el = $(sel);
    if (!el) return;
    el.addEventListener("input", () => schedulePerfTuningSave(false));
    el.addEventListener("change", () => schedulePerfTuningSave(true));
  });
  $$(".perf-preset-btn").forEach((btn) => {
    btn.addEventListener("click", () => {
      if ($("#rngPerfMain")) $("#rngPerfMain").value = btn.dataset.m || "8";
      if ($("#rngPerfSub")) $("#rngPerfSub").value = btn.dataset.s || "1";
      if ($("#rngPerfAux")) $("#rngPerfAux").value = btn.dataset.a || "8";
      if ($("#swPerfRayCb")) $("#swPerfRayCb").checked = btn.dataset.cb === "1";
      if ($("#rngPerfCbMs")) $("#rngPerfCbMs").value = btn.dataset.ms || "0.50";
      if ($("#swPerfCrowdSchedule") && _perfCrowdSupported && btn.dataset.cs !== undefined) {
        $("#swPerfCrowdSchedule").checked = btn.dataset.cs === "1";
      }
      schedulePerfTuningSave(true);
    });
  });

  // Page 3: Mode Switcher
  $("#btnPickDir")?.addEventListener("click", onPickDir);
  $("#btnDeployOffline")?.addEventListener("click", onDeployOffline);
  $("#btnSwitchOnline")?.addEventListener("click", onSwitchOnline);
  $("#btnStashThirdparty")?.addEventListener("click", onStashThirdparty);
  $("#btnRestoreThirdparty")?.addEventListener("click", onRestoreThirdparty);

  // Page 4: Names Pool
  $("#btnSaveNames").addEventListener("click", onSaveNames);
  $("#btnRestoreNames").addEventListener("click", onRestoreNames);
  $("#btnApplyNamesLive").addEventListener("click", onApplyNamesLive);
  $("#btnImportNames").addEventListener("click", onPickImportNames);
  $("#fileImportNames").addEventListener("change", (e) => {
    const file = e.target.files?.[0];
    if (file) onImportNamesFile(file);
    e.target.value = "";
  });

  // Page 5: Version & About
  $(`.tree-item[data-doc-id="about-project"]`).addEventListener("click", () =>
    selectDocItem("about-project")
  );
  $("#inpDocsSearch").addEventListener("input", (e) => {
    renderDocsTree(e.target.value);
  });
  $("#btnCheckUpdate").addEventListener("click", onCheckUpdate);
  $("#btnApplyRemote").addEventListener("click", onApplyRemote);
  $("#btnApplyLocalZip").addEventListener("click", onApplyLocalZip);
  $("#btnRollbackUpdate").addEventListener("click", onRollbackUpdate);

  // External link click handler (uses pywebview api when in desktop shell)
  document.addEventListener("click", (e) => {
    const link = e.target.closest("a[data-external]");
    if (!link) return;
    e.preventDefault();
    openExternalUrl(link.dataset.external || link.href);
  });
}

function updateMaxIcon(isMax) {
  const svg = $("#iconWinMax");
  const btn = $("#btnWinMax");
  if (!svg || !btn) return;
  if (isMax) {
    svg.innerHTML = `<rect x="2" y="3.6" width="6.2" height="6.2" rx="0.6"/><path d="M3.8 3.6V2.4a0.6 0.6 0 0 1 0.6-0.6h5.2a0.6 0.6 0 0 1 0.6 0.6v5.2a0.6 0.6 0 0 1-0.6 0.6H8.2"/>`;
    btn.title = "还原";
    btn.setAttribute("aria-label", "还原");
  } else {
    svg.innerHTML = `<rect x="2.2" y="2.2" width="7.6" height="7.6" rx="0.8"/>`;
    btn.title = "最大化";
    btn.setAttribute("aria-label", "最大化");
  }
}

let titlebarBound = false;
function initFramelessTitlebar() {
  const api = window.pywebview?.api;
  const controls = $("#windowControls");
  const shell = $("#appShell");
  if (!api || !controls) {
    // Edge/Chrome --app= already has a native dark OS titlebar; hide duplicate inner titlebar
    if (shell) shell.classList.add("hide-custom-titlebar");
    return;
  }
  if (shell) shell.classList.remove("hide-custom-titlebar");
  controls.classList.remove("hidden");
  if (titlebarBound) return;
  titlebarBound = true;

  $("#btnWinMin")?.addEventListener("click", () => api.win_minimize?.());
  $("#btnWinMax")?.addEventListener("click", async () => {
    const isMax = await api.win_toggle_max?.();
    updateMaxIcon(Boolean(isMax));
  });
  $("#btnWinClose")?.addEventListener("click", () => api.win_close?.());
  $("#titlebarDrag")?.addEventListener("dblclick", async () => {
    const isMax = await api.win_toggle_max?.();
    updateMaxIcon(Boolean(isMax));
  });
}

async function bootstrap() {
  syncAllToggleLabels();
  bindEvents();
  initFramelessTitlebar();
  window.addEventListener("pywebviewready", initFramelessTitlebar);
  await refreshStatus();
  await Promise.all([loadGameplay(), loadBaseConfig(), loadUpdaterStatus(), loadChangelog()]);
  setPollInterval(LAUNCH_WAITING_PHASES.has(state.lastLaunchPhase) ? 1200 : 2500);
  setTimeout(autoCheckUpdateOnStartup, 1500);
}

document.addEventListener("DOMContentLoaded", bootstrap);
