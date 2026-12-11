<template>
  <div class="panel">
    <div class="toolbar">
      <el-input v-model="keyword" placeholder="按点号 / 名称 / 引用搜索" clearable style="width:280px" @keyup.enter="load" />
      <el-select v-model="type" placeholder="点类型" clearable style="width:140px" @change="load">
        <el-option label="全部" value="" />
        <el-option v-for="t in ['YC','YX','YK','YT','YM','YV']" :key="t" :label="t" :value="t" />
      </el-select>
      <el-button type="primary" @click="load">查询</el-button>
      <el-button :icon="Upload" :disabled="!canOperate" @click="fileInput.click()">导入CSV</el-button>
      <el-button :icon="Download" :disabled="!canOperate" @click="exportCsv">导出CSV</el-button>
      <input ref="fileInput" type="file" accept=".csv" style="display:none" @change="onFile" />
      <span style="color:#7d93ad;font-size:12px">共 {{ points.length }} 点</span>
    </div>

    <el-table :data="points" size="small" height="calc(100vh - 220px)">
      <el-table-column prop="pointNo" label="点号" width="90" />
      <el-table-column prop="name" label="名称" min-width="170" />
      <el-table-column prop="type" label="类型" width="80">
        <template #default="{ row }"><el-tag size="small" effect="plain">{{ row.type }}</el-tag></template>
      </el-table-column>
      <el-table-column prop="channelId" label="通道" width="90" />
      <el-table-column prop="protocol" label="协议" width="100" />
      <el-table-column prop="ref" label="协议引用" min-width="210" show-overflow-tooltip />
      <el-table-column prop="unit" label="单位" width="70" />
      <el-table-column label="倍率/偏移" width="110">
        <template #default="{ row }">{{ row.scale }} / {{ row.offset }}</template>
      </el-table-column>
      <el-table-column label="限值" min-width="150">
        <template #default="{ row }">
          <span v-if="row.limitHH !== undefined">上上{{ row.limitHH }} 上{{ row.limitH }} 下{{ row.limitL }} 下下{{ row.limitLL }}</span>
          <span v-else style="color:#6d88a5">—</span>
        </template>
      </el-table-column>
      <el-table-column prop="groupName" label="分组" width="100" />
      <el-table-column label="压板映射" width="110">
        <template #default="{ row }">
          <span v-if="row.type === 'YX' && row.rawBase >= 0 && row.groupName === '压板'" class="mono">0退/1投/2疑/3故</span>
          <span v-else style="color:#6d88a5">—</span>
        </template>
      </el-table-column>
    </el-table>
  </div>
</template>

<script setup>
import { computed, onMounted, ref } from 'vue'
import { ElMessage } from 'element-plus'
import { Upload, Download } from '@element-plus/icons-vue'
import { api } from '../api/modules'
import { hasRole } from '../store'

const points = ref([])
const keyword = ref('')
const type = ref('')
const fileInput = ref(null)
const canOperate = computed(() => hasRole('operator'))

async function load() {
  const params = new URLSearchParams()
  if (keyword.value) params.set('keyword', keyword.value)
  if (type.value) params.set('type', type.value)
  const qs = params.toString()
  points.value = await api.points(qs ? `?${qs}` : '')
}

async function onFile(e) {
  const file = e.target.files?.[0]
  if (!file) return
  try {
    const text = await file.text()
    const res = await api.importPoints(text)
    ElMessage.success(`导入成功，共 ${res.count} 个点`)
    load()
  } catch (err) {
    ElMessage.error(err.message)
  } finally {
    e.target.value = ''
  }
}

async function exportCsv() {
  const resp = await fetch(api.exportPointsUrl, { headers: { Authorization: `Bearer ${localStorage.getItem('psst_token')}` } })
  if (!resp.ok) return ElMessage.error('导出失败')
  const blob = await resp.blob()
  const url = URL.createObjectURL(blob)
  const a = document.createElement('a')
  a.href = url
  a.download = 'points.csv'
  a.click()
  URL.revokeObjectURL(url)
}

onMounted(load)
</script>
