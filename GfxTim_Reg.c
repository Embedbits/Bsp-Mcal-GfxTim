/**
 * \author Mr.Nobody
 * \file GfxTim_Reg.c
 * \ingroup GfxTim
 * \brief GfxTim module Reg component functionality.
 *
 * Register access of the module: generic accessors (bounds checked register ID)
 * and the register protocols of the graphic timer. The registers are written
 * only here, the masks come from the CMSIS device header.
 *
 * Properties of the registers, which the protocols respect (RM0517, chapter GFXTIM):
 * - The enable bits of the counters (GFXTIM_TCR), the disable bits (GFXTIM_TDR), the force bits of the
 *   clock generator and the watchdog (WDGEN, WDGDIS, FWDGR) are write-only, they read as zero. The
 *   registers with such bits are therefore never written back with the value read, only with the
 *   readable fields (the continuous mode bits, the selections) and the requested command bits.
 * - The flags of GFXTIM_ISR are cleared by writing 1 to the matching bit of GFXTIM_ICR (a write of
 *   zero has no effect), GFXTIM_ICR is never read.
 * - A counter is started and stopped by a command, the state is read from GFXTIM_TSR (the bit
 *   position is the same as of the enable bit in GFXTIM_TCR), the watchdog state from WDGTCR.WDGS.
 *
 */
/* ============================== INCLUDES ================================== */
#include "GfxTim_Reg.h"                     /* Self include                   */
#include "GfxTim_Types.h"                   /* Module types definitions       */
#include "Stm32.h"                          /* GFXTIM registers definition    */
/* ============================== TYPEDEFS ================================== */

#if defined(GFXTIM)

/** \brief Structure type used to store physical address of GFXTIM registers.
 * This array is used to reduce size of configuration array. With this style
 * the registers are referenced through enumeration.
 *
 */
typedef struct
{
    gfxTim_RegId_t      RegId;   /**< Peripheral register ID      */
    volatile uint32_t * RegAddr; /**< Peripheral register address */
}   gfxTim_RegList_t;


/** \brief Bits of a counter in the timers registers */
typedef struct
{
    gfxTim_TimerId_t TimerId;     /**< Counter identification                                            */
    uint32_t         EnableMask;  /**< Enable bit in GFXTIM_TCR                                          */
    uint32_t         DisableMask; /**< Disable bit in GFXTIM_TDR                                         */
    uint32_t         StatusMask;  /**< Status bit in GFXTIM_TSR                                          */
    uint32_t         ModeMask;    /**< Continuous mode bit in GFXTIM_TCR (relative counters, else zero) */
}   gfxTim_TimerList_t;

/* ======================== FORWARD DECLARATIONS ============================ */

static gfxTim_RequestState_t GfxTimReg_Wait_RegVal  ( gfxTim_RegId_t regId, uint32_t regMask, uint32_t regValue );

/* ========================== SYMBOLIC CONSTANTS ============================ */

/** \brief Count of read-back iterations of a written register value and of a started / stopped counter */
#define GFXTIM_REG_READBACK_TIMEOUT_RAW   ( 0x1000u )

/** \brief Register value without any bit set (masked register value of an inactive bit field) */
#define GFXTIM_REG_BITS_CLEAR             ( 0u )

/** \brief Mask of all bits of a register */
#define GFXTIM_REG_ALL_BITS               ( 0xFFFFFFFFu )

/** \brief Readable (rw) bits of GFXTIM_TCR: the continuous mode of the relative counters */
#define GFXTIM_REG_TCR_MODE_BITS          ( GFXTIM_TCR_RFC1CM | GFXTIM_TCR_RFC2CM )

/* =============================== MACROS =================================== */

/* ========================== EXPORTED VARIABLES ============================ */

/* =========================== LOCAL VARIABLES ============================== */

