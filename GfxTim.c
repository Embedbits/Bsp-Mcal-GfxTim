/**
 * \author Mr.Nobody
 * \file GfxTim.c
 * \ingroup GfxTim
 * \brief GfxTim module common functionality
 *
 * # Introduction #
 * The graphic timer (GFXTIM) counts frames and lines of a display and generates events at the programmed
 * frame and line numbers. It exists on the STM32H5E4, H5E5, H5F4 and H5F5 lines (peripheral GFXTIM). On the
 * other lines every function returns \ref GFXTIM_REQUEST_ERROR (the getters keep their output untouched).
 *
 * # Clock generator #
 * The frame clock and the line clock come from
 * - the HSYNC (line clock) and the VSYNC (frame clock) of the LTDC or of the DCMI (the counters of the clock
 *   generator are not used), or
 * - the free-running clock: the line-clock counter (22 bit, down-counter on the peripheral clock) underflows
 *   once per line, the frame-clock counter (12 bit) counts the line-clock underflows and underflows once per
 *   frame. The line period is <tt>f(clock) / ( FrameRate * LinesPerFrame )</tt> clock cycles (rounded down), the
 *   achieved frame rate is read by \ref GfxTim_Get_FrameRate. A counter with the reload value N has the
 *   period of N + 1 clock cycles, the reload registers hold the period decreased by one.
 *
 * # Counters and events #
 * The absolute frame counter (20 bit) and the absolute line counter (12 bit) run from \ref GfxTim_Init on. The
 * absolute line counter is reset by every frame clock, its compare channels give the line events. The relative
 * frame counters (12 bit, auto-reload) are started by \ref GfxTim_Set_RelativeTimer. A timer event has an
 * interrupt (the callback of the configuration, armed by \ref GfxTim_Set_EventActive) and can be routed to
 * a trigger output (\ref GfxTim_Set_TriggerOutput): an event generator of the hardware (four) combines one
 * frame event with one line event, the module uses one event of the module as the frame event or as the line
 * event of an event generator.
 *
 * # Tearing effect #
 * The tearing-effect signal (the pad or the HSYNC / VSYNC of the synchronization source) is detected on the
 * selected edge. The module reads the absolute time at every tearing-effect event: the position of the
 * event in the frame (line) and the number of frames since the previous event (the "period").
 *
 * \note  Behavior of the hardware, which is not verified on a device (no board with GFXTIM): the period of a
 *        relative frame counter is the number of frames of its reload register + 1 (the same as the
 *        counters of the clock generator), the module therefore writes the number of frames decreased by one.
 *        The watchdog alarm comes after the programmed number of frame clocks.
 *
 */
/* ============================== INCLUDES ================================== */
#include "GfxTim.h"                         /* Self include                   */
#include "GfxTim_Port.h"                    /* Own port file include          */
#include "GfxTim_Types.h"                   /* Module types definitions       */
#include "GfxTim_Reg.h"                     /* Register access                */
#include "Gpio_Port.h"                      /* GPIO handler functionality     */
#include "Nvic_Port.h"                      /* NVIC handler functionality     */
#include "Rcc_Port.h"                       /* RCC handler functionality      */
#include "Stm32.h"                          /* GFXTIM registers definition    */
/* ========================== SYMBOLIC CONSTANTS ============================ */

/** Value of major version of SW module */
#define GFXTIM_MAJOR_VERSION            ( 0u )

/** Value of minor version of SW module */
#define GFXTIM_MINOR_VERSION            ( 1u )

/** Value of patch version of SW module */
#define GFXTIM_PATCH_VERSION            ( 0u )

/* ============================== TYPEDEFS ================================== */

#if defined(GFXTIM)

/** \brief Clock configuration converted to the values of the hardware */
typedef struct
{
    uint32_t               SyncValue;   /**< Value of the SYNCS field of CR register (positioned)                */
    uint32_t               CgcrValue;   /**< Value of the clock sources and reload sources of CGCR (positioned) */
    uint32_t               LccReload;   /**< Reload value of the line-clock counter                              */
    uint32_t               FccReload;   /**< Reload value of the frame-clock counter                             */
    gfxTim_FunctionState_t CountersUsed;/**< The counters of the clock generator are used (free-running clock)   */
    gfxTim_FreqHz_t        FrameRate;   /**< Achieved frame rate [Hz], zero when not known                       */
}   gfxTim_CalcClock_t;


/** \brief Configuration converted to the values of the hardware */
typedef struct
{
    gfxTim_CalcClock_t Clock;        /**< Clock generator                                         */
    uint32_t           TearingValue; /**< Value of the TES and TEPOL fields of CR register        */
}   gfxTim_CalcConfig_t;


/** \brief Runtime data of the module */
typedef struct
{
    gfxTim_FunctionState_t     InitState;                           /**< Module is initialized                    */
    gfxTim_ClockSource_t       ClockSource;                         /**< Clock source                             */
    gfxTim_TearingSource_t     TearingSource;                       /**< Source of the tearing effect             */
    gfxTim_FreqHz_t            FrameRate;                           /**< Achieved frame rate, 0 - not known       */
    gfxTim_EventIsr_t         *EventCallback;                       /**< Callback of the timer events             */
    gfxTim_TearingEffectIsr_t *TearingEffectCallback;               /**< Callback of the tearing effect           */
    gfxTim_WatchdogIsr_t      *WatchdogCallback;                    /**< Callback of the watchdog alarm           */
    gfxTim_Trigger_t           EventTrigger[ GFXTIM_EVENT_CNT ];    /**< Trigger output of every event            */
    gfxTim_FunctionState_t     EventState[ GFXTIM_EVENT_CNT ];      /**< Event is armed                           */
    uint32_t                   TearingPacked;                       /**< Last tearing effect: frames << 12 | line */
    gfxTim_Frame_t             TearingPrevFrame;                    /**< Absolute frame of the previous event     */
    gfxTim_FunctionState_t     TearingPrevValid;                    /**< Previous tearing-effect event is known   */
    gfxTim_Frame_t             WatchdogTimeout;                     /**< Configured watchdog timeout [frames]     */
}   gfxTim_RuntimeData_t;

/* ======================== FORWARD DECLARATIONS ============================ */

static gfxTim_RequestState_t GfxTimPriv_Calc_Clock          ( const gfxTim_ClockConfig_t * const clockConfig,
                                                              gfxTim_CalcClock_t * const calcClock );
static gfxTim_RequestState_t GfxTimPriv_Calc_Tearing        ( const gfxTim_TearingConfig_t * const tearingConfig,
                                                              gfxTim_ClockSource_t clockSource,
                                                              uint32_t * const tearingValue );
static gfxTim_RequestState_t GfxTimPriv_Calc_Config         ( const gfxTim_Config_t * const gfxTimConfig,
                                                              gfxTim_CalcConfig_t * const calcConfig );

static gfxTim_RequestState_t GfxTimPriv_Set_Gfxtim          ( const gfxTim_Config_t * const gfxTimConfig,
                                                              const gfxTim_CalcConfig_t * const calcConfig );
static gfxTim_RequestState_t GfxTimPriv_Set_IsrConfig       ( gfxTim_IrqPrio_t irqPriority );
static gfxTim_RequestState_t GfxTimPriv_Set_Cleared         ( void );
static gfxTim_RequestState_t GfxTimPriv_Set_Clock           ( const gfxTim_CalcClock_t * const calcClock );
static gfxTim_RequestState_t GfxTimPriv_Set_TimersStopped   ( void );
static gfxTim_RequestState_t GfxTimPriv_Set_Gate            ( gfxTim_Event_t event,
                                                              gfxTim_FunctionState_t eventState );
static void                  GfxTimPriv_Reset_RuntimeData   ( void );

static void                  GfxTimPriv_Notify_TearingEffect( void );
static void                  GfxTimPriv_IsrHandler          ( void );

/* ========================== SYMBOLIC CONSTANTS ============================ */

/** Frequency value used when the frame rate is not known */
#define GFXTIM_FREQ_NONE                ( 0u )

/** Number of the frames or lines used to signal "nothing" (stored value) */
#define GFXTIM_COUNT_NONE               ( 0u )

/** Value of a register field without any bit set */
#define GFXTIM_FIELD_CLEAR              ( 0u )

/** Mask of all bits of a register */
#define GFXTIM_ALL_BITS                 ( 0xFFFFFFFFu )

/** Largest compare value of the absolute frame counter [frames] */
#define GFXTIM_ABS_FRAME_MAX            ( GFXTIM_AFCC1R_FRAME_Msk >> GFXTIM_AFCC1R_FRAME_Pos )

/** Largest line number of the line counter and of its compare channels */
#define GFXTIM_LINE_MAX                 ( GFXTIM_ALCC1R_LINE_Msk >> GFXTIM_ALCC1R_LINE_Pos )

/** Largest reload value of a relative frame counter */
#define GFXTIM_REL_RELOAD_MAX           ( GFXTIM_RFC1RR_FRAME_Msk >> GFXTIM_RFC1RR_FRAME_Pos )

/** Number of the frames of the shortest relative frame counter period */
#define GFXTIM_REL_FRAMES_MIN           ( 1u )

/** Largest reload value of the watchdog [frames] */
#define GFXTIM_WDG_RELOAD_MAX           ( GFXTIM_WDGRR_RELOAD_Msk >> GFXTIM_WDGRR_RELOAD_Pos )

/** Number of the frames of the shortest watchdog timeout */
#define GFXTIM_WDG_FRAMES_MIN           ( 1u )

/** Largest reload value of the line-clock counter */
#define GFXTIM_LINE_CLK_RELOAD_MAX      ( GFXTIM_LCCRR_RELOAD_Msk >> GFXTIM_LCCRR_RELOAD_Pos )

