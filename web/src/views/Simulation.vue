<template>
  <div style="display:grid;grid-template-columns:1fr 1fr;gap:16px">
    <div class="panel">
      <h3 class="page-title">Modbus TCP 从站仿真</h3>
      <div class="toolbar">
        <span class="status-dot" :class="sim.modbusRunning ? 'online' : 'offline'" />
        <span>{{ sim.modbusRunning ? `运行中 127.0.0.1:${sim.modbusPort}` : '未启动' }}</span>
        <el-button size="small" type="primary" :disabled="sim.modbusRunning || !canOperate" @click="startModbus">启动</el-button>
        <el-button size="small" :disabled="!sim.modbusRunning || !canOperate" @click="stopModbus">停止</el-button>
      </div>

      <el-divider content-position="left">寄存器（可强制值）</el-divider>
      <div v-for="(label, idx) in registerLabels" :key="idx" class="reg-row">
        <span>{{ label }}</span>
        <el-input-number v-model="regInputs[idx]" size="small" :min="0" :max="65535" style="width:140px" />
        <el-button size="small" :disabled="!canOperate" @click="setReg(idx)">写入</el-button>
        <span class="reg-value">当前 {{ sim.holding?.[idx] ?? 0 }}</span>
      </div>

      <el-divider content-position="left">故障注入</el-divider>
      <el-radio-group v-model="fault" :disabled="!canOperate" @change="applyFault">
        <el-radio-button label="none">正常</el-radio-button>
        <el-radio-button label="timeout">不响应</el-radio-button>
        <el-radio-button label="exception">异常码</el-radio-button>
      </el-radio-group>
    </div>

    <div class="panel">
      <h3 class="page-title">压板监测 IED 仿真（DL/T 860）</h3>
      <el-descriptions :column="1" border size="small">
        <el-descriptions-item label="MMS 关联">{{ sim.ied?.online ? '已建立' : '断开' }}</el-descriptions-item>
        <el-descriptions-item label="Report 接收">{{ sim.ied?.rx || 0 }} 帧</el-descriptions-item>
        <el-descriptions-item label="控制字上报">GGIO1$ST$Ind1..3$stVal</el-descriptions-item>
      </el-descriptions>

      <el-divider content-position="left">仿真开关</el-divider>
      <div class="switch-row"><span>暂停上送</span>
        <el-switch v-model="ied.paused" :disabled="!canOperate" @change="applyIed" /></div>
      <div class="switch-row"><span>断开 MMS 链路</span>
        <el-switch v-model="ied.linkDown" :disabled="!canOperate" @change="applyIed" /></div>
      <div class="switch-row"><span>品质异常（q=invalid）</span>
        <el-switch v-model="ied.qualityAbnormal" :disabled="!canOperate" @change="applyIed" /></div>
      <div class="switch-row"><span>停止报告（模拟报告丢失）</span>
        <el-switch v-model="ied.reportLost" :disabled="!canOperate" @change="applyIed" /></div>

      <el-divider content-position="left">压板控制字强制</el-divider>
      <el-select v-model="iedPoint" style="width:180px">
        <el-option label="压板1" :value="2001" /><el-option label="压板2" :value="2002" />
        <el-option label="压板3" :value="2003" />
      </el-select>
      <el-button-group style="margin-left:10px">
        <el-button :disabled="!canOperate" @click="forceWord(0)">退出</el-button>
        <el-button :disabled="!canOperate" @click="forceWord(1)">投入</el-button>
        <el-button :disabled="!canOperate" @click="forceWord(2)">不确定</el-button>
        <el-button :disabled="!canOperate" @click="forceWord(3)">故障</el-button>
      </el-button-group>
    </div>
  </div>
</template>

<script setup>
import { computed, onMounted, onUnmounted, reactive, ref } from 'vue'
import { ElMessage } from 'element-plus'
import { api } from '../api/modules'
import { hasRole } from '../store'

const sim = ref({})
const fault = ref('none')
const iedPoint = ref(2001)
const ied = reactive({ paused: false, linkDown: false, qualityAbnormal: false, reportLost: false })
const regInputs = ref([2200, 152, 3300, 365, 1])
const registerLabels = ['母线电压(×0.1V)', '进线电流(×0.1A)', '有功(×0.1kW)', '温度(×0.1℃)', '压板控制字']
const canOperate = computed(() => hasRole('operator'))
let timer = null

async function load() {
  sim.value = await api.simStatus()
  fault.value = sim.value.fault || 'none'
  const iedStat = sim.value.ied || {}
  Object.assign(ied, {
    paused: !!iedStat.paused,
    linkDown: !!iedStat.linkDown,
    qualityAbnormal: !!iedStat.qualityAbnormal,
    reportLost: !!iedStat.reportLost
  })
}

async function startModbus() { await api.simModbusStart(); load() }
async function stopModbus() { await api.simModbusStop(); load() }
async function setReg(idx) {
  try { await api.simPoint(idx, regInputs.value[idx]); ElMessage.success('寄存器已写入'); load() }
  catch (e) { ElMessage.error(e.message) }
}
async function applyFault() { await api.simFault(fault.value); ElMessage.success('故障注入已更新') }
async function applyIed() { await api.simIed({ ...ied }); ElMessage.success('IED 仿真参数已更新') }
async function forceWord(word) {
  try { await api.simIedPoint(iedPoint.value, word); ElMessage.success('控制字已强制') }
  catch (e) { ElMessage.error(e.message) }
}

onMounted(() => { load(); timer = setInterval(load, 3000) })
onUnmounted(() => clearInterval(timer))
</script>

<style scoped>
.reg-row { display: flex; align-items: center; gap: 10px; margin-bottom: 10px; font-size: 13px; }
.reg-row > span:first-child { width: 150px; color: #a9bfd8; }
.reg-value { color: #6d88a5; font-size: 12px; }
.switch-row { display: flex; justify-content: space-between; align-items: center; padding: 8px 0; font-size: 13px; color: #cfe2f7; }
</style>
