// SPDX-License-Identifier: GPL-2.0
/*******************************************************************************
 * Copyright (c) 2020-2024 Shanghai Awinic Technology Co., Ltd. All Rights Reserved
 *******************************************************************************
 * Author        : awinic
 * Date          : 2021-12-17
 * Description   : .C file function description
 * Version       : 1.0
 * Function List :
 ******************************************************************************/
#include "vendor_info.h"
#include "PD_Types.h"
#include "aw35615_global.h"

void VIF_InitializeSrcCaps(doDataObject_t *src_caps)
{
	AW_U8 i;
	doDataObject_t gSrc_caps[7] = {
		/* macro expects index starting at 1 and type */
		CREATE_SUPPLY_PDO_FIRST(1),
		CREATE_SUPPLY_PDO(2, Src_PDO_Supply_Type2),
		CREATE_SUPPLY_PDO(3, Src_PDO_Supply_Type3),
		CREATE_SUPPLY_PDO(4, Src_PDO_Supply_Type4),
		CREATE_SUPPLY_PDO(5, Src_PDO_Supply_Type5),
		CREATE_SUPPLY_PDO(6, Src_PDO_Supply_Type6),
		CREATE_SUPPLY_PDO(7, Src_PDO_Supply_Type7),
	};

	for (i = 0; i < 7; ++i)
		src_caps[i].object = gSrc_caps[i].object;
}
void VIF_InitializeSnkCaps(doDataObject_t *snk_caps)
{
	AW_U8 i;
	doDataObject_t gSnk_caps[7] = {
		/* macro expects index start at 1 and type */
		CREATE_SINK_PDO(1, Snk_PDO_Supply_Type1),
		CREATE_SINK_PDO(2, Snk_PDO_Supply_Type2),
		CREATE_SINK_PDO(3, Snk_PDO_Supply_Type3),
		CREATE_SINK_PDO(4, Snk_PDO_Supply_Type4),
		CREATE_SINK_PDO(5, Snk_PDO_Supply_Type5),
		CREATE_SINK_PDO(6, Snk_PDO_Supply_Type6),
		CREATE_SINK_PDO(7, Snk_PDO_Supply_Type7),
	};

	for (i = 0; i < 7; ++i)
		snk_caps[i].object = gSnk_caps[i].object;
}

