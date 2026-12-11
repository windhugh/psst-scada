<template>
  <div style="display:grid;grid-template-columns:1.35fr 0.65fr;gap:16px">
    <div class="panel">
      <h3 class="page-title">一次接线与硬压板监测</h3>
      <svg viewBox="0 0 760 420" style="width:100%;height:auto">
        <defs>
          <linearGradient id="bus" x1="0" x2="0" y1="0" y2="1">
            <stop offset="0%" stop-color="#2f7cd6" /><stop offset="100%" stop-color="#174a91" />
          </linearGradient>
        </defs>
        <!-- 母线 -->
        <rect x="60" y="52" width="640" height="10" rx="4" fill="url(#bus)" />
        <text x="62" y="42" fill="#7d93ad" font-size="12">10kV 母线</text>

        <!-- 主变 -->
        <line x1="200" y1="62" x2="200" y2="140" stroke="#7d93ad" stroke-width="2" />
        <circle cx="200" cy="168" r="28" fill="none" stroke="#4a9eff" stroke-width="2" />
        <circle cx="200" cy="202" r="28" fill="none" stroke="#4a9eff" stroke-width="2" />
        <text x="238" y="190" fill="#cfe2f7" font-size="12">1号主变</text>

        <!-- 断路器 -->
        <line x1="200" y1="230" x2="200" y2="268" stroke="#7d93ad" stroke-width="2" />
        <rect x="180" y="268" width="40" height="30" rx="4"
              :fill="breakerClosed ? '#2ea043' : '#3a4b5e'" stroke="#cfe2f7" />
        <text x="232" y="288" fill="#cfe2f7" font-size="12">
          断路器 {{ breakerClosed ? '合位' : '分位' }}
        </text>

        <!-- 出线 -->
        <line x1="200" y1="298" x2="200" y2="352" stroke="#7d93ad" stroke-width="2" />
        <line x1="90" y1="352" x2="310" y2="352" stroke="#2f7cd6" stroke-width="6" />

        <!-- 压板组 -->
        <g v-for="(p, idx) in plates" :key="p.pointNo" @click="selected = p">
          <rect :x="430" :y="110 + idx * 78" width="250" height="58" rx="8"
                :fill="plateColor(p.value) + '22'" :stroke="plateColor(p.value)" stroke-width="2"
                style="cursor:pointer" />
          <circle :cx="454" :cy="139 + idx * 78" r="10" :fill="plateColor(p.value)" />
          <text :x="474" :y="134 + idx * 78" fill="#eaf2fb" font-size="13">{{ p.name }}</text>
          <text :x="474" :y="154 + idx * 78" fill="#9db6d1" font-size="12">
            {{ plateText(p.value) }} · 控制字 {{ Math.round(p.value) }}
          </text>
        </g>

        <text x="430" y="96" fill="#7d93ad" font-size="12">硬压板在线监测（DL/T 860 MMS Report）</text>
      </svg>
    </div>

    <div class="panel">
      <h3 class="page-title">实时数据</h3>
      <div class="voltage">
        <div class="voltage-label">压板回路电压</div>
        <div class="voltage-value">{{ voltage.toFixed(2) }} <span>V</span></div>
        <el-progress :percentage="Math.min(100, voltage / 2.5)" :stroke-width="10"
                     :color="voltageColor" :show-text="false" />
      </div>

      <el-descriptions :column="1" border size="small" style="margin-top:14px">
        <el-descriptions-item label="选中压板">{{ selected?.name || '点击左侧压板查看' }}</el-descriptions-item>
        <el-descriptions-item label="投切状态">{{ selected ? plateText(selected.value) : '—' }}</el-descriptions-item>
        <el-descriptions-item label="控制字">{{ selected ? Math.round(selected.value) : '—' }}</el-descriptions-item>
        <el-descriptions-item label="数据引用">{{ selected?.ref || '—' }}</el-descriptions-item>
        <el-descriptions-item label="时标">{{ selected?.timestamp || '—' }}</el-descriptions-item>
        <el-descriptions-item label="品质">{{ selected?.quality || '—' }}</el-descriptions-item>
      </el-descriptions>

      <div class="legend">
        <span><i style="background:#2ea043"></i>投入</span>
        <span><i style="background:#8b949e"></i>退出</span>
        <span><i style="background:#d29922"></i>不确定</span>
        <span><i style="background:#da3633"></i>故障</span>
      </div>
    </div>
  </div>
</template>

<script setup>
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { api } from '../api/modules'
import { onWsMessage } from '../api/ws'

const values = ref({})
const selected = ref(null)
let timer = null
let off = null

const plateIds = [2001, 2002, 2003]
const plates = computed(() => plateIds.map(id => values.value[id] || {
  pointNo: id, name: `压板${id - 2000}`, value: 0, ref: '', quality: 'not_init', timestamp: ''
}))
const voltage = computed(() => values.value[2011]?.value || 0)
const breakerClosed = computed(() => (values.value[1005]?.value || 0) > 0.5)

const voltageColor = computed(() => {
  if (voltage.value > 240) return '#da3633'
  if (voltage.value >= 190) return '#2ea043'
  return '#d29922'
})

function plateColor(v) {
  return ({ 1: '#2ea043', 0: '#8b949e', 2: '#d29922', 3: '#da3633' })[Math.round(v)] || '#8b949e'
}
function plateText(v) {
  return ({ 1: '投入', 0: '退出', 2: '状态不确定', 3: '采集故障' })[Math.round(v)] || '未知'
}

async function load() {
  const list = await api.snapshot()
  const map = {}
  for (const v of list) map[v.pointNo] = v
  values.value = map
  if (selected.value) selected.value = map[selected.value.pointNo] || selected.value
}

onMounted(() => {
  load()
  timer = setInterval(load, 2000)
  off = onWsMessage((msg) => {
    if (msg.type === 'point') {
      values.value[msg.data.pointNo] = msg.data
      if (selected.value?.pointNo === msg.data.pointNo) selected.value = msg.data
    }
  })
})
onUnmounted(() => { clearInterval(timer); off && off() })
</script>

<style scoped>
.voltage { background: #0f2138; border: 1px solid #1f4a75; border-radius: 8px; padding: 14px; }
.voltage-label { color: #7d93ad; font-size: 12px; }
.voltage-value { font-size: 32px; font-weight: 600; color: #eaf2fb; margin: 6px 0 10px; }
.voltage-value span { font-size: 13px; color: #7d93ad; }
.legend { display: flex; gap: 14px; margin-top: 16px; font-size: 12px; color: #9db6d1; flex-wrap: wrap; }
.legend i { display: inline-block; width: 10px; height: 10px; border-radius: 50%; margin-right: 5px; }
</style>
