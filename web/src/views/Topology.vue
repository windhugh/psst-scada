<template>
  <div class="topo-page">
    <div class="panel toolbar">
      <el-select v-model="stationId" size="small" style="width: 190px">
        <el-option v-for="s in stations" :key="s.id" :label="`${s.name}（${s.id}）`" :value="s.id" />
      </el-select>
      <el-tag v-if="summary" size="small" effect="plain">
        {{ summary.stationCount }} 站 / {{ summary.bayCount }} 间隔 / {{ summary.deviceCount }} 装置
      </el-tag>
      <el-tag v-if="summary && summary.bindingCount" size="small" type="success" effect="plain">
        {{ summary.bindingCount }} 绑定
      </el-tag>
      <el-tag v-if="summary && summary.invalidBindingCount" size="small" type="warning">
        异常绑定 {{ summary.invalidBindingCount }}
      </el-tag>
      <div class="spacer" />
      <el-button-group size="small">
        <el-button @click="setZoom(clampZoom(zoom * 1.15))">放大</el-button>
        <el-button @click="setZoom(clampZoom(zoom / 1.15))">缩小</el-button>
        <el-button @click="fit">适应</el-button>
      </el-button-group>
      <el-button size="small" @click="toggleFullscreen">全屏</el-button>
      <el-button v-if="isAdmin" size="small" type="primary" plain @click="openConfig">组态管理</el-button>
      <el-button v-if="isAdmin" size="small" :loading="reloading" @click="reloadConfig">热加载</el-button>
    </div>

    <div class="topo-body">
      <div class="panel nav">
        <el-input v-model="filter" size="small" placeholder="搜索间隔 / 装置" clearable />
        <el-tree ref="treeRef" :data="treeData" node-key="id"
                 :props="{ label: 'label', children: 'children' }"
                 default-expand-all highlight-current :expand-on-click-node="false"
                 :filter-node-method="filterNode" class="tree" @node-click="onNodeClick" />
      </div>

      <div ref="wrapRef" class="panel canvas-wrap">
        <svg v-if="detail" :viewBox="`0 0 ${detail.canvas.width} ${detail.canvas.height}`"
             :style="{ width: detail.canvas.width * zoom + 'px', height: detail.canvas.height * zoom + 'px' }"
             @wheel.prevent="onWheel" @mousedown="onPanStart" @mousemove="onPanMove"
             @mouseup="onPanEnd" @mouseleave="onPanEnd">
          <rect x="0" y="0" :width="detail.canvas.width" :height="detail.canvas.height" fill="#0b1a2b" />
          <g v-for="lv in detail.voltageLevels" :key="lv.id">
            <text :x="18" :y="lv.y + 22" fill="#4f6a86" font-size="13">{{ lv.name }}</text>
            <line :x1="16" :y1="lv.y + 30" :x2="detail.canvas.width - 16" :y2="lv.y + 30"
                  stroke="#152c44" stroke-width="1" />
          </g>
          <line v-for="(w, i) in detail.wires" :key="'w' + i"
                :x1="w.x1" :y1="w.y1" :x2="w.x2" :y2="w.y2"
                :stroke="w.energized ? '#ff7b72' : '#5b6b7d'" stroke-width="2" />
          <EquipSymbol v-for="eq in detail.equipment" :key="eq.id"
                       :symbol="eq.symbol" :kind="eq.type" :x="eq.x" :y="eq.y" :w="eq.w" :h="eq.h"
                       :label="eq.name" :closed="eq.closed" :energized="eq.energized"
                       :invalid="eq.invalid" :selected="selectedEq && selectedEq.id === eq.id"
                       @click.stop="selectEquipment(eq)" />
          <EquipSymbol v-for="dev in detail.devices" :key="dev.id" :is-device="true"
                       :symbol="dev.symbol" :kind="dev.type" :x="dev.x" :y="dev.y"
                       :w="dev.w" :h="dev.h" :label="dev.name" :energized="true"
                       :invalid="dev.invalid" :over-limit="dev.overLimit"
                       @click.stop="openDevice(dev)" />
        </svg>
        <el-empty v-else description="暂无拓扑数据" />
      </div>

      <div class="panel info">
        <div class="info-title">图例</div>
        <div class="legend">
          <span><i style="background: #ff7b72" />带电</span>
          <span><i style="background: #5b6b7d" />失电</span>
          <span><i style="background: #e5534b" />合位</span>
          <span><i style="background: #2ea043" />分位</span>
          <span><i style="background: #d29922" />品质异常</span>
        </div>

        <template v-if="selectedEq">
          <div class="info-title" style="margin-top: 14px">设备状态</div>
          <el-descriptions :column="1" border size="small">
            <el-descriptions-item label="名称">{{ selectedEq.name }}</el-descriptions-item>
            <el-descriptions-item label="类型">{{ selectedEq.type }}</el-descriptions-item>
            <el-descriptions-item label="间隔">{{ bayName(selectedEq.bayId) || '—' }}</el-descriptions-item>
            <el-descriptions-item label="位置">{{ selectedEq.closed ? '合位' : '分位' }}</el-descriptions-item>
            <el-descriptions-item label="带电">{{ selectedEq.energized ? '带电' : '失电' }}</el-descriptions-item>
            <el-descriptions-item label="状态点">{{ selectedEq.statusPointNo || '—' }}</el-descriptions-item>
            <el-descriptions-item label="品质">{{ selectedEq.quality || '—' }}</el-descriptions-item>
          </el-descriptions>
        </template>
        <div v-else class="info-tip">点击一次设备查看状态，点击二次装置打开监视面板。</div>

        <el-alert v-if="summary && summary.lastError" type="error" :title="summary.lastError"
                  :closable="false" show-icon style="margin-top: 12px" />
        <template v-if="summary && summary.errors && summary.errors.length">
          <div class="info-title" style="margin-top: 14px">组态提示</div>
          <div v-for="(err, i) in summary.errors.slice(0, 6)" :key="'e' + i" class="err-line">{{ err }}</div>
        </template>
      </div>
    </div>

    <el-drawer v-model="deviceDrawer" size="540px" :title="deviceDetail?.name || '二次装置'">
      <div v-if="deviceDetail">
        <el-tabs v-model="deviceTab">
          <el-tab-pane label="装置信息" name="info">
            <el-descriptions :column="1" border size="small">
              <el-descriptions-item label="装置 ID">{{ deviceDetail.id }}</el-descriptions-item>
              <el-descriptions-item label="类型">{{ deviceTypeText(deviceDetail.type) }}</el-descriptions-item>
              <el-descriptions-item label="站点">{{ stationName(deviceDetail.stationId) }}</el-descriptions-item>
              <el-descriptions-item label="间隔">{{ bayName(deviceDetail.bayId) || '站级装置' }}</el-descriptions-item>
              <el-descriptions-item label="型号">{{ deviceDetail.model || '—' }}</el-descriptions-item>
              <el-descriptions-item label="厂商">{{ deviceDetail.vendor || '—' }}</el-descriptions-item>
              <el-descriptions-item label="绑定点数">{{ deviceDetail.bindings?.length || 0 }}</el-descriptions-item>
            </el-descriptions>
          </el-tab-pane>

          <el-tab-pane :label="`遥测遥信（${analogBindings.length + statusBindings.length}）`" name="values">
            <el-table :data="[...analogBindings, ...statusBindings]" size="small"
                      height="calc(100vh - 220px)" :row-class-name="bindingRowClass">
              <el-table-column prop="pointNo" label="点号" width="72" />
              <el-table-column prop="label" label="标签" min-width="110" />
              <el-table-column prop="pointName" label="点名称" min-width="120" />
              <el-table-column label="值" width="90" align="right">
                <template #default="{ row }">
                  <span :style="{ color: row.overLimit ? '#ff7b72' : '#eaf2fb' }">{{ formatValue(row) }}</span>
                </template>
              </el-table-column>
              <el-table-column prop="unit" label="单位" width="60" />
              <el-table-column label="品质" width="90">
                <template #default="{ row }">
                  <el-tag size="small" :type="qualityType(row.quality)">{{ row.quality }}</el-tag>
                </template>
              </el-table-column>
              <el-table-column label="限值" width="96">
                <template #default="{ row }">
                  {{ row.limited ? `${row.limitL}~${row.limitH}` : '—' }}
                </template>
              </el-table-column>
            </el-table>
          </el-tab-pane>

          <el-tab-pane :label="`遥控遥调（${controlBindings.length}）`" name="control">
            <el-alert v-if="!isOperator" type="info" :closable="false" show-icon
                      title="当前账号无操作权限，仅可浏览" style="margin-bottom: 10px" />
            <el-table :data="controlBindings" size="small" height="calc(100vh - 260px)">
              <el-table-column prop="pointNo" label="点号" width="72" />
              <el-table-column prop="label" label="名称" min-width="110" />
              <el-table-column label="类型" width="76">
                <template #default="{ row }">
                  <el-tag size="small" effect="plain">{{ row.pointKind.toUpperCase() }}</el-tag>
                </template>
              </el-table-column>
              <el-table-column label="操作" min-width="240">
                <template #default="{ row }">
                  <template v-if="row.pointKind === 'yk'">
                    <el-radio-group v-model="ykValue" size="small" style="margin-right: 6px">
                      <el-radio-button :label="1">合</el-radio-button>
                      <el-radio-button :label="0">分</el-radio-button>
                    </el-radio-group>
                    <el-button size="small" :disabled="!isOperator" :loading="busy" @click="doPreset(row)">预置</el-button>
                    <el-button size="small" type="success" :disabled="!isOperator || !presetId"
                               :loading="busy" @click="doExecute(row)">执行</el-button>
                  </template>
                  <template v-else>
                    <el-input-number v-model="ytValues[row.pointNo]" size="small" :step="1"
                                     controls-position="right" style="width: 110px; margin-right: 6px" />
                    <el-button size="small" type="primary" :disabled="!isOperator" :loading="busy"
                               @click="doYt(row)">遥调</el-button>
                  </template>
                </template>
              </el-table-column>
            </el-table>
          </el-tab-pane>
        </el-tabs>
      </div>
    </el-drawer>

    <el-dialog v-model="showConfig" title="二次装置组态" width="1040px" top="5vh">
      <div class="config-toolbar">
        <el-button type="primary" size="small" @click="openCreate">新增装置</el-button>
        <el-button size="small" @click="loadConfigData">刷新</el-button>
        <span class="hint">保存后立即写入 devices.json / bindings.csv，无需重启</span>
      </div>
      <el-table :data="deviceRows" size="small" height="430">
        <el-table-column prop="id" label="ID" width="160" />
        <el-table-column prop="name" label="名称" min-width="130" />
        <el-table-column label="类型" width="90">
          <template #default="{ row }">{{ deviceTypeText(row.type) }}</template>
        </el-table-column>
        <el-table-column label="站点" width="100">
          <template #default="{ row }">{{ stationName(row.stationId) }}</template>
        </el-table-column>
        <el-table-column label="间隔" min-width="130">
          <template #default="{ row }">{{ bayName(row.bayId) || '站级' }}</template>
        </el-table-column>
        <el-table-column prop="bindingCount" label="点数" width="70" />
        <el-table-column label="状态" width="110">
          <template #default="{ row }">
            <el-tag v-if="row.invalid" size="small" type="warning">品质异常</el-tag>
            <el-tag v-else-if="row.overLimit" size="small" type="danger">越限</el-tag>
            <span v-else style="color: #7d93ad">正常</span>
          </template>
        </el-table-column>
        <el-table-column label="操作" width="140">
          <template #default="{ row }">
            <el-button link type="primary" size="small" @click="openEdit(row)">编辑</el-button>
            <el-button link type="danger" size="small" @click="removeDevice(row)">删除</el-button>
          </template>
        </el-table-column>
      </el-table>
    </el-dialog>

    <el-dialog v-model="formVisible" :title="editing ? '编辑二次装置' : '新增二次装置'"
               width="640px" append-to-body>
      <el-form label-width="90px" size="small">
        <el-form-item label="装置 ID">
          <el-input v-model="form.id" :disabled="editing" placeholder="字母、数字、- _ ." />
        </el-form-item>
        <el-form-item label="名称">
          <el-input v-model="form.name" placeholder="如：201 线路保护" />
        </el-form-item>
        <el-form-item label="装置类型">
          <el-select v-model="form.type" style="width: 100%">
            <el-option v-for="t in deviceTypeOptions" :key="t.value" :label="t.label" :value="t.value" />
          </el-select>
        </el-form-item>
        <el-form-item label="所属站点">
          <el-select v-model="form.stationId" style="width: 100%" @change="onFormStationChange">
            <el-option v-for="s in stations" :key="s.id" :label="s.name" :value="s.id" />
          </el-select>
        </el-form-item>
        <el-form-item label="所属间隔">
          <el-select v-model="form.bayId" clearable style="width: 100%" placeholder="留空表示站级装置">
            <el-option v-for="b in formBayOptions" :key="b.id" :label="b.name" :value="b.id" />
          </el-select>
        </el-form-item>
        <el-form-item label="图元">
          <el-select v-model="form.symbol" style="width: 100%">
            <el-option v-for="s in symbolOptions" :key="s" :label="s" :value="s" />
          </el-select>
        </el-form-item>
        <el-form-item label="型号">
          <el-input v-model="form.model" />
        </el-form-item>
        <el-form-item label="厂商">
          <el-input v-model="form.vendor" />
        </el-form-item>
        <el-form-item label="绑定点">
          <el-select v-model="form.pointNos" multiple filterable style="width: 100%"
                     placeholder="选择遥测 / 遥信 / 压板 / 控制点">
            <el-option v-for="p in pointsList" :key="p.pointNo"
                       :label="`${p.pointNo} ${p.name}（${p.type}）`" :value="p.pointNo" />
          </el-select>
        </el-form-item>
      </el-form>
      <template #footer>
        <el-button size="small" @click="formVisible = false">取消</el-button>
        <el-button size="small" type="primary" :loading="saving" @click="saveDevice">保存</el-button>
      </template>
    </el-dialog>
  </div>
