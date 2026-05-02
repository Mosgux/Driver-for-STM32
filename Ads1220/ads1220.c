/**
 * @file ads1220.c
 * @brief ADS1220 24位精密 ADC 芯片驱动程序实现
 * @details
 * 该驱动程序使用 STM32 的 SPI 和 DMA 功能与 ADS1220 通信。
 * 采用 DMA 传输提高采样效率，支持中断回调处理。
 * 
 * 工作流程：
 *   1. 初始化：寄存器配置 + 启动连续转换
 *   2. DRDY 下降沿 EXTI 由应用层捕获
 *   3. 应用层发起 DMA 读取操作
 *   4. DMA 完成中断处理采样值并更新状态
 */

#include "ads1220.h"

/* ========== SPI 片选控制 ========== */

/**
 * @brief 选中 ADS1220（拉低 CS 引脚）
 * @details 片选信号为低有效，拉低时芯片开始接收数据
 * @param hads1220 设备句柄指针
 */
static void ADS1220_Select(const ADS1220_HandleTypeDef *hads1220)
{
    (void)hads1220;
    HAL_GPIO_WritePin(ADS1220_CS_GPIO_Port, ADS1220_CS_Pin, GPIO_PIN_RESET);
}

/**
 * @brief 取消选中 ADS1220（拉高 CS 引脚）
 * @details 片选信号为低有效，拉高时芯片释放 SPI 总线
 * @param hads1220 设备句柄指针
 */
static void ADS1220_Deselect(const ADS1220_HandleTypeDef *hads1220)
{
    (void)hads1220;
    HAL_GPIO_WritePin(ADS1220_CS_GPIO_Port, ADS1220_CS_Pin, GPIO_PIN_SET);
}

/* ========== 数据解码 ========== */

/**
 * @brief 从 SPI 接收缓冲区解码采样值
 * @details 
 * ADS1220 返回的 24 位采样数据在 4 字节响应中：
 *   [Byte 0]     - 状态字节（忽略）
 *   [Byte 1-3]   - 24 位采样数据（MSB-MID-LSB）
 * 
 * 数据格式：24 位补码格式，需要符号扩展至 32 位
 * 处理步骤：
 *   1. 将三个字节组合成 24 位值
 *   2. 检查第 23 位（符号位），若为 1 表示负数
 *   3. 对负数进行符号扩展（第 31-24 位填充为 1）
 * 
 * @param buffer 指向 4 字节接收缓冲区
 * @return 解码后的 32 位有符号整数采样值
 */
static int32_t ADS1220_DecodeSample(const uint8_t *buffer)
{
    int32_t value;

    /* 将三字节数据组合成 32 位值 */
    value = ((int32_t)buffer[1] << 16) | ((int32_t)buffer[2] << 8) | buffer[3];
    
    /* 检查第 23 位（24 位补码的符号位）是否为 1 */
    if ((value & 0x00800000L) != 0) {
        /* 若符号位为 1（负数），进行符号扩展：第 31-24 位补 1 */
        value |= 0xFF000000L;
    }

    return value;
}

/* ========== 命令与寄存器操作 ========== */

/**
 * @brief 向 ADS1220 发送单字节命令
 * @details 
 * 基本的 SPI 命令协议：
 *   1. 拉低 CS（选中芯片）
 *   2. 通过 SPI 发送命令字节
 *   3. 拉高 CS（释放芯片）
 * 
 * 常用命令：
 *   - 0x06: RESET（重置）
 *   - 0x08: START（启动转换）
 *   - 0x02: POWERDOWN（断电）
 * 
 * @param hads1220 设备句柄指针
 * @param command 命令字节
 * @return HAL_OK 成功；HAL_ERROR 传输失败
 */
static HAL_StatusTypeDef ADS1220_WriteCommand(ADS1220_HandleTypeDef *hads1220, uint8_t command)
{
    HAL_StatusTypeDef status;

    ADS1220_Select(hads1220);
    /* 发送单字节命令，阻塞等待完成 */
    status = HAL_SPI_Transmit(hads1220->spi, &command, 1, HAL_MAX_DELAY);
    ADS1220_Deselect(hads1220);

    return status;
}

/**
 * @brief 向 ADS1220 写入配置寄存器
 * @details 
 * ADS1220 有 4 个配置寄存器（0-3），每个 8 位。
 * 写入协议：
 *   Byte 0: WREG 命令 (0x40) + 寄存器地址 + 数量编码
 *           Command = WREG | ((start_register << 2) | (count - 1))
 *   Byte 1+: 要写入的寄存器数据
 * 
 * 例如：写入从寄存器 0 开始的 4 个字节
 *   Command = 0x40 | ((0 << 2) | (4-1)) = 0x43
 * 
 * @param hads1220 设备句柄指针
 * @param start_register 起始寄存器号（0-3）
 * @param register_count 要写入的寄存器个数（1-4）
 * @param data 指向寄存器数据的指针
 * @return HAL_OK 成功；HAL_ERROR 传输失败
 */