/** \brief GFXTIM registers configuration structure
 *
 * This structure is used to store addresses of GFXTIM registers.
 * It is used to reduce code size while referring to GFXTIM registers.
 */
static const gfxTim_RegList_t           gfxTim_RegList[] =
{
    { .RegId = GFXTIM_REG_CR     , .RegAddr = &(GFXTIM->CR    ) }, /**< Configuration register              */
    { .RegId = GFXTIM_REG_CGCR   , .RegAddr = &(GFXTIM->CGCR  ) }, /**< Clock generator configuration       */
    { .RegId = GFXTIM_REG_TCR    , .RegAddr = &(GFXTIM->TCR   ) }, /**< Timers configuration                */
    { .RegId = GFXTIM_REG_TDR    , .RegAddr = &(GFXTIM->TDR   ) }, /**< Timers disable                      */
    { .RegId = GFXTIM_REG_EVCR   , .RegAddr = &(GFXTIM->EVCR  ) }, /**< Events control                      */
    { .RegId = GFXTIM_REG_EVSR   , .RegAddr = &(GFXTIM->EVSR  ) }, /**< Events selection                    */
    { .RegId = GFXTIM_REG_WDGTCR , .RegAddr = &(GFXTIM->WDGTCR) }, /**< Watchdog timer configuration        */
    { .RegId = GFXTIM_REG_ISR    , .RegAddr = &(GFXTIM->ISR   ) }, /**< Interrupt status                    */
    { .RegId = GFXTIM_REG_ICR    , .RegAddr = &(GFXTIM->ICR   ) }, /**< Interrupt clear                     */
    { .RegId = GFXTIM_REG_IER    , .RegAddr = &(GFXTIM->IER   ) }, /**< Interrupt enable                    */
    { .RegId = GFXTIM_REG_TSR    , .RegAddr = &(GFXTIM->TSR   ) }, /**< Timers status                       */
    { .RegId = GFXTIM_REG_LCCRR  , .RegAddr = &(GFXTIM->LCCRR ) }, /**< Line-clock counter reload           */
    { .RegId = GFXTIM_REG_FCCRR  , .RegAddr = &(GFXTIM->FCCRR ) }, /**< Frame-clock counter reload          */
    { .RegId = GFXTIM_REG_ATR    , .RegAddr = &(GFXTIM->ATR   ) }, /**< Absolute time                       */
    { .RegId = GFXTIM_REG_AFCR   , .RegAddr = &(GFXTIM->AFCR  ) }, /**< Absolute frame counter              */
    { .RegId = GFXTIM_REG_ALCR   , .RegAddr = &(GFXTIM->ALCR  ) }, /**< Absolute line counter               */
    { .RegId = GFXTIM_REG_AFCC1R , .RegAddr = &(GFXTIM->AFCC1R) }, /**< Absolute frame counter compare 1    */
    { .RegId = GFXTIM_REG_ALCC1R , .RegAddr = &(GFXTIM->ALCC1R) }, /**< Absolute line counter compare 1     */
    { .RegId = GFXTIM_REG_ALCC2R , .RegAddr = &(GFXTIM->ALCC2R) }, /**< Absolute line counter compare 2     */
    { .RegId = GFXTIM_REG_RFC1RR , .RegAddr = &(GFXTIM->RFC1RR) }, /**< Relative frame counter 1 reload     */
    { .RegId = GFXTIM_REG_RFC2RR , .RegAddr = &(GFXTIM->RFC2RR) }, /**< Relative frame counter 2 reload     */
    { .RegId = GFXTIM_REG_WDGRR  , .RegAddr = &(GFXTIM->WDGRR ) }, /**< Watchdog reload                     */
};

_Static_assert( (sizeof(gfxTim_RegList) / sizeof(gfxTim_RegList_t)) == GFXTIM_REG_CNT,
                "GfxTim_Reg: gfxTim_RegList has incorrect size." );