</template>

<script setup>
import { computed, nextTick, onMounted, onUnmounted, ref, watch } from 'vue'
import { ElMessage, ElMessageBox } from 'element-plus'
import { api } from '../api/modules'
import { onWsMessage } from '../api/ws'
import { hasRole } from '../store'
import EquipSymbol from '../components/topology/EquipSymbol.vue'

const stations = ref([])
const summary = ref(null)
const stationId = ref('')
const detail = ref(null)
const selectedEq = ref(null)
const filter = ref('')
const treeRef = ref(null)
const wrapRef = ref(null)
const zoom = ref(1)
const reloading = ref(false)
const isAdmin = computed(() => hasRole('admin'))
const isOperator = computed(() => hasRole('operator'))

const deviceDrawer = ref(false)
const deviceTab = ref('info')
const deviceDetail = ref(null)
const busy = ref(false)
const presetId = ref('')
const ykValue = ref(1)
const ytValues = ref({})

const showConfig = ref(false)
const deviceRows = ref([])
const pointsList = ref([])
const formVisible = ref(false)
const editing = ref(false)
const saving = ref(false)
const form = ref({ id: '', name: '', type: 'protection', stationId: '', bayId: '',
                   symbol: 'protection', model: '', vendor: '', pointNos: [] })

const deviceTypeOptions = [
  { value: 'protection', label: '保护装置' },
  { value: 'measure', label: '测控装置' },
  { value: 'plate', label: '压板采集' },
  { value: 'recorder', label: '故障录波' },
  { value: 'meter', label: '计量表计' },
  { value: 'automation', label: '自动化装置' },
  { value: 'custom', label: '自定义装置' }
]
const symbolOptions = [
  'protection', 'measure', 'plate', 'recorder', 'meter', 'automation', 'custom'
]

