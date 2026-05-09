//-----------------------------------------------------------------
// 程序描述: 
//	AD603AGC模块V1.0_STM32部分测试程序
// 作    者: 凌智电子
// 开始日期: 2018-05-04
// 完成日期: 2018-05-04
// 修改日期:
// 版    本: V1.0
//   - V1.0: 初步模板
// 调试工具: 凌智STM32F103核心板V2.2、LZE_ST LINK2、LCD1602液晶屏
// 说    明:
//	 AGC模块AD603_V1.0设置说明：
//	   (1)可更改需要设置的最大输出电压值MAX_Voltage, 最小输出电压值MIN_Voltage以及电压步进值SBS_Voltage
//     (2)初始化输出幅值为100mV,默认最大输出电压值1000mV, 最小输出电压值100mV, 步进电压为100mV
//     (3)增益控制可能有些误差, 可自行校准（具体内容查看95-98行内容）
//     (4)硬件连接:模块中的DA_in连接到开发板的DAC通道2--PA5
//	 AGC模块AD603_V1.0按键控制说明：
//     'K1'键 ：每按一次，增益按照一定的值(步进SBS_Voltage)加上去，再按'K3'键，则设置生效
//     'K2'键 ：每按一次，增益按照一定的值(步进SBS_Voltage)减下去，再按'K3'键，则设置生效
//     'K3'键 ：确认设置好的增益，并且即时生效.
//-----------------------------------------------------------------

//-----------------------------------------------------------------
// 头文件包含
#include <stm32f10x.h>
#include "CharLCD.h"
#include "DAC.h"
#include "key.h"
#include "Delay.h"
#include "PeripheralInit.h"
#include "stdio.h"

//-----------------------------------------------------------------
// 函数原型声明
void ShowMessage(void);			// 显示输出电压值信息
u8 FirstShow=0;
u16 Voltage =100;						// DA输出的模拟电压

//-----------------------------------------------------------------
// 宏定义
#define MIN_Voltage (100)  	// 可设置的最小输出电压值
#define MAX_Voltage (1000)  // 可设置的最大输出电压值
#define SBS_Voltage  100    // 输出电压步进值

//-----------------------------------------------------------------
// 主程序
//-----------------------------------------------------------------
int main(void)
{
	u8 KeyValue=0xff;								// 按键值, 默认无键按下
	u8 cnt=RESET;													
	u8 FinishFlag=RESET;
	u16 Digital=0;									// 送DA中数字量
  u16 Vol;	

	
	PeripheralInit();								// 外设初始化
	ShowMessage();									// 界面初始化
	FirstShow++;										

	while(1)
	{
		KeyValue = Key_Scan();        	// 得到键值
		if(KeyValue!=0xff||!cnt)    		// 有键按下
		{
			switch(KeyValue)          		// 判断
			{
				// K1按键
				case 1:  if(Voltage+SBS_Voltage<=MAX_Voltage) Voltage+=SBS_Voltage;               // 加键
									else
									{           
										WriteString(2,1,"MAX Volt IS OVER");           // 显示出错信息 
										Voltage=MAX_Voltage;										       // 设置最大输出电压值
										Delay_1ms(255);Delay_1ms(255);Delay_1ms(255);Delay_1ms(255);
										WriteString(2,1,"                ");		       // 清空第二行												
									}break; 
				// K2按键									
				case 2:  if(Voltage-SBS_Voltage>=MIN_Voltage) Voltage-=SBS_Voltage;               // 减键
									else
									{
										WriteString(2,1,"MIN Volt IS OVER");           // 显示出错信息 
										Voltage=MIN_Voltage;                           // 设置最小输出电压值
										Delay_1ms(255);Delay_1ms(255);Delay_1ms(255);Delay_1ms(255);
										WriteString(2,1,"                ");		       // 清空第二行										
									}break; 
				default:  ;break;
			}
			ShowMessage();          								 // 更新信息
			if(KeyValue==1||KeyValue==2)         		 // 加或减
			{
				FinishFlag=SET;
			}			
			if(!cnt||(KeyValue==3&&FinishFlag))      // 确认键
			{
				cnt=SET;
				FinishFlag=RESET;
				Vol=Voltage;
				// AGC控制原理可知输出波形峰峰值应该为DA控制电压的2倍关系.本程序液晶显示和模块输出满足2倍关系。
				// 如果要让液晶显示和模块输出相等只要应用改用公式：  Vol=Voltage/2;
				//    每个模块存在增益误差，由其他增益电路引起，如存在电阻精度，DA精确等等问题,
				//    所以其公式得到电压存在细微偏差.也可由曲线拟合方式得到具体公式，如下所示：	    
//				if(Voltage==100)											 // 曲线拟合公式
//					Vol=Voltage+10;
//				else
//					Vol=Voltage+18;         		 

				
				Digital=Vol*4095/VREF;
				DAC_SetChannel2Data(DAC_Align_12b_R, Digital);     //写入DAC通道2
			}
			if(KeyValue==4&&FinishFlag)              // 取消键
				FinishFlag=RESET;
		}
	}
}


//-----------------------------------------------------------------------------
// void ShowMessage(void)
//-----------------------------------------------------------------------------
//
// 函数功能: 显示信息
// 入口参数: 无
// 返回参数: 无
// 全局变量: 无
// 调用模块: 无     
// 注意事项: 
//-----------------------------------------------------------------------------
void ShowMessage(void)
{
	char strtemp[20];
	
	if(!FirstShow)
	{
		// 显示提示符
		WrCLcdC(0x01);						              // 清屏
		Delay_50ms(10);						   						// 延时0.5s
		WrCLcdC(0x06);													// 设置LCM输入方式:读写操作后AC自增1
		Wr_In1();							      						// 第一行显示AD603_TEST	
		Wr_In2();							      						// 第二行显示Welcome to use!											
		Delay_50ms(40);													// 延时2s
	  WriteString(2,1,"                ");		// 清空第二行
	}
	Delay_50ms(2);														// 延时0.1s
	sprintf(strtemp,"Voltage: %dmV  ",Voltage);
	WriteString(2,1,strtemp);                 // 显示输出电压值信息
}

// End Of File
//-----------------------------------------------------------------
