<template>
  <div style="display:grid;grid-template-columns:0.9fr 1.1fr;gap:16px">
    <div class="panel">
      <h3 class="page-title">遥控 / 遥调</h3>
      <el-form label-width="90px">
        <el-form-item label="操作类型">
          <el-radio-group v-model="mode">
            <el-radio-button label="YK">遥控 YK</el-radio-button>
            <el-radio-button label="YT">遥调 YT</el-radio-button>
          </el-radio-group>
        </el-form-item>
        <el-form-item label="控制点">
          <el-select v-model="pointNo" filterable style="width:100%" placeholder="选择控制点">
            <el-option v-for="p in candidates" :key="p.pointNo"
                       :label="`${p.pointNo} ${p.name} (${p.protocol})`" :value="p.pointNo" />
          </el-select>
        </el-form-item>
        <el-form-item v-if="mode === 'YK'" label="操作">
          <el-radio-group v-model="ykValue">
            <el-radio-button :label="1">合闸 / 投入</el-radio-button>
            <el-radio-button :label="0">分闸 / 退出</el-radio-button>
          </el-radio-group>
        </el-form-item>
        <el-form-item v-else label="给定值">
          <el-input-number v-model="ytValue" :step="1" style="width:200px" />
        </el-form-item>
        <el-form-item>
          <el-button type="primary" :disabled="!pointNo" :loading="busy" @click="preset">预置</el-button>
          <el-button type="success" :disabled="!presetId" :loading="busy" @click="execute">执行</el-button>
          <el-button :disabled="!presetId" @click="cancelPreset">取消</el-button>
        </el-form-item>
      </el-form>

      <el-steps :active="step" finish-status="success" simple style="margin-top:10px">
        <el-step title="预置" />
        <el-step title="返校" />
        <el-step title="执行" />
      </el-steps>

      <el-alert v-if="tip" :title="tip" :type="tipType" show-icon :closable="false" style="margin-top:14px" />
    </div>

    <div class="panel">
      <h3 class="page-title">操作流水</h3>
      <el-table :data="logs" size="small" height="calc(100vh - 240px)">
        <el-table-column prop="time" label="时间" width="190" />
        <el-table-column prop="action" label="动作" width="110" />
        <el-table-column prop="pointNo" label="点号" width="80" />
        <el-table-column prop="result" label="结果" min-width="160">
          <template #default="{ row }">
            <el-tag size="small" :type="row.ok ? 'success' : 'danger'">{{ row.ok ? '成功' : '失败' }}</el-tag>
            <span style="margin-left:8px;color:#9db6d1">{{ row.message }}</span>
          </template>
        </el-table-column>
      </el-table>
    </div>
  </div>
</template>

<script setup>
import { computed, onMounted, ref, watch } from 'vue'
import { ElMessage } from 'element-plus'
import { api } from '../api/modules'
import { hasRole } from '../store'

const mode = ref('YK')
const points = ref([])
const pointNo = ref(null)
const ykValue = ref(1)
const ytValue = ref(0)
const presetId = ref('')
const step = ref(0)
const busy = ref(false)
const tip = ref('')
const tipType = ref('info')
const logs = ref([])

const candidates = computed(() => points.value.filter(p => p.type === mode.value && (mode.value !== 'YK' || hasRole('operator'))))

function addLog(action, ok, message) {
  logs.value.unshift({
    time: new Date().toLocaleString('zh-CN', { hour12: false }),
    action, pointNo: pointNo.value, ok, message
  })
  if (logs.value.length > 100) logs.value.length = 100
}

async function preset() {
  busy.value = true
  tip.value = ''
  try {
    const res = await api.ykPreset(pointNo.value)
    presetId.value = res.presetId
    step.value = 2
    tip.value = '预置成功，装置返校正常，可执行'
    tipType.value = 'success'
    addLog('预置', true, '返校正常')
  } catch (e) {
    step.value = 1
    tip.value = e.message
    tipType.value = 'error'
    addLog('预置', false, e.message)
  } finally { busy.value = false }
}

async function execute() {
  busy.value = true
  try {
    const res = mode.value === 'YK'
      ? await api.ykExecute(pointNo.value, ykValue.value, presetId.value)
      : await api.yt(pointNo.value, ytValue.value)
    step.value = 3
    tip.value = mode.value === 'YK' ? '遥控执行完成' : '遥调下发完成'
    tipType.value = 'success'
    addLog(mode.value === 'YK' ? '执行' : '遥调', true, res.message || '成功')
    presetId.value = ''
    setTimeout(() => { step.value = 0 }, 2000)
  } catch (e) {
    tip.value = e.message
    tipType.value = 'error'
    addLog('执行', false, e.message)
  } finally { busy.value = false }
}

function cancelPreset() {
  presetId.value = ''
  step.value = 0
  tip.value = '已取消预置'
  tipType.value = 'info'
  addLog('取消', true, '预置已取消')
}

watch(mode, () => { pointNo.value = null; presetId.value = ''; step.value = 0 })

onMounted(async () => {
  points.value = await api.points()
})
</script>