let offWs = null
let pollTimer = null
let panning = false
let panStart = { x: 0, y: 0, left: 0, top: 0 }
let dragDistance = 0

const analogBindings = computed(() => (deviceDetail.value?.bindings || []).filter(b => b.pointKind === 'yc'))
const statusBindings = computed(() => (deviceDetail.value?.bindings || [])
  .filter(b => b.pointKind === 'yx' || b.pointKind === 'plate'))
const controlBindings = computed(() => (deviceDetail.value?.bindings || [])
  .filter(b => b.pointKind === 'yk' || b.pointKind === 'yt'))

const treeData = computed(() => {
  if (!detail.value)
    return []
  const devices = detail.value.devices || []
  const levels = [...(detail.value.voltageLevels || [])].sort((a, b) => a.y - b.y)
  const tree = levels.map(lv => ({
    id: lv.id,
    label: lv.name,
    type: 'level',
    children: baysOfLevel(lv.id).map(b => ({
      id: b.id,
      label: b.name,
      type: 'bay',
      children: devices.filter(d => d.bayId === b.id)
        .map(d => ({ id: d.id, label: d.name, type: 'device', raw: d }))
    }))
  }))
  const stationDevices = devices.filter(d => !d.bayId)
  if (stationDevices.length) {
    tree.push({
      id: '__station__',
      label: '站级装置',
      type: 'level',
      children: stationDevices.map(d => ({ id: d.id, label: d.name, type: 'device', raw: d }))
    })
  }
  return tree
})

