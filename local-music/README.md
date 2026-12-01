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

```sh
tools/app.sh build local-music --source-root local/pxa-apps --target esp32p4,esp32s31
```