/** \brief Bits of the counters in the timers registers, indexed by \ref gfxTim_TimerId_t */
static const gfxTim_TimerList_t         gfxTim_TimerList[] =
{
    { .TimerId     = GFXTIM_TIMER_ABS_FRAME,
      .EnableMask  = GFXTIM_TCR_AFCEN,
      .DisableMask = GFXTIM_TDR_AFCDIS,
      .StatusMask  = GFXTIM_TSR_AFCS,
      .ModeMask    = GFXTIM_REG_BITS_CLEAR   },
    { .TimerId     = GFXTIM_TIMER_ABS_LINE,
      .EnableMask  = GFXTIM_TCR_ALCEN,
      .DisableMask = GFXTIM_TDR_ALCDIS,
      .StatusMask  = GFXTIM_TSR_ALCS,
      .ModeMask    = GFXTIM_REG_BITS_CLEAR   },
    { .TimerId     = GFXTIM_TIMER_REL_1,
      .EnableMask  = GFXTIM_TCR_RFC1EN,
      .DisableMask = GFXTIM_TDR_RFC1DIS,
      .StatusMask  = GFXTIM_TSR_RFC1S,
      .ModeMask    = GFXTIM_TCR_RFC1CM       },
    { .TimerId     = GFXTIM_TIMER_REL_2,
      .EnableMask  = GFXTIM_TCR_RFC2EN,
      .DisableMask = GFXTIM_TDR_RFC2DIS,
      .StatusMask  = GFXTIM_TSR_RFC2S,
      .ModeMask    = GFXTIM_TCR_RFC2CM       },
};

_Static_assert( (sizeof(gfxTim_TimerList) / sizeof(gfxTim_TimerList_t)) == GFXTIM_TIMER_CNT,
                "GfxTim_Reg: gfxTim_TimerList has incorrect size." );

/* ========================= EXPORTED FUNCTIONS ============================= */

/**
 * \brief Sets the register bit with given mask.
 *
 * \param regId   [in]: GFXTIM register ID
 * \param bitMask [in]: Mask to apply to the register
 */
void GfxTim_Set_RegBit( gfxTim_RegId_t regId, uint32_t bitMask )
{
    if( GFXTIM_REG_CNT > regId )
    {
        *gfxTim_RegList[regId].RegAddr |= bitMask;
    }
    else
    {
        /* Invalid register ID, no action required */
    }
}


/**
 * \brief Resets the register bit with given mask.
 *
 * \param regId   [in]: GFXTIM register ID
 * \param bitMask [in]: Mask to apply to the register
 */
void GfxTim_Reset_RegBit( gfxTim_RegId_t regId, uint32_t bitMask )
{
    if( GFXTIM_REG_CNT > regId )
    {
        *gfxTim_RegList[regId].RegAddr &= ~bitMask;
    }
    else
    {
        /* Invalid register ID, no action required */
    }
}


/**
 * \brief Gets the register bit value with given mask.
 *
 * \param regId   [in]: GFXTIM register ID
 * \param bitMask [in]: Mask to apply to the register
 * \return Register bit value with applied mask, no bit set for invalid register ID
 */
uint32_t GfxTim_Get_RegBit( gfxTim_RegId_t regId, uint32_t bitMask )
{
    uint32_t retValue = GFXTIM_REG_BITS_CLEAR;

    if( GFXTIM_REG_CNT > regId )
    {
        retValue = ( *gfxTim_RegList[regId].RegAddr & bitMask );
    }
    else
    {
        /* Invalid register ID, no bit is set */
        retValue = GFXTIM_REG_BITS_CLEAR;
    }

    return ( retValue );
}


/**
 * \brief Updates the register value with given mask and value.
 *
 * \param regId    [in]: GFXTIM register ID
 * \param regMask  [in]: Mask to apply to the register
 * \param regValue [in]: Value to set in the register
 */
