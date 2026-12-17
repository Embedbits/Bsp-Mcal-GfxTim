/**
 * \author Mr.Nobody
 * \file GfxTim.h
 * \ingroup GfxTim
 * \brief GfxTim module common functionality header file.
 *
 * This file contains the common functionality used internally by the module,
 * and shall provide interface between the module and the application.
 *
 */

#ifndef GFXTIM_GFXTIM_H
#define GFXTIM_GFXTIM_H

#ifdef __cplusplus
extern "C" {
#endif

/* ============================= INCLUDES =================================== */
#include "GfxTim_Types.h"                   /* Module types definitions       */
#include "GfxTim_Reg.h"                     /* Register identification        */
/* ============================= TYPEDEFS =================================== */

/** \brief Hardware description of one event (the interrupt bits and the selection in the event generator) */
typedef struct
{
    uint32_t               IerMask;    /**< Interrupt enable bit of the event in IER                         */
    uint32_t               FlagMask;   /**< Flag of the event in ISR (the same bit position in ICR)          */
    uint32_t               FrameSel;   /**< Frame event selection of an event generator (at bit 0)           */
    uint32_t               LineSel;    /**< Line event selection of an event generator (at bit 0)            */
    gfxTim_RegId_t         CounterReg; /**< Register of the value passed to the callback (REG_CNT: none)     */
    gfxTim_FunctionState_t TriggerOk;  /**< The event can be routed to a trigger output                      */
}   gfxTim_EventConfig_t;

/* ========================= SYMBOLIC CONSTANTS ============================= */

/* ========================= EXPORTED MACROS ================================ */

/* ========================= EXPORTED VARIABLES ============================= */

/* ======================== EXPORTED FUNCTIONS ============================== */

#ifdef __cplusplus
}
#endif

#endif /* GFXTIM_GFXTIM_H */
