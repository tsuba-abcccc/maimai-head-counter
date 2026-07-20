# M5 联网人数计数器

这是一个运行在 M5 系列 ESP32 设备上的联网人数计数器，适用于机厅、活动现场、小型场馆以及其他需要快速记录两组人数的场景。

设备把人数分为“左机”和“右机”两组，通过机身按键完成增加、减少、切换和清空操作。屏幕实时显示两组人数与合计结果，并通过 HTTP API 与网页或其他客户端双向同步。

仓库同时包含 Arduino 终端程序和 Python 服务端。服务端使用 Flask 提供 API，使用 SQLite 持久化数据，可通过 Docker Compose 或普通 Linux 服务部署。

## 在线演示

当前终端代码预设的演示接口为：

```text
http://abcccc.top:8080/api/counter
```

该地址仅用于演示项目效果，不属于公共托管服务，不保证长期开放、数据保留或访问稳定性。实际使用时应自行部署本仓库中的 Python 服务端，并在 `counter.ino` 和网页中替换为自己的地址。

## 功能

- 分别显示左机、右机和合计人数
- 使用实体按键完成日常计数
- 每台人数限制为 `0–20`
- 本地操作后立即刷新屏幕并上传服务器
- 上传失败时恢复修改前的数据，避免终端和服务器显示不一致
- 定时读取服务器，实现设备与网页双向同步
- 使用 `X-Device-ID` 上报设备心跳
- 自动显示联网、同步、错误和长按倒计时状态
- 支持主 Wi-Fi、备用 Wi-Fi和可直连互联网的开放网络
- 验证当前网络能否访问计数器服务
- 显示电量并根据电量改变颜色
- 针对小尺寸竖屏设计的大字号界面
- Python 服务端内置 SQLite 数据持久化
- API 支持跨域访问，可供独立网页调用
- 提供 Docker、原生 Python 和 Caddy 反向代理配置

## 使用场景

- 两台游戏机的排队人数统计
- 两个入口的人流计数
- 两个区域的在场人数统计
- 活动签到人数记录
- 两组库存或票数的快速计数
- 与网页看板联动的便携数据终端

## 界面

屏幕由以下区域组成：

1. 顶部标题栏显示项目名称和当前电量。
2. 左机卡片显示左机人数。
3. 右机卡片显示右机人数。
4. 合计卡片显示两台机器的人数总和。
5. 底部操作区显示按键提示。
6. 状态栏显示联网、读取、上传和错误信息。

当前选中的机台使用高亮背景、边框和圆点标识。

## 按键操作

| 按键操作 | 功能 |
| --- | --- |
| 蓝键单击 | 当前所选机台人数 `+1` |
| 蓝键长按 3 秒 | 清空当前所选机台人数 |
| 右键单击 | 在左机与右机之间切换 |
| 右键双击 | 当前所选机台人数 `-1` |
| 右键长按 3 秒 | 同时清空左机和右机人数 |

长按超过约 `0.3` 秒后，状态栏开始显示清空倒计时。在倒计时结束前松开按键会取消本次清空。

## 数据范围

- 左机人数：`0–20`
- 右机人数：`0–20`
- 合计人数：`0–40`

终端与服务端都执行人数范围校验。人数达到上限后继续增加不会生效，人数为零时继续减少也不会生效。

## 系统结构

```text
┌──────────────┐        GET / POST         ┌──────────────────┐
│ M5 ESP32 终端 │ ────────────────────────> │ Python Counter API│
└──────────────┘                            │ Flask + SQLite    │
                                            └─────────┬────────┘
                                                      │
┌──────────────┐        GET / POST                    │
│ 网页或其他客户端 │ ────────────────────────────────────┘
└──────────────┘
```

所有客户端读取和写入同一个计数器。终端每 10 秒读取一次服务端数据，因此网页端的修改会自动同步到终端。

## 终端联网策略

设备启动后扫描附近的无线网络，并按照以下顺序连接：

1. 连接主 Wi-Fi `DEER`。
2. 主 Wi-Fi 不可用时连接备用 Wi-Fi `Testabc`。
3. 两个已知网络都不可用时，按信号强度从高到低尝试普通开放网络。
4. Wi-Fi 连接成功后测试计数器服务器端口。
5. 只有能够访问服务器的网络才会被采用。

Wi-Fi 断开后，设备会定期重新扫描并恢复连接。开放网络使用扫描结果中的原始 SSID、信道和 BSSID，因此支持中文 SSID。