/** Largest reload value of the frame-clock counter */
#define GFXTIM_FRAME_CLK_RELOAD_MAX     ( GFXTIM_FCCRR_RELOAD_Msk >> GFXTIM_FCCRR_RELOAD_Pos )

/** Number of the lines of the shortest frame of the free-running clock */
#define GFXTIM_LINES_MIN                ( 1u )

/** Number of the clock cycles of the shortest line period of the free-running clock */
#define GFXTIM_LINE_TICKS_MIN           ( 2u )

/** Distance between the number of the clock cycles of a period and the reload value of a counter */
#define GFXTIM_RELOAD_OFFSET            ( 1u )

/** Clock source codes of the clock generator (CGCR: LCS, FCS fields and hardware reload source fields) */
#define GFXTIM_CGCR_SRC_COUNTER_LINE    ( 0u )
#define GFXTIM_CGCR_SRC_COUNTER_FRAME   ( 1u )
#define GFXTIM_CGCR_SRC_HSYNC_RISING    ( 2u )
#define GFXTIM_CGCR_SRC_VSYNC_RISING    ( 4u )

/** Code of the frame-clock counter clock source: the line-clock counter underflow (CGCR.FCCCS) */
#define GFXTIM_CGCR_FCCCS_LINE_UF       ( 1u )

/** Synchronization source codes (CR.SYNCS): the inputs of the LTDC and of the DCMI */
#define GFXTIM_CR_SYNCS_LTDC            ( 2u )
#define GFXTIM_CR_SYNCS_DCMI            ( 3u )

/** Codes of the tearing-effect source (CR.TES) */
#define GFXTIM_CR_TES_PIN               ( 0u )
#define GFXTIM_CR_TES_HSYNC             ( 2u )
#define GFXTIM_CR_TES_VSYNC             ( 3u )

/** Watchdog clock source code: the frame clock (WDGTCR.WDGCS) */
#define GFXTIM_WDGTCR_WDGCS_FRAME       ( 1u )

/** Frame event selection codes of an event generator (EVSR.FESx) */
#define GFXTIM_FES_NONE                 ( 0u )
#define GFXTIM_FES_ABS_COMPARE          ( 2u )
#define GFXTIM_FES_REL_1_RELOAD         ( 4u )
#define GFXTIM_FES_REL_2_RELOAD         ( 5u )

/** Line event selection codes of an event generator (EVSR.LESx) */
#define GFXTIM_LES_NONE                 ( 0u )
#define GFXTIM_LES_TEARING_EFFECT       ( 2u )
#define GFXTIM_LES_LINE_COMPARE_1       ( 4u )
#define GFXTIM_LES_LINE_COMPARE_2       ( 5u )

/** Bit position of the line event selection of the first event generator in EVSR */
#define GFXTIM_EVSR_LES_POS_FIRST       ( 0u )

/** Bit position of the frame event selection of the first event generator in EVSR */
#define GFXTIM_EVSR_FES_POS_FIRST       ( 4u )

/** Distance of the selections of two neighbor event generators in EVSR [bits] */
#define GFXTIM_EVSR_GENERATOR_STEP      ( 8u )

/** Mask of a selection field of an event generator (3 bits, at bit 0) */
#define GFXTIM_EVSR_SEL_MASK            ( 0x7u )

/** Mask of the enable bit of the first event generator in EVCR */
#define GFXTIM_EVCR_EN_FIRST            ( 1u )

/** All flags of GFXTIM_ISR (the same bit positions are the clear bits of GFXTIM_ICR) */
#define GFXTIM_FLAGS_ALL                ( GFXTIM_ISR_AFCOF  | GFXTIM_ISR_ALCOF  | GFXTIM_ISR_TEF    | \
                                          GFXTIM_ISR_AFCC1F | GFXTIM_ISR_ALCC1F | GFXTIM_ISR_ALCC2F | \
                                          GFXTIM_ISR_RFC1RF | GFXTIM_ISR_RFC2RF | GFXTIM_ISR_EV1F   | \
                                          GFXTIM_ISR_EV2F   | GFXTIM_ISR_EV3F   | GFXTIM_ISR_EV4F   | \
                                          GFXTIM_ISR_WDGAF  | GFXTIM_ISR_WDGPF                         )

/** All interrupt enable bits of GFXTIM_IER */
#define GFXTIM_IER_ALL                  ( GFXTIM_IER_AFCOIE  | GFXTIM_IER_ALCOIE  | GFXTIM_IER_TEIE    | \
                                          GFXTIM_IER_AFCC1IE | GFXTIM_IER_ALCC1IE | GFXTIM_IER_ALCC2IE | \
                                          GFXTIM_IER_RFC1RIE | GFXTIM_IER_RFC2RIE | GFXTIM_IER_EV1IE   | \
                                          GFXTIM_IER_EV2IE   | GFXTIM_IER_EV3IE   | GFXTIM_IER_EV4IE   | \
                                          GFXTIM_IER_WDGAIE  | GFXTIM_IER_WDGPIE                         )

/** Mask of the clock sources and of the hardware reload sources in CGCR (without the force reload bits) */
#define GFXTIM_CGCR_SRC_MASK            ( GFXTIM_CGCR_LCS   | GFXTIM_CGCR_LCCCS  | GFXTIM_CGCR_LCCHRS | \
                                          GFXTIM_CGCR_FCS   | GFXTIM_CGCR_FCCCS  | GFXTIM_CGCR_FCCHRS   )

/** Default interrupt priority used by \ref GfxTim_Get_DefaultConfig */
#define GFXTIM_DEFAULT_IRQ_PRIO         ( 0u )

/** Default frame rate of the free-running clock used by \ref GfxTim_Get_DefaultConfig [Hz] */
#define GFXTIM_DEFAULT_FRAME_RATE_HZ    ( 60u )

/** Default number of the lines of a frame of the free-running clock used by \ref GfxTim_Get_DefaultConfig */
#define GFXTIM_DEFAULT_LINES            ( 480u )

/* =============================== MACROS =================================== */

/** Converts the line-clock source code to the value of the LCS field of CGCR */
#define GFXTIM_CGCR_LCS_VAL( code )     ( ( (uint32_t)(code) << GFXTIM_CGCR_LCS_Pos ) & GFXTIM_CGCR_LCS )

/** Converts the frame-clock source code to the value of the FCS field of CGCR */
#define GFXTIM_CGCR_FCS_VAL( code )     ( ( (uint32_t)(code) << GFXTIM_CGCR_FCS_Pos ) & GFXTIM_CGCR_FCS )

/** Converts the code to the value of the FCCCS field of CGCR */
#define GFXTIM_CGCR_FCCCS_VAL( code )   ( ( (uint32_t)(code) << GFXTIM_CGCR_FCCCS_Pos ) & GFXTIM_CGCR_FCCCS )

/** Converts the code to the value of the SYNCS field of CR */
#define GFXTIM_CR_SYNCS_VAL( code )     ( ( (uint32_t)(code) << GFXTIM_CR_SYNCS_Pos ) & GFXTIM_CR_SYNCS )

/** Converts the code to the value of the TES field of CR */
#define GFXTIM_CR_TES_VAL( code )       ( ( (uint32_t)(code) << GFXTIM_CR_TES_Pos ) & GFXTIM_CR_TES )

/** Converts the code to the value of the WDGCS field of WDGTCR */
#define GFXTIM_WDGTCR_WDGCS_VAL( code ) ( ( (uint32_t)(code) << GFXTIM_WDGTCR_WDGCS_Pos ) & GFXTIM_WDGTCR_WDGCS )

/** Enable bit of an event generator (index 0 ... 3) in EVCR */
#define GFXTIM_EVCR_EN_MASK( idx )      ( GFXTIM_EVCR_EN_FIRST << (idx) )

/** Both selection fields of an event generator (index 0 ... 3) in EVSR */
#define GFXTIM_EVSR_GENERATOR_MASK( idx ) \
            ( ( GFXTIM_EVSR_SEL_MASK << ( GFXTIM_EVSR_LES_POS_FIRST + ( (idx) * GFXTIM_EVSR_GENERATOR_STEP ) ) ) | \
              ( GFXTIM_EVSR_SEL_MASK << ( GFXTIM_EVSR_FES_POS_FIRST + ( (idx) * GFXTIM_EVSR_GENERATOR_STEP ) ) )   )

/** Value of both selection fields of an event generator (index 0 ... 3) in EVSR */
#define GFXTIM_EVSR_GENERATOR_VAL( idx, frameSel, lineSel ) \
            ( ( (uint32_t)(lineSel)  << ( GFXTIM_EVSR_LES_POS_FIRST + ( (idx) * GFXTIM_EVSR_GENERATOR_STEP ) ) ) | \
              ( (uint32_t)(frameSel) << ( GFXTIM_EVSR_FES_POS_FIRST + ( (idx) * GFXTIM_EVSR_GENERATOR_STEP ) ) )   )

/** Value of the packed position of the tearing effect: the frames in the position of the frame of ATR */
#define GFXTIM_TEAR_PACK( frames, line ) \
            ( ( ( (uint32_t)(frames) << GFXTIM_ATR_FRAME_Pos ) & GFXTIM_ATR_FRAME_Msk ) | \
              ( ( (uint32_t)(line) << GFXTIM_ATR_LINE_Pos ) & GFXTIM_ATR_LINE_Msk )        )

/* ========================== EXPORTED VARIABLES ============================ */

/* =========================== LOCAL VARIABLES ============================== */

