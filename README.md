# STM32F103 指南者：SysTick 定时闪烁 + 串口命令控制

基于野火 F103 指南者开发板（STM32F103VET6）+ STM32F10x 标准外设库 V3.5.0，
Keil5 / ARMCC V5（AC5）。**用 SysTick（Cortex-M3 内核定时器）做 1ms 心跳；不使用片上外设定时器 TIM1~TIM8。**

## 功能

| 输入 | 动作 |
|---|---|
| **上电自动** | LED 用 SysTick 每 500ms 换色：红 → 绿 → 蓝 → 红 → 绿 → 蓝 ……（一次只亮一个颜色） |
| **串口发 `1` / `2`** | 三灯全亮（偏白） / 三灯全灭（并退出自动闪烁） |
| **串口发 `3` / `4`** | 蜂鸣器响 / 蜂鸣器停 |
| **串口发 `0`** | 全停：灯灭 + 蜂鸣器停 + 退出自动闪烁 |
| **K1（PA0）** | 灯的亮/灭翻转，等效于交替发 `1`、`2` |
| **K2（PC13）** | 蜂鸣器响/停翻转，等效于交替发 `3`、`4` |
| **RESET** | 恢复到上电默认状态（重新自动红绿蓝闪烁） |

串口命令和按键互相独立、互不干扰：蜂鸣器响着的时候灯照样自动闪，键盘控灯不影响蜂鸣器。

## ★ 本次重点：SysTick 定时器 + 串口命令（新增）

接上 USB 线，电脑打开串口助手（如 FlyMcu 自带的串口调试），设成 **COM 口 + 115200 + 8N1**：

1. 按一下板上 **RESET**，程序从头运行，串口主动发一行提示：
   ```
   READY 115200 8N1 | CMD: 1=LED on 2=LED off 3=BEEP on 4=BEEP off 0=ALL stop
   ```
   同时 LED 开始红→绿→蓝自动闪烁（500ms 一种颜色）。
2. 在串口助手里**发单个字符**（不用回车），即可控制：
   `1` 灯全亮、`2` 灯全灭、`3` 蜂鸣器响、`4` 蜂鸣器停、`0` 全停。
   发出的字符会原样回显，方便确认。
3. 一旦用 `1`/`2` 或 K1 控制过灯，就退出自动闪烁；想恢复自动闪烁按 **RESET**。

### 500ms 是怎么做到的

- `bsp_systick.c/.h` 把 SysTick 配成**每 1ms 中断一次**，中断里只把全局计数 `g_sysTickMs` 加 1。
- `app_control.c` 的主循环任务 `CTRL_Task()` 里比较"当前毫秒 - 上次换色毫秒 ≥ 500"就换下一种颜色。
- 等待的 500ms 里 CPU 不阻塞，继续扫按键、收串口。这就是定时器比 `Delay_ms()` 死等优越的地方。
- ★ 一个真实踩过的坑：SysTick 的中断服务函数 `SysTick_Handler()` 必须写在**参与编译**的文件里。
  本工程 `stm32f10x_it.c` 没加入工程，所以把它写在 `bsp_systick.c`，靠强符号覆盖启动文件里的同名弱函数。
  否则链接的是启动文件的空函数，计数不动、灯不闪。

### 命令收发的分工

串口驱动 `bsp_usart.c` 只提供 `USART1_ReceiveByte()`（收到字节返回 1），
**回显和命令解析在 `app_control.c` 的 `CTRL_Task()` 里做**，驱动层和业务层分开。
两个模式的主循环都调用 `CTRL_Task()`，所以不管按键跑中断版还是循环版，功能完全一致。

## ★ 两种按键检测方式对比（本次重点）

同样的功能，用两种方式实现，方便对比学习：

| 模式 | 原理 | 默认？ |
|---|---|---|
| **中断模式** | 按键按下触发外部中断（EXTI0 / EXTI15_10），CPU 被打断去处理，主循环空转 | **默认启用** |
| **循环模式** | `while(1)` 里反复调用 `KEY_Scan()` 扫描按键（轮询） | 对比时切换 |

**切换方法**：只改 `User/App/app_mode.h` 第 25 行的 `APP_MODE` 一个宏，重新编译下载：

```c
#define APP_MODE    APP_MODE_INTERRUPT   /* 中断版（默认） */
#define APP_MODE    APP_MODE_POLLING     /* 循环版 */
```

