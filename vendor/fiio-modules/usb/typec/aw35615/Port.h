/* SPDX-License-Identifier: GPL-2.0 */
/*******************************************************************************
 * Copyright (c) 2020-2024 Shanghai Awinic Technology Co., Ltd. All Rights Reserved
 *******************************************************************************
 * Author        : awinic
 * Date          : 2021-09-10
 * Description   : .h file function description
 * Version       : 1.0
 * Function List :
 ******************************************************************************/
#ifndef _PORT_H_
#define _PORT_H_
#include "TypeC_Types.h"
#include "PD_Types.h"
#include "aw35615_driver.h"
#ifdef AW_HAVE_VDM
#include "vdm/vdm_callbacks_defs.h"
#endif /* AW_HAVE_VDM */
#ifdef AW_HAVE_DP
#include "vdm/DisplayPort/dp.h"
#endif /* AW_HAVE_DP */
#include "modules/observer.h"
#include "modules/dpm.h"
#include "timer.h"

/* Size of Rx/Tx FIFO protocol buffers */
#define AW_PROTOCOL_BUFFER_SIZE 64

/* Number of timer objects in list */
#define AW_NUM_TIMERS 10

#ifndef NUM_PORTS
#define NUM_PORTS		(1) /* Number of ports in this system */
#endif /* NUM_PORTS */

/**
 * Current port connection state
 */
typedef enum {
	SINK = 0,
	SOURCE
} SourceOrSink;

/**
 * All state variables here for now.
 */
