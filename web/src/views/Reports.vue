<template>
  <div style="display:grid;grid-template-columns:0.9fr 1.1fr;gap:16px">
    <div class="panel">
      <h3 class="page-title">测试报告生成</h3>
      <el-form label-width="90px">
        <el-form-item label="开始时间">
          <el-date-picker v-model="from" type="datetime" style="width:100%" />
        </el-form-item>
        <el-form-item label="结束时间">
          <el-date-picker v-model="to" type="datetime" style="width:100%" />
        </el-form-item>
        <el-form-item label="测试用例">
          <el-checkbox-group v-model="cases" style="display:flex;flex-direction:column;gap:6px">
            <el-checkbox v-for="c in allCases" :key="c.id" :label="c.id">{{ c.title }}</el-checkbox>
          </el-checkbox-group>
        </el-form-item>
        <el-form-item>
          <el-button type="primary" :loading="busy" :disabled="!canOperate" @click="generate">生成报告</el-button>
          <el-button :disabled="!report" @click="download">下载 JSON</el-button>
        </el-form-item>
      </el-form>
    </div>

    <div class="panel">
      <h3 class="page-title">报告预览</h3>
      <el-empty v-if="!report" description="尚未生成报告" :image-size="80" />
      <template v-else>
        <el-descriptions :column="2" border size="small">
          <el-descriptions-item label="生成时间">{{ report.generatedAt }}</el-descriptions-item>
          <el-descriptions-item label="系统">{{ report.system }}</el-descriptions-item>
          <el-descriptions-item label="统计区间">{{ report.from }} ~ {{ report.to }}</el-descriptions-item>
          <el-descriptions-item label="活动告警">{{ report.summary.activeAlarms }}</el-descriptions-item>
          <el-descriptions-item label="SOE 数量">{{ report.summary.soeCount }}</el-descriptions-item>
          <el-descriptions-item label="报文数量">{{ report.summary.messageCount }}</el-descriptions-item>
          <el-descriptions-item label="遥测点">{{ report.summary.ycCount }}</el-descriptions-item>
          <el-descriptions-item label="遥信点">{{ report.summary.yxCount }}</el-descriptions-item>
        </el-descriptions>

        <el-divider content-position="left">用例结果</el-divider>
        <el-table :data="report.cases" size="small">
          <el-table-column prop="id" label="编号" width="80" />
          <el-table-column prop="title" label="用例" min-width="240" />
          <el-table-column prop="result" label="结果" width="100">
            <template #default="{ row }">
              <el-tag size="small" :type="row.result === 'PASS' ? 'success' : 'info'">{{ row.result }}</el-tag>
            </template>
          </el-table-column>
        </el-table>
      </template>
    </div>
  </div>
</template>

<script setup>
import { computed, ref } from 'vue'
import { ElMessage } from 'element-plus'
import { api } from '../api/modules'
import { hasRole } from '../store'

const now = new Date()
const from = ref(new Date(now.getTime() - 3600 * 1000))
const to = ref(now)
const busy = ref(false)
const report = ref(null)
const canOperate = computed(() => hasRole('operator'))

const allCases = [
  { id: 'TC01', title: 'Modbus TCP 轮询采集与越限告警' },
  { id: 'TC02', title: 'IEC104 单/双点遥信变位与 SOE' },
  { id: 'TC03', title: 'IEC104 遥控预置-返校-执行全流程' },
  { id: 'TC04', title: 'DL/T860 Report 订阅，压板控制字上送' },
  { id: 'TC05', title: '压板控制字 2/3 故障告警识别' },
  { id: 'TC06', title: '压板回路电压上送与越限告警' },
  { id: 'TC07', title: 'IED 断链与恢复通信告警' },
  { id: 'TC08', title: '异常报文注入与容错' },
  { id: 'TC09', title: '内置仿真 IED 闭环验证' },
  { id: 'TC10', title: '遥脉、遥调、遥视基础流程' }
]
const cases = ref(allCases.map(c => c.id))

async function generate() {
  busy.value = true
  try {
    report.value = await api.report({
      from: from.value.toISOString(),
      to: to.value.toISOString(),
      cases: cases.value
    })
    ElMessage.success('报告已生成')
  } catch (e) {
    ElMessage.error(e.message)
  } finally { busy.value = false }
}

function download() {
  const blob = new Blob([JSON.stringify(report.value, null, 2)], { type: 'application/json' })
  const a = document.createElement('a')
  a.href = URL.createObjectURL(blob)
  a.download = `psst-report-${Date.now()}.json`
  a.click()
  URL.revokeObjectURL(a.href)
}
</script>