const formBayOptions = computed(() => baysForStation(form.value.stationId))

function baysOfLevel(levelId) {
  return (detail.value?.bays || [])
    .filter(b => b.voltageLevelId === levelId)
    .sort((a, b) => a.order - b.order)
}
function baysForStation(id) {
  const st = stations.value.find(s => s.id === id)
  const out = []
  for (const lv of st?.voltageLevels || []) {
    for (const b of lv.bays || [])
      out.push({ id: b.id, name: `${lv.name} / ${b.name}` })
  }
  return out
}
function bayName(id) {
  if (!id)
    return ''
  return (detail.value?.bays || []).find(b => b.id === id)?.name || id
}
function stationName(id) {
  return stations.value.find(s => s.id === id)?.name || id || '—'
}
function deviceTypeText(type) {
  return deviceTypeOptions.find(t => t.value === type)?.label || type
}
function clampZoom(value) {
  return Math.max(0.25, Math.min(3, value))
}

async function loadStations() {
  stations.value = await api.topologyStations()
  if (!stationId.value && stations.value.length)
    stationId.value = stations.value[0].id
}
async function loadSummary() {
  try {
    summary.value = await api.topologySummary()
  } catch {
    summary.value = null
  }
}
async function loadDetail(preserveView = false) {
  if (!stationId.value)
    return
  detail.value = await api.topologyStation(stationId.value)
  selectedEq.value = null
  if (!preserveView) {
    await nextTick()
    fit()
  }
}
async function loadAll() {
  await loadStations()
  await loadSummary()
  await loadDetail()
}

