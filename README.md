# STM32F103 指南者：按键控制 LED 与蜂鸣器

基于野火 F103 指南者开发板（STM32F103VET6）+ STM32F10x 标准外设库 V3.5.0，
Keil5 / ARMCC V5（AC5）。**全程不使用硬件定时器（TIM）。**

## 功能

| 按键 / 外设 | 动作 |
|---|---|
| **K1（PA0）** | 按一下 LED 亮，再按一下灭 |
| **K2（PC13）** | 按一下蜂鸣器响，再按一下停 |
| **串口 USART1（PA9-TX / PA10-RX）** | 按 RESET 后主动发一行提示给电脑；之后电脑发什么就原样返回（回显 echo） |

两个按键互相独立：LED 亮着的时候照样可以开关蜂鸣器。串口回显和按键也互不干扰，可以同时用。

## ★ 串口回显实验（本次新增）

接上 USB 线，电脑打开串口助手（如 FlyMcu 自带的串口调试），设成 **COM 口 + 115200 + 8N1**：

1. 按一下板上的 **RESET** 键，程序从头运行，串口会主动发一行：
   ```
   USART1 ready. 115200 8N1. Type anything to echo.
   ```
2. 之后在串口助手里随便输入字符发送，发什么就原样返回什么（例如发 `ABC` 回 `ABC`）。
3. 这是**轮询回显**：主循环一遍遍查"收到字节了吗"，收到就发回，**不用定时器、不用串口中断**。

串口驱动在 `User/USART/bsp_usart.c/.h`，两个模式的主循环里都加了 `USART1_ReceiveEcho()`，
所以不管按键跑中断版还是循环版，串口回显都正常。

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
中断版的消抖用**纯软件空循环**实现，没用 TIM 也没用 SysTick，严格满足"不用定时器"。

## 〇、仓库内容

