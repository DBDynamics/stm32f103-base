# STM32F103VET6 基础工程（72MHz）

裸机工程，不依赖 CMSIS / HAL / 标准库，只用 `arm-none-eabi-gcc` + 自写启动文件和链接脚本。
当前固件：**X0..X3 输入镜像到 Y0..Y3 输出 + 停止开关 + 状态灯 + 双串口**。

- 主频：**72MHz**（HSE 8MHz ×9，Flash 2 等待周期）
- 固件：`build/f103_base.bin`，10380 字节
- 产物副本：`/sdcard/Download/DSH-Go/f103_base.bin`

---

## 1. 引脚表（LQFP100，脚号依 DS5792 Table 5）

> 完整网络表另见 [docs/引脚网络表.md](docs/引脚网络表.md) 与 `/sdcard/Download/DSH-Go/STM32F103-引脚网络表.xlsx`。

| 功能 | 标签 | 引脚 | LQFP100 | 配置 |
|---|---|---|---|---|
| 数字输入 | X0 | PB5 | 91 | 下拉输入 |
| 数字输入 | X1 | PB4 | 90 | 下拉输入（需关 JTAG） |
| 数字输入 | X2 | PC9 | 66 | 下拉输入 |
| 数字输入 | X3 | PB3 | 89 | 下拉输入（需关 JTAG） |
| 数字输出 | Y0 | PC6 | 63 | 推挽 50MHz |
| 数字输出 | Y1 | PE9 | 40 | 推挽 50MHz |
| 数字输出 | Y2 | PE13 | 44 | 推挽 50MHz |
| 数字输出 | Y3 | PE14 | 45 | 推挽 50MHz |
| RS485 TX | — | PD8 | 55 | USART3 完全重映射，复用推挽 |
| RS485 RX | — | PD9 | 56 | USART3 完全重映射，浮空输入 |
| RS485 DE | — | PA8 | 67 | 推挽输出，空闲低（接收），发送时拉高，发完等 TC 后释放 |
| USB 串口 TX | — | PA9 | 68 | USART1，复用推挽 |
| USB 串口 RX | — | PA10 | 69 | USART1，浮空输入 |
| 停止开关 | — | PD3 | 84 | 下拉输入，**高 = 停止** |
| 运行指示灯 | RUN | PD0 | 81 | 推挽，**低电平亮** |
| 错误指示灯 | ERR | PD1 | 82 | 推挽，**低电平亮** |

---

## 2. 时钟

```
HSE 8MHz ──► PLL ×9 ──► SYSCLK 72MHz
                        ├─ AHB  /1 = 72MHz
                        ├─ APB1 /2 = 36MHz（USART3）
                        └─ APB2 /1 = 72MHz（USART1）
Flash: 2 等待周期 + 预取 + 半周期访问
```

- 换晶振只改 `clock_init()` 里的 `PLLMUL` 和 `FLASH_ACR` 等待周期。
- **容错**：HSE 起振失败 / PLL 没锁定 → 自动退回 HSI 8MHz 直跑，
  串口 BRR 按实际 PCLK 重算，仍然 115200，不会变砖；上电串口会打印 `clock 8MHz HSI fallback!`。

---

## 3. 默认行为

1. 每 1ms 采一次 X0..X3，**5ms 消抖**后镜像到 Y0..Y3。
2. **PD3 为高 = 停止**：Y0..Y3 全部拉低，运行灯灭、错误灯常亮；恢复低电平后继续跟随输入。
3. 运行灯 PD0：运行中 2Hz 闪烁；停止时熄灭。
4. 错误灯 PD1：运行中熄灭；停止时常亮（当作“停机”指示）。
5. 上电先把输入读一遍再启动，避免把初始电平当成跳变。

### 串口（均为 115200 8N1）

| 口 | 行为 |
|---|---|
| USART1（USB） | 状态变化立即上报 + 每 2s 心跳；接受全部命令 |
| USART3（485） | 同样的命令集（半双工，发完自动释放 DE） |

三种模式：

- **FLOW**（默认）：Y0..Y3 流水灯，300ms 一步，循环 Y0→Y1→Y2→Y3；PD3 为高（STOP）时四路全灭，恢复 RUN 时从 Y0 重新开始；
- **AUTO**：X0..X3 的消抖结果实时跟随到 Y0..Y3；STOP 时 Y 全部拉低；
- **MANUAL**：Y 由串口命令控制，保持到下次命令；STOP 时 Y 全部拉低。

