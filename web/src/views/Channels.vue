<template>
  <div class="panel">
    <div class="toolbar">
      <el-button type="primary" :icon="Refresh" @click="load">刷新</el-button>
      <span style="color:#7d93ad;font-size:12px">主站通过 IEC 60870-5-104 链路接入前置机；通道地址、端口与超时可在本页修改，重启通道后生效</span>
    </div>

    <el-table :data="channels" size="small">
      <el-table-column prop="id" label="通道号" width="90" />
      <el-table-column prop="name" label="通道名称" min-width="200" />
      <el-table-column prop="protocol" label="协议" width="110">
        <template #default="{ row }">
          <el-tag size="small" effect="plain">{{ row.protocol }}</el-tag>
        </template>
      </el-table-column>
      <el-table-column prop="host" label="地址" width="130" />
      <el-table-column prop="port" label="端口" width="80" />
      <el-table-column label="状态" width="110">
        <template #default="{ row }">
          <span class="status-dot" :class="row.online ? 'online' : 'offline'" />
          {{ row.online ? '在线' : (row.running ? '离线' : '未启动') }}
        </template>
      </el-table-column>
      <el-table-column label="操作" width="270" fixed="right">
        <template #default="{ row }">
          <el-button size="small" type="primary" plain :disabled="row.running" @click="start(row)">启动</el-button>
          <el-button size="small" :disabled="!row.running" @click="stop(row)">停止</el-button>
          <el-button size="small" @click="showStat(row)">统计</el-button>
          <el-button size="small" :disabled="!canEdit" @click="edit(row)">编辑</el-button>
        </template>
      </el-table-column>
    </el-table>

    <el-dialog v-model="statVisible" title="通道统计" width="420px">
      <el-descriptions :column="1" border size="small">
        <el-descriptions-item label="通道">{{ stat.id }}</el-descriptions-item>
        <el-descriptions-item label="在线">{{ stat.online ? '是' : '否' }}</el-descriptions-item>
        <el-descriptions-item label="接收帧">{{ stat.rx || 0 }}</el-descriptions-item>
        <el-descriptions-item label="发送帧">{{ stat.tx || 0 }}</el-descriptions-item>
        <el-descriptions-item label="异常帧">{{ stat.errors || 0 }}</el-descriptions-item>
        <el-descriptions-item label="最近错误">{{ stat.lastError || '无' }}</el-descriptions-item>
      </el-descriptions>
    </el-dialog>

    <el-dialog v-model="editVisible" title="编辑通道" width="460px">
      <el-form :model="form" label-width="90px">
        <el-form-item label="通道号"><el-input v-model="form.id" disabled /></el-form-item>
        <el-form-item label="名称"><el-input v-model="form.name" /></el-form-item>
        <el-form-item label="地址"><el-input v-model="form.host" /></el-form-item>
        <el-form-item label="端口"><el-input-number v-model="form.port" :min="1" :max="65535" /></el-form-item>
        <el-form-item label="超时(ms)"><el-input-number v-model="form.timeoutMs" :min="200" :step="100" /></el-form-item>
        <el-form-item label="周期(ms)"><el-input-number v-model="form.periodMs" :min="200" :step="100" /></el-form-item>
      </el-form>
      <template #footer>
        <el-button @click="editVisible = false">取消</el-button>
        <el-button type="primary" @click="save">保存</el-button>
      </template>
    </el-dialog>
  </div>
</template>

<script setup>
import { computed, onMounted, reactive, ref } from 'vue'
import { ElMessage } from 'element-plus'
import { Refresh } from '@element-plus/icons-vue'
import { api } from '../api/modules'
import { hasRole } from '../store'

const channels = ref([])
const statVisible = ref(false)
const editVisible = ref(false)
const stat = ref({})
const form = reactive({})
const canEdit = computed(() => hasRole('admin'))

async function load() {
  channels.value = await api.channels()
}

async function start(row) {
  try { await api.startChannel(row.id); ElMessage.success('通道已启动'); load() }
  catch (e) { ElMessage.error(e.message) }
}

async function stop(row) {
  try { await api.stopChannel(row.id); ElMessage.success('通道已停止'); load() }
  catch (e) { ElMessage.error(e.message) }
}

async function showStat(row) {
  stat.value = await api.channelStat(row.id)
  statVisible.value = true
}

function edit(row) {
  Object.assign(form, row)
  editVisible.value = true
}

async function save() {
  try {
    await api.updateChannel(form.id, {
      name: form.name, host: form.host, port: form.port,
      timeoutMs: form.timeoutMs, periodMs: form.periodMs
    })
    ElMessage.success('已保存，重启通道后生效')
    editVisible.value = false
    load()
  } catch (e) { ElMessage.error(e.message) }
}

onMounted(load)
</script>