两种模式在编译时就二选一（条件编译），不会同时生效，所以不存在"按一次被处理两遍"的问题。
注意：**本次需求已变更**——按键检测方式（中断/循环）的对比仍然保留，但 overall 工程现在**用 SysTick 做 500ms 闪烁定时器**。
中断版的按键消抖仍用纯软件空循环（不依赖 SysTick）；循环版的 `KEY_Scan()` 消抖则改用新的 SysTick 全局计数（原来的查询式 `Delay_ms` 已改写）。
无论哪种模式，500ms 闪烁和串口命令都由公共的 `CTRL_Task()` 处理，表现一致。

## 〇、仓库内容

| 目录/文件 | 说明 |
|---|---|
| `User/` | 应用代码：main + key / beep / led / delay / **systick** / **usart** 六个驱动 + **App 模式选择/中断/循环/控制层四个文件**，另含标准库配置 `stm32f10x_conf.h` 与中断模板 `stm32f10x_it.c/.h` |
| `Libraries/` | CMSIS 内核/启动文件 + 标准外设库 V3.5.0，**只保留本工程实际编译的 8 个 `.c`/`.s`（含 `stm32f10x_exti.c` 和新增 `stm32f10x_usart.c`）及全部头文件**（34 个文件） |
| `Project/RVMDK（uv4）/` | Keil5 工程文件 + 调试配置（路径全为相对路径，clone 后可直接打开） |
| `Firmware/Hex_ZH.hex` | **已编译好的固件（中断版）**，可直接用 FlyMcu 烧录，不必先装 Keil |
| `Output/`、`Listing/` | 编译产物，已在 `.gitignore` 中排除，Keil 编译时自动生成 |

库文件不是"整套拷进来"的，见第四节「为什么 Libraries 只保留这些文件」。

## 一、硬件连接（依据《野火_指南者原理图_2020-05-06.pdf》）

| 功能 | 引脚 | 原理图电路 | 有效电平 |
|---|---|---|---|
| KEY1（丝印 K1） | **PA0** | PA0 —R7(1K)— 节点；节点 —R4(4.7K)— GND，C6(104) 到 3V3；K1 按下把节点接到 **3V3** | **高电平有效** |
| KEY2（丝印 K2） | **PC13** | 同上，R11(1K)、R5(4.7K) 下拉 | **高电平有效** |
| 蜂鸣器 BEEP1 | **PA8** | PA8 —R19(1K)— Q4(S8050, NPN) 基极，R12(10K) 基极下拉；Q4 发射极→GND，集电极→BEEP1 负极；BEEP1 正极→3V3，D6(IN4148) 续流 | **高电平响** |
| 串口 USART1-TX | **PA9** | PA9 复用推挽输出，经板载 CH340 转 USB 接电脑 | TTL 电平 |
| 串口 USART1-RX | **PA10** | PA10 浮空输入，接 CH340 输出 | TTL 电平 |
| RGB LED D3（红） | **PB5** | 阳极共接 3V3，阴极经 R26 到 PB5 | **低电平亮** |
| RGB LED D3（绿） | **PB0** | 阳极共接 3V3，阴极经 R24 到 PB0 | **低电平亮** |
| RGB LED D3（蓝） | **PB1** | 阳极共接 3V3，阴极经 R44 到 PB1 | **低电平亮** |

三条必须记住的结论：

1. **按键高电平有效**：外部 4.7K 下拉，按下接 3V3。不要配内部下拉，也不要沿用"按下为低"的写法，否则现象完全相反（按下没反应、松开才动作）。
2. **蜂鸣器高电平响**：PA8 高 → Q4 导通 → 有源蜂鸣器响。BEEP1 是两脚元件直接焊在板上，中间**没有**跳帽或插座。
3. **LED 低电平亮**：与蜂鸣器正好相反，这是最容易写反的一处。
   三色 LED 全部点亮混成偏白，本工程默认三色一起控制。

## 二、代码结构

