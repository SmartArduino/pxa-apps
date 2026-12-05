# LocalSend for PXA

在同一 Wi-Fi 下与 Android、iOS、桌面 LocalSend 及其他 PXA 设备互传文件。应用使用 LocalSend v2.2 的发现、注册和上传接口。[协议规范](https://github.com/localsend/protocol)

## 使用

1. 打开应用并允许局域网访问。应用默认全屏，前台保持亮屏。底部下载图标进入接收页，上传图标进入发送页。接收页显示本机名称和 IPv4 地址。板型专用包默认使用板型名，通用包默认使用 PXA 返回的运行目标。点铅笔可修改设备名称，这里也能查看型号。保存后会用新名称公告，重启后仍然有效。
2. 点首页右上的**文件夹图标**，在系统选择器中打开 SD 卡或目标目录并确认。授予的目录同时用于接收和选取发送文件，下次启动会尝试恢复。
3. **接收**时，在手机或电脑上选择接收页显示的设备名称。PXA 会列出发送方、文件名和总大小，点 **接收** 后开始写入。
4. **发送**时，点底部上传图标。点文件栏，在可上下滑动的列表中选择文件，再点「附近设备」中的接收方，在对端确认。文件列表分批读取并显示文件大小。
5. 设备未出现时，点「附近设备」旁的刷新图标重新发现，或在发送页点 **+**，输入对方的 IPv4 地址。默认端口为 53317，也可填写 `IP:端口`。

接收端使用 HTTPS。应用首次运行时生成设备专属的密钥和证书，保存在应用私有存储内。向 HTTPS 对端传输前会比对发现时记录的证书指纹。通过注册发现的 HTTP 对端会在设备名后标记 HTTP。

文件分块读写。接收端检查声明大小及发送方提供的 SHA-256，通过后才将文件发布到所选目录。同名文件会被保留，取消或中断的临时写入随文件句柄关闭而清理。

## 兼容范围

- 发现使用 UDP 53317，向标准组播地址 `224.0.0.167` 及本地广播地址发送公告。支持 UDP 应答和 HTTPS 注册，按设备指纹更新名称和地址。
- 实现 `/api/localsend/v2/` 下的 `info`、`register`、`prepare-upload`、`upload`、`cancel`。上传支持 Content-Length 和 chunked 编码。
- 每次可从 PXA 发送一个普通文件，接收一次最多 32 个同目录文件，元数据上限为 16 KiB。文件夹层级、PIN 和浏览器下载链接当前未实现。
- 运行需要支持 Net 0.7 和 FS 0.6 的 PXA Host，以及可授权写入的卷。组播被路由器过滤时可使用 IP 直连，两台设备仍需能互访。

## 构建

在 PXA 固件工作区根目录执行以下命令。应用复用同一应用仓库中的 cJSON，首次构建会下载并校验固定版本的 Mbed TLS。

```sh
tools/app.sh build localsend --source-root local/pxa-apps --target all
```

制作特定板型的安装包时，可在构建命令前设置 `LOCALSEND_BOARD_MODEL="DOIT GameKit 2"` 等准确板型名。该名称随安装包写入，仅用于对应板型。通用发布应省略此变量。两种包均通过协议的 `deviceModel` 字段提供型号信息，修改设备别名以后仍会保留该字段。

默认输出为 `local/app-output/pai-touch/pxa-localsend.pxa`。可通过 PXADB GUI 的应用安装功能选择该文件。命令行示例如下，串口按设备实际情况替换。

```sh
pxadb package install local/app-output/pai-touch/pxa-localsend.pxa --port /dev/ttyACM0
pxadb package run pxa-localsend --port /dev/ttyACM0
```

`tests/receiver.py` 可对已选择测试目录的模拟器运行 HTTPS 接收回归，覆盖用户确认、并发上传、令牌、取消及完整性校验。第三方版权和许可随包保存在 `assets/`。