/** \brief Hardware description of the events, indexed by \ref gfxTim_Event_t */
static const gfxTim_EventConfig_t gfxTim_EventList[] =
{
    { .IerMask = GFXTIM_IER_AFCC1IE, .FlagMask = GFXTIM_ISR_AFCC1F, .FrameSel = GFXTIM_FES_ABS_COMPARE ,
      .LineSel = GFXTIM_LES_NONE           , .CounterReg = GFXTIM_REG_AFCC1R, .TriggerOk = GFXTIM_FUNCTION_ACTIVE   },
    { .IerMask = GFXTIM_IER_RFC1RIE, .FlagMask = GFXTIM_ISR_RFC1RF, .FrameSel = GFXTIM_FES_REL_1_RELOAD,
      .LineSel = GFXTIM_LES_NONE           , .CounterReg = GFXTIM_REG_AFCR  , .TriggerOk = GFXTIM_FUNCTION_ACTIVE   },
    { .IerMask = GFXTIM_IER_RFC2RIE, .FlagMask = GFXTIM_ISR_RFC2RF, .FrameSel = GFXTIM_FES_REL_2_RELOAD,
      .LineSel = GFXTIM_LES_NONE           , .CounterReg = GFXTIM_REG_AFCR  , .TriggerOk = GFXTIM_FUNCTION_ACTIVE   },
    { .IerMask = GFXTIM_IER_ALCC1IE, .FlagMask = GFXTIM_ISR_ALCC1F, .FrameSel = GFXTIM_FES_NONE        ,
      .LineSel = GFXTIM_LES_LINE_COMPARE_1 , .CounterReg = GFXTIM_REG_ALCC1R, .TriggerOk = GFXTIM_FUNCTION_ACTIVE   },
    { .IerMask = GFXTIM_IER_ALCC2IE, .FlagMask = GFXTIM_ISR_ALCC2F, .FrameSel = GFXTIM_FES_NONE        ,
      .LineSel = GFXTIM_LES_LINE_COMPARE_2 , .CounterReg = GFXTIM_REG_ALCC2R, .TriggerOk = GFXTIM_FUNCTION_ACTIVE   },
    { .IerMask = GFXTIM_IER_TEIE   , .FlagMask = GFXTIM_ISR_TEF   , .FrameSel = GFXTIM_FES_NONE        ,
      .LineSel = GFXTIM_LES_TEARING_EFFECT , .CounterReg = GFXTIM_REG_CNT   , .TriggerOk = GFXTIM_FUNCTION_ACTIVE   },
    { .IerMask = GFXTIM_IER_WDGAIE , .FlagMask = GFXTIM_ISR_WDGAF , .FrameSel = GFXTIM_FES_NONE        ,
      .LineSel = GFXTIM_LES_NONE           , .CounterReg = GFXTIM_REG_CNT   , .TriggerOk = GFXTIM_FUNCTION_INACTIVE },
};

_Static_assert( GFXTIM_EVENT_CNT == ( sizeof( gfxTim_EventList ) / sizeof( gfxTim_EventConfig_t ) ),
                "GfxTim event list size mismatch" );


/** \brief Runtime data of the module */
static volatile gfxTim_RuntimeData_t gfxTim_RuntimeData =
{
    .InitState             = GFXTIM_FUNCTION_INACTIVE,
    .ClockSource           = GFXTIM_CLK_LTDC,
    .TearingSource         = GFXTIM_TE_SOURCE_PIN,
    .FrameRate             = GFXTIM_FREQ_NONE,
    .EventCallback         = GFXTIM_NULL_PTR,
    .TearingEffectCallback = GFXTIM_NULL_PTR,
    .WatchdogCallback      = GFXTIM_NULL_PTR,
    .EventTrigger          = { GFXTIM_TRIGGER_UNUSED },
    .EventState            = { GFXTIM_FUNCTION_INACTIVE },
    .TearingPacked         = GFXTIM_COUNT_NONE,
    .TearingPrevFrame      = GFXTIM_COUNT_NONE,
    .TearingPrevValid      = GFXTIM_FUNCTION_INACTIVE,
    .WatchdogTimeout       = GFXTIM_COUNT_NONE,
};

#endif /* GFXTIM */

/* ========================= EXPORTED FUNCTIONS ============================= */

/**
 * \brief Returns module SW version
 *
 * \return Module SW version
 */
gfxTim_ModuleVersion_t GfxTim_Get_ModuleVersion( void )
{
    gfxTim_ModuleVersion_t retVersion;

    retVersion.Major = GFXTIM_MAJOR_VERSION;
    retVersion.Minor = GFXTIM_MINOR_VERSION;
    retVersion.Patch = GFXTIM_PATCH_VERSION;

    return (retVersion);
}


/**
 * \brief Initializes and starts the graphic timer.
 *
 * Sequence: the clock generator values are calculated and validated (the peripheral clock of the RCC module
 * is read for the free-running clock), peripheral clock, interrupt deactivation and configuration (NVIC),
 * all events, interrupts and the watchdog are cleared, clock generator, tearing-effect configuration and
 * absolute counters (each register write is verified by read-back), interrupt activation. The events are
 * disabled after the initialization, each is armed by \ref GfxTim_Set_EventActive.
 *
 * \pre   Configuration shall be valid (clock source, a frame rate and a line period achievable with the
 *        peripheral clock for the free-running clock, tearing-effect source usable with the clock source);
 *        otherwise \ref GFXTIM_REQUEST_ERROR is returned and nothing is changed. A failure after the first
 *        change deinitializes the module (\ref GfxTim_Deinit) and returns \ref GFXTIM_REQUEST_ERROR.
 *
 * \param gfxTimConfig [in]: Pointer to GFXTIM configuration, see \ref gfxTim_Config_t. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR.
 */
gfxTim_RequestState_t GfxTim_Init( const gfxTim_Config_t * const gfxTimConfig )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    gfxTim_CalcConfig_t calcConfig;

    if( GFXTIM_NULL_PTR != gfxTimConfig )
    {
        /*------------- Configuration calculation and validation -------------*/
        retState = GfxTimPriv_Calc_Config( gfxTimConfig, &calcConfig );

        /*------------------------ Timer configuration -----------------------*/
        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTimPriv_Set_Gfxtim( gfxTimConfig, &calcConfig );

            if( GFXTIM_REQUEST_OK != retState )
            {
                /* Self-verification failed - the module is deinitialized */
                (void)GfxTim_Deinit();
            }
            else
            {
                /* Timer is running with the required configuration */
            }
        }
        else
        {
            /* Invalid configuration, nothing is written */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)gfxTimConfig;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Deinitializes module GfxTim
 *
 * Deactivates the interrupt in NVIC, stops the counters and the watchdog, disables all events and
 * interrupts, clears the flags, deactivates the peripheral clock and removes the callbacks.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR.
 */
