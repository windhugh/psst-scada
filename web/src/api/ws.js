import { store } from '../store'

let socket = null
let retryTimer = null
const handlers = new Set()

function wsUrl() {
  const host = location.hostname || '127.0.0.1'
  return `ws://${host}:18081/ws`
}

export function connectWs() {
  if (socket && (socket.readyState === WebSocket.OPEN || socket.readyState === WebSocket.CONNECTING))
    return
  socket = new WebSocket(wsUrl())

  socket.onopen = () => {
    if (retryTimer) { clearTimeout(retryTimer); retryTimer = null }
    socket.send(JSON.stringify({ type: 'subscribe' }))
  }

  socket.onmessage = (event) => {
    try {
      const msg = JSON.parse(event.data)
      if (msg.type === 'channel') {
        store.channelOnline[msg.data.id] = msg.data.online
      } else if (msg.type === 'alarm') {
        store.lastAlarm = msg.data
      } else if (msg.type === 'message') {
        store.messages.unshift(msg.data)
        if (store.messages.length > 500)
          store.messages.length = 500
      }
      handlers.forEach((fn) => fn(msg))
    } catch { /* 忽略非法消息 */ }
  }

  socket.onclose = () => {
    retryTimer = setTimeout(connectWs, 3000)
  }
  socket.onerror = () => { socket?.close() }
}

export function onWsMessage(fn) {
  handlers.add(fn)
  return () => handlers.delete(fn)
}
