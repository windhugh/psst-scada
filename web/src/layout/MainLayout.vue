<template>
  <el-container class="layout">
    <el-aside width="220px" class="aside">
      <div class="brand">
        <div class="brand-mark">PSST</div>
        <div class="brand-text">
          <div class="brand-title">电力SCADA测试系统</div>
          <div class="brand-sub">协议调试 · 六遥验证</div>
        </div>
      </div>
      <el-menu :default-active="$route.path" router class="menu" background-color="transparent"
               text-color="#a9bfd8" active-text-color="#ffffff">
        <el-menu-item index="/"><el-icon><DataBoard /></el-icon><span>总览</span></el-menu-item>
        <el-menu-item index="/channels"><el-icon><Connection /></el-icon><span>通道配置</span></el-menu-item>
        <el-menu-item index="/points"><el-icon><List /></el-icon><span>点表管理</span></el-menu-item>
        <el-menu-item index="/diagram"><el-icon><Share /></el-icon><span>主接线组态</span></el-menu-item>
        <el-menu-item index="/topology"><el-icon><OfficeBuilding /></el-icon><span>电网拓扑</span></el-menu-item>
        <el-menu-item index="/control"><el-icon><SwitchButton /></el-icon><span>六遥操作</span></el-menu-item>
        <el-menu-item index="/curves"><el-icon><TrendCharts /></el-icon><span>实时曲线</span></el-menu-item>
        <el-menu-item index="/alarms"><el-icon><Bell /></el-icon><span>告警与SOE</span></el-menu-item>
        <el-menu-item index="/messages"><el-icon><Document /></el-icon><span>报文监视器</span></el-menu-item>
        <el-menu-item v-if="showSim" index="/simulation"><el-icon><Cpu /></el-icon><span>仿真控制</span></el-menu-item>
        <el-menu-item index="/reports"><el-icon><Tickets /></el-icon><span>测试报告</span></el-menu-item>
      </el-menu>
      <div class="aside-foot">仅用于研发调试与演示<br/>禁止用于生产调度</div>
    </el-aside>

    <el-container>
      <el-header height="56px" class="header">
        <div class="header-title">{{ $route.meta.title || '总览' }}</div>
        <div class="header-right">
          <el-tag size="small" :type="wsReady ? 'success' : 'info'" effect="dark">
            {{ wsReady ? '实时推送已连接' : '实时推送重连中' }}
          </el-tag>
          <el-dropdown @command="onCommand">
            <span class="user">
              {{ store.user?.displayName || store.user?.username }}
              <el-tag size="small" effect="plain" style="margin-left:8px">{{ roleText }}</el-tag>
            </span>
            <template #dropdown>
              <el-dropdown-menu>
                <el-dropdown-item command="logout">退出登录</el-dropdown-item>
              </el-dropdown-menu>
            </template>
          </el-dropdown>
        </div>
      </el-header>
      <el-main class="main">
        <router-view />
      </el-main>
    </el-container>
  </el-container>
</template>

<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { useRouter } from 'vue-router'
import { store, clearSession } from '../store'
import { api } from '../api/modules'
import { connectWs, onWsMessage } from '../api/ws'

const router = useRouter()
const wsReady = ref(true)
const showSim = ref(true)
let offHandler = null
let timer = null

const roleText = computed(() => ({
  admin: '管理员', operator: '测试操作员', viewer: '浏览用户'
}[store.user?.role] || '未登录'))

function onCommand(cmd) {
  if (cmd === 'logout') {
    api.logout().catch(() => {})
    clearSession()
    router.push('/login')
  }
}

onMounted(async () => {
  connectWs()
  offHandler = onWsMessage((msg) => {
    if (msg.type === 'heartbeat')
      wsReady.value = true
  })
  timer = setInterval(() => { wsReady.value = navigator.onLine }, 5000)
  // 主站以 104 链路接入前置机，不内置装置仿真时隐藏仿真入口
  try {
    const status = await api.status()
    showSim.value = !!status.sim
  } catch { /* 保持默认 */ }
})

onUnmounted(() => {
  offHandler && offHandler()
  clearInterval(timer)
})
</script>

<style scoped>
.layout { height: 100vh; background: var(--psst-bg); }
.aside {
  background: linear-gradient(180deg, #0e2238 0%, #0a1828 100%);
  border-right: 1px solid #17324f;
  display: flex;
  flex-direction: column;
}
.brand { display: flex; align-items: center; gap: 10px; padding: 18px 16px 14px; }
.brand-mark {
  width: 44px; height: 44px; border-radius: 8px;
  background: linear-gradient(135deg, #1f6feb, #123f7a);
  display: flex; align-items: center; justify-content: center;
  font-weight: 700; letter-spacing: 1px; color: #fff;
}
.brand-title { font-size: 14px; font-weight: 600; color: #eaf2fb; }
.brand-sub { font-size: 11px; color: var(--psst-muted); margin-top: 3px; }
.menu { flex: 1; padding: 4px 8px; }
.menu :deep(.el-menu-item) { border-radius: 6px; margin-bottom: 2px; height: 42px; }
.menu :deep(.el-menu-item.is-active) { background: linear-gradient(90deg, #1f6feb, #174a91); }
.aside-foot { padding: 12px 16px; font-size: 11px; color: #54718f; line-height: 1.7; border-top: 1px solid #17324f; }
.header {
  display: flex; align-items: center; justify-content: space-between;
  background: #0e2238; border-bottom: 1px solid #17324f; color: #d7e3f4;
}
.header-title { font-size: 15px; font-weight: 600; }
.header-right { display: flex; align-items: center; gap: 14px; }
.user { cursor: pointer; color: #cfe2f7; font-size: 13px; }
.main { padding: 18px; overflow: auto; }
</style>
