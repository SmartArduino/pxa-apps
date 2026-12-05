// SPDX-License-Identifier: MIT
#pragma once
#include <string_view>
namespace files {
inline constexpr std::string_view manager_page = R"PT(<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>PT管理器 · 局域网</title>
<style>
*{box-sizing:border-box}body{margin:0;color:#252525;background:#fafafa;font:16px system-ui,sans-serif}
header{background:#303030;color:white;padding:16px max(16px,calc((100% - 760px)/2));font-size:20px}
main{max-width:800px;margin:auto;padding:18px}nav,.tools,li{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
nav{border-bottom:1px solid #ddd;padding-bottom:10px}#path,.name{overflow-wrap:anywhere}.name{flex:1;text-align:left;min-width:80px}
button,.button,input{font:inherit;border:1px solid #bbb;background:white;color:#285e96;border-radius:4px;padding:7px 10px}
button,.button{cursor:pointer}.tools{margin:12px 0}ul{padding:0;list-style:none}li{border-bottom:1px solid #ddd;padding:8px 0}
small{color:#666}#message{min-height:1.5em;color:#355d80}progress{width:100%}[hidden]{display:none!important}
</style><header>PT管理器</header><main>
<form id="pair"><label>设备配对码 <input id="pin" inputmode="numeric" pattern="[0-9]{8}" required maxlength="8"></label> <button>连接</button></form>
<section id="desk" hidden><nav><button id="up" aria-label="上一级">↑</button><strong id="path">/</strong></nav>
<div class="tools"><label class="button">上传文件<input id="files" type="file" multiple hidden></label><button id="newFolder" hidden>新建文件夹</button><button id="reload">刷新</button></div>
<button id="cancel" type="button" aria-label="取消上传" title="取消上传" hidden>■ 取消上传</button><progress id="bar" hidden></progress><ul id="list"></ul></section><p id="message" role="status"></p></main>
<script>
'use strict'
const el = id => document.getElementById(id)
let dir = [], manage = false, revision = 0
const encode = parts => parts.map(encodeURIComponent).join('/')
const api = (verb, parts) => '/' + verb + '/' + encode(parts)
function report(text) { el('message').textContent = text }
async function request(url, options) {
  const r = await fetch(url, options)
  if (!r.ok) throw Error(({403:'请重新配对或检查目录权限',404:'文件或目录已不存在',409:'名称冲突或文件夹非空',507:'存储空间不足'})[r.status] || '操作失败（' + r.status + '）')
  return r
}
function act(fn) { return (...args) => Promise.resolve(fn(...args)).catch(e => report(e.message)) }
function button(text, fn) {
  const b = document.createElement('button')
  b.textContent = text
  b.onclick = act(fn)
  return b
}
function leaf(text) { return text && !/[\/\\]/.test(text) && text !== '.' && text !== '..' }
async function refresh(parts = dir) {
  const id = ++revision
  const raw = await (await request(api('list',parts))).text()
  if (id !== revision) return
  dir = parts
  el('path').textContent = '/' + parts.join('/')
  el('up').disabled = !parts.length
  const fragment = document.createDocumentFragment()
  for (const line of raw.split('\n')) {
    if (!line) continue
    const [type,size,encoded] = line.split('\t')
    const name = decodeURIComponent(encoded), path = parts.concat(name)
    const row = document.createElement('li')
    let link
    if (type === 'D') link = button('▸ ' + name, () => refresh(path))
    else {
      link = document.createElement('a')
      link.href = api('file',path)
      link.download = link.textContent = name
    }
    link.className = 'name'
    row.append(link)
    if (type !== 'D') {
      const bytes = document.createElement('small')
      bytes.textContent = Number(size).toLocaleString() + ' B'
      row.append(bytes)
    }
    if (manage) {
      row.append(button('重命名', async () => {
        const dest = prompt('新名称',name)
        if (!dest || dest === name) return
        if (!leaf(dest)) throw Error('请输入单个文件名')
        await request(api('move',path) + '?' + encode(parts.concat(dest)),{method:'POST'})
        await refresh()
      }),button('移动', async () => {
        const dest = prompt('目标目录（相对于共享根目录）','/')
        if (dest === null) return
        const parents = dest.split('/').filter(Boolean)
        if (!parents.every(leaf)) throw Error('目录无效')
        await request(api('move',path) + '?' + encode(parents.concat(name)),{method:'POST'})
        await refresh()
      }),button('删除', async () => {
        if (!confirm('删除' + (type === 'D' ? '空文件夹' : '文件') + '「' + name + '」？')) return
        await request(api('file',path),{method:'DELETE'})
        await refresh()
      }))
    }
    fragment.append(row)
  }
  if (!fragment.childNodes.length) fragment.append('空目录')
  el('list').replaceChildren(fragment)
  report('')
}
async function enter() {
  manage = (await (await request('/mode')).text()) === 'manage'
  await refresh([])
  el('newFolder').hidden = !manage
  el('pair').hidden = true
  el('desk').hidden = false
}
async function connect(pin) {
  await request('/pair',{method:'POST',headers:{'X-PXA-Pair':pin}})
  await enter()
}
el('pair').onsubmit = act(async e => { e.preventDefault(); await connect(el('pin').value) })
el('up').onclick = act(() => refresh(dir.slice(0,-1)))
el('reload').onclick = act(() => refresh())
el('newFolder').onclick = act(async () => {
  const name = prompt('文件夹名称')
  if (!name) return
  if (!leaf(name)) throw Error('请输入单个文件夹名')
  await request(api('mkdir',dir.concat(name)),{method:'POST'})
  await refresh()
})
el('files').onchange = act(async e => {
  const input = e.target, folder = dir.slice()
  input.disabled = true
  const bar = el('bar')
  const cancel = el('cancel')
  let active = null, cancelled = false, completed = 0
  cancel.onclick = () => { cancelled = true; active?.abort() }
  cancel.hidden = false
  bar.hidden = false
  try {
    for (const file of input.files) {
      if (cancelled) break
      report('正在上传 ' + file.name)
      bar.value = 0
      await new Promise((ok,fail) => {
        const xhr = new XMLHttpRequest()
        active = xhr
        xhr.onabort = () => fail(new Error('已取消上传'))
        xhr.open('PUT',api('file',folder.concat(file.name)))
        xhr.upload.onprogress = e => { if(e.lengthComputable) bar.value = e.loaded / e.total }
        xhr.onload = () => xhr.status === 201 ? ok() : fail(Error(file.name + '：' + (xhr.status === 409 ? '已存在同名文件' : '上传失败 ' + xhr.status)))
        xhr.onerror = () => fail(Error('连接中断'))
        xhr.send(file)
      })
      active = null
      completed++
    }
  } catch (err) {
    if (!cancelled) throw err
  } finally {
    cancel.hidden = bar.hidden = true
    cancel.onclick = null
    active = null
    input.value = ''
    input.disabled = false
  }
  await refresh()
  report(cancelled ? '已停止上传，已确认完成 ' + completed + ' 个文件' : '上传完成')
})
const code = location.hash.slice(1)
history.replaceState(null,'','/')
if (code) connect(code).catch(e => enter().catch(() => report(e.message)))
else enter().catch(() => {})
</script></html>)PT";
} // namespace files
