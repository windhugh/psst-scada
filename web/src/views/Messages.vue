<template>
  <div class="panel">
    <div class="toolbar">
      <el-select v-model="channel" clearable placeholder="通道" style="width:150px">
        <el-option v-for="c in channels" :key="c.id" :label="c.id" :value="c.id" />
      </el-select>
      <el-select v-model="protocol" clearable placeholder="协议" style="width:150px">
        <el-option label="modbus" value="modbus" />
        <el-option label="iec104" value="iec104" />
        <el-option label="iec61850" value="iec61850" />
      </el-select>
      <el-switch v-model="paused" active-text="暂停滚动" />
      <el-button @click="clear">清空</el-button>
      <el-button @click="exportCsv">导出CSV</el-button>
      <el-button @click="loadHistory">加载历史报文</el-button>
      <span style="font-size:12px;color:#7d93ad">共 {{ filtered.length }} 帧</span>
    </div>

    <el-table :data="visibleRows" size="small" height="calc(100vh - 230px)" @row-click="showDetail">
      <el-table-column prop="timestamp" label="时间" width="205" />
      <el-table-column prop="channelId" label="通道" width="90" />
      <el-table-column prop="protocol" label="协议" width="110">
        <template #default="{ row }"><el-tag size="small" effect="plain">{{ row.protocol }}</el-tag></template>
      </el-table-column>
      <el-table-column label="方向" width="70">
        <template #default="{ row }">
          <el-tag size="small" :type="row.dir === 'tx' ? 'warning' : 'success'">{{ row.dir === 'tx' ? '发送' : '接收' }}</el-tag>
        </template>
      </el-table-column>
      <el-table-column prop="summary" label="解码摘要" min-width="300" show-overflow-tooltip />
      <el-table-column prop="hex" label="原始报文" min-width="320" show-overflow-tooltip class-name="mono" />
    </el-table>

    <el-drawer v-model="drawer" title="报文详情" size="480px">
      <el-descriptions :column="1" border size="small">
        <el-descriptions-item label="时间">{{ detail.timestamp }}</el-descriptions-item>
        <el-descriptions-item label="通道">{{ detail.channelId }}</el-descriptions-item>
        <el-descriptions-item label="协议">{{ detail.protocol }}</el-descriptions-item>
        <el-descriptions-item label="方向">{{ detail.dir }}</el-descriptions-item>
        <el-descriptions-item label="解码">{{ detail.summary }}</el-descriptions-item>
      </el-descriptions>
      <div class="hexbox mono">{{ detail.hex }}</div>
    </el-drawer>
  </div>
</template>

<script setup>
import { computed, onMounted, ref } from 'vue'
import { store } from '../store'
import { api } from '../api/modules'

const channel = ref('')
const protocol = ref('')
const paused = ref(false)
const historyRows = ref([])
const drawer = ref(false)
const detail = ref({})
const channels = ref([])

const filtered = computed(() => {
  return store.messages.filter(m =>
    (!channel.value || m.channelId === channel.value) &&
    (!protocol.value || m.protocol === protocol.value)
  )
})
const visibleRows = computed(() => paused.value ? historyRows.value : filtered.value.slice(0, 300))

function clear() { store.messages.length = 0; historyRows.value = [] }
function showDetail(row) { detail.value = row; drawer.value = true }

async function loadHistory() {
  historyRows.value = await api.messages('?limit=300')
  paused.value = true
}

function exportCsv() {
  const rows = filtered.value.length ? filtered.value : historyRows.value
  const header = 'timestamp,channelId,protocol,dir,summary,hex\n'
  const body = rows.map(r =>
    [r.timestamp, r.channelId, r.protocol, r.dir, `"${(r.summary || '').replace(/"/g, '""')}"`, r.hex].join(',')
  ).join('\n')
  const blob = new Blob([header + body], { type: 'text/csv;charset=utf-8' })
  const a = document.createElement('a')
  a.href = URL.createObjectURL(blob)
  a.download = 'messages.csv'
  a.click()
  URL.revokeObjectURL(a.href)
}

onMounted(async () => { channels.value = await api.channels() })
</script>

<style scoped>
.hexbox {
  margin-top: 14px; padding: 12px; background: #0b1a2b;
  border: 1px solid #1d3a5c; border-radius: 6px; word-break: break-all;
  line-height: 1.7; font-size: 12px; color: #9db6d1;
}
</style>