gfxTim_RequestState_t GfxTim_Deinit( void )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    const nvic_RequestState_t nvicState = Nvic_Set_PeriphIrq_Inactive( NVIC_PERIPH_IRQ_GFXTIM );

    if( NVIC_REQUEST_OK == nvicState )
    {
        retState = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    if( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )
    {
        /* Timers, events and interrupts are stopped while the clock of the peripheral runs */
        const gfxTim_RequestState_t clearState = GfxTimPriv_Set_Cleared();

        if( GFXTIM_REQUEST_OK != clearState )
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
        else
        {
            /* Peripheral is stopped */
        }

        const rcc_RequestState_t rccState = Rcc_Set_PeriphInactive( RCC_PERIPH_GFXTIM );

        if( RCC_REQUEST_OK != rccState )
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
        else
        {
            /* Peripheral clock is deactivated */
        }
    }
    else
    {
        /* Peripheral clock was not activated by this module */
    }

    GfxTimPriv_Reset_RuntimeData();
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Module task (the module needs no cyclic processing, everything is served by the interrupt).
 */
void GfxTim_Task( void )
{
    return;
}


/**
 * \brief Fills the default configuration.
 *
 * Free-running clock of 60 Hz with 480 lines per frame, tearing effect from the pin on the rising edge,
 * no callback, interrupt priority 0.
 *
 * \param gfxTimConfig [out]: Pointer to GFXTIM configuration to fill. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR.
 */
gfxTim_RequestState_t GfxTim_Get_DefaultConfig( gfxTim_Config_t * const gfxTimConfig )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( GFXTIM_NULL_PTR != gfxTimConfig )
    {
        gfxTimConfig->Clock.Source            = GFXTIM_CLK_FREE_RUNNING;
        gfxTimConfig->Clock.FrameRate         = GFXTIM_DEFAULT_FRAME_RATE_HZ;
        gfxTimConfig->Clock.LinesPerFrame     = GFXTIM_DEFAULT_LINES;
        gfxTimConfig->TearingEffect.Source    = GFXTIM_TE_SOURCE_PIN;
        gfxTimConfig->TearingEffect.Edge      = GFXTIM_EDGE_RISING;
        gfxTimConfig->EventCallback           = GFXTIM_NULL_PTR;
        gfxTimConfig->TearingEffectCallback   = GFXTIM_NULL_PTR;
        gfxTimConfig->WatchdogCallback        = GFXTIM_NULL_PTR;
        gfxTimConfig->IrqPriority             = GFXTIM_DEFAULT_IRQ_PRIO;

        retState = GFXTIM_REQUEST_OK;
    }
    else
    {
        /* Invalid pointer, nothing is filled */
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)gfxTimConfig;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Changes the clock source and the frame rate of the clock generator.
 *
 * The counters (absolute and relative) are stopped while the clock generator is changed, the absolute
 * counters are started again, the relative frame counters stay stopped (start by \ref GfxTim_Set_RelativeTimer).
 * The configuration is validated before any register is written.
 *
 * \param clockConfig [in]: Pointer to the clock configuration, see \ref gfxTim_ClockConfig_t. Must not be
 *                          GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (also when the
 *         module is not initialized or the tearing effect uses HSYNC / VSYNC and the new clock is free-running).
 */
gfxTim_RequestState_t GfxTim_Set_ClockConfig( const gfxTim_ClockConfig_t * const clockConfig )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    gfxTim_CalcClock_t calcClock;

    if( ( GFXTIM_NULL_PTR        != clockConfig                  ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        retState = GfxTimPriv_Calc_Clock( clockConfig, &calcClock );

        /* HSYNC / VSYNC of the tearing effect do not exist with the free-running clock */
        if( ( GFXTIM_REQUEST_OK       == retState                         ) &&
            ( GFXTIM_CLK_FREE_RUNNING == clockConfig->Source              ) &&
            ( GFXTIM_TE_SOURCE_PIN    != gfxTim_RuntimeData.TearingSource )    )
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
        else
        {
            /* Clock source is usable with the tearing effect source */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTimPriv_Set_Clock( &calcClock );
        }
        else
        {
            /* Invalid configuration, nothing is written */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            gfxTim_RuntimeData.ClockSource = clockConfig->Source;
            gfxTim_RuntimeData.FrameRate   = calcClock.FrameRate;
        }
        else
        {
            /* Clock generator was not changed or the change was not confirmed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)clockConfig;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Gets the frame rate achieved by the free-running clock.
 *
 * \note  The frame rate of the LTDC / DCMI synchronization is not known to the module, zero is returned.
 *
 * \param frameRate [out]: Pointer to the frame rate [Hz], 0 when not known. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (also when the
 *         module is not initialized).
 */
gfxTim_RequestState_t GfxTim_Get_FrameRate( gfxTim_FreqHz_t * const frameRate )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_NULL_PTR        != frameRate                    ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        *frameRate = gfxTim_RuntimeData.FrameRate;
        retState   = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)frameRate;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Sets the compare value of the absolute frame counter.
 *
 * \param frame [in]: Frame number (0 ... 1048575) at which the event \ref GFXTIM_EVENT_ABSOLUTE_COMPARE occurs.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid frame number,
 *         module not initialized, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_AbsoluteCompare( gfxTim_Frame_t frame )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_ABS_FRAME_MAX   >= frame                        ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_AFCC1R, GFXTIM_AFCC1R_FRAME, frame );
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)frame;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Gets the value of the absolute frame counter.
 *
 * \param frame [out]: Pointer to the frame counter value. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (also when the
 *         module is not initialized).
 */
gfxTim_RequestState_t GfxTim_Get_AbsoluteFrame( gfxTim_Frame_t * const frame )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_NULL_PTR        != frame                        ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        *frame   = GfxTim_Get_RegVal( GFXTIM_REG_AFCR, GFXTIM_AFCR_FRAME );
        retState = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)frame;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Starts a relative frame counter.
 *
 * The counter is stopped, loaded with the number of frames and started. In the continuous mode it reloads
 * itself and the reload event repeats every \e reload frames, in the one shot mode it stops after the first
 * reload event. The event \ref GFXTIM_EVENT_RELATIVE_1_RELOAD / \ref GFXTIM_EVENT_RELATIVE_2_RELOAD is armed
 * by \ref GfxTim_Set_EventActive.
 *
 * \param timerId [in]: Relative frame counter.
 * \param reload  [in]: Number of the frames between the reload events (1 ... 4096).
 * \param mode    [in]: Continuous or one shot mode.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid parameter,
 *         module not initialized, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_RelativeTimer( gfxTim_RelativeId_t timerId, gfxTim_Frame_t reload, gfxTim_Mode_t mode )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_RELATIVE_CNT                              >  timerId                      ) &&
        ( GFXTIM_MODE_CNT                                  >  mode                         ) &&
        ( GFXTIM_REL_FRAMES_MIN                            <= reload                       ) &&
        ( ( GFXTIM_REL_RELOAD_MAX + GFXTIM_RELOAD_OFFSET ) >= reload                       ) &&
        ( GFXTIM_FUNCTION_ACTIVE                           == gfxTim_RuntimeData.InitState )    )
    {
        /* The two counters have the same order in the timers list and in the registers */
        const gfxTim_TimerId_t timerItem = (gfxTim_TimerId_t)( (uint32_t)GFXTIM_TIMER_REL_1 + (uint32_t)timerId );
        const gfxTim_RegId_t   regItem   = (gfxTim_RegId_t)( (uint32_t)GFXTIM_REG_RFC1RR + (uint32_t)timerId );
        const gfxTim_Event_t   eventItem = (gfxTim_Event_t)( (uint32_t)GFXTIM_EVENT_RELATIVE_1_RELOAD +
                                                             (uint32_t)timerId );

        retState = GfxTim_Reg_Set_TimerDisable( timerItem );

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_Verified( regItem, GFXTIM_RFC1RR_FRAME, ( reload - GFXTIM_RELOAD_OFFSET ) );
        }
        else
        {
            /* Counter was not stopped */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_TimerMode( timerItem, mode );
        }
        else
        {
            /* Previous step failed */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            /* A reload event of the previous run is not reported */
            GfxTim_Reg_Clear_Flags( gfxTim_EventList[ eventItem ].FlagMask );

            retState = GfxTim_Reg_Set_TimerEnable( timerItem );
        }
        else
        {
            /* Previous step failed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)timerId;
    (void)reload;
    (void)mode;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Sets the line of a line compare channel of the absolute line counter.
 *
 * \param compareId [in]: Line compare channel.
 * \param line      [in]: Line number (0 ... 4095) at which the event \ref GFXTIM_EVENT_LINE_COMPARE_1 /
 *                        \ref GFXTIM_EVENT_LINE_COMPARE_2 occurs.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid parameter,
 *         module not initialized, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_LineCompare( gfxTim_CompareId_t compareId, gfxTim_Line_t line )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_COMPARE_CNT     >  compareId                    ) &&
        ( GFXTIM_LINE_MAX        >= line                         ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        const gfxTim_RegId_t regItem = (gfxTim_RegId_t)( (uint32_t)GFXTIM_REG_ALCC1R + (uint32_t)compareId );

        retState = GfxTim_Reg_Set_Verified( regItem, GFXTIM_ALCC1R_LINE, line );
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)compareId;
    (void)line;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Gets the value of the absolute line counter (the line of the current frame).
 *
 * \param line [out]: Pointer to the line counter value. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (also when the
 *         module is not initialized).
 */
gfxTim_RequestState_t GfxTim_Get_LinePosition( gfxTim_Line_t * const line )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_NULL_PTR        != line                         ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        *line    = GfxTim_Get_RegVal( GFXTIM_REG_ALCR, GFXTIM_ALCR_LINE );
        retState = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)line;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Configures the tearing-effect detection (source and active edge).
 *
 * The measured period is restarted (the next event is the first one again).
 *
 * \param tearingConfig [in]: Pointer to the tearing-effect configuration. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid parameter, HSYNC /
 *         VSYNC source with the free-running clock, module not initialized, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_TearingEffectConfig( const gfxTim_TearingConfig_t * const tearingConfig )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    uint32_t tearingValue = GFXTIM_FIELD_CLEAR;

    if( ( GFXTIM_NULL_PTR        != tearingConfig                ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        retState = GfxTimPriv_Calc_Tearing( tearingConfig, gfxTim_RuntimeData.ClockSource, &tearingValue );

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_CR, ( GFXTIM_CR_TES | GFXTIM_CR_TEPOL ), tearingValue );
        }
        else
        {
            /* Invalid configuration, nothing is written */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            gfxTim_RuntimeData.TearingSource    = tearingConfig->Source;
            gfxTim_RuntimeData.TearingPrevValid = GFXTIM_FUNCTION_INACTIVE;
            gfxTim_RuntimeData.TearingPacked    = GFXTIM_COUNT_NONE;
        }
        else
        {
            /* Tearing effect was not reconfigured */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)tearingConfig;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Gets the position of the last tearing-effect event.
 *
 * The absolute time is read by the interrupt at every tearing-effect event, the event has to be armed by
 * \ref GfxTim_Set_EventActive. Zero is returned until the first event came (the number of the frames
 * is 0 for the first event).
 *
 * \param period [out]: Pointer to the position of the last tearing-effect event. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (also when the
 *         module is not initialized).
 */
