import { createRouter, createWebHashHistory } from 'vue-router'
import { store } from '../store'

const routes = [
  { path: '/login', component: () => import('../views/Login.vue'), meta: { public: true } },
  {
    path: '/',
    component: () => import('../layout/MainLayout.vue'),
    children: [
      { path: '', name: 'dashboard', component: () => import('../views/Dashboard.vue'), meta: { title: '总览' } },
      { path: 'channels', name: 'channels', component: () => import('../views/Channels.vue'), meta: { title: '通道配置' } },
      { path: 'points', name: 'points', component: () => import('../views/Points.vue'), meta: { title: '点表管理' } },
      { path: 'diagram', name: 'diagram', component: () => import('../views/Diagram.vue'), meta: { title: '主接线组态' } },
      { path: 'topology', name: 'topology', component: () => import('../views/Topology.vue'), meta: { title: '电网拓扑' } },
      { path: 'control', name: 'control', component: () => import('../views/Control.vue'), meta: { title: '六遥操作' } },
      { path: 'curves', name: 'curves', component: () => import('../views/Curves.vue'), meta: { title: '实时曲线' } },
      { path: 'alarms', name: 'alarms', component: () => import('../views/Alarms.vue'), meta: { title: '告警与SOE' } },
      { path: 'messages', name: 'messages', component: () => import('../views/Messages.vue'), meta: { title: '报文监视器' } },
      { path: 'simulation', name: 'simulation', component: () => import('../views/Simulation.vue'), meta: { title: '仿真控制' } },
      { path: 'reports', name: 'reports', component: () => import('../views/Reports.vue'), meta: { title: '测试报告' } }
    ]
  }
]

const router = createRouter({
  history: createWebHashHistory(),
  routes
})

router.beforeEach((to) => {
  if (to.meta.public)
    return true
  if (!store.token)
    return { path: '/login' }
  return true
})

export default router