| 目录/文件 | 说明 |
|---|---|
| `User/` | 应用代码：main + key / beep / led / delay / **usart** 五个驱动 + **App 模式选择/中断/循环三个文件**（14 个），另含标准库配置 `stm32f10x_conf.h` 与中断模板 `stm32f10x_it.c/.h`（3 个），共 17 个 |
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
├── main.c                 只做三件事：初始化 GPIO -> APP_Key_Init() -> APP_MainLoop()
├── App/
│   ├── app_mode.h         ★ 模式总开关：APP_MODE 宏选中断/循环，默认中断
│   ├── app_interrupt.c    中断模式：EXTI0/EXTI15_10 + NVIC + 中断服务函数
│   └── app_polling.c      循环模式：while(1) 里 KEY_Scan 扫按键（对比用）
├── Key/bsp_key.c/.h       按键底层：20ms 消抖 + 等松手（循环模式用）
├── beep/bsp_beep.c/.h     蜂鸣器：PA8 高/低 + BEEP_Toggle()
├── Led/bsp_led.c/.h       LED：PB5/PB0/PB1 低电平点亮 + LED_Toggle()
├── USART/bsp_usart.c/.h   串口：USART1 初始化 + 发字符串 + 轮询回显（本次新增）
├── SysTick/bsp_delay.c/.h SysTick 查询式 Delay_ms（72MHz），供循环模式消抖使用
├── stm32f10x_conf.h       标准库裁剪配置：决定 #include 哪些外设头文件
└── stm32f10x_it.c/.h      中断服务函数模板（本工程的中断函数写在 app_interrupt.c）
```

按"职责"分文件而不是按引脚数量：`main.c` 一行寄存器操作都没有，只把控制权交给选中的模式；
`bsp_beep.c` 只管 PA8，`bsp_led.c` 只管 PB0/PB1/PB5；
`app_interrupt.c` / `app_polling.c` 只管"怎么发现按键被按下"这一件事。
这样换引脚、换检测方式都只改一个文件。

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

1. `main.c` —— 先弄清整体骨架：初始化 + 把控制权交给模式
2. `App/app_mode.h` —— 看模式开关，理解"为什么两个模式只能二选一"
3. `App/app_interrupt.c` —— **本次重点**：AFIO 时钟 → 引脚映射 EXTI → NVIC → 中断服务函数，四步走
4. `App/app_polling.c` —— 对比用，就是老式 while(1) 轮询
5. `bsp_usart.h` / `bsp_usart.c` —— **本次新增**：串口 TX/RX 引脚、8N1、轮询回显怎么写
6. `bsp_key.h`、`bsp_beep.h`、`bsp_led.h` —— 看引脚宏，理解"高电平有效/低电平点亮"这组相反极性
7. `bsp_key.c` 的 `KEY_Scan()` —— 循环模式的消抖：为什么必须消抖、为什么必须等松手
8. `bsp_beep.c` / `bsp_led.c` —— 重点看 `Toggle()` 为什么读输出寄存器
9. `bsp_delay.c` —— 最后看，SysTick 的 72000 怎么算出来的

**几个初学者最常卡住的概念，代码里都有就地解释**：

- 为什么每个 `Config()` 第一句都要 `RCC_APB2PeriphClockCmd`（不开时钟写寄存器无效）
- 推挽输出（`Out_PP`）与浮空输入（`IN_FLOATING`）分别是什么意思
- 按键消抖为什么是 20ms，`KEY_Scan` 第三段那个空 `while` 为什么不能删
- `BEEP_Toggle()` 为什么读 `GPIO_ReadOutputDataBit` 而不是读引脚电平
- `LED_On()` 里为什么调的却是 `GPIO_ResetBits`（清 0 = 低电平 = 亮）

## 三、关键实现说明

### 为什么不需要定时器

- **蜂鸣器**：板载是**有源蜂鸣器**（规格书 P344/P432 明确：内部带振荡电路，加电压就响）。
  引脚给高电平它就一直响，给低就停，**不需要 PWM 也不需要计时**。这也是为什么本工程
  能用"再按一次就停"的最简写法实现。
- **LED**：推挽输出高/低即可，静态点亮同样不需要定时器。
- 时间等待只有 20ms 按键消抖，两种模式的实现不同：
  - **中断模式（默认）**：`app_interrupt.c` 里的 `APP_SoftwareDelayMs()`，**纯软件空循环**数圈数，
    既不用 TIM 也不用 SysTick，最严格地满足"不用定时器"。
  - **循环模式**：`KEY_Scan()` 用 Cortex-M3 内核自带的 SysTick 查询标志位（不开中断），
    不属于片上外设定时器。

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

`main()` 里初始化后显式调用 `LED_AllOff()` 和 `BEEP_OFF()`，保证上电是"灯灭、静音"，
不依赖引脚复位后的默认电平。

## 四、编译（Keil5）

打开工程：`Project\RVMDK（uv4）\iSO-STM32.uvprojx`，按 F7 编译，
输出在 `Output\Hex_ZH.hex`（该目录不入库，编译时自动创建）。

本次已在 Keil 5.36 / ARMCC V5.06 下编译通过：**0 Error, 0 Warning**。
默认中断模式：Code 2628 / RO 336 / RW 20 / ZI 1028；切到循环模式：Code 2148 / RO 336 / RW 40 / ZI 1024
（循环版小一些，因为它不带 EXTI/NVIC 初始化代码；两版都含串口代码，所以比加串口前的 1852/1372 大了一块）。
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

- 上电：LED 灭，蜂鸣器静音。
- 按 **K1**：三色 LED 点亮（偏白）；再按一次熄灭。可反复。
- 按 **K2**：蜂鸣器持续鸣叫；再按一次停止。可反复。
- 按住不放只切换一次：中断模式在中断函数里等松手，循环模式由 `KEY_Scan()` 等松手。
- 两种模式对外现象完全一致，区别只在"怎么发现按键被按下"——这正是对比的目的。
- 按 **RESET**：串口助手收到一行 `USART1 ready...`；之后发什么就回什么，和按键互不影响。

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