gfxTim_RequestState_t GfxTim_Get_TearingEffectPeriod( gfxTim_TearingPeriod_t * const period )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_NULL_PTR        != period                       ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        /* The position is stored as one word, the interrupt can not change it between the two fields */
        const uint32_t packed = gfxTim_RuntimeData.TearingPacked;

        period->Frames = ( ( packed & GFXTIM_ATR_FRAME_Msk ) >> GFXTIM_ATR_FRAME_Pos );
        period->Line   = ( ( packed & GFXTIM_ATR_LINE_Msk  ) >> GFXTIM_ATR_LINE_Pos  );
        retState       = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)period;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Arms an event.
 *
 * The flag of the event is cleared, the interrupt of the event is enabled when the callback for it is
 * configured (event callback, tearing-effect callback, watchdog callback) and the event generator of
 * the trigger output is enabled when the event is routed to one (\ref GfxTim_Set_TriggerOutput).
 *
 * \param event [in]: Event to arm.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid event, module
 *         not initialized, the event has neither a callback nor a trigger output, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_EventActive( gfxTim_Event_t event )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_EVENT_CNT       >  event                        ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        retState = GfxTimPriv_Set_Gate( event, GFXTIM_FUNCTION_ACTIVE );

        if( GFXTIM_REQUEST_OK == retState )
        {
            gfxTim_RuntimeData.EventState[ event ] = GFXTIM_FUNCTION_ACTIVE;
        }
        else
        {
            /* Event was not armed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)event;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Disarms an event (interrupt and event generator of its trigger output are disabled, the flag is cleared).
 *
 * \param event [in]: Event to disarm.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid event, module
 *         not initialized, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_EventInactive( gfxTim_Event_t event )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_EVENT_CNT       >  event                        ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        retState = GfxTimPriv_Set_Gate( event, GFXTIM_FUNCTION_INACTIVE );

        if( GFXTIM_REQUEST_OK == retState )
        {
            gfxTim_RuntimeData.EventState[ event ] = GFXTIM_FUNCTION_INACTIVE;
        }
        else
        {
            /* Event was not disarmed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)event;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Routes an event to a trigger output (an event generator of the hardware).
 *
 * The event generator combines a frame event with a line event: the module programs the event as the
 * frame event (absolute compare, relative counter reload) or as the line event (line compare, tearing
 * effect) of the generator of the trigger. The watchdog alarm can not be routed. A previous trigger output of the
 * event is released. The generator is enabled when the event is armed (\ref GfxTim_Set_EventActive; an event
 * which is armed already is enabled at once). Every trigger output serves one event.
 *
 * \param event   [in]: Event to route.
 * \param trigger [in]: Trigger output, \ref GFXTIM_TRIGGER_UNUSED releases the trigger output of the event.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid parameter, the
 *         event can not be routed, the trigger output serves another event, module not initialized, read-back
 *         mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_TriggerOutput( gfxTim_Event_t event, gfxTim_Trigger_t trigger )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_EVENT_CNT       >  event                        ) &&
        ( GFXTIM_TRIGGER_CNT     >  trigger                      ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        gfxTim_FunctionState_t usable = GFXTIM_FUNCTION_ACTIVE;

        if( GFXTIM_TRIGGER_UNUSED != trigger )
        {
            /* The event has to be routable and the trigger output free */
            usable = gfxTim_EventList[ event ].TriggerOk;

            for( uint32_t idx = 0u; ( GFXTIM_EVENT_CNT > idx ); idx++ )
            {
                if( ( idx     != (uint32_t)event                      ) &&
                    ( trigger == gfxTim_RuntimeData.EventTrigger[idx] )    )
                {
                    usable = GFXTIM_FUNCTION_INACTIVE;
                }
                else
                {
                    /* The trigger output is not used by this other event */
                }
            }
        }
        else
        {
            /* Release of the trigger output, no condition */
        }

        if( GFXTIM_FUNCTION_ACTIVE == usable )
        {
            retState = GFXTIM_REQUEST_OK;
        }
        else
        {
            retState = GFXTIM_REQUEST_ERROR;
        }

        /* Previous trigger output of the event is released */
        const gfxTim_Trigger_t oldTrigger = gfxTim_RuntimeData.EventTrigger[ event ];

        if( ( GFXTIM_REQUEST_OK     == retState   ) &&
            ( GFXTIM_TRIGGER_UNUSED != oldTrigger )    )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVCR,
                                                GFXTIM_EVCR_EN_MASK( oldTrigger ),
                                                GFXTIM_FIELD_CLEAR );

            if( GFXTIM_REQUEST_OK == retState )
            {
                retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVSR,
                                                    GFXTIM_EVSR_GENERATOR_MASK( oldTrigger ),
                                                    GFXTIM_FIELD_CLEAR );
            }
            else
            {
                /* Generator was not disabled */
            }

            if( GFXTIM_REQUEST_OK == retState )
            {
                gfxTim_RuntimeData.EventTrigger[ event ] = GFXTIM_TRIGGER_UNUSED;
            }
            else
            {
                /* Previous trigger output was not released */
            }
        }
        else
        {
            /* Nothing to release or invalid request */
        }

        /* New trigger output */
        if( ( GFXTIM_REQUEST_OK     == retState ) &&
            ( GFXTIM_TRIGGER_UNUSED != trigger  )    )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVSR,
                                                GFXTIM_EVSR_GENERATOR_MASK( trigger ),
                                                GFXTIM_EVSR_GENERATOR_VAL( trigger,
                                                                           gfxTim_EventList[ event ].FrameSel,
                                                                           gfxTim_EventList[ event ].LineSel ) );

            if( GFXTIM_REQUEST_OK == retState )
            {
                gfxTim_RuntimeData.EventTrigger[ event ] = trigger;
            }
            else
            {
                /* Selection was not written */
            }

            if( ( GFXTIM_REQUEST_OK      == retState                               ) &&
                ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.EventState[ event ] )    )
            {
                retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVCR,
                                                    GFXTIM_EVCR_EN_MASK( trigger ),
                                                    GFXTIM_EVCR_EN_MASK( trigger ) );
            }
            else
            {
                /* Event is not armed or the previous step failed, generator stays disabled */
            }
        }
        else
        {
            /* Trigger output is released only or the previous step failed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)event;
    (void)trigger;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Configures the watchdog: the timeout in frames.
 *
 * The watchdog counts the frame clock down from the timeout, it is started by \ref GfxTim_Set_WatchdogActive
 * (the counter is loaded at the start) and reloaded by \ref GfxTim_Set_WatchdogRefresh. When it reaches zero it
 * stops and raises the alarm (event \ref GFXTIM_EVENT_WATCHDOG).
 *
 * \param timeoutFrames [in]: Number of the frames until the alarm (1 ... 65535).
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (invalid timeout, module
 *         not initialized, read-back mismatch).
 */
gfxTim_RequestState_t GfxTim_Set_WatchdogConfig( gfxTim_Frame_t timeoutFrames )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_WDG_FRAMES_MIN  <= timeoutFrames                ) &&
        ( GFXTIM_WDG_RELOAD_MAX  >= timeoutFrames                ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_WDGTCR,
                                            ( GFXTIM_WDGTCR_WDGCS | GFXTIM_WDGTCR_WDGHRC ),
                                            GFXTIM_WDGTCR_WDGCS_VAL( GFXTIM_WDGTCR_WDGCS_FRAME ) );

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_WDGRR, GFXTIM_WDGRR_RELOAD, timeoutFrames );
        }
        else
        {
            /* Clock source was not written */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            gfxTim_RuntimeData.WatchdogTimeout = timeoutFrames;
        }
        else
        {
            /* Watchdog was not configured */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)timeoutFrames;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Starts the watchdog (the counter is loaded with the configured timeout).
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (the watchdog is not
 *         configured by \ref GfxTim_Set_WatchdogConfig, module not initialized, start not confirmed).
 */
gfxTim_RequestState_t GfxTim_Set_WatchdogActive( void )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState       ) &&
        ( GFXTIM_COUNT_NONE      != gfxTim_RuntimeData.WatchdogTimeout )    )
    {
        /* An alarm of the previous run is not reported */
        GfxTim_Reg_Clear_Flags( GFXTIM_ISR_WDGAF | GFXTIM_ISR_WDGPF );

        retState = GfxTim_Reg_Set_WatchdogEnable();
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Stops the watchdog.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (module not
 *         initialized, stop not confirmed).
 */
gfxTim_RequestState_t GfxTim_Set_WatchdogInactive( void )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )
    {
        retState = GfxTim_Reg_Set_WatchdogDisable();
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Reloads the watchdog counter with the configured timeout (the application confirms that the
 *        graphic pipeline works).
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (module not
 *         initialized or the watchdog is not running).
 */
gfxTim_RequestState_t GfxTim_Set_WatchdogRefresh( void )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    gfxTim_FunctionState_t watchdogState = GFXTIM_FUNCTION_INACTIVE;

    if( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )
    {
        watchdogState = GfxTim_Reg_Get_WatchdogState();
    }
    else
    {
        /* Module is not initialized, the watchdog state is not read */
    }

    if( GFXTIM_FUNCTION_ACTIVE == watchdogState )
    {
        GfxTim_Reg_Set_WatchdogReload();

        retState = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Sets the priority of the interrupt of the module.
 *
 * \param irqPriority [in]: Interrupt priority (0 - highest priority).
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (module not initialized
 *         or the priority was refused by the NVIC module).
 */
gfxTim_RequestState_t GfxTim_Set_IrqPriority( gfxTim_IrqPrio_t irqPriority )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )
    {
        const nvic_RequestState_t nvicState = Nvic_Set_PeriphIrq_Prio( NVIC_PERIPH_IRQ_GFXTIM, irqPriority );

        if( NVIC_REQUEST_OK == nvicState )
        {
            retState = GFXTIM_REQUEST_OK;
        }
        else
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)irqPriority;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Gets the priority of the interrupt of the module.
 *
 * \param irqPriority [out]: Pointer to the interrupt priority. Must not be GFXTIM_NULL_PTR.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (module not initialized
 *         or the priority can not be read from the NVIC module).
 */
gfxTim_RequestState_t GfxTim_Get_IrqPriority( gfxTim_IrqPrio_t * const irqPriority )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( ( GFXTIM_NULL_PTR        != irqPriority                  ) &&
        ( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.InitState )    )
    {
        const nvic_RequestState_t nvicState = Nvic_Get_PeriphIrq_Prio( NVIC_PERIPH_IRQ_GFXTIM, irqPriority );

        if( NVIC_REQUEST_OK == nvicState )
        {
            retState = GFXTIM_REQUEST_OK;
        }
        else
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)irqPriority;
#endif /* GFXTIM */

    return ( retState );
}


/**
 * \brief Configures the tearing-effect input pin (alternate function, no pull - the panel drives the signal).
 *
 * \param tearingEffectPin [in]: Pin of the tearing-effect input.
 *
 * \return Function processing state. Returns \ref GFXTIM_REQUEST_OK if request
 *         was processed without problems. Otherwise returns \ref GFXTIM_REQUEST_ERROR (unused pin or the pin
 *         was refused by the GPIO module).
 */
gfxTim_RequestState_t GfxTim_InitTearingEffectGpio( gfxTim_TePin_t tearingEffectPin )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