```
User/
├── main.c                 初始化 GPIO -> SysTick_Init() -> CTRL_Init() -> APP_Key_Init() -> APP_MainLoop()
├── App/
│   ├── app_mode.h         ★ 模式总开关：APP_MODE 宏选中断/循环，默认中断
│   ├── app_control.c/.h   ★ 业务逻辑层：自动闪烁状态机 + 500ms 换色 + 串口命令 0~4
│   │                        （按键和串口共用这里的动作函数，保证行为一致）
│   ├── app_interrupt.c    中断模式：EXTI0/EXTI15_10 + NVIC，按键中断里调 CTRL_xxx()
│   └── app_polling.c      循环模式：while(1) 里 KEY_Scan 扫按键（对比用）
├── Key/bsp_key.c/.h       按键底层：20ms 消抖 + 等松手（循环模式用）
├── beep/bsp_beep.c/.h     蜂鸣器：PA8 高/低 + BEEP_Toggle()
├── Led/bsp_led.c/.h       LED：PB5/PB0/PB1 低电平点亮 + LED_On/Off/Toggle
├── USART/bsp_usart.c/.h   串口：USART1 初始化 + 发字符串 + 轮询收一字节
├── SysTick/bsp_systick.c/.h ★本次新增：SysTick 1ms 中断心跳 + SysTick_Handler
├── SysTick/bsp_delay.c/.h Delay_ms 改为读 bsp_systick 的全局毫秒计数（不再独占 SysTick）
├── stm32f10x_conf.h       标准库裁剪配置：决定 #include 哪些外设头文件
└── stm32f10x_it.c/.h      中断模板（未加入工程；SysTick 中断函数实际在 bsp_systick.c）
```

按"职责"分文件而不是按引脚数量：`main.c` 一行寄存器操作都没有，只做初始化和交接；
`bsp_beep.c` 只管 PA8，`bsp_led.c` 只管 PB0/PB1/PB5；
`app_interrupt.c` / `app_polling.c` 只管"怎么发现按键被按下"这一件事，发现后统一调 `CTRL_xxx()`；
`app_control.c` 只管"该做什么动作"，不关心按键是中断来的还是轮询来的。
这样换引脚、换检测方式、换命令都只改一个文件。

## 二·补 代码注释与阅读顺序（给初学者）

`User/` 下 9 个源文件（5 个模块）都写了面向初学者的注释，不只是"这一行干什么"，还解释**为什么这么写**。
注释分四类，读的时候按需取用：

| 位置 | 内容 |
|---|---|
| 每个 `.h` / `.c` 文件开头 | 一段 `====` 包围的文件说明：这个文件负责什么、硬件怎么接、关键结论是什么 |
| 每个函数前 | `@brief` 作用、`@param` 参数、`@retval` 返回值、`@note` 注意事项 |
| 关键代码行旁 | 逐行解释（如 `RCC_APB2PeriphClockCmd` 为什么必须先开时钟） |
| 易错处 | 用 `★` 标出，例如"LED 低电平点亮，与蜂鸣器相反" |

**建议阅读顺序**（约 40 分钟能通读一遍）：

1. `main.c` —— 先弄清整体骨架：初始化 + 启动 SysTick + 把控制权交给模式
2. `App/app_control.c` —— **本次重点**：状态机 `s_ledAuto`、500ms 换色、命令 0~4 怎么解析
3. `SysTick/bsp_systick.c` —— **本次重点**：SysTick 1ms 中断、72000 怎么算、`SysTick_Handler` 为什么写在这里
4. `App/app_mode.h` —— 看模式开关，理解"为什么两个模式只能二选一"
5. `App/app_interrupt.c` —— 中断模式：AFIO 时钟 → 引脚映射 EXTI → NVIC → 中断服务函数
6. `App/app_polling.c` —— 对比用，就是老式 while(1) 轮询
7. `bsp_usart.c` —— 串口 TX/RX 引脚、8N1、轮询收一字节
8. `bsp_key.h`、`bsp_beep.h`、`bsp_led.h` —— 看引脚宏，理解"高电平有效/低电平点亮"这组相反极性
9. `bsp_delay.c` —— 为什么改成读全局毫秒计数（避免和 1ms 心跳抢 SysTick）

**几个初学者最常卡住的概念，代码里都有就地解释**：

- 为什么每个 `Config()` 第一句都要 `RCC_APB2PeriphClockCmd`（不开时钟写寄存器无效）
- 推挽输出（`Out_PP`）与浮空输入（`IN_FLOATING`）分别是什么意思
- 按键消抖为什么是 20ms，`KEY_Scan` 第三段那个空 `while` 为什么不能删
- `BEEP_Toggle()` 为什么读 `GPIO_ReadOutputDataBit` 而不是读引脚电平
- `LED_On()` 里为什么调的却是 `GPIO_ResetBits`（清 0 = 低电平 = 亮）

