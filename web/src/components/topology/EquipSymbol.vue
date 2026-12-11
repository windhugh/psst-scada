<template>
  <g :transform="`translate(${x},${y})`" class="equip-symbol" style="cursor:pointer">
    <rect v-if="selected" x="-6" y="-6" :width="w + 12" :height="h + 12" rx="6"
          fill="none" stroke="#ffd666" stroke-dasharray="4 3" stroke-width="1.5" />

    <!-- 母线 -->
    <template v-if="symbol === 'busbar'">
      <rect x="0" y="0" :width="w" :height="h" rx="3" :fill="liveColor" :stroke="liveColor" />
      <text x="2" y="-6" fill="#8fa8c2" font-size="11">{{ label }}</text>
    </template>

    <!-- 断路器 -->
    <template v-else-if="symbol === 'breaker'">
      <rect x="8" y="4" :width="Math.max(10, w - 16)" :height="h - 8" rx="3"
            :fill="closed ? '#e5534b' : 'transparent'"
            :stroke="closed ? '#ff9a90' : '#2ea043'" stroke-width="2" />
      <line v-if="!closed" x1="10" y1="8" :x2="w - 10" :y2="h - 8" stroke="#2ea043" stroke-width="2" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 隔离开关 -->
    <template v-else-if="symbol === 'disconnector'">
      <circle cx="7" :cy="h / 2" r="4" :stroke="switchColor" fill="none" stroke-width="2" />
      <circle :cx="w - 7" :cy="h / 2" r="4" :stroke="switchColor" fill="none" stroke-width="2" />
      <line v-if="closed" x1="11" :y1="h / 2" :x2="w - 11" :y2="h / 2" :stroke="switchColor" stroke-width="2" />
      <line v-else x1="11" :y1="h / 2" :x2="w - 12" :y2="h / 2 - 9" stroke="#2ea043" stroke-width="2" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 接地开关 -->
    <template v-else-if="symbol === 'earthSwitch'">
      <line :x1="w / 2" y1="2" :x2="w / 2" :y2="h - 14" :stroke="liveColor" stroke-width="2" />
      <line :x1="w / 2 - 9" :y1="h - 10" :x2="w / 2 + 9" :y2="h - 10" :stroke="liveColor" stroke-width="2" />
      <line :x1="w / 2 - 6" :y1="h - 5" :x2="w / 2 + 6" :y2="h - 5" :stroke="liveColor" stroke-width="2" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 两卷变 -->
    <template v-else-if="symbol === 'transformer2w'">
      <circle :cx="w / 2" :cy="h * 0.3" :r="Math.min(w, h) * 0.22"
              fill="none" :stroke="liveColor" stroke-width="2" />
      <circle :cx="w / 2" :cy="h * 0.7" :r="Math.min(w, h) * 0.22"
              fill="none" :stroke="liveColor" stroke-width="2" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 三卷变 -->
    <template v-else-if="symbol === 'transformer3w'">
      <circle :cx="w * 0.32" :cy="h * 0.32" :r="Math.min(w, h) * 0.2"
              fill="none" :stroke="liveColor" stroke-width="2" />
      <circle :cx="w * 0.68" :cy="h * 0.32" :r="Math.min(w, h) * 0.2"
              fill="none" :stroke="liveColor" stroke-width="2" />
      <circle :cx="w * 0.5" :cy="h * 0.68" :r="Math.min(w, h) * 0.2"
              fill="none" :stroke="liveColor" stroke-width="2" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 线路 -->
    <template v-else-if="symbol === 'line'">
      <line :x1="w / 2" y1="0" :x2="w / 2" :y2="h - 10" :stroke="liveColor" stroke-width="2" />
      <path :d="`M ${w / 2 - 5} ${h - 12} L ${w / 2 + 5} ${h - 12} L ${w / 2} ${h - 3} Z`"
            :fill="liveColor" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 负荷 / PT -->
    <template v-else-if="symbol === 'load'">
      <rect :x="6" y="4" :width="w - 12" :height="h - 8" rx="3"
            fill="#132b45" :stroke="liveColor" stroke-width="2" />
      <path :d="`M ${w / 2 - 6} ${h / 2 + 5} L ${w / 2} ${h / 2 - 6} L ${w / 2 + 6} ${h / 2 + 5} Z`"
            :fill="liveColor" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <!-- 二次装置 -->
    <template v-else>
      <rect x="0" y="0" :width="w" :height="h" rx="5"
            :fill="overLimit ? '#3a1717' : '#122b45'"
            :stroke="overLimit ? '#e5534b' : (invalid ? '#d29922' : '#3f6fa8')"
            :stroke-dasharray="invalid ? '4 3' : ''" stroke-width="1.6" />
      <text :x="w / 2" :y="h / 2 + 5" text-anchor="middle" fill="#dbe9f8" font-size="14">
        {{ deviceChar }}
      </text>
      <circle :cx="w - 8" cy="8" r="3.5" :fill="invalid ? '#d29922' : '#2ea043'" />
      <text :x="w / 2" :y="h + 13" text-anchor="middle" fill="#9fb6cd" font-size="10">{{ shortLabel }}</text>
    </template>

    <g v-if="invalid" :transform="`translate(${w - 2}, -2)`">
      <circle r="7" fill="#d29922" />
      <text x="0" y="3.5" text-anchor="middle" fill="#1b1b1b" font-size="9" font-weight="700">IV</text>
    </g>
    <circle v-if="overLimit" :cx="w - 8" cy="8" r="4.5" fill="#e5534b">
      <animate attributeName="opacity" values="1;0.25;1" dur="1s" repeatCount="indefinite" />
    </circle>
  </g>
</template>

<script setup>
import { computed } from 'vue'

const props = defineProps({
  symbol: { type: String, default: 'custom' },
  kind: { type: String, default: '' },
  x: { type: Number, default: 0 },
  y: { type: Number, default: 0 },
  w: { type: Number, default: 40 },
  h: { type: Number, default: 32 },
  label: { type: String, default: '' },
  closed: { type: Boolean, default: true },
  energized: { type: Boolean, default: false },
  invalid: { type: Boolean, default: false },
  overLimit: { type: Boolean, default: false },
  selected: { type: Boolean, default: false },
  isDevice: { type: Boolean, default: false }
})

const liveColor = computed(() => (props.energized ? '#ff7b72' : '#5b6b7d'))
const switchColor = computed(() => (props.energized ? '#ff7b72' : '#7d93ad'))
const shortLabel = computed(() => {
  const text = props.label || ''
  return text.length > 10 ? text.slice(0, 10) + '…' : text
})
const deviceChar = computed(() => ({
  protection: '保', measure: '测', plate: '压', recorder: '录',
  meter: '表', automation: '自', custom: '装'
}[props.kind] || '装'))
</script>

<style scoped>
.equip-symbol:hover {
  filter: drop-shadow(0 0 4px rgba(255, 214, 102, 0.8));
}
</style>
