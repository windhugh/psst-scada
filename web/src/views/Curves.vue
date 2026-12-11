<template>
  <div class="panel">
    <div class="toolbar">
      <el-select v-model="selected" multiple collapse-tags filterable placeholder="选择遥测点" style="width:420px">
        <el-option v-for="p in ycPoints" :key="p.pointNo" :label="`${p.pointNo} ${p.name}`" :value="p.pointNo" />
      </el-select>
      <el-select v-model="range" style="width:150px" @change="load">
        <el-option label="最近 5 分钟" value="5" />
        <el-option label="最近 15 分钟" value="15" />
        <el-option label="最近 60 分钟" value="60" />
        <el-option label="最近 24 小时" value="1440" />
      </el-select>
      <el-button type="primary" @click="load">查询</el-button>
      <el-button :disabled="!selected.length" @click="exportCsv">导出CSV</el-button>
    </div>
    <div ref="chartEl" style="width:100%;height:calc(100vh - 230px)"></div>
  </div>
</template>

<script setup>
import { onMounted, onUnmounted, ref } from 'vue'
import * as echarts from 'echarts'
import { ElMessage } from 'element-plus'
import { api } from '../api/modules'
import { hasRole } from '../store'

const ycPoints = ref([])
const selected = ref([])
const range = ref('15')
const chartEl = ref(null)
let chart = null

const colors = ['#4a9eff', '#2ea043', '#d29922', '#da3633', '#a371f7', '#39c5cf']

// 历史库按本地时间字符串存储与比较，查询条件需使用同格式，避免 UTC 偏移导致查不到数据
function localIso(d) {
  const p = n => String(n).padStart(2, '0')
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}T${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`
}

async function load() {
  if (!selected.value.length) {
    chart?.clear()
    return
  }
  const to = new Date()
  const from = new Date(to.getTime() - Number(range.value) * 60000)
  const params = new URLSearchParams({
    points: selected.value.join(','),
    from: localIso(from),
    to: localIso(to),
    limit: '5000'
  })
  try {
    const rows = await api.history(`?${params.toString()}`)
    const seriesMap = {}
    for (const id of selected.value) seriesMap[id] = []
    for (const r of rows) {
      const t = new Date(r.timestamp).getTime()
      if (seriesMap[r.pointNo] && !Number.isNaN(t))
        seriesMap[r.pointNo].push([t, r.value])
    }
    chart.setOption({
      backgroundColor: 'transparent',
      tooltip: { trigger: 'axis' },
      legend: { textStyle: { color: '#cfe2f7' } },
      grid: { left: 60, right: 30, top: 50, bottom: 60 },
      xAxis: { type: 'time', axisLabel: { color: '#9db6d1' }, axisLine: { lineStyle: { color: '#1f4a75' } } },
      yAxis: { type: 'value', axisLabel: { color: '#9db6d1' }, splitLine: { lineStyle: { color: '#16324f' } } },
      dataZoom: [{ type: 'inside' }, { type: 'slider', bottom: 10, textStyle: { color: '#9db6d1' } }],
      series: selected.value.map((id, idx) => {
        const p = ycPoints.value.find(x => x.pointNo === id)
        return {
          name: `${id} ${p?.name || ''}`,
          type: 'line',
          showSymbol: false,
          smooth: true,
          data: seriesMap[id],
          lineStyle: { width: 1.6, color: colors[idx % colors.length] },
          itemStyle: { color: colors[idx % colors.length] }
        }
      })
    }, true)
  } catch (e) {
    ElMessage.error(e.message)
  }
}

async function exportCsv() {
  const to = new Date()
  const from = new Date(to.getTime() - Number(range.value) * 60000)
  const params = new URLSearchParams({
    points: selected.value.join(','), from: localIso(from), to: localIso(to), limit: '5000'
  })
  const resp = await fetch(`/api/history/export?${params.toString()}`, {
    headers: { Authorization: `Bearer ${localStorage.getItem('psst_token')}` }
  })
  if (!resp.ok) return ElMessage.error('导出失败')
  const blob = await resp.blob()
  const a = document.createElement('a')
  a.href = URL.createObjectURL(blob)
  a.download = 'history.csv'
  a.click()
  URL.revokeObjectURL(a.href)
}

onMounted(async () => {
  chart = echarts.init(chartEl.value)
  const points = await api.points('?type=YC')
  ycPoints.value = points
  selected.value = points.slice(0, 2).map(p => p.pointNo)
  load()
  window.addEventListener('resize', resize)
})
onUnmounted(() => { window.removeEventListener('resize', resize); chart?.dispose() })

function resize() { chart?.resize() }
</script>
