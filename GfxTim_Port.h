/**
 * \author Mr.Nobody
 * \file GfxTim_Port.h
 * \ingroup GfxTim
 * \brief GfxTim module public functionality
 *
 * This file contains all available public functionality, any other files shall
 * not used outside of the module.
 *
 */

#ifndef GFXTIM_GFXTIM_PORT_H
#define GFXTIM_GFXTIM_PORT_H

#ifdef __cplusplus
extern "C" {
#endif

/* ============================== INCLUDES ================================== */
#include "GfxTim_Types.h"                   /* Module types definition        */
/* ============================== TYPEDEFS ================================== */

/* ========================== SYMBOLIC CONSTANTS ============================ */

/* ========================== EXPORTED MACROS =============================== */

/* ========================== EXPORTED VARIABLES ============================ */

/* ========================= EXPORTED FUNCTIONS ============================= */

gfxTim_ModuleVersion_t      GfxTim_Get_ModuleVersion        ( void );

gfxTim_RequestState_t       GfxTim_Init                     ( const gfxTim_Config_t * const gfxTimConfig );
gfxTim_RequestState_t       GfxTim_Deinit                   ( void );
void                        GfxTim_Task                     ( void );

gfxTim_RequestState_t       GfxTim_Get_DefaultConfig        ( gfxTim_Config_t * const gfxTimConfig );

/* --------------------------------- Clock ---------------------------------- */

gfxTim_RequestState_t       GfxTim_Set_ClockConfig          ( const gfxTim_ClockConfig_t * const clockConfig );
gfxTim_RequestState_t       GfxTim_Get_FrameRate            ( gfxTim_FreqHz_t * const frameRate );

/* --------------------------------- Timers --------------------------------- */

gfxTim_RequestState_t       GfxTim_Set_AbsoluteCompare      ( gfxTim_Frame_t frame );
gfxTim_RequestState_t       GfxTim_Get_AbsoluteFrame        ( gfxTim_Frame_t * const frame );
gfxTim_RequestState_t       GfxTim_Set_RelativeTimer        ( gfxTim_RelativeId_t timerId,
                                                              gfxTim_Frame_t reload,
                                                              gfxTim_Mode_t mode );
gfxTim_RequestState_t       GfxTim_Set_LineCompare          ( gfxTim_CompareId_t compareId, gfxTim_Line_t line );
gfxTim_RequestState_t       GfxTim_Get_LinePosition         ( gfxTim_Line_t * const line );

/* ----------------------------- Tearing effect ----------------------------- */

gfxTim_RequestState_t       GfxTim_Set_TearingEffectConfig  ( const gfxTim_TearingConfig_t * const tearingConfig );
gfxTim_RequestState_t       GfxTim_Get_TearingEffectPeriod  ( gfxTim_TearingPeriod_t * const period );

/* --------------------------- Events and triggers -------------------------- */

gfxTim_RequestState_t       GfxTim_Set_EventActive          ( gfxTim_Event_t event );
gfxTim_RequestState_t       GfxTim_Set_EventInactive        ( gfxTim_Event_t event );
gfxTim_RequestState_t       GfxTim_Set_TriggerOutput        ( gfxTim_Event_t event, gfxTim_Trigger_t trigger );

/* -------------------------------- Watchdog -------------------------------- */

gfxTim_RequestState_t       GfxTim_Set_WatchdogConfig       ( gfxTim_Frame_t timeoutFrames );
gfxTim_RequestState_t       GfxTim_Set_WatchdogActive       ( void );
gfxTim_RequestState_t       GfxTim_Set_WatchdogInactive     ( void );
gfxTim_RequestState_t       GfxTim_Set_WatchdogRefresh      ( void );

/* ------------------------------- Interrupts ------------------------------- */

gfxTim_RequestState_t       GfxTim_Set_IrqPriority          ( gfxTim_IrqPrio_t irqPriority );
gfxTim_RequestState_t       GfxTim_Get_IrqPriority          ( gfxTim_IrqPrio_t * const irqPriority );

/* ---------------------------------- Pins ---------------------------------- */

gfxTim_RequestState_t       GfxTim_InitTearingEffectGpio    ( gfxTim_TePin_t tearingEffectPin );

#ifdef __cplusplus
}
#endif

#endif /* GFXTIM_GFXTIM_PORT_H */