function fit() {
  const wrap = wrapRef.value
  if (!wrap || !detail.value)
    return
  const c = detail.value.canvas || { width: 1600, height: 900 }
  const next = Math.min((wrap.clientWidth - 16) / c.width, (wrap.clientHeight - 16) / c.height)
  zoom.value = clampZoom(next || 1)
  wrap.scrollLeft = 0
  wrap.scrollTop = 0
}

function setZoom(next, clientX, clientY) {
  const value = clampZoom(next)
  const wrap = wrapRef.value
  if (!wrap) {
    zoom.value = value
    return
  }
  const rect = wrap.getBoundingClientRect()
  const offX = (clientX ?? rect.left + rect.width / 2) - rect.left
  const offY = (clientY ?? rect.top + rect.height / 2) - rect.top
  const contentX = wrap.scrollLeft + offX
  const contentY = wrap.scrollTop + offY
  const ratio = value / zoom.value
  zoom.value = value
  nextTick(() => {
    wrap.scrollLeft = contentX * ratio - offX
    wrap.scrollTop = contentY * ratio - offY
  })
}

function onWheel(event) {
  setZoom(zoom.value * (event.deltaY < 0 ? 1.12 : 0.89), event.clientX, event.clientY)
}
function onPanStart(event) {
  if (event.button !== 0)
    return
  panning = true
  dragDistance = 0
  panStart = { x: event.clientX, y: event.clientY,
               left: wrapRef.value.scrollLeft, top: wrapRef.value.scrollTop }
}
function onPanMove(event) {
  if (!panning)
    return
  dragDistance += Math.abs(event.clientX - panStart.x) + Math.abs(event.clientY - panStart.y)
  wrapRef.value.scrollLeft = panStart.left - (event.clientX - panStart.x)
  wrapRef.value.scrollTop = panStart.top - (event.clientY - panStart.y)
}
function onPanEnd() {
  panning = false
}
function consumeDrag() {
  if (dragDistance > 4) {
    dragDistance = 0
    return true
  }
  return false
}
function toggleFullscreen() {
  const target = wrapRef.value?.closest('.topo-body') || wrapRef.value
  if (!document.fullscreenElement)
    target?.requestFullscreen?.()
  else
    document.exitFullscreen()
}