## 三、关键实现说明

### 定时器用在哪、不用在哪

- **本次用了定时器**：SysTick（Cortex-M3 内核自带定时器）配成 1ms 中断，
  用来给 LED 的 500ms 自动换色提供准确时基。注意它是**内核定时器，不是片上外设 TIM1~TIM8**。
- **蜂鸣器仍不需要定时器**：板载是**有源蜂鸣器**（内部带振荡电路，加电压就响），
  给高电平就一直响、给低就停，不需要 PWM。串口 '3'/'4' 和 K2 只是开/关它。
- **LED 静态亮灭也不需要定时器**：推挽输出高/低即可；只有"500ms 自动换色"需要计时。
- **按键消抖不占 sysTick 心跳**：
  - 中断模式（默认）：`app_interrupt.c` 的 `APP_SoftwareDelayMs()` 纯软件空循环。
  - 循环模式：`KEY_Scan()` 用 `Delay_ms(20)`，而 `Delay_ms()` 已改为读 SysTick 全局计数
    （不再是原来的查询式独占），所以不会破坏 1ms 心跳。
- ★ **SysTick 的中断服务函数必须落在参与编译的文件里**。本工程 `stm32f10x_it.c` 未加入工程，
  所以 `SysTick_Handler()` 定义在 `bsp_systick.c`，覆盖启动文件的弱定义。详见第一节的坑说明。

### 两个 toggle 怎么写

```c
/* bsp_led.c：低电平亮，所以读输出寄存器为 0 表示当前是亮的 */
uint8_t LED_Toggle(void)
{
    if ((GPIO_ReadOutputData(LED_GPIO_PORT) & LED_ALL_PIN) == 0U)
    {
        LED_AllOff();  return 0U;
    }
    LED_AllOn();       return 1U;
}
```

状态**不另存变量，直接读输出寄存器**。好处是别处（比如以后加的 `BEEP_Sound()`）改了引脚
状态，也不会出现"内部记录说亮着、实际已经灭了"的不一致。

### 为什么两个按键用两个 if，不是 if/else if

`KEY_Scan()` 内部会等到松手才返回，所以两个 if 依次执行不会互相卡住，而且能保证
"改 LED"和"改蜂鸣器"这两件事互不干扰。若写成 `else if`，K1 一旦命中，K2 那一轮就被跳过。

### 上电状态

`main()` 里初始化后调用 `CTRL_Init()`：进入自动闪烁模式、先点亮红灯并开始 500ms 轮换、
蜂鸣器静音。这些都是显式设置的，不依赖引脚复位后的默认电平。按 RESET 可随时回到这个状态。

## 四、编译（Keil5）

打开工程：`Project\RVMDK（uv4）\iSO-STM32.uvprojx`，按 F7 编译，
输出在 `Output\Hex_ZH.hex`（该目录不入库，编译时自动创建）。

本次已在 Keil 5.36 / ARMCC V5.06 下编译通过：**0 Error, 0 Warning**。
默认中断模式：Code 3140 / RO 416 / RW 56 / ZI 1024；切到循环模式：Code 2592 / RO 416 / RW 56 / ZI 1024
（循环版小一些，因为它不带 EXTI/NVIC 初始化代码；两版都含 SysTick、控制层和串口代码）。
目标器件 STM32F103ZE（同系列 HD 启动文件）。两种模式都已实际编译验证为 0 Error 0 Warning。

**不想装 Keil 也可以**：仓库里的 `Firmware/Hex_ZH.hex` 就是这次编译的产物，
直接烧录即可，见下一节。

### 为什么 Libraries 只保留这些文件

标准外设库一拷就是整套（59 个文件、4.2 万行），但本工程**实际参与编译的只有 7 个**：

| 文件 | 作用 |
|---|---|
| `CMSIS/startup/startup_stm32f10x_hd.s` | 启动文件：设置堆栈、复位向量表，跳转到 `main()` |
| `CMSIS/core_cm3.c` | Cortex-M3 内核函数 |
| `CMSIS/system_stm32f10x.c` | 系统时钟初始化（把主频配到 72MHz） |
| `FWlib/src/misc.c` | NVIC 中断向量配置（中断模式用） |
| `FWlib/src/stm32f10x_gpio.c` | GPIO 驱动 + `GPIO_EXTILineConfig`（引脚映射到 EXTI） |
| `FWlib/src/stm32f10x_rcc.c` | 时钟（RCC）驱动，含 AFIO 时钟开关 |
| `FWlib/src/stm32f10x_exti.c` | EXTI 外部中断驱动（中断模式用） |
| `FWlib/src/stm32f10x_usart.c` | **本次新增**：USART 串口驱动（回显用） |