void GfxTim_Set_RegVal( gfxTim_RegId_t regId, uint32_t regMask, uint32_t regValue )
{
    if( GFXTIM_REG_CNT > regId )
    {
        /* Set the register value with mask */
        *gfxTim_RegList[regId].RegAddr = ( ( *gfxTim_RegList[regId].RegAddr & ~regMask ) |
                                           ( regValue & regMask ) );
    }
    else
    {
        /* Invalid register ID, no action required */
    }
}


/**
 * \brief Gets the register value with given mask.
 *
 * \param regId   [in]: GFXTIM register ID.
 * \param regMask [in]: Mask to apply to the register
 * \return Register value with applied mask, no bit set for invalid register ID
 */
uint32_t GfxTim_Get_RegVal( gfxTim_RegId_t regId, uint32_t regMask )
{
    uint32_t retValue = GFXTIM_REG_BITS_CLEAR;

    if( GFXTIM_REG_CNT > regId )
    {
        /* Get the register value with mask */
        retValue = ( *gfxTim_RegList[regId].RegAddr & regMask );
    }
    else
    {
        /* Invalid register ID, no bit is set */
        retValue = GFXTIM_REG_BITS_CLEAR;
    }

    return ( retValue );
}


/**
 * \brief Writes the masked bits of a register and verifies them by read-back.
 *
 * \param regId    [in]: GFXTIM register ID
 * \param regMask  [in]: Mask of the written bits
 * \param regValue [in]: Value of the written bits (positioned, inside the mask)
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the value read back within the timeout. Returns
 *         \ref GFXTIM_REQUEST_ERROR for an invalid register or a value outside the mask (nothing
 *         is written) and when the read-back does not match.
 */