#if defined(GFXTIM)
    if( GFXTIM_TE_PIN_UNUSED != tearingEffectPin )
    {
        gpio_Config_t gpioConfig;

        gpioConfig.PortId         = (gpio_PortId_t)GFXTIM_BIT_MASK_DECODE_PORT( tearingEffectPin );
        gpioConfig.PinId          = (gpio_PinId_t)GFXTIM_BIT_MASK_DECODE_PIN( tearingEffectPin );
        gpioConfig.PinMode        = GPIO_PIN_MODE_ALTERNATE;
        gpioConfig.PinPull        = GPIO_PIN_PULL_NONE;
        gpioConfig.PinSpeed       = GPIO_PIN_SPEED_VERY_HIGH;
        gpioConfig.PinOutType     = GPIO_PIN_OUTPUT_PUSHPULL;
        gpioConfig.PinAltFunction = (gpio_AltFunction_t)GFXTIM_BIT_MASK_DECODE_AF( tearingEffectPin );
        gpioConfig.PinActiveLevel = GPIO_PIN_LEVEL_HIGH;

        const gpio_RequestState_t gpioState = Gpio_Init( &gpioConfig );

        if( GPIO_REQUEST_OK == gpioState )
        {
            retState = GFXTIM_REQUEST_OK;
        }
        else
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
    }
    else
    {
        /* Unused pin, no action required */
        retState = GFXTIM_REQUEST_ERROR;
    }
#else
    (void)tearingEffectPin;
#endif /* GFXTIM */

    return ( retState );
}

#if defined(GFXTIM)

/* =========================== LOCAL FUNCTIONS ============================== */

/**
 * \brief Calculates the values of the hardware of the clock generator.
 *
 * LTDC / DCMI: line clock = HSYNC rising edge, frame clock = VSYNC rising edge of the synchronization
 * source, the counters of the clock generator are disabled. Free-running: the line-clock counter on the
 * peripheral clock gives the line clock, the frame-clock counter counts the line clock underflows and gives
 * the frame clock; the line period is rounded down to whole clock cycles (the achieved frame rate is not below
 * the required one).
 *
 * \param clockConfig [in] : Pointer to the clock configuration. Must not be GFXTIM_NULL_PTR.
 * \param calcClock   [out]: Pointer to the values of the hardware. Must not be GFXTIM_NULL_PTR.
 *
 * \return \ref GFXTIM_REQUEST_OK if the configuration is valid. Otherwise \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimPriv_Calc_Clock( const gfxTim_ClockConfig_t * const clockConfig,
                                                    gfxTim_CalcClock_t * const calcClock )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( ( GFXTIM_NULL_PTR != clockConfig ) &&
        ( GFXTIM_NULL_PTR != calcClock   )    )
    {
        calcClock->SyncValue    = GFXTIM_FIELD_CLEAR;
        calcClock->CgcrValue    = GFXTIM_FIELD_CLEAR;
        calcClock->LccReload    = GFXTIM_FIELD_CLEAR;
        calcClock->FccReload    = GFXTIM_FIELD_CLEAR;
        calcClock->CountersUsed = GFXTIM_FUNCTION_INACTIVE;
        calcClock->FrameRate    = GFXTIM_FREQ_NONE;

        if( ( GFXTIM_CLK_LTDC == clockConfig->Source ) ||
            ( GFXTIM_CLK_DCMI == clockConfig->Source )    )
        {
            if( GFXTIM_CLK_LTDC == clockConfig->Source )
            {
                calcClock->SyncValue = GFXTIM_CR_SYNCS_VAL( GFXTIM_CR_SYNCS_LTDC );
            }
            else
            {
                calcClock->SyncValue = GFXTIM_CR_SYNCS_VAL( GFXTIM_CR_SYNCS_DCMI );
            }

            calcClock->CgcrValue = ( GFXTIM_CGCR_LCS_VAL( GFXTIM_CGCR_SRC_HSYNC_RISING ) |
                                     GFXTIM_CGCR_FCS_VAL( GFXTIM_CGCR_SRC_VSYNC_RISING )   );
            retState = GFXTIM_REQUEST_OK;
        }
        else if( GFXTIM_CLK_FREE_RUNNING == clockConfig->Source )
        {
            rcc_FreqHz_t clkHz = GFXTIM_FREQ_NONE;

            const rcc_RequestState_t rccState = Rcc_Get_PeriphClk( RCC_PERIPH_GFXTIM, &clkHz );

            /* Line period in clock cycles = clock / ( frame rate * lines per frame ), products in 64 bit */
            const uint64_t periodCnt  = ( (uint64_t)clockConfig->FrameRate * (uint64_t)clockConfig->LinesPerFrame );
            uint64_t       lineTicks  = GFXTIM_COUNT_NONE;

            if( ( RCC_REQUEST_OK                                         == rccState                   ) &&
                ( GFXTIM_FREQ_NONE                                       != clkHz                      ) &&
                ( GFXTIM_LINES_MIN                                       <= clockConfig->LinesPerFrame ) &&
                ( ( GFXTIM_FRAME_CLK_RELOAD_MAX + GFXTIM_RELOAD_OFFSET ) >= clockConfig->LinesPerFrame ) &&
                ( GFXTIM_COUNT_NONE                                      != periodCnt                  )    )
            {
                lineTicks = ( (uint64_t)clkHz / periodCnt );
            }
            else
            {
                /* Clock unknown or invalid number of lines or frame rate, the period stays zero */
            }

            if( ( GFXTIM_LINE_TICKS_MIN                                 <= lineTicks ) &&
                ( ( GFXTIM_LINE_CLK_RELOAD_MAX + GFXTIM_RELOAD_OFFSET ) >= lineTicks )    )
            {
                calcClock->CgcrValue    = ( GFXTIM_CGCR_LCS_VAL( GFXTIM_CGCR_SRC_COUNTER_LINE )    |
                                            GFXTIM_CGCR_LCCCS                                      |
                                            GFXTIM_CGCR_FCS_VAL( GFXTIM_CGCR_SRC_COUNTER_FRAME )   |
                                            GFXTIM_CGCR_FCCCS_VAL( GFXTIM_CGCR_FCCCS_LINE_UF )       );
                calcClock->LccReload    = (uint32_t)( lineTicks - GFXTIM_RELOAD_OFFSET );
                calcClock->FccReload    = ( clockConfig->LinesPerFrame - GFXTIM_RELOAD_OFFSET );
                calcClock->CountersUsed = GFXTIM_FUNCTION_ACTIVE;
                calcClock->FrameRate    = (gfxTim_FreqHz_t)( (uint64_t)clkHz /
                                                             ( lineTicks * (uint64_t)clockConfig->LinesPerFrame ) );
                retState = GFXTIM_REQUEST_OK;
            }
            else
            {
                /* Line period out of the range of the line-clock counter */
                retState = GFXTIM_REQUEST_ERROR;
            }
        }
        else
        {
            /* Invalid clock source */
            retState = GFXTIM_REQUEST_ERROR;
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Calculates the value of the tearing-effect fields of CR register.
 *
 * \param tearingConfig [in] : Pointer to the tearing-effect configuration. Must not be GFXTIM_NULL_PTR.
 * \param clockSource   [in] : Clock source the configuration is used with.
 * \param tearingValue  [out]: Pointer to the value of the TES and TEPOL fields. Must not be GFXTIM_NULL_PTR.
 *
 * \return \ref GFXTIM_REQUEST_OK if the configuration is valid. Otherwise \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimPriv_Calc_Tearing( const gfxTim_TearingConfig_t * const tearingConfig,
                                                      gfxTim_ClockSource_t clockSource,
                                                      uint32_t * const tearingValue )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( ( GFXTIM_NULL_PTR      != tearingConfig         ) &&
        ( GFXTIM_NULL_PTR      != tearingValue          ) &&
        ( GFXTIM_TE_SOURCE_CNT >  tearingConfig->Source ) &&
        ( GFXTIM_EDGE_CNT      >  tearingConfig->Edge   )    )
    {
        uint32_t value = GFXTIM_FIELD_CLEAR;

        if( GFXTIM_TE_SOURCE_PIN == tearingConfig->Source )
        {
            value    = GFXTIM_CR_TES_VAL( GFXTIM_CR_TES_PIN );
            retState = GFXTIM_REQUEST_OK;
        }
        else if( GFXTIM_CLK_FREE_RUNNING != clockSource )
        {
            /* HSYNC and VSYNC come from the synchronization source (LTDC or DCMI) */
            if( GFXTIM_TE_SOURCE_HSYNC == tearingConfig->Source )
            {
                value = GFXTIM_CR_TES_VAL( GFXTIM_CR_TES_HSYNC );
            }
            else
            {
                value = GFXTIM_CR_TES_VAL( GFXTIM_CR_TES_VSYNC );
            }

            retState = GFXTIM_REQUEST_OK;
        }
        else
        {
            /* No synchronization source with the free-running clock */
            retState = GFXTIM_REQUEST_ERROR;
        }

        if( GFXTIM_EDGE_FALLING == tearingConfig->Edge )
        {
            value |= GFXTIM_CR_TEPOL;
        }
        else
        {
            /* Rising edge: the polarity bit stays cleared */
        }

        *tearingValue = value;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Calculates and validates the whole configuration (nothing is written).
 *
 * \param gfxTimConfig [in] : Pointer to the configuration. Must not be GFXTIM_NULL_PTR.
 * \param calcConfig   [out]: Pointer to the values of the hardware. Must not be GFXTIM_NULL_PTR.
 *
 * \return \ref GFXTIM_REQUEST_OK if the configuration is valid. Otherwise \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimPriv_Calc_Config( const gfxTim_Config_t * const gfxTimConfig,
                                                     gfxTim_CalcConfig_t * const calcConfig )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( ( GFXTIM_NULL_PTR != gfxTimConfig ) &&
        ( GFXTIM_NULL_PTR != calcConfig   )    )
    {
        retState = GfxTimPriv_Calc_Clock( &gfxTimConfig->Clock, &calcConfig->Clock );

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTimPriv_Calc_Tearing( &gfxTimConfig->TearingEffect,
                                                gfxTimConfig->Clock.Source,
                                                &calcConfig->TearingValue );
        }
        else
        {
            /* Invalid clock configuration */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Applies the validated configuration: clock, interrupt, registers.
 *
 * \param gfxTimConfig [in]: Pointer to the configuration. Must not be GFXTIM_NULL_PTR.
 * \param calcConfig   [in]: Pointer to the values of the hardware. Must not be GFXTIM_NULL_PTR.
 *
 * \return \ref GFXTIM_REQUEST_OK if the timer runs with the required configuration. Otherwise
 *         \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimPriv_Set_Gfxtim( const gfxTim_Config_t * const gfxTimConfig,
                                                    const gfxTim_CalcConfig_t * const calcConfig )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( ( GFXTIM_NULL_PTR != gfxTimConfig ) &&
        ( GFXTIM_NULL_PTR != calcConfig   )    )
    {
        /*---------------- Data of the previous initialization ---------------*/
        GfxTimPriv_Reset_RuntimeData();

        /*------------------------- Peripheral clock -------------------------*/
        const rcc_RequestState_t rccState = Rcc_Set_PeriphActive( RCC_PERIPH_GFXTIM );

        if( RCC_REQUEST_OK == rccState )
        {
            /* From now on the peripheral is cleared at a failure (GfxTim_Deinit) */
            gfxTim_RuntimeData.InitState = GFXTIM_FUNCTION_ACTIVE;

            /*------ Interrupt deactivation, configuration (activated last) ----*/
            const nvic_RequestState_t nvicState = Nvic_Set_PeriphIrq_Inactive( NVIC_PERIPH_IRQ_GFXTIM );

            if( NVIC_REQUEST_OK == nvicState )
            {
                retState = GfxTimPriv_Set_IsrConfig( gfxTimConfig->IrqPriority );
            }
            else
            {
                retState = GFXTIM_REQUEST_ERROR;
            }
        }
        else
        {
            /* Peripheral clock can not be activated */
            retState = GFXTIM_REQUEST_ERROR;
        }

        /*------------- Events, interrupts and the watchdog cleared ----------*/
        if( GFXTIM_REQUEST_OK == retState )
        {
            gfxTim_RuntimeData.EventCallback         = gfxTimConfig->EventCallback;
            gfxTim_RuntimeData.TearingEffectCallback = gfxTimConfig->TearingEffectCallback;
            gfxTim_RuntimeData.WatchdogCallback      = gfxTimConfig->WatchdogCallback;

            retState = GfxTimPriv_Set_Cleared();
        }
        else
        {
            /* Previous step failed */
        }

        /*---------------- Tearing-effect configuration (CR) -----------------*/
        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_CR,
                                                ( GFXTIM_CR_TES | GFXTIM_CR_TEPOL ),
                                                calcConfig->TearingValue );
        }
        else
        {
            /* Previous step failed */
        }

        /*------------------------- Clock generator --------------------------*/
        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTimPriv_Set_Clock( &calcConfig->Clock );
        }
        else
        {
            /* Previous step failed */
        }

        /*----------------------- Interrupt activation -----------------------*/
        if( GFXTIM_REQUEST_OK == retState )
        {
            const nvic_RequestState_t nvicState = Nvic_Set_PeriphIrq_Active( NVIC_PERIPH_IRQ_GFXTIM );

            if( NVIC_REQUEST_OK == nvicState )
            {
                gfxTim_RuntimeData.ClockSource    = gfxTimConfig->Clock.Source;
                gfxTim_RuntimeData.FrameRate      = calcConfig->Clock.FrameRate;
                gfxTim_RuntimeData.TearingSource  = gfxTimConfig->TearingEffect.Source;
            }
            else
            {
                retState = GFXTIM_REQUEST_ERROR;
            }
        }
        else
        {
            /* Previous step failed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Configures the interrupt handler and the priority in NVIC module (the interrupt is not activated).
 *
 * \param irqPriority [in]: Interrupt priority.
 *
 * \return \ref GFXTIM_REQUEST_OK if the NVIC module accepted both. Otherwise \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimPriv_Set_IsrConfig( gfxTim_IrqPrio_t irqPriority )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;
    nvic_RequestState_t   nvicState = Nvic_Set_PeriphIrq_Handler( NVIC_PERIPH_IRQ_GFXTIM, GfxTimPriv_IsrHandler );

    if( NVIC_REQUEST_OK == nvicState )
    {
        nvicState = Nvic_Set_PeriphIrq_Prio( NVIC_PERIPH_IRQ_GFXTIM, irqPriority );
    }
    else
    {
        /* Handler configuration failed */
    }

    if( NVIC_REQUEST_OK == nvicState )
    {
        retState = GFXTIM_REQUEST_OK;
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Stops the counters and the watchdog, disables all events and interrupts and clears the flags.
 *
 * \return \ref GFXTIM_REQUEST_OK if every step was confirmed. Otherwise \ref GFXTIM_REQUEST_ERROR (all
 *         steps are done anyway).
 */
static gfxTim_RequestState_t GfxTimPriv_Set_Cleared( void )
{
    gfxTim_RequestState_t retState  = GfxTimPriv_Set_TimersStopped();
    gfxTim_RequestState_t stepState = GfxTim_Reg_Set_WatchdogDisable();

    if( GFXTIM_REQUEST_OK != stepState )
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
    else
    {
        /* Watchdog is stopped */
    }

    stepState = GfxTim_Reg_Set_Verified( GFXTIM_REG_IER, GFXTIM_IER_ALL, GFXTIM_FIELD_CLEAR );

    if( GFXTIM_REQUEST_OK != stepState )
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
    else
    {
        /* Interrupts are disabled */
    }

    stepState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVCR, GFXTIM_ALL_BITS, GFXTIM_FIELD_CLEAR );

    if( GFXTIM_REQUEST_OK != stepState )
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
    else
    {
        /* Event generators are disabled */
    }

    stepState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVSR, GFXTIM_ALL_BITS, GFXTIM_FIELD_CLEAR );

    if( GFXTIM_REQUEST_OK != stepState )
    {
        retState = GFXTIM_REQUEST_ERROR;
    }
    else
    {
        /* Event generators select no event */
    }

    GfxTim_Reg_Clear_Flags( GFXTIM_FLAGS_ALL );

    return ( retState );
}


