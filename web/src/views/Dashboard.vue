<template>
  <div>
    <div class="grid-cards" style="margin-bottom:16px">
      <div class="stat-card"><div class="label">测点总数</div><div class="value">{{ status.pointCount || 0 }}</div></div>
      <div class="stat-card"><div class="label">通道在线</div><div class="value green">{{ onlineCount }} / {{ status.channelCount || 0 }}</div></div>
      <div class="stat-card"><div class="label">活动告警</div><div class="value" :class="status.activeAlarms ? 'red' : 'green'">{{ status.activeAlarms || 0 }}</div></div>
      <div class="stat-card"><div class="label">运行时长</div><div class="value">{{ uptimeText }}</div></div>
    </div>

    <div style="display:grid;grid-template-columns:1.1fr 0.9fr;gap:16px">
      <div class="panel">
        <h3 class="page-title">通道状态</h3>
        <el-table :data="channels" size="small">
          <el-table-column prop="name" label="通道" min-width="180" />
          <el-table-column prop="protocol" label="协议" width="110" />
          <el-table-column label="状态" width="100">
            <template #default="{ row }">
              <span class="status-dot" :class="row.online ? 'online' : 'offline'" />
              {{ row.online ? '在线' : (row.running ? '离线' : '未启动') }}
            </template>
          </el-table-column>
          <el-table-column label="报文(收/发)" width="130">
            <template #default="{ row }">{{ statOf(row.id).rx || 0 }} / {{ statOf(row.id).tx || 0 }}</template>
          </el-table-column>
        </el-table>
      </div>

      <div class="panel">
        <h3 class="page-title">最新告警</h3>
        <el-empty v-if="alarms.length === 0" description="暂无活动告警" :image-size="70" />
        <div v-for="a in alarms" :key="a.id" class="alarm-item">
          <el-tag size="small" :type="levelType(a.level)" effect="dark">{{ levelText(a.level) }}</el-tag>
          <div class="alarm-text">
            <div>{{ a.text }}</div>
            <div class="alarm-time">{{ a.occurTime }}</div>
          </div>
        </div>
      </div>
    </div>
  </div>
</template>

<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { api } from '../api/modules'
import { onWsMessage } from '../api/ws'

const status = ref({})
const channels = ref([])
const stats = ref({})
const alarms = ref([])
let timer = null
let off = null

const onlineCount = computed(() => channels.value.filter(c => c.online).length)
const uptimeText = computed(() => {
  const s = status.value.uptimeSec || 0
  const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60)
  return `${h}h ${m}m`
})

function statOf(id) { return stats.value[id] || {} }
function levelText(l) { return ({ 1: '紧急', 2: '重要', 3: '一般', 4: '提示' })[l] || '一般' }
function levelType(l) { return ({ 1: 'danger', 2: 'warning', 3: 'primary', 4: 'info' })[l] || 'info' }

async function load() {
  try {
    status.value = await api.status()
    channels.value = await api.channels()
    const all = await api.status()
    stats.value = all.channelStats || {}
    const res = await api.alarms('?state=active&page=1&size=6')
    alarms.value = res.items || []
  } catch { /* 页面保持静默轮询 */ }
}

onMounted(() => {
  load()
  timer = setInterval(load, 5000)
  off = onWsMessage((msg) => { if (msg.type === 'alarm') load() })
})
onUnmounted(() => { clearInterval(timer); off && off() })
</script>

<style scoped>
.alarm-item { display: flex; gap: 10px; padding: 10px 0; border-bottom: 1px dashed #1d3a5c; }
.alarm-text { font-size: 13px; color: #cfe2f7; line-height: 1.4; }
.alarm-time { font-size: 11px; color: #6d88a5; margin-top: 3px; }
</style>
