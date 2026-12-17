/**
 * \author Mr.Nobody
 * \file GfxTim_Reg.h
 * \ingroup GfxTim
 * \brief GfxTim module Reg component header file.
 *
 * This component contains functionality for register operations. It is private
 * to the module (the register access is not shared with other modules).
 *
 */

#ifndef GFXTIM_REG_GFXTIM_REG_H
#define GFXTIM_REG_GFXTIM_REG_H

#ifdef __cplusplus
extern "C" {
#endif

/* ============================= INCLUDES =================================== */
#include "GfxTim_Types.h"                   /* Module types definition        */
/* ============================= TYPEDEFS =================================== */

/** \brief List of GFXTIM registers */
typedef enum
{
    GFXTIM_REG_CR  = 0u, /**< GFXTIM configuration register                         */
    GFXTIM_REG_CGCR    , /**< GFXTIM clock generator configuration register         */
    GFXTIM_REG_TCR     , /**< GFXTIM timers configuration register                  */
    GFXTIM_REG_TDR     , /**< GFXTIM timers disable register                        */
    GFXTIM_REG_EVCR    , /**< GFXTIM events control register                        */
    GFXTIM_REG_EVSR    , /**< GFXTIM events selection register                      */
    GFXTIM_REG_WDGTCR  , /**< GFXTIM watchdog timer configuration register          */
    GFXTIM_REG_ISR     , /**< GFXTIM interrupt status register                      */
    GFXTIM_REG_ICR     , /**< GFXTIM interrupt clear register                       */
    GFXTIM_REG_IER     , /**< GFXTIM interrupt enable register                      */
    GFXTIM_REG_TSR     , /**< GFXTIM timers status register                         */
    GFXTIM_REG_LCCRR   , /**< GFXTIM line-clock counter reload register             */
    GFXTIM_REG_FCCRR   , /**< GFXTIM frame-clock counter reload register            */
    GFXTIM_REG_ATR     , /**< GFXTIM absolute time register                         */
    GFXTIM_REG_AFCR    , /**< GFXTIM absolute frame counter register                */
    GFXTIM_REG_ALCR    , /**< GFXTIM absolute line counter register                 */
    GFXTIM_REG_AFCC1R  , /**< GFXTIM absolute frame counter compare 1 register      */
    GFXTIM_REG_ALCC1R  , /**< GFXTIM absolute line counter compare 1 register       */
    GFXTIM_REG_ALCC2R  , /**< GFXTIM absolute line counter compare 2 register       */
    GFXTIM_REG_RFC1RR  , /**< GFXTIM relative frame counter 1 reload register       */
    GFXTIM_REG_RFC2RR  , /**< GFXTIM relative frame counter 2 reload register       */
    GFXTIM_REG_WDGRR   , /**< GFXTIM watchdog reload register                       */
    GFXTIM_REG_CNT       /**< Count of available GFXTIM registers                   */
}   gfxTim_RegId_t;


/** \brief List of the counters enabled and disabled by the timers registers */
typedef enum
{
    GFXTIM_TIMER_ABS_FRAME = 0u, /**< Absolute frame counter  */
    GFXTIM_TIMER_ABS_LINE,       /**< Absolute line counter   */
    GFXTIM_TIMER_REL_1,          /**< Relative frame counter 1 */
    GFXTIM_TIMER_REL_2,          /**< Relative frame counter 2 */
    GFXTIM_TIMER_CNT             /**< Count of the timers     */
}   gfxTim_TimerId_t;

/* ========================= SYMBOLIC CONSTANTS ============================= */

/* ========================= EXPORTED MACROS ================================ */

/* ========================= EXPORTED VARIABLES ============================= */

/* ======================== EXPORTED FUNCTIONS ============================== */

/* ---------------------------- Generic accessors --------------------------- */

void                        GfxTim_Set_RegBit           ( gfxTim_RegId_t regId, uint32_t bitMask );
void                        GfxTim_Reset_RegBit         ( gfxTim_RegId_t regId, uint32_t bitMask );
uint32_t                    GfxTim_Get_RegBit           ( gfxTim_RegId_t regId, uint32_t bitMask );

void                        GfxTim_Set_RegVal           ( gfxTim_RegId_t regId, uint32_t regMask, uint32_t regValue );
uint32_t                    GfxTim_Get_RegVal           ( gfxTim_RegId_t regId, uint32_t regMask );

/* ----------------------------- Register protocol -------------------------- */

gfxTim_RequestState_t       GfxTim_Reg_Set_Verified     ( gfxTim_RegId_t regId, uint32_t regMask, uint32_t regValue );

gfxTim_RequestState_t       GfxTim_Reg_Set_TimerEnable  ( gfxTim_TimerId_t timerId );
gfxTim_RequestState_t       GfxTim_Reg_Set_TimerDisable ( gfxTim_TimerId_t timerId );
gfxTim_FunctionState_t      GfxTim_Reg_Get_TimerState   ( gfxTim_TimerId_t timerId );
gfxTim_RequestState_t       GfxTim_Reg_Set_TimerMode    ( gfxTim_TimerId_t timerId, gfxTim_Mode_t mode );

gfxTim_RequestState_t       GfxTim_Reg_Set_WatchdogEnable  ( void );
gfxTim_RequestState_t       GfxTim_Reg_Set_WatchdogDisable ( void );
gfxTim_FunctionState_t      GfxTim_Reg_Get_WatchdogState   ( void );
void                        GfxTim_Reg_Set_WatchdogReload  ( void );

void                        GfxTim_Reg_Clear_Flags      ( uint32_t flagMask );
uint32_t                    GfxTim_Reg_Get_Flags        ( void );

#ifdef __cplusplus
}
#endif

#endif /* GFXTIM_REG_GFXTIM_REG_H */