function selectEquipment(eq) {
  if (consumeDrag())
    return
  selectedEq.value = eq
}

async function openDevice(dev) {
  if (consumeDrag())
    return
  deviceDrawer.value = true
  deviceTab.value = 'info'
  deviceDetail.value = null
  presetId.value = ''
  try {
    deviceDetail.value = await api.topologyDevice(dev.id)
    const values = {}
    for (const b of deviceDetail.value.bindings || [])
      if (b.pointKind === 'yt')
        values[b.pointNo] = Number(b.value) || 0
    ytValues.value = values
  } catch (e) {
    ElMessage.error(e.message)
  }
}

function applyState(state) {
  if (!state || !detail.value)
    return
  for (const eq of detail.value.equipment) {
    const s = state.equipment?.[eq.id]
    if (s) {
      eq.closed = s.closed
      eq.energized = s.energized
      eq.invalid = s.invalid
      eq.quality = s.quality
    }
  }
  for (const dev of detail.value.devices) {
    const s = state.devices?.[dev.id]
    if (s) {
      dev.invalid = s.invalid
      dev.overLimit = s.overLimit
    }
  }
  for (const wire of detail.value.wires)
    wire.energized = !!state.nodes?.[wire.node]
}

function updateBindingValue(pv) {
  const binding = deviceDetail.value?.bindings?.find(b => b.pointNo === pv.pointNo)
  if (!binding)
    return
  binding.value = pv.value
  binding.raw = pv.raw
  binding.quality = pv.quality || 'not_init'
  binding.timestamp = pv.timestamp
  binding.invalid = binding.quality !== 'valid'
  binding.overLimit = !!binding.limited && (
    (binding.limitHH && binding.value >= binding.limitHH)
    || (binding.limitH && binding.value >= binding.limitH)
    || (binding.limitLL && binding.value <= binding.limitLL)
    || (binding.limitL && binding.value <= binding.limitL))
}

function formatValue(binding) {
  if (binding.pointKind === 'yc')
    return Number(binding.value).toFixed(2)
  if (binding.pointKind === 'yx')
    return binding.value > 0.5 ? '合' : '分'
  if (binding.pointKind === 'plate')
    return binding.value > 0.5 ? '投入' : '退出'
  return Number(binding.value).toFixed(2)
}
function qualityType(quality) {
  if (quality === 'valid')
    return 'success'
  if (quality === 'not_init')
    return 'info'
  return 'warning'
}
function bindingRowClass({ row }) {
  if (row.invalid)
    return 'row-invalid'
  if (row.overLimit)
    return 'row-over'
  return ''
}

