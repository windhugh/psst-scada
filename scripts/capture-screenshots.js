// 使用 Edge 无头模式 + CDP 捕获 Web 界面截图
// 依赖：Node.js 22+（内置 fetch 与 WebSocket）、Microsoft Edge
// 用法：先按 sim → fep → master 启动三进程，然后执行
//   node scripts/capture-screenshots.js
// 输出：docs/screenshots/*.png

const { spawn } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');

const EDGE_CANDIDATES = [
  'C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe',
  'C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe',
];
const BASE = process.env.PSST_WEB_URL || 'http://127.0.0.1:18080';
const OUT_DIR = path.join(__dirname, '..', 'docs', 'screenshots');
const PORT = 9222;
const WIDTH = 1600;
const HEIGHT = 1000;

const EDGE = EDGE_CANDIDATES.find((p) => fs.existsSync(p));
if (!EDGE) {
  console.error('未找到 Microsoft Edge，无法截图');
  process.exit(1);
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function getJson(url) {
  const res = await fetch(url);
  return res.json();
}

async function waitForTarget(timeoutMs = 20000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const list = await getJson(`http://127.0.0.1:${PORT}/json/list`);
      const page = list.find((t) => t.type === 'page' && t.webSocketDebuggerUrl);
      if (page) return page;
    } catch {}
    await sleep(300);
  }
  throw new Error('等待 Edge 调试端口超时');
}

class Cdp {
  constructor(ws) {
    this.ws = ws;
    this.id = 0;
    this.pending = new Map();
    ws.addEventListener('message', (ev) => {
      const msg = JSON.parse(ev.data);
      if (msg.id && this.pending.has(msg.id)) {
        const { resolve, reject } = this.pending.get(msg.id);
        this.pending.delete(msg.id);
        if (msg.error) reject(new Error(JSON.stringify(msg.error)));
        else resolve(msg.result);
      }
    });
  }

  send(method, params = {}) {
    const id = ++this.id;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject });
      this.ws.send(JSON.stringify({ id, method, params }));
      setTimeout(() => {
        if (this.pending.has(id)) {
          this.pending.delete(id);
          reject(new Error(`CDP 超时: ${method}`));
        }
      }, 30000);
    });
  }
}

async function main() {
  fs.mkdirSync(OUT_DIR, { recursive: true });
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'psst-edge-'));
  const edge = spawn(EDGE, [
    '--headless=new',
    '--disable-gpu',
    '--hide-scrollbars',
    '--no-first-run',
    '--no-default-browser-check',
    '--disable-extensions',
    `--remote-debugging-port=${PORT}`,
    `--user-data-dir=${profile}`,
    `--window-size=${WIDTH},${HEIGHT}`,
    'about:blank',
  ], { stdio: 'ignore' });

  try {
    const target = await waitForTarget();
    const ws = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((resolve, reject) => {
      ws.addEventListener('open', resolve, { once: true });
      ws.addEventListener('error', reject, { once: true });
    });
    const cdp = new Cdp(ws);

    await cdp.send('Page.enable');
    await cdp.send('Runtime.enable');
    await cdp.send('Emulation.setDeviceMetricsOverride', {
      width: WIDTH,
      height: HEIGHT,
      deviceScaleFactor: 1,
      mobile: false,
    });

    const navigate = async (url, wait = 2200) => {
      await cdp.send('Page.navigate', { url });
      await sleep(wait);
    };

    const shot = async (name) => {
      const { data } = await cdp.send('Page.captureScreenshot', { format: 'png' });
      fs.writeFileSync(path.join(OUT_DIR, `${name}.png`), Buffer.from(data, 'base64'));
      console.log(`已保存 docs/screenshots/${name}.png`);
    };

    await navigate(`${BASE}/#/login`, 1800);
    await shot('login');

    const login = await cdp.send('Runtime.evaluate', {
      expression: `(async () => {
        const r = await fetch('/api/auth/login', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ username: 'admin', password: 'admin123' })
        });
        const j = await r.json();
        if (j.code !== 0) return 'FAIL ' + JSON.stringify(j);
        localStorage.setItem('psst_token', j.data.token);
        localStorage.setItem('psst_user', JSON.stringify(j.data.user));
        return 'OK';
      })()`,
      awaitPromise: true,
      returnByValue: true,
    });
    if (login.result.value !== 'OK') {
      throw new Error(`登录失败: ${JSON.stringify(login)}`);
    }

    // 刷新页面，让前端从 localStorage 初始化会话
    await cdp.send('Page.reload', { ignoreCache: true });
    await sleep(3000);

    await navigate(`${BASE}/#/`, 2500);

    const pages = [
      ['dashboard', '/#/'],
      ['channels', '/#/channels'],
      ['points', '/#/points'],
      ['diagram', '/#/diagram'],
      ['topology', '/#/topology'],
      ['control', '/#/control'],
      ['curves', '/#/curves'],
      ['alarms', '/#/alarms'],
      ['messages', '/#/messages'],
      ['simulation', '/#/simulation'],
      ['reports', '/#/reports'],
    ];

    for (const [name, hash] of pages) {
      if (name !== 'dashboard') {
        await cdp.send('Runtime.evaluate', { expression: `location.hash = ${JSON.stringify(hash.slice(1))}` });
      }
      await sleep(name === 'topology' ? 3200 : 2200);
      await shot(name);
    }

    ws.close();
  } finally {
    try { edge.kill(); } catch {}
    await sleep(500);
    try { fs.rmSync(profile, { recursive: true, force: true }); } catch {}
  }
}

main().catch((err) => {
  console.error(err.message || err);
  process.exit(1);
});