/**
 * \brief Writes the clock generator: stops the counters, selects the synchronization source and the clock
 *        sources, loads the counters of the clock generator and starts the absolute counters.
 *
 * \param calcClock [in]: Pointer to the values of the hardware. Must not be GFXTIM_NULL_PTR.
 *
 * \return \ref GFXTIM_REQUEST_OK if every register value was read back and the absolute counters run.
 *         Otherwise \ref GFXTIM_REQUEST_ERROR.
 */
static gfxTim_RequestState_t GfxTimPriv_Set_Clock( const gfxTim_CalcClock_t * const calcClock )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( GFXTIM_NULL_PTR != calcClock )
    {
        retState = GfxTimPriv_Set_TimersStopped();

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_CR, GFXTIM_CR_SYNCS, calcClock->SyncValue );
        }
        else
        {
            /* Counters were not stopped */
        }

        if( ( GFXTIM_REQUEST_OK      == retState                ) &&
            ( GFXTIM_FUNCTION_ACTIVE == calcClock->CountersUsed )    )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_LCCRR, GFXTIM_LCCRR_RELOAD, calcClock->LccReload );

            if( GFXTIM_REQUEST_OK == retState )
            {
                retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_FCCRR, GFXTIM_FCCRR_RELOAD, calcClock->FccReload );
            }
            else
            {
                /* Reload value of the line-clock counter was not written */
            }
        }
        else
        {
            /* Counters of the clock generator are not used or the previous step failed */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_CGCR, GFXTIM_CGCR_SRC_MASK, calcClock->CgcrValue );
        }
        else
        {
            /* Previous step failed */
        }

        if( ( GFXTIM_REQUEST_OK      == retState                ) &&
            ( GFXTIM_FUNCTION_ACTIVE == calcClock->CountersUsed )    )
        {
            /* The counters take over the reload values (force reload bits are write-only commands) */
            GfxTim_Set_RegVal( GFXTIM_REG_CGCR,
                               ( GFXTIM_CGCR_LCCFR | GFXTIM_CGCR_FCCFR ),
                               ( GFXTIM_CGCR_LCCFR | GFXTIM_CGCR_FCCFR ) );
        }
        else
        {
            /* No reload of the counters of the clock generator needed */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_TimerEnable( GFXTIM_TIMER_ABS_FRAME );
        }
        else
        {
            /* Previous step failed */
        }

        if( GFXTIM_REQUEST_OK == retState )
        {
            retState = GfxTim_Reg_Set_TimerEnable( GFXTIM_TIMER_ABS_LINE );
        }
        else
        {
            /* Previous step failed */
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Stops all counters (absolute and relative).
 *
 * \return \ref GFXTIM_REQUEST_OK if all counters are stopped. Otherwise \ref GFXTIM_REQUEST_ERROR (all
 *         counters are commanded anyway).
 */
static gfxTim_RequestState_t GfxTimPriv_Set_TimersStopped( void )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_OK;

    for( uint32_t idx = 0u; ( (uint32_t)GFXTIM_TIMER_CNT > idx ); idx++ )
    {
        const gfxTim_RequestState_t stepState = GfxTim_Reg_Set_TimerDisable( (gfxTim_TimerId_t)idx );

        if( GFXTIM_REQUEST_OK != stepState )
        {
            retState = GFXTIM_REQUEST_ERROR;
        }
        else
        {
            /* Counter is stopped */
        }
    }

    return ( retState );
}


