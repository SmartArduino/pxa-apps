// SPDX-License-Identifier: MIT
#pragma once
#include <string_view>
namespace media {
inline constexpr std::string_view transfer_page=R"HTML(<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>局域网传输</title>
<style>*{box-sizing:border-box}body{margin:0;background:#10191f;color:#eef7f4;font:16px system-ui,sans-serif}main{max-width:640px;margin:auto;padding:32px 20px}h1{font-size:26px}h2{font-size:18px;margin-top:32px}button,label.pick{display:inline-block;background:#8de2c9;color:#122820;border:0;border-radius:12px;padding:12px 18px;font:inherit;font-weight:600;cursor:pointer}input{font:inherit;padding:10px;max-width:100%}progress{width:100%;accent-color:#8de2c9}p{overflow-wrap:anywhere;color:#c2d4ce}a{display:block;color:#ddf7ed;border-bottom:1px solid #334349;text-decoration:none;padding:13px 0;overflow-wrap:anywhere}[hidden]{display:none!important}</style>
<main><h1>局域网传输</h1><form id="pair"><label>设备上的配对码 <input id="pin" inputmode="numeric" pattern="[0-9]{8}" maxlength="8" required></label> <button>连接</button></form>
<section id="library" hidden><label class="pick">选择文件上传<input id="files" hidden type="file" accept="@ACCEPT@" multiple></label><p id="task"></p><progress id="bar" hidden></progress><h2>当前目录</h2><div id="list"></div></section><p role="status" id="message"></p></main>
<script>
const el = id => document.getElementById(id)
const message = el('message')
async function refresh() {
  const res = await fetch('/files', {cache: 'no-store'})
  if (!res.ok) return false
  const rows = document.createDocumentFragment()
  for (const name of (await res.text()).split('\n')) {
    if (!name) continue
    const link = document.createElement('a')
    link.href = '/file/' + name
    link.textContent = link.download = decodeURIComponent(name)
    rows.append(link)
  }
  if (!rows.childNodes.length) rows.append('还没有媒体文件')
  el('list').replaceChildren(rows)
  el('pair').hidden = true
  el('library').hidden = false
  return true
}
async function connect(code) {
  const res = await fetch('/pair', {method: 'POST', headers: {'X-PXA-Pair': code}})
  if (!res.ok) throw Error('配对失败，请核对设备上的配对码')
  if (!await refresh()) throw Error('目录读取失败')
}
el('pair').onsubmit = async event => {
  event.preventDefault()
  try {
    await connect(el('pin').value)
    message.textContent = ''
  } catch (err) {
    message.textContent = err.message
  }
}
function upload(file) {
  const errors = {403: '请重新配对', 409: '已存在同名文件', 415: '播放器不支持此扩展名', 507: '存储空间不足'}
  return new Promise((resolve, reject) => {
    const req = new XMLHttpRequest()
    req.open('PUT', '/file/' + encodeURIComponent(file.name))
    req.upload.onprogress = event => {
      if (event.lengthComputable) el('bar').value = event.loaded / event.total
    }
    req.onload = () => {
      if (req.status === 201) resolve()
      else reject(Error(errors[req.status] || '上传失败（' + req.status + '）'))
    }
    req.onerror = () => reject(Error('连接中断'))
    req.send(file)
  })
}
el('files').onchange = async event => {
  const input = event.target
  const files = Array.from(input.files)
  if (!files.length) return
  input.disabled = true
  el('bar').hidden = false
  let saved = 0
  const errors = []
  try {
    for (const [index, file] of files.entries()) {
      el('task').textContent = (index + 1) + ' / ' + files.length + '　' + file.name
      el('bar').value = 0
      try {
        await upload(file)
        saved++
      } catch (err) {
        errors.push(file.name + '：' + err.message)
      }
    }
    if (!await refresh()) errors.push('目录读取失败')
  } catch (err) {
    errors.push(err.message)
  } finally {
    message.textContent = '已保存 ' + saved + ' 个文件。' + errors.join('　')
    el('task').textContent = ''
    el('bar').hidden = true
    input.value = ''
    input.disabled = false
  }
}
async function start() {
  const code = location.hash.slice(1)
  if (code) {
    history.replaceState(null, '', '/')
    try {
      await connect(code)
    } catch (err) {
      if (!await refresh()) throw err
    }
  } else {
    await refresh()
  }
}
start().catch(err => message.textContent = err.message)
</script></html>)HTML";
}
