# ADS1220 驱动程序实现指南

## 📋 驱动概述

ADS1220 是一款 24 位精密 ADC（模数转换器）芯片，此驱动程序使用 STM32 的 **SPI + DMA** 机制与其通信。

## 🏗️ 整体架构

```
主程序（main.c）
    ↓
轮询 DRDY（数据就绪）
    ↓
发起 ADS1220_RequestSampleDMA()
    ↓
DMA 自动传输 4 字节数据
    ↓
中断触发 ADS1220_OnSpiTransferComplete()
    ↓
解码采样值并更新状态
```

## 🔧 主要功能模块

### 1. **GPIO 管理**
- **ADS1220_InitGpio()**：初始化两个关键引脚
  - **CS（片选）**：输出，推挽，初始为 1（未选中）
  - **DRDY（数据就绪）**：输入，监测芯片数据完成信号

### 2. **SPI 通信控制**
- **ADS1220_Select()**：拉低 CS（选中芯片）
- **ADS1220_Deselect()**：拉高 CS（释放芯片）
- 确保 SPI 总线独占访问

### 3. **命令与寄存器配置**
- **ADS1220_WriteCommand()**：发送单字节命令
  - `0x06` - RESET（复位）
  - `0x08` - START（启动转换）
  - `0x02` - POWERDOWN（断电）
  - `0x10` - RDATA（读数据）

- **ADS1220_WriteRegisters()**：配置 4 个寄存器
  ```
  REG0 (0x00): 基本配置
  REG1 (0x14): 转换模式、数据速率
  REG2 (0xE0): 偏置补偿、增益等级
  REG3 (0x00): 参考电源配置
  ```

### 4. **数据解码**
- **ADS1220_DecodeSample()**：24 位补码转换
  ```
  输入：[状态字节][MSB][MID][LSB]
  输出：32 位有符号整数
  
  处理步骤：
  1. 组合三字节：(MSB << 16) | (MID << 8) | LSB
  2. 检查符号位（第 23 位）
  3. 若为负数，补符号扩展（第 31-24 位填充 1）
  ```

### 5. **初始化流程**
```c
ADS1220_Init():
  ✓ 参数检查
  ✓ GPIO 初始化
  ✓ 延迟 5ms（稳定）
  ✓ 发送 RESET 命令
  ✓ 延迟 5ms
  ✓ 写入 4 字节寄存器配置
  ✓ 发送 START 命令启动转换
```

### 6. **DMA 异步采样**
```c
ADS1220_RequestSampleDMA():
  ✓ 检查 DMA 不忙
  ✓ 准备发送缓冲：[0x10][0xFF][0xFF][0xFF]
  ✓ 拉低 CS 选中芯片
  ✓ 启动 SPI DMA 双向传输（4 字节）
  ✓ 返回控制权给主程序（非阻塞）
  
  DMA 完成中断处理：
  ↓
  ADS1220_OnSpiTransferComplete():
    ✓ 拉高 CS 释放芯片
    ✓ 解码接收数据
    ✓ 清除 DMA 忙标志
    ✓ 设置数据就绪标志
```

### 7. **数据就绪监测**
- **ADS1220_IsDataReady()**：检查 DRDY 引脚
  ```
  读取 DRDY 电平
  ├─ 低电平 (0) → 返回 1（数据就绪）
  └─ 高电平 (1) → 返回 0（未就绪）
  ```

### 8. **错误处理**
- **ADS1220_OnSpiTransferError()**：DMA 传输出错
  ```
  ✓ 拉高 CS 释放芯片
  ✓ 清除 DMA 忙标志（允许重试）
  ```

## 📊 数据结构

```c
typedef struct {
    SPI_HandleTypeDef *spi;      // SPI 接口
    GPIO_TypeDef *cs_port;       // CS 端口
    uint16_t cs_pin;             // CS 引脚
    GPIO_TypeDef *drdy_port;     // DRDY 端口
    uint16_t drdy_pin;           // DRDY 引脚
    volatile uint8_t dma_busy;   // DMA 忙标志（原子操作）
    volatile uint8_t sample_ready;// 数据就绪标志（原子操作）
    uint8_t tx_buffer[4];        // SPI 发送缓冲
    uint8_t rx_buffer[4];        // SPI 接收缓冲
    int32_t latest_sample;       // 最新采样值
} ADS1220_HandleTypeDef;
```

## 🔄 典型工作流程

### 初始化阶段（一次性）
```c
ADS1220_HandleTypeDef ads1220;
ads1220.spi = &hspi1;
ads1220.cs_port = GPIOB;
ads1220.cs_pin = GPIO_PIN_0;
ads1220.drdy_port = GPIOB;
ads1220.drdy_pin = GPIO_PIN_1;

if (ADS1220_Init(&ads1220) != HAL_OK) {
    // 初始化失败处理
}
```

### 循环采样阶段（主循环）
```c
while (1) {
    // 检查数据是否就绪（DRDY 低电平）
    if (ADS1220_IsDataReady(&ads1220)) {
        // 发起 DMA 读取
        if (ADS1220_RequestSampleDMA(&ads1220) == HAL_OK) {
            // DMA 启动成功，将在中断中处理
        }
    }
    
    // 检查是否有新数据到达
    if (ads1220.sample_ready) {
        int32_t value = ads1220.latest_sample;
        ads1220.sample_ready = 0;  // 清除标志
        
        // 处理采样值...
        // 如转换为电压、USART 输出等
    }
}
```

### 中断回调（HAL_SPI 中断）
```c
// 在 stm32h7xx_it.c 中
void DMA1_Stream0_IRQHandler(void)  // 假设 SPI RX 使用此 DMA
{
    HAL_DMA_IRQHandler(&hdma_spi1_rx);
}

// 在用户回调中
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI1) {
        ADS1220_OnSpiTransferComplete(&ads1220);
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI1) {
        ADS1220_OnSpiTransferError(&ads1220);
    }
}
```

## 📌 关键设计考虑

### 1. **非阻塞设计**
- 使用 DMA 不阻塞主程序
- 标志位（`dma_busy`, `sample_ready`）协调状态
- 中断驱动采样完成处理

### 2. **24 位→32 位转换**
- ADS1220 输出 24 位补码数据
- 驱动自动扩展至 32 位有符号整数
- 便于后续运算（无需手动符号扩展）

### 3. **SPI 协议遵循**
```
写命令：MCU → 芯片
  CS ↓ → [命令] → CS ↑

读数据：MCU ↔ 芯片（全双工）
  CS ↓ → [命令][DUMMY×3] ← [状态][MSB][MID][LSB] → CS ↑
```

### 4. **时序约束**
- 复位后需 5ms 延迟
- GPIO 初始化后需 5ms 稳定时间
- DMA 传输期间 CS 必须保持低电平

## 🚀 使用建议

1. **缓冲读取**：主程序应定期读取 `latest_sample` 和 `sample_ready`
2. **错误恢复**：DMA 出错时自动清除 `dma_busy`，允许重试
3. **中断优先级**：确保 SPI DMA 中断优先级适当
4. **电源管理**：长期不用时调用 `ADS1220_WriteCommand(..., ADS1220_POWERDOWN)`

## 📝 配置示例

| 参数 | 值 | 说明 |
|------|-----|------|
| SPI 速率 | 1MHz+ | 推荐 10MHz |
| 模式 | SPI Mode 1 | CPOL=0, CPHA=1 |
| 数据宽度 | 8 位 | 字节传输 |
| DMA | 全双工 | RX/TX 同步 |
| CS 极性 | 低有效 | 正常 GPIO |
| DRDY 极性 | 低有效 | 数据就绪时拉低 |

