<template>
  <div class="login-wrap">
    <div class="login-card">
      <div class="login-brand">
        <div class="mark">PSST</div>
        <h1>电力SCADA演示及二次规约测试系统</h1>
        <p>Modbus TCP / IEC 60870-5-104 / DL/T 860 (MMS)</p>
      </div>
      <el-form :model="form" @keyup.enter="submit">
        <el-form-item>
          <el-input v-model="form.username" size="large" placeholder="用户名" :prefix-icon="User" />
        </el-form-item>
        <el-form-item>
          <el-input v-model="form.password" size="large" type="password" show-password placeholder="密码" :prefix-icon="Lock" />
        </el-form-item>
        <el-button type="primary" size="large" :loading="loading" style="width:100%" @click="submit">登 录</el-button>
      </el-form>
      <div class="hint">
        演示账号：admin/admin123 · operator/op123 · viewer/view123
      </div>
      <div class="warning">本系统仅用于研发调试、协议学习与演示验证，禁止用于电力生产调度</div>
    </div>
  </div>
</template>

<script setup>
import { reactive, ref } from 'vue'
import { useRouter } from 'vue-router'
import { ElMessage } from 'element-plus'
import { User, Lock } from '@element-plus/icons-vue'
import { api } from '../api/modules'
import { setSession } from '../store'

const router = useRouter()
const form = reactive({ username: 'admin', password: 'admin123' })
const loading = ref(false)

async function submit() {
  if (!form.username || !form.password)
    return ElMessage.warning('请输入用户名和密码')
  loading.value = true
  try {
    const data = await api.login(form.username, form.password)
    setSession(data.token, data.user)
    router.push('/')
  } catch (e) {
    ElMessage.error(e.message)
  } finally {
    loading.value = false
  }
}
</script>

<style scoped>
.login-wrap {
  height: 100vh; display: flex; align-items: center; justify-content: center;
  background: radial-gradient(1200px 600px at 20% 10%, #12365c 0%, #0b1a2b 55%, #071220 100%);
}
.login-card {
  width: 420px; padding: 34px 32px; border-radius: 12px;
  background: rgba(18, 38, 61, 0.92); border: 1px solid #1f4a75;
  box-shadow: 0 18px 50px rgba(0, 0, 0, 0.45);
}
.login-brand { text-align: center; margin-bottom: 24px; }
.mark {
  width: 64px; height: 64px; margin: 0 auto 12px; border-radius: 12px;
  background: linear-gradient(135deg, #1f6feb, #0d396b);
  display: flex; align-items: center; justify-content: center;
  font-size: 18px; font-weight: 700; letter-spacing: 2px; color: #fff;
}
.login-brand h1 { font-size: 17px; margin: 0 0 8px; color: #eaf2fb; }
.login-brand p { font-size: 12px; color: #7d93ad; margin: 0; }
.hint { margin-top: 16px; font-size: 12px; color: #7d93ad; text-align: center; line-height: 1.6; }
.warning { margin-top: 12px; font-size: 11px; color: #d29922; text-align: center; }
</style>