/**
 * \brief Arms or disarms an event: its flag, the interrupt enable bit (when its callback exists) and the
 *        enable bit of the event generator of its trigger output (when it is routed).
 *
 * \param event      [in]: Event.
 * \param eventState [in]: \ref GFXTIM_FUNCTION_ACTIVE arms the event, \ref GFXTIM_FUNCTION_INACTIVE disarms it.
 *
 * \return \ref GFXTIM_REQUEST_OK if the registers were read back. \ref GFXTIM_REQUEST_ERROR when the event to be armed
 *         has neither a callback nor a trigger output, for an invalid event and at a read-back mismatch.
 */
static gfxTim_RequestState_t GfxTimPriv_Set_Gate( gfxTim_Event_t event, gfxTim_FunctionState_t eventState )
{
    gfxTim_RequestState_t retState = GFXTIM_REQUEST_ERROR;

    if( GFXTIM_EVENT_CNT > event )
    {
        gfxTim_FunctionState_t callbackState = GFXTIM_FUNCTION_INACTIVE;
        const gfxTim_Trigger_t trigger       = gfxTim_RuntimeData.EventTrigger[ event ];
        const uint32_t         ierMask       = gfxTim_EventList[ event ].IerMask;
        uint32_t               ierValue      = GFXTIM_FIELD_CLEAR;
        uint32_t               evcrValue     = GFXTIM_FIELD_CLEAR;

        if( ( ( GFXTIM_EVENT_TEARING_EFFECT >  event                                    ) &&
              ( GFXTIM_NULL_PTR             != gfxTim_RuntimeData.EventCallback         )    ) ||
            ( ( GFXTIM_EVENT_TEARING_EFFECT == event                                    ) &&
              ( GFXTIM_NULL_PTR             != gfxTim_RuntimeData.TearingEffectCallback )    ) ||
            ( ( GFXTIM_EVENT_WATCHDOG       == event                                    ) &&
              ( GFXTIM_NULL_PTR             != gfxTim_RuntimeData.WatchdogCallback      )    )    )
        {
            callbackState = GFXTIM_FUNCTION_ACTIVE;
        }
        else
        {
            /* No callback for the event, no interrupt */
        }

        if( GFXTIM_FUNCTION_ACTIVE == eventState )
        {
            if( GFXTIM_FUNCTION_ACTIVE == callbackState )
            {
                ierValue = ierMask;
            }
            else
            {
                /* Interrupt stays disabled */
            }

            if( GFXTIM_TRIGGER_UNUSED != trigger )
            {
                evcrValue = GFXTIM_EVCR_EN_MASK( trigger );
            }
            else
            {
                /* Event is not routed to a trigger output */
            }
        }
        else
        {
            /* Disarmed event: interrupt and event generator disabled */
        }

        if( ( GFXTIM_FUNCTION_ACTIVE == eventState ) &&
            ( GFXTIM_FIELD_CLEAR     == ierValue   ) &&
            ( GFXTIM_FIELD_CLEAR     == evcrValue  )    )
        {
            /* Nothing would be armed: neither a callback nor a trigger output */
            retState = GFXTIM_REQUEST_ERROR;
        }
        else
        {
            /* Flag is cleared before the interrupt is enabled (and when the event is disarmed) */
            GfxTim_Reg_Clear_Flags( gfxTim_EventList[ event ].FlagMask );

            retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_IER, ierMask, ierValue );

            if( ( GFXTIM_REQUEST_OK     == retState ) &&
                ( GFXTIM_TRIGGER_UNUSED != trigger  )    )
            {
                retState = GfxTim_Reg_Set_Verified( GFXTIM_REG_EVCR, GFXTIM_EVCR_EN_MASK( trigger ), evcrValue );
            }
            else
            {
                /* Event has no trigger output or the previous step failed */
            }
        }
    }
    else
    {
        retState = GFXTIM_REQUEST_ERROR;
    }

    return ( retState );
}


/**
 * \brief Sets the runtime data to the state of an initialization which did not happen yet.
 */
static void GfxTimPriv_Reset_RuntimeData( void )
{
    gfxTim_RuntimeData.InitState             = GFXTIM_FUNCTION_INACTIVE;
    gfxTim_RuntimeData.ClockSource           = GFXTIM_CLK_LTDC;
    gfxTim_RuntimeData.TearingSource         = GFXTIM_TE_SOURCE_PIN;
    gfxTim_RuntimeData.FrameRate             = GFXTIM_FREQ_NONE;
    gfxTim_RuntimeData.EventCallback         = GFXTIM_NULL_PTR;
    gfxTim_RuntimeData.TearingEffectCallback = GFXTIM_NULL_PTR;
    gfxTim_RuntimeData.WatchdogCallback      = GFXTIM_NULL_PTR;
    gfxTim_RuntimeData.TearingPacked         = GFXTIM_COUNT_NONE;
    gfxTim_RuntimeData.TearingPrevFrame      = GFXTIM_COUNT_NONE;
    gfxTim_RuntimeData.TearingPrevValid      = GFXTIM_FUNCTION_INACTIVE;
    gfxTim_RuntimeData.WatchdogTimeout       = GFXTIM_COUNT_NONE;

    for( uint32_t idx = 0u; ( (uint32_t)GFXTIM_EVENT_CNT > idx ); idx++ )
    {
        gfxTim_RuntimeData.EventTrigger[idx] = GFXTIM_TRIGGER_UNUSED;
        gfxTim_RuntimeData.EventState[idx]   = GFXTIM_FUNCTION_INACTIVE;
    }
}


/**
 * \brief Reads the absolute time of a tearing-effect event, stores its position and the number of the
 *        frames since the previous event and calls the callback.
 */
static void GfxTimPriv_Notify_TearingEffect( void )
{
    const uint32_t       atrValue = GfxTim_Get_RegVal( GFXTIM_REG_ATR, GFXTIM_ALL_BITS );
    const gfxTim_Frame_t frame    = ( ( atrValue & GFXTIM_ATR_FRAME_Msk ) >> GFXTIM_ATR_FRAME_Pos );
    const gfxTim_Line_t  line     = ( ( atrValue & GFXTIM_ATR_LINE_Msk  ) >> GFXTIM_ATR_LINE_Pos  );
    gfxTim_Frame_t       frames   = GFXTIM_COUNT_NONE;

    if( GFXTIM_FUNCTION_ACTIVE == gfxTim_RuntimeData.TearingPrevValid )
    {
        /* The frame counter wraps at 20 bit */
        frames = ( ( frame - gfxTim_RuntimeData.TearingPrevFrame ) & GFXTIM_ABS_FRAME_MAX );
    }
    else
    {
        /* First event: there is no previous one */
        frames = GFXTIM_COUNT_NONE;
    }

    gfxTim_RuntimeData.TearingPrevFrame = frame;
    gfxTim_RuntimeData.TearingPrevValid = GFXTIM_FUNCTION_ACTIVE;
    gfxTim_RuntimeData.TearingPacked    = GFXTIM_TEAR_PACK( frames, line );

    if( GFXTIM_NULL_PTR != gfxTim_RuntimeData.TearingEffectCallback )
    {
        const gfxTim_TearingPeriod_t period = { .Frames = frames, .Line = line };

        gfxTim_RuntimeData.TearingEffectCallback( &period );
    }
    else
    {
        /* Callback is not configured */
    }
}

/* =========================== INTERRUPT HANDLERS =========================== */

/**
 * \brief GFXTIM interrupt handler.
 *
 * Serves the flags which are enabled: the flag is cleared before the callback is called, so the
 * callback can arm or disarm the event again. The timer events pass their counter value to the event
 * callback, the tearing effect measures its position, the watchdog alarm calls its callback.
 */
static void GfxTimPriv_IsrHandler( void )
{
    const uint32_t pending = ( GfxTim_Reg_Get_Flags() & GfxTim_Get_RegVal( GFXTIM_REG_IER, GFXTIM_ALL_BITS ) );

    for( uint32_t idx = 0u; ( (uint32_t)GFXTIM_EVENT_CNT > idx ); idx++ )
    {
        if( GFXTIM_FIELD_CLEAR != ( pending & gfxTim_EventList[idx].FlagMask ) )
        {
            GfxTim_Reg_Clear_Flags( gfxTim_EventList[idx].FlagMask );

            if( (uint32_t)GFXTIM_EVENT_TEARING_EFFECT > idx )
            {
                if( GFXTIM_NULL_PTR != gfxTim_RuntimeData.EventCallback )
                {
                    const uint32_t counterValue = GfxTim_Get_RegVal( gfxTim_EventList[idx].CounterReg,
                                                                     GFXTIM_ALL_BITS );

                    gfxTim_RuntimeData.EventCallback( (gfxTim_Event_t)idx, counterValue );
                }
                else
                {
                    /* Callback is not configured */
                }
            }
            else if( (uint32_t)GFXTIM_EVENT_TEARING_EFFECT == idx )
            {
                GfxTimPriv_Notify_TearingEffect();
            }
            else
            {
                if( GFXTIM_NULL_PTR != gfxTim_RuntimeData.WatchdogCallback )
                {
                    gfxTim_RuntimeData.WatchdogCallback();
                }
                else
                {
                    /* Callback is not configured */
                }
            }
        }
        else
        {
            /* Event is not pending */
        }
    }

    __DSB();
}

#endif /* GFXTIM */
