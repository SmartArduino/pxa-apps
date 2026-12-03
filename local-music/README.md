# 本地音乐

从系统文件夹选择器选中 SD 卡根目录或音乐文件夹，首次使用需要授予只读权限。
授权可跨启动恢复。浏览时只保留当前页和一项预读，打开曲目即可播放。

| 扩展名 | 支持的编码 |
| --- | --- |
| .mp3 | MPEG Layer III，单声道或双声道 |
| .wav | RIFF/WAVE PCM，16 位，单声道或双声道 |
| .aac | ADTS 封装的 AAC-LC，单声道或双声道，需要 Host 的 Audio 0.17 AAC 解码能力 |

采样率范围为 8–48 kHz。使用系统音量，支持暂停、继续和前后跳转 15 秒。
PCM WAV 按采样定位。MP3 和 ADTS 从附近的完整帧继续，可变码率曲目的时长或跳转为估算值。

播放按需从 SD 卡读取并使用有界的 Host 音频队列。MP3 由工作区已有的
minimp3 解码，其 CC0 许可在 `../common/media/vendor/LICENSE`。
AAC 压缩帧交给 Host 音频工作线程解码。

在播放控件中可切换关闭循环、单曲循环和当前目录循环。

## 局域网传输

设备连上手机热点，或两者连接到允许设备互访的同一 Wi-Fi。点目录页的上传图标，选择接收目录并允许局域网监听。用手机扫码，或在浏览器打开设备显示的地址并输入配对码。

网页可多选上传 MP3、WAV 或 AAC 文件，也可浏览和下载所选目录中的媒体。上传成功后返回播放器即可看到新文件。同名文件会保留，未完成的上传会在连接关闭时取消。离开传输页会关闭监听，空闲会话在 15 分钟后过期。

## 构建

按板型分别构建，安装包仅包含对应架构的 AOT 程序。测试曲目放在 SD 卡，随包资源位于 `assets/`。

```sh
tools/app.sh build local-music --source-root local/pxa-apps --board doit-gamekit-2
tools/app.sh build local-music --source-root local/pxa-apps --board espp4-a
```

两个安装包分别输出到 `local/app-output/doit-gamekit-2/` 和 `local/app-output/espp4-a/`。