static HAL_StatusTypeDef ADS1220_WriteRegisters(ADS1220_HandleTypeDef *hads1220,
                                                uint8_t start_register,
                                                uint8_t register_count,
                                                const uint8_t *data)
{
    HAL_StatusTypeDef status;
    uint8_t tx_buffer[5] = {0};
    uint8_t index;

    /* 构造 WREG 命令字节 */
    tx_buffer[0] = ADS1220_WREG | (((start_register << 2) & 0x0CU) | ((register_count - 1U) & 0x03U));
    for (index = 0U; index < register_count; index++) {
        tx_buffer[index + 1U] = data[index];
    }

    ADS1220_Select(hads1220);
    status = HAL_SPI_Transmit(hads1220->spi,
                              tx_buffer,
                              (uint16_t)(register_count + 1U),
                              HAL_MAX_DELAY);
    ADS1220_Deselect(hads1220);

    return status;
}

HAL_StatusTypeDef ADS1220_ReadRegisters(ADS1220_HandleTypeDef *hads1220,
                                        uint8_t start_register,
                                        uint8_t register_count,
                                        uint8_t *data)
{
    HAL_StatusTypeDef status;
    uint8_t command;
    uint8_t tx_buffer[5] = {0};
    uint8_t rx_buffer[5] = {0};
    uint8_t index;

    if ((hads1220 == NULL) || (hads1220->spi == NULL) || (data == NULL)) {
        return HAL_ERROR;
    }

    if ((register_count == 0U) || (register_count > 4U)) {
        return HAL_ERROR;
    }

    if (hads1220->dma_busy != 0U) {
        return HAL_BUSY;
    }

    command = ADS1220_RREG | (((start_register << 2) & 0x0CU) | ((register_count - 1U) & 0x03U));
    tx_buffer[0] = command;
    for (index = 1U; index <= register_count; index++) {
        tx_buffer[index] = 0xFFU;
    }

    ADS1220_Select(hads1220);
    status = HAL_SPI_TransmitReceive(hads1220->spi,
                                     tx_buffer,
                                     rx_buffer,
                                     (uint16_t)(register_count + 1U),
                                     HAL_MAX_DELAY);
    if (status == HAL_OK) {
        for (index = 0U; index < register_count; index++) {
            data[index] = rx_buffer[index + 1U];
        }
    }
    ADS1220_Deselect(hads1220);

    return status;
}

/* ========== 公共 API 实现 ========== */

/**
 * @brief 初始化 ADS1220 ADC 芯片
 * @details 
 * 初始化流程：
 *   1. 参数检查和状态初始化
 *   2. 发送复位命令
 *   3. 寄存器配置（4 个寄存器）
 *   4. 启动连续转换
 * 
 * 配置寄存器内容（4 字节）：
 *   REG[0]=0x00: 基本配置
 *   REG[1]=0x14: 转换模式和数据速率
 *   REG[2]=0xE0: 偏置和增益等级
 *   REG[3]=0x00: 参考电压源
 * 
 * @param hads1220 指向 ADS1220 句柄的指针
 * @return HAL_OK 初始化成功；HAL_ERROR 初始化失败
 */
HAL_StatusTypeDef ADS1220_Init(ADS1220_HandleTypeDef *hads1220)
{
    /*
     * 与 JourneyXuu/ADS1220 参考仓库保持一致：
     * REG0 = 0x00: AIN0/AIN1 差分输入，PGA 使能，增益 1
     * REG1 = 0x14: 连续转换，330 SPS，正常模式，禁用温度传感器/烧毁检测
     * REG2 = 0xE0: AVDD/AVSS 作为基准，50/60Hz 抑制，PSW 关闭，IDAC 关闭
     * REG3 = 0x00: IDAC 路由关闭，DRDY 引脚仅作为数据就绪指示
     */
    static const uint8_t config[4] = {
        0x00U,
        0x14U,
        0xE0U,
        0x00U,
    };
    HAL_StatusTypeDef status;

    /* 参数检查 */
    if ((hads1220 == NULL) || (hads1220->spi == NULL)) {
        return HAL_ERROR;
    }

    hads1220->dma_busy = 0U;           /* DMA 空闲 */
    hads1220->sample_ready = 0U;       /* 采样数据未就绪 */
    hads1220->latest_sample = 0;       /* 初始采样值为 0 */

    HAL_Delay(5);

    /* 第一步：发送复位命令 */
    status = ADS1220_WriteCommand(hads1220, ADS1220_RESET);
    if (status != HAL_OK) {
        return status;
    }

    /* 等待芯片复位完成 */
    HAL_Delay(5);

    /* 第二步：配置寄存器 */
    status = ADS1220_WriteRegisters(hads1220, 0U, 4U, config);
    if (status != HAL_OK) {
        return status;
    }

    /* 第三步：启动转换 */
    return ADS1220_WriteCommand(hads1220, ADS1220_START);
}