需要网页认证的商场、酒店和公共 Wi-Fi 无法直接访问 API，不会被终端视为可用网络。

## 数据同步流程

### 启动

1. 初始化屏幕、电源和按键。
2. 扫描并连接可用 Wi-Fi。
3. 从服务端下载左右机人数。
4. 使用服务端数据刷新终端界面。

### 终端修改人数

1. 按键操作改变本地人数。
2. 屏幕立即显示新数据。
3. 终端向服务端发送 POST 请求。
4. 服务端写入 SQLite 数据库并返回最新状态。
5. 上传成功后终端显示“同步成功”。
6. 上传失败时终端恢复修改前的数据，并在后台重新尝试同步。

### 后台同步与心跳

设备每 `10` 秒发送一次 GET 请求。请求用于获取网页端的最新修改，同时通过 `X-Device-ID` 更新设备最后在线时间。默认情况下，服务端在 30 秒内收到过设备请求就会返回 `deviceOnline: true`。

## API

### `GET /api/counter`

读取当前人数，并在请求带有 `X-Device-ID` 时更新设备心跳。

请求示例：

```http
GET /api/counter HTTP/1.1
Host: counter.example.com
X-Device-ID: m5-counter-01
```

响应示例：

```json
{
  "left": 3,
  "right": 5,
  "updatedAt": "2026-07-20T10:20:30+00:00",
  "deviceOnline": true,
  "lastDeviceSeen": "2026-07-20T10:20:32+00:00",
  "deviceId": "m5-counter-01"
}
```

Arduino 终端只读取 `left` 和 `right`，其余字段供网页状态展示使用。

### `POST /api/counter`

更新左右机人数。两个字段必须同时提供，并且必须是 `0–20` 之间的整数。

请求示例：

```http
POST /api/counter HTTP/1.1
Host: counter.example.com
Content-Type: application/json
X-Device-ID: m5-counter-01

{
  "left": 3,
  "right": 5
}
```

更新成功后返回与 GET 相同的完整 JSON。参数缺失、类型错误或超出范围时返回 HTTP `400`。

### `GET /healthz`

用于容器和反向代理执行健康检查。服务正常且数据库可访问时返回：

```json
{
  "status": "ok"
}
```

### `GET /`

返回服务名称、运行状态和主要接口路径。

## 硬件要求

- 支持 M5Unified 的 M5 系列 ESP32 设备
- USB 数据线
- 2.4 GHz Wi-Fi 网络
- 一台用于部署 API 的电脑、NAS 或云服务器

当前界面按照小尺寸竖屏设计。其他 M5 设备可能具有不同的屏幕尺寸、旋转方向或按键映射。

## Arduino 依赖