命令（大小写不敏感，回车或换行结尾）：

| 命令 | 说明 |
|---|---|
| `?` | 查询状态 |
| `h` | 帮助 |
| `flow` | 流水灯模式（上电默认） |
| `auto` | 回到跟随模式 |
| `manual` | 进入手动模式，保持当前输出 |
| `y0=1` / `y0=0` | 设置单路（自动切到 MANUAL） |
| `y=1010` | 一次设置四路，依次 Y0 Y1 Y2 Y3 |

状态格式：

```
X=0101 Y=0101 RUN AUTO
X=0000 Y=0000 STOP MAN
```

`X=` 依次是 X0 X1 X2 X3，`Y=` 依次是 Y0 Y1 Y2 Y3。

---

## 4. 构建

```bash
apt-get install -y gcc-arm-none-eabi make   # 一次即可
make                                        # 生成 build/f103_base.bin
make clean
```

没有 make 时手动编译：

```bash
CF="-mcpu=cortex-m3 -mthumb -Os -g3 -ffunction-sections -fdata-sections \
    -Wall -Wextra -std=c11 -nostdlib -ffreestanding -fno-builtin -Isrc"
arm-none-eabi-gcc $CF -c src/startup_stm32f103.c -o s.o
arm-none-eabi-gcc $CF -c src/main.c             -o m.o
arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -T stm32f103xe.ld \
    -Wl,--gc-sections -nostdlib -Wl,--build-id=none s.o m.o -o fw.elf
arm-none-eabi-objcopy -O binary fw.elf f103_base.bin
```

---

## 5. 烧录与上电自检

通过 **B-Link**（SWD）烧 `f103_base.bin`，烧完自动复位。BOOT0 必须为低。

上电后 USB 串口（115200）应看到：

```
STM32F103VET6 base
clock 72MHz (HSE 8MHz x9)
cmds: ? status  h help
X=0000 Y=0000 RUN
```

自检步骤：

1. 串口有 `clock 72MHz` → 晶振和倍频正常；若显示 `fallback` 则 HSE 没起振（查晶振/负载电容/焊接）。
2. 运行灯 PD0 2Hz 闪、错误灯灭 → 处于运行态。
3. 把 PB5 接 3.3V：串口立刻出现 `X=1000 Y=1000 RUN`，PC6 变高。
4. 把 PD3 接 3.3V：`X=... Y=0000 STOP`，Y 全低、PD1 常亮；松开恢复。
5. 485 侧用 USB-485 发 `?`，应收到一行状态；发别的字符会原样回显。

> X 输入是**下拉**：适合“干接点接 3.3V / 高电平有效”的接法。
> 如果现场是 NPN 漏型（输入对地导通），把 `board.h` 里 X 的 `GPIO_ODR` 改成置 1（上拉）。

---

## 6. 需要确认的两点

1. **485 方向脚 DE**：你没提，我按惯例放在 PA8（高 = 发送）。如果板子没有 DE
   （收发器自动收发或 DE 直接拉死），把 `board.h` 里 `PIN_485_DE` 换掉，
   或把 `rs485_send()` 里的拉高/拉低两行删掉。
2. **停止开关 PD3 的极性**：现在配下拉 → 悬空 = 运行，接 3.3V = 停止。
   如果希望“断线即停”（失效安全），把 `board.h` 里 PD3 的 `GPIO_ODR` 改成置 1（上拉），
   高电平 = 停止的判定不用改。

---

## 7. 文件

```
stm32f103-base/
├── Makefile
├── stm32f103xe.ld          # 512KB Flash / 64KB RAM，栈顶 0x20010000
├── src/
│   ├── regs.h              # 寄存器地址
│   ├── board.h             # 引脚表 + 板级初始化
│   ├── startup_stm32f103.c # 向量表 + 复位入口（60 个外设中断）
│   └── main.c              # 时钟、SysTick、串口、消抖与输出逻辑
├── build/f103_base.bin     # 烧录产物
└── README.md
```

## 8. 注意

- PB3/PB4 复位后是 JTDO/NJTRST，代码里已把 `AFIO_MAPR.SWJ_CFG` 设为 `0b010`
  （关 JTAG、保留 SWD），否则当输入读不到。
- 72MHz 必须 2 个 Flash 等待周期，写少了会跑飞。
- PD8/PD9 占用后 PA9/PA10 仍可独立做 USART1，两者不冲突（一个 USART1 一个 USART3）。