/**
 * @brief 使用 DMA 异步读取 ADS1220 采样数据
 * @details 
 * 此函数启动一个 SPI DMA 双向传输：
 * 
 * 协议流程：
 *   1. 检查 DMA 是否空闲（dma_busy == 0），如果忙则返回 HAL_BUSY
 *   2. 准备发送缓冲：[RDATA cmd][0xFF][0xFF][0xFF]
 *      - RDATA (0x10): 读数据命令
 *      - 0xFF 为填充字节（SPI 需要同时接收和发送）
 *   3. 清空接收缓冲，准备接收数据
 *   4. 拉低 CS（选中芯片）
 *   5. 启动 SPI DMA 双向传输（4 字节）
 *   6. 传输完成后，在中断中调用 ADS1220_OnSpiTransferComplete 处理结果
 * 
 * 接收数据格式：[Status][MSB][MID][LSB]
 *   - Status: 状态字节（通常忽略）
 *   - MSB/MID/LSB: 24 位采样数据
 * 
 * @param hads1220 指向 ADS1220 句柄的指针
 * @return HAL_OK 成功启动 DMA 传输
 *         HAL_ERROR 参数无效或 SPI 指针为空
 *         HAL_BUSY DMA 已在传输中
 */
HAL_StatusTypeDef ADS1220_RequestSampleDMA(ADS1220_HandleTypeDef *hads1220)
{
    HAL_StatusTypeDef status;

    /* 参数检查 */
    if ((hads1220 == NULL) || (hads1220->spi == NULL)) {
        return HAL_ERROR;
    }

    /* 检查 DMA 是否已在进行中 */
    if (hads1220->dma_busy != 0U) {
        return HAL_BUSY;
    }

    /* 准备发送缓冲区 */
    hads1220->tx_buffer[0] = ADS1220_RDATA;  /* 发送读数据命令 */
    hads1220->tx_buffer[1] = 0xFFU;          /* 发送填充数据 */
    hads1220->tx_buffer[2] = 0xFFU;          /* 发送填充数据 */
    hads1220->tx_buffer[3] = 0xFFU;          /* 发送填充数据 */

    /* 清空接收缓冲区 */
    hads1220->rx_buffer[0] = 0U;
    hads1220->rx_buffer[1] = 0U;
    hads1220->rx_buffer[2] = 0U;
    hads1220->rx_buffer[3] = 0U;

    /* 清除数据就绪标志 */
    hads1220->sample_ready = 0U;
    
    /* 标记 DMA 为忙 */
    hads1220->dma_busy = 1U;

    /* 拉低 CS，选中芯片 */
    ADS1220_Select(hads1220);
    
    /* 启动 SPI DMA 双向传输（同时发送和接收） */
    status = HAL_SPI_TransmitReceive_DMA(hads1220->spi,
                                         hads1220->tx_buffer,
                                         hads1220->rx_buffer,
                                         4U);
    
    /* 如果 DMA 启动失败，恢复状态并释放 CS */
    if (status != HAL_OK) {
        hads1220->dma_busy = 0U;
        ADS1220_Deselect(hads1220);
    }

    return status;
}

/**
 * @brief SPI DMA 传输完成中断回调
 * @details 
 * 此函数应在 SPI DMA 传输完成中断服务程序中被调用。
 * 处理流程：
 *   1. 拉高 CS（释放芯片）
 *   2. 解码接收的 24 位采样数据
 *   3. 清除 DMA 忙标志
 *   4. 设置采样数据就绪标志
 * 
 * 用例：在 HAL_SPI_TxRxCpltCallback 中调用
 * 
 * @param hads1220 指向 ADS1220 句柄的指针
 */
void ADS1220_OnSpiTransferComplete(ADS1220_HandleTypeDef *hads1220)
{
    /* 释放芯片（拉高 CS） */
    ADS1220_Deselect(hads1220);
    
    /* 解码接收缓冲区中的采样数据 */
    hads1220->latest_sample = ADS1220_DecodeSample(hads1220->rx_buffer);
    
    /* 清除 DMA 忙标志 */
    hads1220->dma_busy = 0U;
    
    /* 设置采样数据就绪标志，表示 latest_sample 中有新数据 */
    hads1220->sample_ready = 1U;
}

/**
 * @brief SPI DMA 传输错误中断回调
 * @details 
 * 此函数应在 SPI DMA 传输错误中断服务程序中被调用。
 * 错误处理：
 *   1. 拉高 CS（释放芯片）
 *   2. 清除 DMA 忙标志（允许重新发起请求）
 * 
 * 用例：在 HAL_SPI_ErrorCallback 中调用
 * 
 * @param hads1220 指向 ADS1220 句柄的指针
 */
void ADS1220_OnSpiTransferError(ADS1220_HandleTypeDef *hads1220)
{
    /* 释放芯片（拉高 CS） */
    ADS1220_Deselect(hads1220);
    
    /* 清除 DMA 忙标志，允许重试 */
    hads1220->dma_busy = 0U;
}