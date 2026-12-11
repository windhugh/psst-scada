import { store, clearSession } from '../store'

const base = '/api'

async function request(path, options = {}) {
  const headers = { ...(options.headers || {}) }
  if (store.token)
    headers.Authorization = `Bearer ${store.token}`
  if (options.body && !(options.body instanceof Blob))
    headers['Content-Type'] = 'application/json'

  const resp = await fetch(base + path, { ...options, headers })
  if (resp.status === 401) {
    clearSession()
    if (!location.hash.includes('/login'))
      location.hash = '#/login'
    throw new Error('登录已失效')
  }
  const text = await resp.text()
  let data = null
  try { data = text ? JSON.parse(text) : null } catch { data = text }
  if (!resp.ok) {
    const message = data?.message || `请求失败 (${resp.status})`
    throw new Error(message)
  }
  if (data && typeof data === 'object' && 'code' in data && data.code !== 0) {
    throw new Error(data.message || '业务处理失败')
  }
  return data?.data !== undefined ? data.data : data
}

export const http = {
  get: (path) => request(path),
  post: (path, body) => request(path, { method: 'POST', body: body === undefined ? undefined : JSON.stringify(body) }),
  put: (path, body) => request(path, { method: 'PUT', body: JSON.stringify(body) }),
  del: (path) => request(path, { method: 'DELETE' }),
  rawPost: (path, text) => request(path, { method: 'POST', body: text, headers: { 'Content-Type': 'text/csv' } })
}
