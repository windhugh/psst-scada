import { http } from './http'

export const api = {
  login: (username, password) => http.post('/auth/login', { username, password }),
  logout: () => http.post('/auth/logout'),
  me: () => http.get('/auth/me'),
  status: () => http.get('/system/status'),

  channels: () => http.get('/channels'),
  channelStat: (id) => http.get(`/channels/${id}/stat`),
  startChannel: (id) => http.post(`/channels/${id}/start`),
  stopChannel: (id) => http.post(`/channels/${id}/stop`),
  updateChannel: (id, body) => http.put(`/channels/${id}`, body),

  points: (params = '') => http.get(`/points${params}`),
  importPoints: (csv) => http.rawPost('/points/import', csv),
  exportPointsUrl: '/api/points/export',
  snapshot: () => http.get('/realtime/snapshot'),

  ykPreset: (pointNo) => http.post('/control/yk/preset', { pointNo }),
  ykExecute: (pointNo, value, presetId) => http.post('/control/yk/execute', { pointNo, value, presetId }),
  yt: (pointNo, value) => http.post('/control/yt', { pointNo, value }),

  alarms: (params = '') => http.get(`/alarms${params}`),
  ackAlarm: (id) => http.post(`/alarms/${id}/ack`),
  soe: (params = '') => http.get(`/soe${params}`),
  history: (params = '') => http.get(`/history${params}`),
  historyExportUrl: '/api/history/export',
  messages: (params = '') => http.get(`/messages${params}`),
  audit: (limit = 50) => http.get(`/audit?limit=${limit}`),

  simStatus: () => http.get('/sim/status'),
  simModbusStart: () => http.post('/sim/modbus/start'),
  simModbusStop: () => http.post('/sim/modbus/stop'),
  simPoint: (address, value) => http.post('/sim/point', { address, value }),
  simFault: (fault) => http.post('/sim/fault', { fault }),
  simIed: (options) => http.post('/sim/ied', options),
  simIedPoint: (pointNo, value) => http.post('/sim/ied/point', { pointNo, value }),

  report: (body) => http.post('/reports/generate', body),

  topologySummary: () => http.get('/topology/summary'),
  topologyStations: () => http.get('/topology/stations'),
  topologyStation: (id) => http.get(`/topology/stations/${id}`),
  topologyState: (id) => http.get(`/topology/stations/${id}/state`),
  topologyAllState: () => http.get('/topology/state'),
  topologyDevices: (params = '') => http.get(`/topology/devices${params}`),
  topologyDevice: (id) => http.get(`/topology/devices/${id}`),
  createTopologyDevice: (body) => http.post('/topology/devices', body),
  updateTopologyDevice: (id, body) => http.put(`/topology/devices/${id}`, body),
  deleteTopologyDevice: (id) => http.del(`/topology/devices/${id}`),
  topologyBindings: () => http.get('/topology/bindings'),
  saveTopologyBindings: (bindings) => http.put('/topology/bindings', bindings),
  reloadTopology: () => http.post('/topology/reload')
}