struct Port {
	DevicePolicy_t          *dpm;
	PortConfig_t            PortConfig;
	AW_U8                   PortID;
	AW_U8                   I2cAddr;
	DeviceReg_t             Registers;
	AW_BOOL                 TCIdle;
	AW_BOOL                 PEIdle;
	AW_U32                  Bist_Flag;
	CCTermType              CCTerm;
	CCTermType              CCTermCCDebounce;
	CCTermType              CCTermPDDebounce;
	CCTermType              CCTermPDDebouncePrevious;
	CCTermType              VCONNTerm;
	AW_BOOL                 pd_state;
	AW_BOOL                 no_clear_message;
	SourceOrSink            sourceOrSink;
	USBTypeCCurrent         SinkCurrent;
	USBTypeCCurrent         SourceCurrent;
	CCOrientation           CCPin;
	AW_BOOL                 SMEnabled;
	ConnectionState         ConnState;
	AW_U8                   TypeCSubState;
	AW_U16                  DetachThreshold;
	AW_U8                   loopCounter;
	AW_BOOL                 C2ACable;
	PolicyState_t           PolicyState;
	AW_U8                   PolicySubIndex;
	SopType                 PolicyMsgTxSop;
	AW_BOOL                 USBPDActive;
	AW_BOOL                 USBPDEnabled;
	AW_BOOL                 PolicyIsSource;
	AW_BOOL                 PolicyIsDFP;
	AW_BOOL                 PolicyHasContract;
	AW_BOOL                 isContractValid;
	AW_BOOL                 IsHardReset;
	AW_BOOL                 IsPRSwap;
	AW_BOOL                 IsVCONNSource;
	AW_BOOL                 USBPDTxFlag;
	AW_U8                   CollisionCounter;
	AW_U8                   HardResetCounter;
	AW_U8                   CapsCounter;
	sopMainHeader_t         src_cap_header;
	sopMainHeader_t         snk_cap_header;
	doDataObject_t          src_caps[7];
	doDataObject_t          snk_caps[7];
	AW_U8                   PdRevSop;
	AW_U8                   PdRevCable;
	AW_BOOL                 PpsEnabled;
	AW_BOOL                 WaitingOnHR;
	AW_BOOL                 WaitSent;
	AW_BOOL                 WaitInSReady;
	ProtocolState_t         ProtocolState;
	sopMainHeader_t         PolicyRxHeader;
	sopMainHeader_t         PolicyTxHeader;
	sopMainHeader_t         PDTransmitHeader;
	sopMainHeader_t         SrcCapsHeaderReceived;
	sopMainHeader_t         SnkCapsHeaderReceived;
	doDataObject_t          PolicyRxDataObj[7];
	doDataObject_t          PolicyTxDataObj[7];
	doDataObject_t          PDTransmitObjects[7];
	doDataObject_t          SrcCapsReceived[7];
	doDataObject_t          SnkCapsReceived[7];
	doDataObject_t          USBPDContract;
	doDataObject_t          SinkRequest;
	doDataObject_t          PartnerCaps;
	doPDO_t                 vendor_info_source[7];
	doPDO_t                 vendor_info_sink[7];
	SopType                 ProtocolMsgRxSop;
	SopType                 ProtocolMsgTxSop;
	PDTxStatus_t            PDTxStatus;
	AW_BOOL                 ProtocolMsgRx;
	AW_BOOL                 ProtocolMsgRxPending;
	AW_U8                   ProtocolTxBytes;
	AW_U8                   ProtocolTxBuffer[64];
	AW_U8                   ProtocolRxBuffer[64];
	AW_U8                   MessageIDCounter[5];
	AW_U8                   MessageID[5];
	AW_BOOL                 DoTxFlush;
	struct TimerObj         PDDebounceTimer;
	struct TimerObj         CCDebounceTimer;
	struct TimerObj         StateTimer;
	struct TimerObj         LoopCountTimer;
	struct TimerObj         PolicyStateTimer;
	struct TimerObj         ProtocolTimer;
	struct TimerObj         SwapSourceStartTimer;
	struct TimerObj         PpsTimer;
	struct TimerObj         VBusPollTimer;
	struct TimerObj         VdmTimer;
	struct TimerObj         *Timers[AW_NUM_TIMERS];
	ExtSrcCapBlock_t        SrcCapExt;
	ExtMsgState_t           ExtTxOrRx;
	ExtHeader_t             ExtTxHeader;
	ExtHeader_t             ExtRxHeader;
	AW_BOOL                 ExtWaitTxRx;
	AW_U16                  ExtChunkOffset;
	AW_U8                   ExtMsgBuffer[260];
	AW_U8                   ExtChunkNum;
	VdmDiscoveryState_t     AutoVdmState;
	VdmManager              vdmm;
	PolicyState_t           vdm_next_ps;
	PolicyState_t           originalPolicyState;
	SvidInfo                core_svid_info;
	SopType                 VdmMsgTxSop;
	doDataObject_t          vdm_msg_obj[7];
	AW_U32                  my_mode;
	AW_U32                  vdm_msg_length;
	AW_BOOL                 sendingVdmData;
	AW_BOOL                 VdmTimerStarted;
	AW_BOOL                 vdm_timeout;
	AW_BOOL                 vdm_expectingresponse;
	AW_BOOL                 svid_enable;
	AW_BOOL                 mode_enable;
	AW_BOOL                 mode_entered;
	AW_BOOL                 AutoModeEntryEnabled;
	AW_S32                  AutoModeEntryObjPos;
	AW_S16                  svid_discvry_idx;
	AW_BOOL                 svid_discvry_done;
	AW_U16                  my_svid;
	AW_U16                  discoverIdCounter;
	AW_BOOL                 cblPresent;
	CableResetState_t       cblRstState;
	DisplayPortData_t       DisplayPortData;
};

/**
 * @brief Initializes the port structure and state machine behaviors
 *
 * Initializes the port structure with default values.
 * Also sets the i2c address of the device and enables the TypeC state machines.
 *
 * @param port Pointer to the port structure
 * @param i2c_address 8-bit value with bit zero (R/W bit) set to zero.
 * @return None
 */
void PortInit(Port_t *port);

/**
 * @brief Set the next Type-C state.
 *
 * Also clears substate and logs the new state value.
 *
 * @param port Pointer to the port structure
 * @param state Next Type-C state
 * @return None
 */
void SetTypeCState(Port_t *port, ConnectionState state);
/* @brief Set the next Policy Engine state.
 *
 * Also clears substate and logs the new state value.
 *
 * @param port Pointer to the port structure
 * @param state Next Type-C state
 * @return None
 */
void SetPEState(Port_t *port, PolicyState_t state);

/**
 * @brief Revert the ports current setting to the configured value.
 *
 * @param port Pointer to the port structure
 * @return None
 */
void SetConfiguredCurrent(Port_t *port);

/* Forward Declarations */
void SetPortDefaultConfiguration(Port_t *port);
void InitializeRegisters(Port_t *port);
void InitializeTypeCVariables(Port_t *port);
void InitializeEfuseRetry(Port_t *port);
void InitializePDProtocolVariables(Port_t *port);
void InitializePDPolicyVariables(Port_t *port);
#endif /* _PORT_H_ */
