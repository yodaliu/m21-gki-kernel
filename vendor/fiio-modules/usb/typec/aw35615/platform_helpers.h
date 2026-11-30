/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __AW_PLATFORM_HELPERS_H_
#define __AW_PLATFORM_HELPERS_H_

#include "aw35615_global.h"

#define RETRIES_I2C		 (3) /* Number of retries for I2C reads/writes */

#define REG_RD_ACCESS		(1 << 0)
#define REG_WR_ACCESS		(1 << 1)
#define AW35615_REG_MAX		(0x44)

typedef enum {
	SET_VOUT_0000MV = 0,      // 0V
	SET_VOUT_5000MV = 5000,   // 5V
	SET_VOUT_9000MV = 9000,   // 9V
	SET_VOUT_12000MV = 12000, // 12V
	SET_VOUT_15000MV = 15000, // 15V
	SET_VOUT_20000MV = 20000, // 20V
} SET_VOUT_MV;

/**
 * Events that platform uses to notify modules listening to the events.
 * The subscriber to event signal can subscribe to individual events or
 * a event in group.
 */
typedef enum {
	CC1_ORIENT			= 0x1,
	CC2_ORIENT			= 0x2,
	CC_AUDIO_ORIENT		= 0x3,
	CC_NO_ORIENT		= 0x4,
	CC_AUDIO_OPEN		= 0x5,
	CC_ORIENT_ALL		= CC1_ORIENT | CC2_ORIENT | CC_NO_ORIENT,
	PD_NEW_CONTRACT		= 0x8,
	PD_NO_CONTRACT		= 0x9,
	PD_CONTRACT_ALL		= PD_NEW_CONTRACT | PD_NO_CONTRACT,
	PD_STATE_CHANGED	= 0xa,
	ACC_UNSUPPORTED		= 0xb,
	BIST_DISABLED		= 0xc,
	BIST_ENABLED		= 0xd,
	BIST_ALL			= BIST_ENABLED | BIST_DISABLED,
	ALERT_EVENT			= 0x10,
	POWER_ROLE			= 0x11,
	DATA_ROLE			= 0x12,
	AUDIO_ACC			= 0x13,
	CUSTOM_SRC			= 0x14,
	VBUS_OK				= 0x15,
	VBUS_DIS			= 0x16,
	WATERPROOFING		= 0x17,
	CC1_AND_CC2			= 0x18,
	LPD_NOTICE			= 0x19,
	EVENT_ALL			= 0xFF,
} Events_t;

AW_BOOL aw_request_pr_swap(void);
AW_BOOL aw_request_dr_swap(void);
AW_S32 aw_InitializeGPIO(void);
AW_BOOL aw_GPIO_Get_IntN(void);
void aw_GPIO_Cleanup(void);
int DeviceWrite(Port_t *port, AW_U8 reg_addr, AW_U8 length, AW_U8 *data);
int DeviceRead(Port_t *port, AW_U8 reg_addr, AW_U8 length, AW_U8 *data);
void aw_Delay10us(AW_U32 delay10us);
void platform_delay_10us(AW_U32 delayCount);
AW_BOOL platform_get_device_irq_state(AW_U8 port);
void platform_set_pps_voltage(AW_U8 port, AW_U32 mv);
AW_U16 platform_get_pps_voltage(AW_U8 port);
void platform_set_pps_current(AW_U8 port, AW_U32 ma);
#ifdef AW_HAVE_DP
AW_BOOL platform_dp_enable_pins(AW_BOOL enable, AW_U32 config);
void platform_dp_status_update(AW_U32 status);
#endif
void aw_Sysfs_Init(void);
AW_BOOL aw_set_pdo(AW_U16 pdo_num, AW_U16 pdo_cur);
AW_BOOL aw_set_apdo(AW_U16 apdo_vol, AW_U16 apdo_cur);
void aw_InitializeCore(void);
AW_BOOL aw_IsDeviceValid(struct aw35615_chip *chip);
void aw_InitChipData(void);
AW_S32 aw_EnableInterrupts(void);
void aw_StartTimer(struct hrtimer *timer, AW_U32 time_ms);
void aw_StopTimer(struct hrtimer *timer);
AW_U64 get_system_time_ms(void);
void aw_pdo_set_show(int i, AW_U32 *Voltage, AW_U32 *MaxCurrent);
void handle_core_event(AW_U32 event, AW_U8 portId, void *usr_ctx, void *app_ctx);
void aw35615_init_event_handler(void);

#endif  // __AW_PLATFORM_HELPERS_H_