async function doPreset(row) {
  busy.value = true
  try {
    const res = await api.ykPreset(row.pointNo)
    presetId.value = res.presetId
    ElMessage.success(`点 ${row.pointNo} 预置成功，可执行`)
  } catch (e) {
    ElMessage.error(e.message)
  } finally {
    busy.value = false
  }
}
async function doExecute(row) {
  busy.value = true
  try {
    const res = await api.ykExecute(row.pointNo, ykValue.value, presetId.value)
    ElMessage.success(res.message || '遥控执行完成')
    presetId.value = ''
    if (deviceDetail.value)
      deviceDetail.value = await api.topologyDevice(deviceDetail.value.id)
  } catch (e) {
    ElMessage.error(e.message)
  } finally {
    busy.value = false
  }
}
async function doYt(row) {
  busy.value = true
  try {
    const res = await api.yt(row.pointNo, ytValues.value[row.pointNo] ?? 0)
    ElMessage.success(res.message || '遥调下发完成')
    if (deviceDetail.value)
      deviceDetail.value = await api.topologyDevice(deviceDetail.value.id)
  } catch (e) {
    ElMessage.error(e.message)
  } finally {
    busy.value = false
  }
}

function onNodeClick(node) {
  if (node.type === 'device' && node.raw)
    openDevice(node.raw)
}
function filterNode(value, data) {
  if (!value)
    return true
  return String(data.label || '').includes(value)
}
watch(filter, (value) => treeRef.value?.filter(value))
watch(stationId, () => {
  if (stationId.value)
    loadDetail()
})

async function reloadConfig() {
  reloading.value = true
  try {
    summary.value = await api.reloadTopology()
    ElMessage.success('拓扑组态已重新加载')
    await loadStations()
    await loadDetail(true)
  } catch (e) {
    ElMessage.error(e.message)
  } finally {
    reloading.value = false
  }
}

async function loadConfigData() {
  try {
    deviceRows.value = await api.topologyDevices()
    if (!pointsList.value.length)
      pointsList.value = await api.points()
  } catch (e) {
    ElMessage.error(e.message)
  }
}
async function openConfig() {
  showConfig.value = true
  await loadConfigData()
}
function openCreate() {
  editing.value = false
  form.value = {
    id: `dev-${Date.now().toString(36)}`,
    name: '',
    type: 'protection',
    stationId: stationId.value || stations.value[0]?.id || '',
    bayId: '',
    symbol: 'protection',
    model: '',
    vendor: '',
    pointNos: []
  }
  formVisible.value = true
}
async function openEdit(row) {
  editing.value = true
  let pointNos = []
  try {
    const info = await api.topologyDevice(row.id)
    pointNos = (info.bindings || []).map(b => b.pointNo)
  } catch { /* 允许在无绑定信息时编辑基础属性 */ }
  form.value = {
    id: row.id,
    name: row.name,
    type: row.type,
    stationId: row.stationId,
    bayId: row.bayId,
    symbol: row.symbol,
    model: row.model,
    vendor: row.vendor,
    pointNos
  }
  formVisible.value = true
}
function onFormStationChange() {
  form.value.bayId = ''
}