- Arduino IDE 2.x 或 Arduino CLI
- ESP32 Arduino Core
- [M5Unified](https://github.com/m5stack/M5Unified)
- [M5GFX](https://github.com/m5stack/M5GFX)
- `WiFi.h`
- `HTTPClient.h`

`WiFi` 和 `HTTPClient` 随 ESP32 Arduino Core 提供。

## Arduino 终端安装

### 1. 安装开发板支持

在 Arduino IDE 的开发板管理器中安装 ESP32 开发板支持。

### 2. 安装库

在库管理器中安装：

- `M5Unified`
- `M5GFX`

### 3. 修改网络和服务端配置

打开 `counter.ino`，修改文件开头的配置：

```cpp
const char* WIFI_DEER_SSID = "YOUR_PRIMARY_WIFI";
const char* WIFI_DEER_PASSWORD = "YOUR_PRIMARY_PASSWORD";

const char* WIFI_TESTABC_SSID = "YOUR_BACKUP_WIFI";
const char* WIFI_TESTABC_PASSWORD = "YOUR_BACKUP_PASSWORD";

const char* COUNTER_API =
    "http://YOUR_SERVER_IP:8080/api/counter";

const char* API_HOST = "YOUR_SERVER_IP";
static const uint16_t API_PORT = 8080;

const char* DEVICE_ID = "m5-counter-01";
```

`COUNTER_API`、`API_HOST` 和 `API_PORT` 必须指向同一个服务端。多个终端使用不同的 `DEVICE_ID` 即可分别显示在线状态；计数数据仍由所有终端共享。

### 4. 编译与上传

选择实际使用的 M5 开发板和串口，打开 `counter.ino`，依次执行“验证”和“上传”。

### 5. 串口日志

串口监视器波特率：

```text
115200
```

日志包含 Wi-Fi 扫描结果、IP 地址、信号强度、HTTP 状态码和服务端响应。

## 服务端环境变量

| 变量 | 默认值 | 说明 |
| --- | --- | --- |
| `COUNTER_DB_PATH` | `server/data/counter.db` | SQLite 数据库路径 |
| `MAX_PER_MACHINE` | `20` | 单台人数上限，应与终端配置一致 |
| `ONLINE_TIMEOUT_SECONDS` | `30` | 判定设备离线的超时时间 |
| `CORS_ORIGIN` | `*` | 允许访问 API 的网页来源 |
| `HOST` | `0.0.0.0` | 直接运行 Python 服务时的监听地址 |
| `PORT` | `8080` | 容器内或直接运行时的监听端口 |
| `COUNTER_BIND_IP` | `0.0.0.0` | Docker 映射到宿主机的地址 |
| `COUNTER_PORT` | `8080` | Docker 映射到宿主机的端口 |

## 部署方案一：Docker Compose

这是仓库提供的标准部署方式。服务器需要安装 Docker Engine 和 Docker Compose 插件。

### 1. 获取代码

```bash
git clone YOUR_REPOSITORY_URL
cd counter
```

### 2. 创建环境配置

```bash
cp .env.example .env
```

`.env` 默认允许所有网页来源访问 API，并把端口 `8080` 暴露到所有网络接口。配置指定网站域名时可以写成：

```dotenv
COUNTER_BIND_IP=0.0.0.0
COUNTER_PORT=8080
MAX_PER_MACHINE=20
ONLINE_TIMEOUT_SECONDS=30
CORS_ORIGIN=https://your-website.example.com
```

### 3. 构建并启动

```bash
docker compose up -d --build
```

### 4. 检查状态

```bash
docker compose ps
docker compose logs -f counter-api
curl http://127.0.0.1:8080/healthz
curl http://127.0.0.1:8080/api/counter
```

### 5. 更新服务

```bash
git pull
docker compose up -d --build
```

### 6. 停止服务

```bash
docker compose down
```

SQLite 数据保存在宿主机的 `server/data/counter.db`，重新构建或删除容器不会删除该文件。

## 部署方案二：Linux 原生 Python 服务

服务器需要 Python 3.10 或更高版本。Gunicorn 用于生产环境运行 Flask 应用。

### 1. 安装代码和依赖

```bash
sudo mkdir -p /opt/m5-counter
sudo chown "$USER":"$USER" /opt/m5-counter
git clone YOUR_REPOSITORY_URL /opt/m5-counter
cd /opt/m5-counter/server
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --upgrade pip
pip install -r requirements.txt
```

### 2. 测试运行

```bash
COUNTER_DB_PATH=/opt/m5-counter/server/data/counter.db \
gunicorn --bind 127.0.0.1:8080 --workers 2 --threads 4 app:app
```

### 3. 注册 systemd 服务

创建 `/etc/systemd/system/m5-counter.service`：

```ini
[Unit]
Description=M5 Counter API
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=www-data
Group=www-data
WorkingDirectory=/opt/m5-counter/server
Environment=COUNTER_DB_PATH=/opt/m5-counter/server/data/counter.db
Environment=MAX_PER_MACHINE=20
Environment=ONLINE_TIMEOUT_SECONDS=30
Environment=CORS_ORIGIN=*
ExecStart=/opt/m5-counter/server/.venv/bin/gunicorn --bind 127.0.0.1:8080 --workers 2 --threads 4 --access-logfile - --error-logfile - app:app
Restart=on-failure
RestartSec=3

[Install]
WantedBy=multi-user.target
```

设置目录权限并启动：

```bash
sudo mkdir -p /opt/m5-counter/server/data
sudo chown -R www-data:www-data /opt/m5-counter/server/data
sudo systemctl daemon-reload
sudo systemctl enable --now m5-counter
sudo systemctl status m5-counter
```

日志查看命令：

```bash
sudo journalctl -u m5-counter -f
```

## 本地 Windows 测试

Windows 可直接使用 Flask 内置服务器进行功能测试：

```powershell
cd server
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe app.py
```

测试地址：

```text
http://127.0.0.1:8080/api/counter
```

Flask 内置服务器只用于本地测试。仓库中的 Docker 镜像和 Linux 部署使用 Gunicorn 运行生产服务；Gunicorn 本身不支持原生 Windows。

## 域名、反向代理与 HTTPS

仓库包含 `Caddyfile.example`：

```caddyfile
counter.example.com {
    reverse_proxy 127.0.0.1:8080
}
```

完整配置流程：

1. 将域名的 A 或 AAAA 记录指向服务器。
2. 开放服务器的 TCP `80` 和 `443` 端口。
3. 将 `.env` 中的 `COUNTER_BIND_IP` 改为 `127.0.0.1`。
4. 启动 Docker Compose 服务。
5. 把 `Caddyfile.example` 中的域名替换为实际域名。
6. 将配置保存到 `/etc/caddy/Caddyfile`。
7. 验证并重新加载 Caddy。

```bash
sudo caddy validate --config /etc/caddy/Caddyfile
sudo systemctl reload caddy
curl https://counter.example.com/healthz
```

Caddy 在域名正确解析且 80、443 端口可访问时自动申请和续期 HTTPS 证书。反向代理配置使用官方的 `reverse_proxy` 指令。

当前 Arduino 程序默认使用普通 HTTP 和端口 `8080`。直接兼容终端的部署地址为：

```text
http://YOUR_SERVER_IP:8080/api/counter
```

HTTPS 地址可直接供网页使用。终端切换到 HTTPS 时，需要同时使用 ESP32 的安全连接客户端并配置证书验证逻辑。

## 网页接入

网页只需要调用自行部署的 API，不依赖仓库中的演示地址。

读取人数：

```js
const API_URL = "https://counter.example.com/api/counter";

const response = await fetch(API_URL, {
  cache: "no-store",
});

const counter = await response.json();
console.log(counter.left, counter.right, counter.deviceOnline);
```

更新人数：

```js
const response = await fetch(API_URL, {
  method: "POST",
  headers: {
    "Content-Type": "application/json",
  },
  body: JSON.stringify({
    left: 3,
    right: 5,
  }),
});

const counter = await response.json();
```

网页和 API 位于不同域名时，由 `CORS_ORIGIN` 控制允许访问的来源。`*` 允许任意网站访问；填写完整网站来源后，仅该来源能够通过浏览器跨域调用 API。

## 手动测试 API

读取：

```bash
curl http://127.0.0.1:8080/api/counter
```

模拟终端心跳：

```bash
curl -H "X-Device-ID: test-device" \
  http://127.0.0.1:8080/api/counter
```

更新人数：

```bash
curl -X POST \
  -H "Content-Type: application/json" \
  -H "X-Device-ID: test-device" \
  -d '{"left":3,"right":5}' \
  http://127.0.0.1:8080/api/counter
```

超出范围的请求会返回 HTTP `400`：

```bash
curl -X POST \
  -H "Content-Type: application/json" \
  -d '{"left":21,"right":0}' \
  http://127.0.0.1:8080/api/counter
```

## 数据库与备份

服务端使用 SQLite，首次启动时自动创建数据表，不需要手动执行迁移。

Docker 部署的数据文件：

```text
server/data/counter.db
```

原生部署的数据文件由 `COUNTER_DB_PATH` 决定。

一致性备份流程：

```bash
docker compose stop counter-api
cp server/data/counter.db counter-backup.db
docker compose start counter-api
```

恢复时停止服务，用备份文件替换 `server/data/counter.db`，再启动服务。

## 主要终端配置

| 配置项 | 默认值 | 说明 |
| --- | --- | --- |
| `MAX_PER_MACHINE` | `20` | 每台机器允许的最大人数 |
| `WIFI_CONNECT_TIMEOUT` | `8000 ms` | 单个网络的连接等待时间 |
| `SERVER_REFRESH_INTERVAL` | `10000 ms` | 从服务器读取数据的间隔 |
| `LONG_PRESS_TIME` | `3000 ms` | 触发清空操作的长按时间 |
| `COUNTDOWN_START_TIME` | `300 ms` | 开始显示倒计时的时间 |
| `MAX_OPEN_NETWORKS` | `20` | 最多保存并尝试的开放网络数量 |

## 项目结构

```text
counter/
├─ counter.ino            Arduino 终端主程序
├─ server/
│  ├─ app.py              Flask API 与 SQLite 数据层
│  ├─ requirements.txt    Python 依赖
│  ├─ Dockerfile          服务端容器镜像
│  └─ .dockerignore       Docker 构建忽略规则
├─ compose.yaml           Docker Compose 部署配置
├─ Caddyfile.example      域名和 HTTPS 反向代理示例
├─ .env.example           服务端环境变量模板
├─ .gitignore             Git 忽略规则
├─ LICENSE                MIT License
└─ README.md              项目文档
```

运行后产生的 `server/data/` 数据目录不会提交到 Git。

## 状态提示

| 提示 | 含义 |
| --- | --- |
| 正在扫描网络 | 正在查找附近 Wi-Fi |
| 正在连接 | 正在连接指定网络 |
| 正在测试服务器 | Wi-Fi 已连接，正在检查 API |
| 数据读取成功 | 已从服务器获得最新人数 |
| 正在同步 | 正在上传本地修改 |
| 同步成功 | 服务端已经接受本次修改 |
| 同步超时，已恢复 | 上传失败，终端恢复修改前的数据 |
| 网络异常，稍后重试 | 当前无法上传，稍后自动重试 |
| 继续长按 N 秒清空 | 长按清空倒计时 |

## 常见问题

### 设备找不到 Wi-Fi

- Wi-Fi 名称和密码区分大小写。
- ESP32 使用 2.4 GHz Wi-Fi，不能连接仅提供 5 GHz 的网络。
- 串口日志会列出设备扫描到的网络。

### Wi-Fi 已连接，但无法访问服务器

- `COUNTER_API`、`API_HOST` 和 `API_PORT` 必须对应同一服务。
- 服务器的 8080 端口需要能够从设备所在网络访问。
- 带有网页认证的开放 Wi-Fi 不能直接供终端使用。
- `GET /healthz` 可用于区分服务故障和接口数据问题。

### 按键修改后数字恢复

POST 请求失败时，终端会恢复修改前的数据。串口日志中的 HTTP 状态码和响应内容记录了失败原因。

### 网站修改后终端没有立即变化

终端默认每 10 秒读取一次服务端，因此网站修改最多需要约 10 秒显示在终端上。

### 网页出现跨域错误

服务端的 `CORS_ORIGIN` 必须是网页的完整来源，例如：

```text
https://your-website.example.com
```

修改 Docker 的 `.env` 后需要重新创建容器：

```bash
docker compose up -d
```

### SQLite 显示只读

运行服务的用户必须拥有数据库目录的写权限。Docker 部署需要确保 `server/data/` 可由容器写入，原生部署需要确保 systemd 的 `www-data` 用户拥有该目录。

### 中文显示异常

项目使用 M5GFX 内置中文字体。M5Unified 和 M5GFX 需要同时正确安装并保持兼容。

### 编译时找不到头文件

`M5Unified.h` 或 `M5GFX.h` 缺失表示对应 Arduino 库尚未安装。

## GitHub 发布

```bash
git init
git add .
git status
git commit -m "Initial release"
git branch -M main
git remote add origin YOUR_REPOSITORY_URL
git push -u origin main
```

`.gitignore` 会排除 Arduino 编译产物、Python 缓存、虚拟环境、SQLite 运行数据、编辑器配置和本地环境变量。

## 技术限制

- 演示接口不保证长期可用，正式实例需要自行部署。
- 当前 Arduino 配置直接写在源代码中，公开仓库会同时公开其中的 Wi-Fi 和服务器信息。
- 当前终端默认通过 HTTP 明文访问服务端。
- 服务端没有内置用户登录或 API 鉴权，能够访问接口的客户端可以修改人数。
- 自动连接开放网络存在安全和稳定性风险。
- 服务端保存一组全局计数，多个终端和网页共享同一份数据。
- SQLite 适用于本项目的小规模请求，不用于高并发集群部署。

## License

本项目采用 [MIT License](LICENSE) 开源。任何人都可以在保留版权和许可声明的前提下使用、复制、修改、合并、发布、分发、再授权或销售本项目的软件副本。

## 参考文档

- [Flask：使用 Gunicorn 部署](https://flask.palletsprojects.com/en/stable/deploying/gunicorn/)
- [Docker Compose 文档](https://docs.docker.com/compose/)
- [Caddy reverse_proxy 文档](https://caddyserver.com/docs/caddyfile/directives/reverse_proxy)
- [Caddy HTTPS 反向代理快速入门](https://caddyserver.com/docs/quick-starts/reverse-proxy)