---

## 9. BeeS 电机控制（485）

485 口现在是电机总线，跑 BeeS 协议（参考 `sdkBeeS/DBDynamics.py`）。

- 串口：USART3（PD8/PD9），**500,000 8N1**，方向脚 PA8；
- 帧格式：8 字节 `[func][index][id][subid][int32 小端]`，无校验；
  `func` 1=写、0=读，电机回 3=写成功、2=读成功；
- 常用寄存器：2=控制字（1 使能 / 0 断使能）、3=运行模式、4=状态字、
  7=目标速度、9=目标位置、10=实际位置、8=实际速度、11=加减速时间；
- 模式：21 平滑速度、31 平滑位置、61 急停。

控制台仍是 USB 串口 115200：

| 命令 | 说明 |
|---|---|
| `on [id]` / `off [id]` | 使能 / 断使能 |
| `vel <v>` | 速度模式 + 目标速度（pulse/ms） |
| `pos <p>` | 位置模式 + 目标位置（pulse） |
| `acc <ms>` | 加减速时间 |
| `stop` | 急停（模式 61） |
| `read [id]` | 读实际位置 / 速度 / 状态字 |
| `id <n>` | 设置默认电机 ID（上电默认 0） |
| `baud <n>` | 改 485 波特率，默认 500000 |
| `scan` | 重新扫描总线 |
| `raw <f> <i> <id> <d>` | 直接发一帧，回显电机返回的 int32 |

安全：PD3 为高（STOP）时自动发一帧“断使能”，并拒绝 on/vel/pos/stop 命令；
恢复 RUN 后需要重新 `on`。

接线：板子 485 的 A/B 接驱动器 485 的 A/B，两端共地；2Mbps 建议线短（<1m）、
总线两端 120Ω 终端电阻。如果电机不是 2Mbps，上电后先发 `baud 1000000` 之类试。

### 状态机

上电后自动扫描 ID 0..63（每个 ID 3ms 超时，全扫完约 200ms）：

| 状态 | 现象 | 下一步 |
|---|---|---|
| SCAN | 运行灯 10Hz 快闪 | 扫到就进 READY，扫不到进 NO_MOTOR |
| READY | 运行灯 1Hz 闪、错误灯灭 | 每 2s 探活，掉线回 SCAN |
| NO_MOTOR | 错误灯常亮、运行灯灭 | 每 2s 自动重扫 |

扫描判据与 SDK 的 `scanDevices()` 一致：读寄存器 0（板类型），有应答且值非 0 即在线。

### 代码结构

| 文件 | 作用 |
|---|---|
| `src/motor.c/.h` | BeeS 协议封装：帧收发、读写、使能、速度、位置、急停、扫描 |
| `src/serial.h` | 串口寄存器级工具 |
| `src/timebase.c/.h` | SysTick 1ms 时基 |
| `src/main.c` | 状态机、流水灯、控制台 |

### 总线时序与收帧

一发一收：每帧 8 字节发出后，等电机回 8 字节（最多 3ms），再空 1ms 才发下一帧。
发完等 TXE + TC 才释放 DE，避免最后一个字节被切掉。

收数据用 **DMA + IDLE**：

- DMA1_Channel3 循环搬 USART3_RX 到 64 字节缓冲；
- USART3 空闲中断里算这一批收到的字节数，**正好 8 才当作一帧**，其余丢掉；
- 校验 `func`（0x02/0x03）、`index`、`id`、`subid`，过滤自己回显和总线噪声；
- 这样不依赖轮询时机，首字节不会被漏掉。

### RUN / STOP 动作（v0.6）

- **STOP（PD3 高）**：给电机发断使能（寄存器 2 = 0），电机可自由转动；
- **RUN（PD3 低）**：只发使能（寄存器 2 = 1），**不再自动动作**；
- 上电扫到电机时同样只使能，不会自己转。

### 固件 API（命名对齐 DBDynamics.py 的 BeeS 类）

`src/motor.c/.h` 暴露的函数与 Python SDK 同名同义，调用方式一致：