async function saveDevice() {
  if (!form.value.id.trim() || !form.value.name.trim() || !form.value.stationId) {
    ElMessage.warning('装置 ID、名称和站点不能为空')
    return
  }
  const bindings = form.value.pointNos.map((pointNo) => {
    const point = pointsList.value.find(p => p.pointNo === pointNo)
    const kind = point?.type === 'YC' ? 'yc'
      : point?.type === 'YK' ? 'yk'
        : point?.type === 'YT' ? 'yt' : 'yx'
    return { pointNo, pointKind: kind, ioa: pointNo, label: point?.name || '' }
  })
  const body = {
    name: form.value.name.trim(),
    type: form.value.type,
    stationId: form.value.stationId,
    bayId: form.value.bayId || '',
    symbol: form.value.symbol,
    model: form.value.model,
    vendor: form.value.vendor,
    bindings
  }
  saving.value = true
  try {
    if (editing.value)
      await api.updateTopologyDevice(form.value.id, body)
    else
      await api.createTopologyDevice({ id: form.value.id.trim(), ...body })
    ElMessage.success('装置组态已保存')
    formVisible.value = false
    await loadStations()
    await loadSummary()
    await loadDetail(true)
    await loadConfigData()
  } catch (e) {
    ElMessage.error(e.message)
  } finally {
    saving.value = false
  }
}

async function removeDevice(row) {
  try {
    await ElMessageBox.confirm(`确认删除装置「${row.name}」及其点绑定？`, '提示', { type: 'warning' })
  } catch {
    return
  }
  try {
    await api.deleteTopologyDevice(row.id)
    ElMessage.success('装置已删除')
    await loadConfigData()
    await loadStations()
    await loadSummary()
    await loadDetail(true)
  } catch (e) {
    ElMessage.error(e.message)
  }
}

onMounted(async () => {
  try {
    await loadAll()
    window.addEventListener('resize', fit)
    offWs = onWsMessage((msg) => {
      if (msg.type === 'topology') {
        loadStations()
        loadSummary()
        loadDetail(true)
      } else if (msg.type === 'topologyState') {
        applyState(msg.data?.stations?.[stationId.value])
      } else if (msg.type === 'point') {
        updateBindingValue(msg.data)
      }
    })
    pollTimer = setInterval(async () => {
      if (document.hidden || !stationId.value)
        return
      try {
        applyState(await api.topologyState(stationId.value))
      } catch { /* 忽略轮询错误 */ }
    }, 3000)
  } catch (e) {
    ElMessage.error(e.message)
  }
})

onUnmounted(() => {
  offWs && offWs()
  clearInterval(pollTimer)
  window.removeEventListener('resize', fit)
})
</script>

<style scoped>
.topo-page { display: flex; flex-direction: column; gap: 12px; height: calc(100vh - 92px); }
.toolbar { display: flex; align-items: center; gap: 10px; padding: 10px 12px; }
.spacer { flex: 1; }
.topo-body { flex: 1; display: grid; grid-template-columns: 210px minmax(0, 1fr) 268px; gap: 12px; min-height: 0; }
.nav { padding: 10px; display: flex; flex-direction: column; gap: 8px; min-height: 0; }
.tree { flex: 1; overflow: auto; background: transparent; --el-tree-node-hover-bg-color: #14293f; color: #cfe2f7; }
.tree :deep(.el-tree-node__content) { height: 26px; }
.canvas-wrap { position: relative; overflow: auto; padding: 0; min-width: 0; cursor: grab; }
.canvas-wrap:active { cursor: grabbing; }
.canvas-wrap svg { display: block; }
.info { padding: 12px; overflow: auto; }
.info-title { font-size: 12px; color: #6f8fb0; margin-bottom: 8px; letter-spacing: 1px; }
.info-tip { font-size: 12px; color: #7d93ad; line-height: 1.8; margin-top: 12px; }
.legend { display: flex; flex-wrap: wrap; gap: 10px; font-size: 12px; color: #9db6d1; }
.legend i { display: inline-block; width: 10px; height: 10px; border-radius: 2px; margin-right: 4px; }
.err-line { font-size: 12px; color: #d29922; line-height: 1.7; }
.config-toolbar { display: flex; align-items: center; gap: 10px; margin-bottom: 10px; }
.hint { font-size: 12px; color: #7d93ad; }
:deep(.row-invalid) { background: rgba(210, 153, 34, 0.12); }
:deep(.row-over) { background: rgba(229, 83, 75, 0.12); }
</style>
