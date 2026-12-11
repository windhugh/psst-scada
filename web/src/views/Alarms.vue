<template>
  <div class="panel">
    <el-tabs v-model="tab">
      <el-tab-pane label="活动告警" name="active">
        <div class="toolbar">
          <el-select v-model="level" clearable placeholder="告警等级" style="width:150px" @change="load">
            <el-option label="紧急" :value="1" /><el-option label="重要" :value="2" />
            <el-option label="一般" :value="3" /><el-option label="提示" :value="4" />
          </el-select>
          <el-button @click="load">刷新</el-button>
          <span style="font-size:12px;color:#7d93ad">共 {{ total }} 条</span>
        </div>
        <el-table :data="alarms" size="small" height="calc(100vh - 290px)">
          <el-table-column prop="occurTime" label="发生时间" width="200" />
          <el-table-column label="等级" width="90">
            <template #default="{ row }">
              <el-tag size="small" :type="levelType(row.level)" effect="dark">{{ levelText(row.level) }}</el-tag>
            </template>
          </el-table-column>
          <el-table-column prop="type" label="类型" width="100" />
          <el-table-column prop="pointNo" label="点号" width="80" />
          <el-table-column prop="text" label="告警内容" min-width="300" show-overflow-tooltip />
          <el-table-column prop="state" label="状态" width="100" />
          <el-table-column label="操作" width="110" fixed="right">
            <template #default="{ row }">
              <el-button size="small" type="primary" plain :disabled="row.state !== 'active'"
                         @click="ack(row)">确认</el-button>
            </template>
          </el-table-column>
        </el-table>
      </el-tab-pane>

      <el-tab-pane label="历史告警" name="history">
        <el-table :data="historyRows" size="small" height="calc(100vh - 260px)">
          <el-table-column prop="occurTime" label="发生时间" width="200" />
          <el-table-column label="等级" width="90">
            <template #default="{ row }">
              <el-tag size="small" :type="levelType(row.level)">{{ levelText(row.level) }}</el-tag>
            </template>
          </el-table-column>
          <el-table-column prop="type" label="类型" width="100" />
          <el-table-column prop="text" label="告警内容" min-width="320" show-overflow-tooltip />
          <el-table-column prop="ackTime" label="确认时间" width="200" />
          <el-table-column prop="recoverTime" label="恢复时间" width="200" />
          <el-table-column prop="state" label="状态" width="100" />
        </el-table>
        <el-pagination v-model:current-page="page" :page-size="20" layout="prev, pager, next, total"
                       :total="historyTotal" style="margin-top:10px" @current-change="loadHistory" />
      </el-tab-pane>

      <el-tab-pane label="SOE 事件" name="soe">
        <el-table :data="soeRows" size="small" height="calc(100vh - 260px)">
          <el-table-column prop="occurTime" label="发生时标" width="210" />
          <el-table-column prop="pointNo" label="点号" width="90" />
          <el-table-column prop="channelId" label="通道" width="100" />
          <el-table-column label="变位" width="140">
            <template #default="{ row }">{{ row.oldValue }} → {{ row.newValue }}</template>
          </el-table-column>
          <el-table-column prop="rawValue" label="原始值" width="100" />
          <el-table-column prop="quality" label="品质" width="100" />
          <el-table-column prop="receiveTime" label="接收时标" min-width="200" />
        </el-table>
      </el-tab-pane>
    </el-tabs>
  </div>
</template>

<script setup>
import { onMounted, onUnmounted, ref, watch } from 'vue'
import { ElMessage } from 'element-plus'
import { api } from '../api/modules'
import { onWsMessage } from '../api/ws'

const tab = ref('active')
const alarms = ref([])
const historyRows = ref([])
const soeRows = ref([])
const level = ref('')
const total = ref(0)
const historyTotal = ref(0)
const page = ref(1)
let timer = null
let off = null

function levelText(l) { return ({ 1: '紧急', 2: '重要', 3: '一般', 4: '提示' })[l] || '一般' }
function levelType(l) { return ({ 1: 'danger', 2: 'warning', 3: 'primary', 4: 'info' })[l] || 'info' }

async function load() {
  const res = await api.alarms(`?state=active&page=1&size=100${level.value ? `&level=${level.value}` : ''}`)
  alarms.value = res.items || []
  total.value = res.total || 0
}

async function loadHistory() {
  const res = await api.alarms(`?page=${page.value}&size=20${level.value ? `&level=${level.value}` : ''}`)
  historyRows.value = res.items || []
  historyTotal.value = res.total || 0
}

async function loadSoe() {
  soeRows.value = await api.soe('?limit=200')
}

async function ack(row) {
  try {
    await api.ackAlarm(row.id)
    ElMessage.success('告警已确认')
    load()
  } catch (e) { ElMessage.error(e.message) }
}

watch(tab, (v) => {
  if (v === 'active') load()
  else if (v === 'history') loadHistory()
  else loadSoe()
})

onMounted(() => {
  load()
  loadSoe()
  timer = setInterval(() => { if (tab.value === 'active') load() }, 5000)
  off = onWsMessage((msg) => { if (msg.type === 'alarm' && tab.value === 'active') load() })
})
onUnmounted(() => { clearInterval(timer); off && off() })
</script>