其余 18 个外设 `.c`（ADC / CAN / I2C / SPI / TIM / DMA …）和 7 个其他型号的
启动文件都没进工程，已删除。因为它们本来就不参与链接，删掉不影响编译。
（若以后要用到，用下面的 git 命令从历史取回 `stm32f10x_usart.c` 的办法同样适用。）

**头文件全部保留**（`FWlib/inc/` 23 个）。原因：`User/stm32f10x_conf.h` 里 `#include` 了
全部 22 个外设头，删任何一个都会直接编译失败。

**以后加外设怎么办**（以 ADC 为例）：

```bash
# 方式一：从 git 历史里取回单个文件（本次恢复串口库就是这么做的）
git show 7a5c9e6^:Libraries/FWlib/src/stm32f10x_usart.c > Libraries/FWlib/src/stm32f10x_usart.c
# 方式二：找同学或野火光盘里的标准库 V3.5.0 拷回来
```

然后在 Keil 里右键 `FWLB` 分组 → Add Existing Files 加进去即可。`.h` 已经在，
不需要改 IncludePath。

工程里的头文件搜索路径只保留 9 个真实存在的目录
（`CMSIS`、`FWlib/inc`、`User`、`User/Led`、`User/SysTick`、`User/Key`、`User/beep`、`User/App`、**`User/USART`**），
模板遗留的 `User/usart`（小写，空）、`User/ds18b20`、`User/lcd` 三个空路径已删除。

## 五、烧录（串口 ISP，FlyMcu）

1. 板上 **BOOT0 跳帽接到 3V3**（进入系统存储器 ISP 模式），复位一次。
2. 打开 mcuisp，端口选插上 USB 转串口后多出来的那个 **COM 口**
   （本机是 USB-SERIAL CH340 = COM10；蓝牙虚拟串口不要选），波特率 115200。
3. 勾选「校验」「编程后执行」，文件选 `Firmware\Hex_ZH.hex`
   （FlyMcu 的默认路径可能还指向 `Output\`，clone 下来那个目录是空的，要改指到 `Firmware\`）。
4. 点「开始编程(p)」，等待成功提示。
5. 烧完把 **BOOT0 跳回 0/GND**，再按复位，程序从 Flash 启动。

无法连接时依次检查：BOOT0 是否在 3V3、CH340 驱动、串口是否被其它软件占用、TX/RX 是否插反。

## 六、现象

- **上电/按 RESET**：串口收到一行 `READY ...`；LED 开始红→绿→蓝自动闪烁（每种颜色亮 500ms），蜂鸣器静音。
- **串口发 `1`**：三灯全亮（偏白），自动闪烁停止；发 `2`：全灭。发的字符会回显。
- **串口发 `3`**：蜂鸣器持续响；发 `4`：停止。
- **串口发 `0`**：灯灭 + 蜂鸣器停 + 自动闪烁停止（全停）。
- **按 K1**：灯亮/灭翻转（自动闪烁时按下会先灭灯并退出自动模式）。
- **按 K2**：蜂鸣器响/停翻转。
- 想恢复自动红绿蓝闪烁：按 **RESET**。
- 两种模式对外现象完全一致（包括串口命令和自动闪烁），区别只在"怎么发现按键被按下"——这正是对比的目的。

## 附：旧的旋律节奏版本已移除

早期版本用蜂鸣器演奏《Axel F》节奏（长短音打拍子，约 16.6 秒，支持 K2 中途停止）。
那套代码（`bsp_music.c/.h`）不参与当前工程的编译，属于孤立文件，**已从仓库删除**，
以免 clone 下来分不清哪些文件真正在工程里。

需要时从历史提交取回：

```bash
git show 43d1d01:User/beep/bsp_music.c > User/beep/bsp_music.c
git show 43d1d01:User/beep/bsp_music.h > User/beep/bsp_music.h
```

注意两点：一是**板载是有源蜂鸣器，音高固定**，那套代码只能还原节奏、还原不了旋律；
二是它依赖阻塞式 `Delay_ms`，与现在的 toggle 写法可以共存，但要自己安排按键优先级。
