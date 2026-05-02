/**
 * @file ads1220.h
 * @brief ADS1220 24位精密模数转换芯片驱动程序头文件
 * @details
 * 该驱动程序仅处理 ADS1220 协议本身。
 * 所有 STM32 管脚、EXTI、DMA 与 SPI/UART 外设配置均由 CubeMX 生成代码负责。
 */

#ifndef ADS1220_H
#define ADS1220_H

#include "main.h"
#include "spi.h"

/* ========== ADS1220 命令字定义 ========== */
#define ADS1220_RESET       0x06U    /* 重置芯片 */
#define ADS1220_START       0x08U    /* 启动转换 */
#define ADS1220_POWERDOWN   0x02U    /* 关闭芯片 */
#define ADS1220_RDATA       0x10U    /* 读取数据命令 */
#define ADS1220_RREG        0x20U    /* 读取寄存器命令 */
#define ADS1220_WREG        0x40U    /* 写入寄存器命令 */

/* 这些别名直接映射到 CubeMX 生成的 main.h 宏。 */
#define ADS1220_CS_GPIO_Port CS_GPIO_Port
#define ADS1220_CS_Pin       CS_Pin
#define ADS1220_DRDY_GPIO_Port DRDY_GPIO_Port
#define ADS1220_DRDY_Pin       DRDY_Pin

/* ========== ADS1220 句柄结构体 ========== */
/**
 * @struct ADS1220_HandleTypeDef
 * @brief ADS1220 设备句柄，管理与芯片相关的所有信息
 */
typedef struct {
    SPI_HandleTypeDef *spi;              /* SPI 接口指针 */
    volatile uint8_t dma_busy;           /* DMA 传输忙标志：0=空闲，1=正在传输 */
    volatile uint8_t sample_ready;       /* 采样数据就绪标志：0=未就绪，1=已就绪 */
    uint8_t tx_buffer[4];                /* 发送缓冲区（命令+填充数据）：[CMD][DUMMY][DUMMY][DUMMY] */
    uint8_t rx_buffer[4];                /* 接收缓冲区（状态+数据）：[STATUS][MSB][MID][LSB] */
    int32_t latest_sample;               /* 最新采样值（24位有符号整数扩展为32位） */
} ADS1220_HandleTypeDef;

/* ========== 公共 API 函数声明 ========== */

/**
 * @brief 初始化 ADS1220 芯片
 * @param hads1220 指向 ADS1220 句柄的指针
 * @return HAL_OK 成功；HAL_ERROR 失败
 */
HAL_StatusTypeDef ADS1220_Init(ADS1220_HandleTypeDef *hads1220);

/**
 * @brief 使用 DMA 发起一次采样数据读取
 * @details 此函数启动 SPI DMA 传输来读取 ADS1220 的最新采样值
 * @param hads1220 指向 ADS1220 句柄的指针
 * @return HAL_OK 成功；HAL_ERROR 参数无效；HAL_BUSY DMA 已在传输中
 */
HAL_StatusTypeDef ADS1220_RequestSampleDMA(ADS1220_HandleTypeDef *hads1220);

/**
 * @brief 阻塞读取 ADS1220 配置寄存器
 * @param hads1220 指向 ADS1220 句柄的指针
 * @param start_register 起始寄存器地址（0-3）
 * @param register_count 读取寄存器数量（1-4）
 * @param data 读回数据缓冲区
 * @return HAL_OK 成功；HAL_ERROR 或 HAL_BUSY 失败
 */
HAL_StatusTypeDef ADS1220_ReadRegisters(ADS1220_HandleTypeDef *hads1220,
                                        uint8_t start_register,
                                        uint8_t register_count,
                                        uint8_t *data);

/**
 * @brief SPI DMA 传输完成回调函数
 * @details 在 SPI DMA 传输完成中断服务程序中调用此函数
 * @param hads1220 指向 ADS1220 句柄的指针
 */
void ADS1220_OnSpiTransferComplete(ADS1220_HandleTypeDef *hads1220);

/**
 * @brief SPI DMA 传输错误回调函数
 * @details 在 SPI DMA 传输出错中断服务程序中调用此函数
 * @param hads1220 指向 ADS1220 句柄的指针
 */
void ADS1220_OnSpiTransferError(ADS1220_HandleTypeDef *hads1220);

#endif