| 固件函数 | 对应 SDK |
|---|---|
| `bee_init(pclk, baud)` / `bee_setBaud(n)` | `BeeS(port, baudrate)` |
| `bee_scanDevices(ids, max, timeout)` | `scanDevices()` |
| `bee_setPowerOn(id)` / `bee_setPowerOnPro(...)` | `setPowerOn` / `setPowerOnPro` |
| `bee_setPowerOff(id)` / `bee_setPowerOffPro(...)` | `setPowerOff` / `setPowerOffPro` |
| `bee_setVelocityMode(id)` | `setVelocityMode` |
| `bee_setPositionMode(id)` | `setPositionMode` |
| `bee_setHomingMode(id)` | `setHomingMode` |
| `bee_setEStopMode(id)` / `bee_setEStopDec(id, d)` | `setEStopMode` / `setEStopDec` |
| `bee_setTargetVelocity(id, v)` | `setTargetVelocity` |
| `bee_setTargetPosition(id, p)` | `setTargetPosition` |
| `bee_setAccTime(id, ms)` | `setAccTime` |
| `bee_setRunningCurrent` / `bee_setKeepingCurrent` | 同名 |
| `bee_setLED(id, r, g, b)` | `setLEDRed/Green/Blue` |
| `bee_getActualPosition(id, &p)` | `getActualPosition` |
| `bee_getActualVelocity(id, &v)` | `getActualVelocity` |
| `bee_getStatus(id, &s)` | `getStatus` |
| `bee_getTargetPosition/Velocity` | 同名 |
| `bee_waitTargetPositionReached(id, ms)` | `waitTargetPositionReached` |
| `bee_saveParameters(id)` | `saveParameters` |
| `bee_xfer(func, index, id, data, &out, t)` | 底层帧（`_sendMessage`） |

返回值统一：成功 1，超时/校验失败 0。

### 同步插补（SIP）轨迹

从电机固件 `fwBeeS/Src/rs485.c` 确认：同步模式下主站发 **128 字节帧**（32 个 int32），
每台电机取 `Data[DeviceID]` 作为插补目标（写进寄存器 12），**这一帧不应答**；
固件里另有 130 字节 PSDO 分支和 256 字节多轴分支，SDK 里的 32 字节是旧版协议。

固件实现：

- 模式切 34（`OPMODE_INTERPOLATION_POSITION_SYNC`），先把寄存器 12 写成当前位置；
- 每 **10ms** 发一帧 128 字节（128B @500k 约 2.56ms，占空比约 26%）；
- 帧是 32 轴广播：启动时先把所有在线电机的当前位置填进各自槽位，只有被控轴按轨迹更新，其它轴保持不动；
- 轨迹用 smoothstep：`s(u) = 3u² − 2u³`，起止速度为 0、加速度连续；
- 控制台命令 `traj <delta> [ms]`，例如 `traj 51200 1000` 是一圈走 1 秒；
- 运行中切 STOP 立即停发并断使能。

峰值速度 = 1.5·|delta|/T，峰值加速度 = 6·|delta|/T²，按需要调 T。

### 8 轴演示（v0.7）

```
demo sync 1      # 同步往返：8 台一起走一圈再回来
demo wave 2      # 波浪：每台错开 100ms 依次走
demo fan 1       # 扇形：0 号不动，行程逐台递增，7 号走满一圈
demo sin 2       # 正弦行波：绕起点 ±1/4 圈，相位依次错开 45°
demo chase 1     # 接力：依次走一圈，最后一台走完再一起回来
demo 3           # 不写模式默认 wave
demo seq          # 流动：0→7 每台转 10 圈，前一台走到一半下一台就起步；再倒序回来，全程 9s
                  # （别名 demo flow）
demo wave 2 300   # 第三个参数是单程时长（默认 600ms），300ms 一圈
demo seq 1 800    # 每台 0.8s 转 10 圈（更快）
demo show         # 呼吸波：幅度逐轴递增、相位错开 45°，包络先涨后落，16s（别名 breathe）

```

- 一轮 = 去程 2s（smoothstep）+ 回程 2s，结束回到起点；
- 所有在线轴（0~7）用**同一帧 128 字节**广播，10ms 一帧，天然同步；
- 中途 STOP：立刻停发、全部断使能，回 `ABORT`；
- 完成回 `DONE 8 axes, 470 frames`（帧数 = 总时长 / 10ms）。

**速度上限**：电机 8000 pulse / 10ms = 800 pulse/ms。demo 会按
`峰值 = 1.5·|行程| / T` 检查，超过 800 就自动把 T 拉长，并在开头回一行
`SPEED 192ms/leg, peak 800 p/ms`。一圈 51200 的最短单程时间是 96ms。
