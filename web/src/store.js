import { reactive } from 'vue'

export const store = reactive({
  token: localStorage.getItem('psst_token') || '',
  user: JSON.parse(localStorage.getItem('psst_user') || 'null'),
  channelOnline: {},
  lastAlarm: null,
  messages: []
})

export function setSession(token, user) {
  store.token = token
  store.user = user
  localStorage.setItem('psst_token', token)
  localStorage.setItem('psst_user', JSON.stringify(user))
}

export function clearSession() {
  store.token = ''
  store.user = null
  localStorage.removeItem('psst_token')
  localStorage.removeItem('psst_user')
}

export function hasRole(role) {
  const rank = { viewer: 1, operator: 2, admin: 3 }
  return (rank[store.user?.role] || 0) >= (rank[role] || 99)
}