gfxTim_RequestState_t GfxTim_Reg_Set_Verified( gfxTim_RegId_t regId, uint32_t regMask, uint32_t regValue )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( ( GFXTIM_REG_CNT        >  regId                   ) &&
        ( GFXTIM_REG_BITS_CLEAR == ( regValue & ~regMask ) )    )
    {
        GfxTim_Set_RegVal( regId, regMask, regValue );

        retState = GfxTimReg_Wait_RegVal( regId, regMask, regValue );
    }
    else
    {
        /* Invalid register or a value out of the mask, nothing is written */
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Starts a counter and waits for its status bit.
 *
 * The enable bit is written together with the continuous mode bits as they are (the enable bits of
 * the other counters read as zero, they are not written).
 *
 * \param timerId [in]: Counter identification
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the counter runs within the timeout. Returns
 *         \ref GFXTIM_REQUEST_ERROR for an invalid counter or when the start was not confirmed.
 */
gfxTim_RequestState_t GfxTim_Reg_Set_TimerEnable( gfxTim_TimerId_t timerId )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( GFXTIM_TIMER_CNT > timerId )
    {
        const uint32_t modeBits = GfxTim_Get_RegVal( GFXTIM_REG_TCR, GFXTIM_REG_TCR_MODE_BITS );

        GfxTim_Set_RegVal( GFXTIM_REG_TCR, GFXTIM_REG_ALL_BITS, ( modeBits | gfxTim_TimerList[timerId].EnableMask ) );

        retState = GfxTimReg_Wait_RegVal( GFXTIM_REG_TSR,
                                          gfxTim_TimerList[timerId].StatusMask,
                                          gfxTim_TimerList[timerId].StatusMask );
    }
    else
    {
        /* Invalid counter, nothing is written */
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Stops a counter and waits for its status bit.
 *
 * \param timerId [in]: Counter identification
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the counter is stopped within the timeout. Returns
 *         \ref GFXTIM_REQUEST_ERROR for an invalid counter or when the stop was not confirmed.
 */
gfxTim_RequestState_t GfxTim_Reg_Set_TimerDisable( gfxTim_TimerId_t timerId )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( GFXTIM_TIMER_CNT > timerId )
    {
        GfxTim_Set_RegVal( GFXTIM_REG_TDR, GFXTIM_REG_ALL_BITS, gfxTim_TimerList[timerId].DisableMask );

        retState = GfxTimReg_Wait_RegVal( GFXTIM_REG_TSR,
                                          gfxTim_TimerList[timerId].StatusMask,
                                          GFXTIM_REG_BITS_CLEAR );
    }
    else
    {
        /* Invalid counter, nothing is written */
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Reads the state of a counter.
 *
 * \param timerId [in]: Counter identification
 *
 * \return \ref GFXTIM_FUNCTION_ACTIVE if the counter runs, otherwise (also for an invalid counter)
 *         \ref GFXTIM_FUNCTION_INACTIVE.
 */
gfxTim_FunctionState_t GfxTim_Reg_Get_TimerState( gfxTim_TimerId_t timerId )
{
    gfxTim_FunctionState_t retState = GFXTIM_FUNCTION_INACTIVE;

    if( GFXTIM_TIMER_CNT > timerId )
    {
        const uint32_t status = GfxTim_Get_RegBit( GFXTIM_REG_TSR, gfxTim_TimerList[timerId].StatusMask );

        if( GFXTIM_REG_BITS_CLEAR != status )
        {
            retState = GFXTIM_FUNCTION_ACTIVE;
        }
        else
        {
            retState = GFXTIM_FUNCTION_INACTIVE;
        }
    }
    else
    {
        /* Invalid counter */
        retState = GFXTIM_FUNCTION_INACTIVE;
    }

    return ( retState );
}


/**
 * \brief Selects the continuous mode or the one shot mode of a relative frame counter.
 *
 * Only the mode bits are written (together with the other mode bit as it is), no enable bit.
 *
 * \param timerId [in]: Counter identification (a relative frame counter)
 * \param mode    [in]: Mode of the counter
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the mode bit was read back. Returns \ref GFXTIM_REQUEST_ERROR
 *         for a counter without the mode or an invalid mode (nothing is written) and when the read-back
 *         does not match.
 */
gfxTim_RequestState_t GfxTim_Reg_Set_TimerMode( gfxTim_TimerId_t timerId, gfxTim_Mode_t mode )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( ( GFXTIM_TIMER_CNT      >  timerId                            ) &&
        ( GFXTIM_MODE_CNT       >  mode                               ) &&
        ( GFXTIM_REG_BITS_CLEAR != gfxTim_TimerList[timerId].ModeMask )    )
    {
        const uint32_t modeMask = gfxTim_TimerList[timerId].ModeMask;
        const uint32_t modeBits = GfxTim_Get_RegVal( GFXTIM_REG_TCR, GFXTIM_REG_TCR_MODE_BITS );
        uint32_t       newBits  = ( modeBits & ~modeMask );

        if( GFXTIM_MODE_CONTINUOUS == mode )
        {
            newBits |= modeMask;
        }
        else
        {
            /* One shot: the continuous mode bit stays cleared */
        }

        GfxTim_Set_RegVal( GFXTIM_REG_TCR, GFXTIM_REG_ALL_BITS, newBits );

        retState = GfxTimReg_Wait_RegVal( GFXTIM_REG_TCR, modeMask, ( newBits & modeMask ) );
    }
    else
    {
        /* Counter without a mode or an invalid mode, nothing is written */
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Starts the watchdog and waits for its status bit.
 *
 * Only the enable bit is set (read-modify-write, the clock source stays; the command bits read as zero).
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the watchdog runs within the timeout. Otherwise returns
 *         \ref GFXTIM_REQUEST_ERROR.
 */
gfxTim_RequestState_t GfxTim_Reg_Set_WatchdogEnable( void )
{
    GfxTim_Set_RegBit( GFXTIM_REG_WDGTCR, GFXTIM_WDGTCR_WDGEN );

    return ( GfxTimReg_Wait_RegVal( GFXTIM_REG_WDGTCR, GFXTIM_WDGTCR_WDGS, GFXTIM_WDGTCR_WDGS ) );
}


/**
 * \brief Stops the watchdog and waits for its status bit.
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the watchdog is stopped within the timeout. Otherwise returns
 *         \ref GFXTIM_REQUEST_ERROR.
 */
gfxTim_RequestState_t GfxTim_Reg_Set_WatchdogDisable( void )
{
    GfxTim_Set_RegBit( GFXTIM_REG_WDGTCR, GFXTIM_WDGTCR_WDGDIS );

    return ( GfxTimReg_Wait_RegVal( GFXTIM_REG_WDGTCR, GFXTIM_WDGTCR_WDGS, GFXTIM_REG_BITS_CLEAR ) );
}


/**
 * \brief Reads the state of the watchdog.
 *
 * \return \ref GFXTIM_FUNCTION_ACTIVE if the watchdog runs, otherwise \ref GFXTIM_FUNCTION_INACTIVE.
 */
gfxTim_FunctionState_t GfxTim_Reg_Get_WatchdogState( void )
{
    gfxTim_FunctionState_t retState = GFXTIM_FUNCTION_INACTIVE;
    const uint32_t         status   = GfxTim_Get_RegBit( GFXTIM_REG_WDGTCR, GFXTIM_WDGTCR_WDGS );

    if( GFXTIM_REG_BITS_CLEAR != status )
    {
        retState = GFXTIM_FUNCTION_ACTIVE;
    }
    else
    {
        retState = GFXTIM_FUNCTION_INACTIVE;
    }

    return ( retState );
}


/**
 * \brief Forces the reload of the watchdog counter (only the force bit is set, the configuration stays).
 */
void GfxTim_Reg_Set_WatchdogReload( void )
{
    GfxTim_Set_RegBit( GFXTIM_REG_WDGTCR, GFXTIM_WDGTCR_FWDGR );
}


/**
 * \brief Clears flags of GFXTIM_ISR (writes the same bit positions to GFXTIM_ICR).
 *
 * \param flagMask [in]: Mask of the flags (bit positions of GFXTIM_ISR)
 */
void GfxTim_Reg_Clear_Flags( uint32_t flagMask )
{
    GfxTim_Set_RegVal( GFXTIM_REG_ICR, GFXTIM_REG_ALL_BITS, flagMask );
}


/**
 * \brief Reads all flags of GFXTIM_ISR.
 *
 * \return Value of GFXTIM_ISR
 */
uint32_t GfxTim_Reg_Get_Flags( void )
{
    return ( GfxTim_Get_RegVal( GFXTIM_REG_ISR, GFXTIM_REG_ALL_BITS ) );
}

/* =========================== LOCAL FUNCTIONS ============================== */

/**
 * \brief Waits (bounded) until the masked bits of a register have the given value.
 *
 * \param regId    [in]: GFXTIM register ID
 * \param regMask  [in]: Mask of the checked bits
 * \param regValue [in]: Expected value of the masked bits
 *
 * \return Returns \ref GFXTIM_REQUEST_OK if the value was read within the timeout. Otherwise returns
 *         \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimReg_Wait_RegVal( gfxTim_RegId_t regId, uint32_t regMask, uint32_t regValue )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    for( uint32_t iterationCnt = 0u;
         ( GFXTIM_REG_READBACK_TIMEOUT_RAW > iterationCnt ) &&
         ( GFXTIM_REQUEST_OK              != retState     );
         iterationCnt++ )
    {
        const uint32_t readValue = GfxTim_Get_RegVal( regId, regMask );

        if( readValue == regValue )
        {
            retState = GFXTIM_REQUEST_OK;
        }
        else
        {
            /* Value is not confirmed yet */
            retState = GFXTIM_REQUEST_ERROR;
        }
    }

    return ( retState );
}

#endif /* GFXTIM */
