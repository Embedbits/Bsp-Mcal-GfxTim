/**
 * \author Mr.Nobody
 * \file Test_GfxTim.c
 * \ingroup GfxTim
 * \brief Unit tests of the graphic timer (GFXTIM) module.
 *
 * GfxTim.c and GfxTim_Reg.c are compiled unchanged, the GFXTIM registers are emulated by RegMem, the RCC, NVIC and
 * GPIO modules are mocked by CMock. The peripheral exists on the STM32H5E4, H5E5, H5F4 and H5F5 lines only: on the
 * other lines the tests of the peripheral are ignored and the test of the missing peripheral runs.
 *
 * Values used by the tests (peripheral clock 100 MHz, 60 Hz, 480 lines): the line period is
 * 100 MHz / ( 60 Hz * 480 ) = 3472.2 clock cycles rounded down to 3472 (line-clock counter reload 3471), the
 * frame-clock counter reload is 479, the achieved frame rate is 100 MHz / ( 3472 * 480 ) = 60.006 Hz = 60 Hz.
 *
 * \note Limitations of the register emulation (RegMem registers are plain memory): the behavior of the hardware
 *       is emulated by the HW model UtGfxTim_HwModel, which runs after every store:
 *       - the timers disable register (TDR) clears the enable bit and the status bit of the counter, an enable
 *         bit of the timers configuration register (TCR) sets the status bit (TSR),
 *       - the watchdog disable bit clears the enable and the status bit, the enable bit sets the status bit,
 *       - a write to the interrupt clear register (ICR) clears the flag of the interrupt status register (ISR),
 *         the accumulated clear requests are kept for the tests,
 *       - the counters do not count, the tests preset the counter registers and the flags.
 *       A value which the hardware would not accept (read-back mismatch) is created by the failure bits of the
 *       model (utGfxTim_Fail). Every test case is executed in its own process (CTest).
 *       Unverified on a device: the behavior of the counters, the events and the trigger outputs (no board with
 *       GFXTIM), the tests prove the register values written by the module.
 */

/* ============================= INCLUDES =================================== */
#include "unity.h"                          /* Unity testing framework        */
#include "RegMem.h"                         /* Register memory emulation      */
#include "GfxTim_Port.h"                    /* Module under test              */
#include "GfxTim_Reg.h"                     /* Register access of the module  */
#include "MockRcc_Port.h"                   /* RCC module mock                */
#include "MockNvic_Port.h"                  /* NVIC module mock               */
#include "MockGpio_Port.h"                  /* GPIO module mock               */
#include "Stm32.h"                          /* GFXTIM registers definition    */

/* ========================= SYMBOLIC CONSTANTS ============================= */

/** Expected version of the module */
#define UT_GFXTIM_VERSION_MAJOR             ( 0u )
#define UT_GFXTIM_VERSION_MINOR             ( 1u )
#define UT_GFXTIM_VERSION_PATCH             ( 0u )

/** Register value without any bit set */
#define UT_GFXTIM_ZERO                      ( 0u )

/** Mask of all bits of a register */
#define UT_GFXTIM_ALL_BITS                  ( 0xFFFFFFFFu )

/** Count of calls */
#define UT_GFXTIM_CALLS_ONCE                ( 1u )
#define UT_GFXTIM_CALLS_TWICE               ( 2u )

/** Value of an output which is not changed by a failing getter */
#define UT_GFXTIM_UNTOUCHED                 ( 0x5A5A5A5Au )

/** Interrupt priority used by the tests and the other priority */
#define UT_GFXTIM_IRQ_PRIO                  ( 3u )
#define UT_GFXTIM_IRQ_PRIO_OTHER            ( 5u )

/** Default values of GfxTim_Get_DefaultConfig */
#define UT_GFXTIM_DEFAULT_FRAME_RATE        ( 60u )
#define UT_GFXTIM_DEFAULT_LINES             ( 480u )
#define UT_GFXTIM_DEFAULT_IRQ_PRIO          ( 0u )

/** Peripheral clock of the nominal tests [Hz] */
#define UT_GFXTIM_CLK_HZ                    ( 100000000u )

/** Free-running clock of the nominal tests: reload values and the achieved frame rate */
#define UT_GFXTIM_LINE_RELOAD               ( 3471u )
#define UT_GFXTIM_FRAME_RELOAD              ( 479u )
#define UT_GFXTIM_ACHIEVED_RATE             ( 60u )

/** Fast clock: 3000 Hz with one line per frame at 1 MHz (333.3 clock cycles rounded down to 333) */
#define UT_GFXTIM_CLK_SLOW_HZ               ( 1000000u )
#define UT_GFXTIM_FAST_RATE                 ( 3000u )
#define UT_GFXTIM_FAST_LINE_RELOAD          ( 332u )
#define UT_GFXTIM_FAST_ACHIEVED_RATE        ( 3003u )
#define UT_GFXTIM_ONE_LINE                  ( 1u )

/** Largest number of lines of a frame, 1 Hz at 100 MHz (24414 clock cycles per line) */
#define UT_GFXTIM_LINES_MAX                 ( 4096u )
#define UT_GFXTIM_LINES_ABOVE_MAX           ( 4097u )
#define UT_GFXTIM_LINES_MAX_LINE_RELOAD     ( 24413u )
#define UT_GFXTIM_LINES_MAX_FRAME_RELOAD    ( 4095u )
#define UT_GFXTIM_LINES_MAX_RATE            ( 1u )

/** Shortest line period (2 clock cycles): 2 MHz, 1000 Hz, 1000 lines */
#define UT_GFXTIM_CLK_SHORTEST_HZ           ( 2000000u )
#define UT_GFXTIM_SHORTEST_RATE             ( 1000u )
#define UT_GFXTIM_SHORTEST_LINES            ( 1000u )
#define UT_GFXTIM_SHORTEST_LINE_RELOAD      ( 1u )

/** Line period of one clock cycle: 1 MHz, 1000 Hz, 1000 lines */
#define UT_GFXTIM_ONE_TICK_RATE             ( 1000u )

/** Longest line period (4194304 clock cycles) and one cycle more */
#define UT_GFXTIM_CLK_LONGEST_HZ            ( 4194304u )
#define UT_GFXTIM_CLK_ABOVE_LONGEST_HZ      ( 4194305u )
#define UT_GFXTIM_LONGEST_LINE_RELOAD       ( 0x3FFFFFu )

/** Frame rate of one Hz */
#define UT_GFXTIM_RATE_ONE_HZ               ( 1u )

/** Largest compare value of the absolute frame counter and one above */
#define UT_GFXTIM_ABS_FRAME_MAX             ( 0xFFFFFu )
#define UT_GFXTIM_ABS_FRAME_ABOVE_MAX       ( 0x100000u )

/** Absolute frame counter and line counter values used by the tests */
#define UT_GFXTIM_FRAME_VALUE               ( 0x123u )
#define UT_GFXTIM_LINE_VALUE                ( 100u )
#define UT_GFXTIM_LINE_MAX                  ( 4095u )
#define UT_GFXTIM_LINE_ABOVE_MAX            ( 4096u )

/** Relative frame counters */
#define UT_GFXTIM_REL_FRAMES                ( 10u )
#define UT_GFXTIM_REL_RELOAD                ( 9u )
#define UT_GFXTIM_REL_FRAMES_MAX            ( 4096u )
#define UT_GFXTIM_REL_RELOAD_MAX            ( 4095u )
#define UT_GFXTIM_REL_FRAMES_ABOVE_MAX      ( 4097u )

/** Watchdog timeout [frames] */
#define UT_GFXTIM_WDG_FRAMES                ( 1000u )
#define UT_GFXTIM_WDG_FRAMES_MAX            ( 65535u )
#define UT_GFXTIM_WDG_FRAMES_ABOVE_MAX      ( 65536u )

/** Position of the events in the registers: line selection, frame selection, distance of the generators */
#define UT_GFXTIM_EVSR_LES_POS              ( 0u )
#define UT_GFXTIM_EVSR_FES_POS              ( 4u )
#define UT_GFXTIM_EVSR_GEN_STEP             ( 8u )

/** Indexes of the event generators (the trigger outputs 59 ... 62) */
#define UT_GFXTIM_GEN_1                     ( 0u )
#define UT_GFXTIM_GEN_2                     ( 1u )
#define UT_GFXTIM_GEN_3                     ( 2u )
#define UT_GFXTIM_GEN_4                     ( 3u )

/** Selection codes of the event generators */
#define UT_GFXTIM_FES_ABS_COMPARE           ( 2u )
#define UT_GFXTIM_FES_REL_1                 ( 4u )
#define UT_GFXTIM_FES_REL_2                 ( 5u )
#define UT_GFXTIM_LES_TEARING               ( 2u )
#define UT_GFXTIM_LES_LINE_1                ( 4u )
#define UT_GFXTIM_LES_LINE_2                ( 5u )

/** Codes of the clock sources and of the tearing-effect source */
#define UT_GFXTIM_SYNCS_LTDC                ( 2u << GFXTIM_CR_SYNCS_Pos )
#define UT_GFXTIM_SYNCS_DCMI                ( 3u << GFXTIM_CR_SYNCS_Pos )
#define UT_GFXTIM_TES_HSYNC                 ( 2u << GFXTIM_CR_TES_Pos )
#define UT_GFXTIM_TES_VSYNC                 ( 3u << GFXTIM_CR_TES_Pos )
#define UT_GFXTIM_CGCR_HW_SYNC              ( ( 2u << GFXTIM_CGCR_LCS_Pos ) | ( 4u << GFXTIM_CGCR_FCS_Pos ) )
#define UT_GFXTIM_CGCR_FREE_RUNNING         ( GFXTIM_CGCR_LCCCS | ( 1u << GFXTIM_CGCR_FCS_Pos ) | \
                                              ( 1u << GFXTIM_CGCR_FCCCS_Pos )                     )
#define UT_GFXTIM_CGCR_SRC_MASK             ( GFXTIM_CGCR_LCS   | GFXTIM_CGCR_LCCCS  | GFXTIM_CGCR_LCCHRS | \
                                              GFXTIM_CGCR_FCS   | GFXTIM_CGCR_FCCCS  | GFXTIM_CGCR_FCCHRS   )
#define UT_GFXTIM_CGCR_FORCE_RELOAD         ( GFXTIM_CGCR_LCCFR | GFXTIM_CGCR_FCCFR )

/** Watchdog clock source: the frame clock */
#define UT_GFXTIM_WDGCS_FRAME               ( 1u << GFXTIM_WDGTCR_WDGCS_Pos )

/** Both absolute counters are running (status bits) */
#define UT_GFXTIM_ABS_RUNNING               ( GFXTIM_TSR_AFCS | GFXTIM_TSR_ALCS )

/** All flags of the module */
#define UT_GFXTIM_FLAGS_ALL                 ( GFXTIM_ISR_AFCOF  | GFXTIM_ISR_ALCOF  | GFXTIM_ISR_TEF    | \
                                              GFXTIM_ISR_AFCC1F | GFXTIM_ISR_ALCC1F | GFXTIM_ISR_ALCC2F | \
                                              GFXTIM_ISR_RFC1RF | GFXTIM_ISR_RFC2RF | GFXTIM_ISR_EV1F   | \
                                              GFXTIM_ISR_EV2F   | GFXTIM_ISR_EV3F   | GFXTIM_ISR_EV4F   | \
                                              GFXTIM_ISR_WDGAF  | GFXTIM_ISR_WDGPF                         )

/** All interrupt enable bits of the module */
#define UT_GFXTIM_IER_ALL                   ( GFXTIM_IER_AFCOIE  | GFXTIM_IER_ALCOIE  | GFXTIM_IER_TEIE    | \
                                              GFXTIM_IER_AFCC1IE | GFXTIM_IER_ALCC1IE | GFXTIM_IER_ALCC2IE | \
                                              GFXTIM_IER_RFC1RIE | GFXTIM_IER_RFC2RIE | GFXTIM_IER_EV1IE   | \
                                              GFXTIM_IER_EV2IE   | GFXTIM_IER_EV3IE   | GFXTIM_IER_EV4IE   | \
                                              GFXTIM_IER_WDGAIE  | GFXTIM_IER_WDGPIE                         )

/** Tearing-effect positions: absolute time register values (frame, line) */
#define UT_GFXTIM_TE_FRAME_A                ( 100u )
#define UT_GFXTIM_TE_LINE_A                 ( 20u )
#define UT_GFXTIM_TE_FRAME_B                ( 103u )
#define UT_GFXTIM_TE_LINE_B                 ( 45u )
#define UT_GFXTIM_TE_FRAMES_BETWEEN         ( 3u )
#define UT_GFXTIM_TE_FRAME_WRAP_A           ( 0xFFFFEu )
#define UT_GFXTIM_TE_FRAME_WRAP_B           ( 1u )

/** Failure bits of the HW model */
#define UT_GFXTIM_FAIL_NONE                 ( 0u )
#define UT_GFXTIM_FAIL_CR                   ( 1u )
#define UT_GFXTIM_FAIL_TSR                  ( 2u )
#define UT_GFXTIM_FAIL_WDGS                 ( 4u )
#define UT_GFXTIM_FAIL_EVSR                 ( 8u )
#define UT_GFXTIM_FAIL_IER                  ( 16u )

/** Count of the storage items for the frequency returned by the RCC mock */
#define UT_GFXTIM_CLK_SLOT_CNT              ( 3u )

/** Count of the events and of the counters of the module */
#define UT_GFXTIM_EVENT_CNT                 ( (uint32_t)GFXTIM_EVENT_CNT )
#define UT_GFXTIM_TIMER_ITEM_CNT            ( 4u )

/* ======================== FORWARD DECLARATIONS ============================ */

#if defined(GFXTIM)

static nvic_RequestState_t  UtGfxTim_NvicHandlerStub    ( nvic_PeriphIrqList_t irqId,
                                                          const nvic_IsrCallback_t irqHandler,
                                                          int callCnt );
static gpio_RequestState_t  UtGfxTim_GpioInitStub       ( gpio_Config_t *gpioConfig, int callCnt );
static void                 UtGfxTim_EventCallback      ( gfxTim_Event_t event, gfxTim_Frame_t counterValue );
static void                 UtGfxTim_TearingCallback    ( const gfxTim_TearingPeriod_t * const period );
static void                 UtGfxTim_WatchdogCallback   ( void );
static void                 UtGfxTim_HwModel            ( void );
static void                 UtGfxTim_Expect_ClkHz       ( rcc_FreqHz_t clkHz );
static void                 UtGfxTim_Expect_Init        ( gfxTim_ClockSource_t source );
static void                 UtGfxTim_Expect_Deinit      ( void );
static gfxTim_Config_t      UtGfxTim_Get_Config         ( gfxTim_ClockSource_t source );
static void                 UtGfxTim_Init_Running       ( gfxTim_ClockSource_t source );
static void                 UtGfxTim_Init_NoCallbacks   ( void );
static void                 UtGfxTim_Init_FreeRunningInvalid( rcc_FreqHz_t clkHz,
                                                          gfxTim_FreqHz_t frameRate,
                                                          gfxTim_Line_t lines );
static void                 UtGfxTim_Init_Failing       ( uint32_t failBits );
static void                 UtGfxTim_Set_Atr            ( gfxTim_Frame_t frame, gfxTim_Line_t line );
static uint32_t             UtGfxTim_Get_EvsrValue      ( uint32_t generator, uint32_t frameSel, uint32_t lineSel );

/* ============================== TYPEDEFS ================================== */

/** Event description: event, interrupt enable bit and flag */
typedef struct
{
    gfxTim_Event_t Event;    /**< Event of the module                  */
    uint32_t       IerMask;  /**< Interrupt enable bit of the event    */
    uint32_t       FlagMask; /**< Flag of the event                    */
}   utGfxTim_EventItem_t;

/** Counter description for the HW model: enable bit, disable bit and status bit */
typedef struct
{
    uint32_t EnableMask;  /**< Enable bit in TCR     */
    uint32_t DisableMask; /**< Disable bit in TDR    */
    uint32_t StatusMask;  /**< Status bit in TSR     */
}   utGfxTim_TimerItem_t;

/* ========================== LOCAL VARIABLES =============================== */

/** The events of the module with their interrupt enable bits and flags */
static const utGfxTim_EventItem_t utGfxTim_EventItems[] =
{
    { GFXTIM_EVENT_ABSOLUTE_COMPARE , GFXTIM_IER_AFCC1IE, GFXTIM_ISR_AFCC1F },
    { GFXTIM_EVENT_RELATIVE_1_RELOAD, GFXTIM_IER_RFC1RIE, GFXTIM_ISR_RFC1RF },
    { GFXTIM_EVENT_RELATIVE_2_RELOAD, GFXTIM_IER_RFC2RIE, GFXTIM_ISR_RFC2RF },
    { GFXTIM_EVENT_LINE_COMPARE_1   , GFXTIM_IER_ALCC1IE, GFXTIM_ISR_ALCC1F },
    { GFXTIM_EVENT_LINE_COMPARE_2   , GFXTIM_IER_ALCC2IE, GFXTIM_ISR_ALCC2F },
    { GFXTIM_EVENT_TEARING_EFFECT   , GFXTIM_IER_TEIE   , GFXTIM_ISR_TEF    },
    { GFXTIM_EVENT_WATCHDOG         , GFXTIM_IER_WDGAIE , GFXTIM_ISR_WDGAF  },
};

/** The counters of the module for the HW model */
static const utGfxTim_TimerItem_t utGfxTim_TimerItems[] =
{
    { GFXTIM_TCR_AFCEN , GFXTIM_TDR_AFCDIS , GFXTIM_TSR_AFCS  },
    { GFXTIM_TCR_ALCEN , GFXTIM_TDR_ALCDIS , GFXTIM_TSR_ALCS  },
    { GFXTIM_TCR_RFC1EN, GFXTIM_TDR_RFC1DIS, GFXTIM_TSR_RFC1S },
    { GFXTIM_TCR_RFC2EN, GFXTIM_TDR_RFC2DIS, GFXTIM_TSR_RFC2S },
};

/** ISR registered in NVIC */
static nvic_IsrCallback_t   utGfxTim_Isr;

/** Failure bits of the HW model */
static volatile uint32_t    utGfxTim_Fail;

/** Accumulated requests written to the interrupt clear register */
static volatile uint32_t    utGfxTim_IcrSeen;

/** Last call of the event callback */
static gfxTim_Event_t       utGfxTim_CbEvent;
static gfxTim_Frame_t       utGfxTim_CbCounter;
static uint32_t             utGfxTim_CbEventCnt;

/** Last call of the tearing-effect callback */
static gfxTim_TearingPeriod_t utGfxTim_CbPeriod;
static uint32_t             utGfxTim_CbTearingCnt;

/** Count of the watchdog callback calls */
static uint32_t             utGfxTim_CbWatchdogCnt;

/** Configuration of the pin passed to the GPIO mock */
static gpio_Config_t        utGfxTim_GpioConfig;
static gpio_RequestState_t  utGfxTim_GpioResult;

/** Storage of the frequencies returned by the RCC mock (every expectation needs its own) */
static rcc_FreqHz_t         utGfxTim_ClkRet[ UT_GFXTIM_CLK_SLOT_CNT ];
static uint32_t             utGfxTim_ClkSlot;

#endif /* GFXTIM */

/* ============================ TEST FIXTURE ================================ */

void setUp( void )
{
    TEST_ASSERT_EQUAL( REGMEM_REQUEST_OK, RegMem_Reset() );

#if defined(GFXTIM)
    utGfxTim_Isr             = GFXTIM_NULL_PTR;
    utGfxTim_Fail            = UT_GFXTIM_FAIL_NONE;
    utGfxTim_IcrSeen         = UT_GFXTIM_ZERO;
    utGfxTim_CbEvent         = GFXTIM_EVENT_CNT;
    utGfxTim_CbCounter       = UT_GFXTIM_ZERO;
    utGfxTim_CbEventCnt      = UT_GFXTIM_ZERO;
    utGfxTim_CbTearingCnt    = UT_GFXTIM_ZERO;
    utGfxTim_CbWatchdogCnt   = UT_GFXTIM_ZERO;
    utGfxTim_CbPeriod.Frames = UT_GFXTIM_ZERO;
    utGfxTim_CbPeriod.Line   = UT_GFXTIM_ZERO;
    utGfxTim_GpioResult      = GPIO_REQUEST_OK;
    utGfxTim_ClkSlot         = UT_GFXTIM_ZERO;

    TEST_ASSERT_EQUAL( REGMEM_REQUEST_OK, RegMem_Set_ModelActive( UtGfxTim_HwModel ) );

    Nvic_Set_PeriphIrq_Handler_Stub( UtGfxTim_NvicHandlerStub );
    Gpio_Init_Stub( UtGfxTim_GpioInitStub );
#endif /* GFXTIM */
}


void tearDown( void )
{
    /* Mocks are verified by generated runner */
}

/* ========================== MODULE VERSION ================================ */

/**
 * \brief   GfxTim_Get_ModuleVersion() returns the version of the module.
 *
 * \details Reads the module version structure.
 *
 * \par Expected results
 * - Version 0.1.0.
 */
void Ut_GfxTim_Get_ModuleVersion_Called_ReturnsVersion( void )
{
    const gfxTim_ModuleVersion_t version = GfxTim_Get_ModuleVersion();

    TEST_ASSERT_EQUAL_UINT8( UT_GFXTIM_VERSION_MAJOR, version.Major );
    TEST_ASSERT_EQUAL_UINT8( UT_GFXTIM_VERSION_MINOR, version.Minor );
    TEST_ASSERT_EQUAL_UINT8( UT_GFXTIM_VERSION_PATCH, version.Patch );
}

/* ======================= PERIPHERAL MISSING ============================== */

/**
 * \brief   Every function returns the error when the MCU has no GFXTIM.
 *
 * \details Calls all public functions on a line without the peripheral. The getters keep their output.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR from every function, the outputs are not changed, the mocks are not called.
 * - Ignored on the lines with the peripheral.
 */
void Ut_GfxTim_AllFunctions_PeripheralMissing_ReturnError( void )
{
#if !defined(GFXTIM)
    gfxTim_Config_t        config;
    gfxTim_ClockConfig_t   clockConfig;
    gfxTim_TearingConfig_t tearingConfig;
    gfxTim_FreqHz_t        frameRate = UT_GFXTIM_UNTOUCHED;
    gfxTim_Frame_t         frame     = UT_GFXTIM_UNTOUCHED;
    gfxTim_Line_t          line      = UT_GFXTIM_UNTOUCHED;
    gfxTim_IrqPrio_t       prio      = UT_GFXTIM_UNTOUCHED;
    gfxTim_TearingPeriod_t period;

    period.Frames = UT_GFXTIM_UNTOUCHED;
    period.Line   = UT_GFXTIM_UNTOUCHED;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_DefaultConfig( &config ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Deinit() );
    GfxTim_Task();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_ClockConfig( &clockConfig ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_AbsoluteCompare( UT_GFXTIM_FRAME_VALUE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_AbsoluteFrame( &frame ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_LineCompare( GFXTIM_COMPARE_1, UT_GFXTIM_LINE_VALUE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_LinePosition( &line ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventInactive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogActive() );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogInactive() );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogRefresh() );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_IrqPriority( UT_GFXTIM_IRQ_PRIO ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_IrqPriority( &prio ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_InitTearingEffectGpio( GFXTIM_TE_PIN_UNUSED ) );

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, frameRate );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, frame );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, line );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, prio );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, period.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, period.Line );
#else
    TEST_IGNORE_MESSAGE( "MCU with GFXTIM" );
#endif
}

/* ============================ DEFAULT CONFIG ============================== */

/**
 * \brief   GfxTim_Get_DefaultConfig() fills the configuration.
 *
 * \details Reads the default configuration.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, free-running clock 60 Hz and 480 lines, tearing effect from the pad on the rising edge,
 *   no callbacks, priority 0.
 */
void Ut_GfxTim_Get_DefaultConfig_Called_FillsDefaults( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_DefaultConfig( &config ) );

    TEST_ASSERT_EQUAL( GFXTIM_CLK_FREE_RUNNING, config.Clock.Source );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_DEFAULT_FRAME_RATE, config.Clock.FrameRate );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_DEFAULT_LINES, config.Clock.LinesPerFrame );
    TEST_ASSERT_EQUAL( GFXTIM_TE_SOURCE_PIN, config.TearingEffect.Source );
    TEST_ASSERT_EQUAL( GFXTIM_EDGE_RISING, config.TearingEffect.Edge );
    TEST_ASSERT_NULL( config.EventCallback );
    TEST_ASSERT_NULL( config.TearingEffectCallback );
    TEST_ASSERT_NULL( config.WatchdogCallback );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_DEFAULT_IRQ_PRIO, config.IrqPriority );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Get_DefaultConfig() rejects the null pointer.
 *
 * \details Passes a null pointer.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR.
 */
void Ut_GfxTim_Get_DefaultConfig_NullPointer_ReturnsError( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_DefaultConfig( GFXTIM_NULL_PTR ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================ INITIALIZATION ============================== */

/**
 * \brief   GfxTim_Init() rejects the null pointer.
 *
 * \details Passes a null pointer.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no module is called (CMock), no register written.
 */
void Ut_GfxTim_Init_NullPointer_ReturnsError( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( GFXTIM_NULL_PTR ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() with the LTDC as the clock source.
 *
 * \details Initializes with the LTDC synchronization (HSYNC line clock, VSYNC frame clock), tearing effect from
 *          the pad on the rising edge.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the clock is activated, the handler registered, the interrupt activated last.
 * - CR: synchronization source LTDC, tearing effect from the pad, rising edge.
 * - CGCR: line clock HSYNC, frame clock VSYNC, the counters of the clock generator are not used.
 * - The absolute frame counter and the absolute line counter run, the relative counters do not.
 * - The frame rate is not known (0 Hz).
 */
void Ut_GfxTim_Init_LtdcSource_ConfiguresSynchronization( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config    = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );
    gfxTim_FreqHz_t       frameRate = UT_GFXTIM_UNTOUCHED;

    UtGfxTim_Expect_Init( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_NOT_NULL( utGfxTim_Isr );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SYNCS_LTDC, GFXTIM->CR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_CGCR_HW_SYNC, GFXTIM->CGCR & UT_GFXTIM_CGCR_SRC_MASK );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ABS_RUNNING, GFXTIM->TSR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() with the DCMI as the clock source.
 *
 * \details Initializes with the DCMI synchronization.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, CR: synchronization source DCMI, CGCR: HSYNC and VSYNC as the clocks.
 */
void Ut_GfxTim_Init_DcmiSource_ConfiguresSynchronization( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_DCMI );

    UtGfxTim_Expect_Init( GFXTIM_CLK_DCMI );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SYNCS_DCMI, GFXTIM->CR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_CGCR_HW_SYNC, GFXTIM->CGCR & UT_GFXTIM_CGCR_SRC_MASK );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() with the free-running clock calculates the reload values.
 *
 * \details Initializes 60 Hz with 480 lines at 100 MHz (line period 3472 clock cycles).
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, line-clock counter reload 3471, frame-clock counter reload 479, the counters of the
 *   clock generator are the sources, the reload was forced, no synchronization source.
 * - GfxTim_Get_FrameRate() returns the achieved 60 Hz.
 */
void Ut_GfxTim_Init_FreeRunning_CalculatesReloadAndFrameRate( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config    = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );
    gfxTim_FreqHz_t       frameRate = UT_GFXTIM_ZERO;

    UtGfxTim_Expect_Init( GFXTIM_CLK_FREE_RUNNING );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->CR & GFXTIM_CR_SYNCS );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LINE_RELOAD, GFXTIM->LCCRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_FRAME_RELOAD, GFXTIM->FCCRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_CGCR_FREE_RUNNING, GFXTIM->CGCR & UT_GFXTIM_CGCR_SRC_MASK );
    TEST_ASSERT_BITS_HIGH( UT_GFXTIM_CGCR_FORCE_RELOAD, GFXTIM->CGCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ABS_RUNNING, GFXTIM->TSR );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ACHIEVED_RATE, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() reports the achieved frame rate, not the required one.
 *
 * \details Initializes 3000 Hz with one line at 1 MHz: the line period is 333.3 clock cycles rounded down to 333.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, line-clock counter reload 332, frame-clock counter reload 0, achieved rate 3003 Hz.
 */
void Ut_GfxTim_Init_FreeRunningRounding_ReturnsAchievedFrameRate( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config    = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );
    gfxTim_FreqHz_t frameRate = UT_GFXTIM_ZERO;

    config.Clock.FrameRate     = UT_GFXTIM_FAST_RATE;
    config.Clock.LinesPerFrame = UT_GFXTIM_ONE_LINE;

    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_SLOW_HZ );
    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Active_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_FAST_LINE_RELOAD, GFXTIM->LCCRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->FCCRR );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_FAST_ACHIEVED_RATE, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() accepts the largest number of lines of a frame.
 *
 * \details Initializes 1 Hz with 4096 lines at 100 MHz (line period 24414 clock cycles).
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, line-clock counter reload 24413, frame-clock counter reload 4095.
 */
void Ut_GfxTim_Init_FreeRunningMaxLines_Accepted( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );

    config.Clock.FrameRate     = UT_GFXTIM_LINES_MAX_RATE;
    config.Clock.LinesPerFrame = UT_GFXTIM_LINES_MAX;

    UtGfxTim_Expect_Init( GFXTIM_CLK_FREE_RUNNING );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LINES_MAX_LINE_RELOAD, GFXTIM->LCCRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LINES_MAX_FRAME_RELOAD, GFXTIM->FCCRR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() accepts the shortest line period (2 clock cycles).
 *
 * \details Initializes 1000 Hz with 1000 lines at 2 MHz.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, line-clock counter reload 1.
 */
void Ut_GfxTim_Init_FreeRunningShortestPeriod_Accepted( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );

    config.Clock.FrameRate     = UT_GFXTIM_SHORTEST_RATE;
    config.Clock.LinesPerFrame = UT_GFXTIM_SHORTEST_LINES;

    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_SHORTEST_HZ );
    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Active_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SHORTEST_LINE_RELOAD, GFXTIM->LCCRR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() accepts the longest line period (4194304 clock cycles).
 *
 * \details Initializes 1 Hz with one line at 4194304 Hz.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, line-clock counter reload 0x3FFFFF (22 bit).
 */
void Ut_GfxTim_Init_FreeRunningLongestPeriod_Accepted( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );

    config.Clock.FrameRate     = UT_GFXTIM_RATE_ONE_HZ;
    config.Clock.LinesPerFrame = UT_GFXTIM_ONE_LINE;

    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_LONGEST_HZ );
    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Active_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LONGEST_LINE_RELOAD, GFXTIM->LCCRR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects a line period above the line-clock counter.
 *
 * \details Initializes 1 Hz with one line at 4194305 Hz (line period 4194305 clock cycles).
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written, the clock of the peripheral is not activated.
 */
void Ut_GfxTim_Init_FreeRunningPeriodTooLong_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_FreeRunningInvalid( UT_GFXTIM_CLK_ABOVE_LONGEST_HZ, UT_GFXTIM_RATE_ONE_HZ, UT_GFXTIM_ONE_LINE );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects a line period of one clock cycle.
 *
 * \details Initializes 1000 Hz with 1000 lines at 1 MHz.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written.
 */
void Ut_GfxTim_Init_FreeRunningPeriodTooShort_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_FreeRunningInvalid( UT_GFXTIM_CLK_SLOW_HZ, UT_GFXTIM_ONE_TICK_RATE, UT_GFXTIM_SHORTEST_LINES );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects a frame rate of zero.
 *
 * \details Initializes 0 Hz.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written.
 */
void Ut_GfxTim_Init_FreeRunningZeroFrameRate_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_FreeRunningInvalid( UT_GFXTIM_CLK_HZ, UT_GFXTIM_ZERO, UT_GFXTIM_DEFAULT_LINES );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects zero lines of a frame.
 *
 * \details Initializes 0 lines.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written.
 */
void Ut_GfxTim_Init_FreeRunningZeroLines_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_FreeRunningInvalid( UT_GFXTIM_CLK_HZ, UT_GFXTIM_DEFAULT_FRAME_RATE, UT_GFXTIM_ZERO );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects more lines than the frame-clock counter counts.
 *
 * \details Initializes 4097 lines.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written.
 */
void Ut_GfxTim_Init_FreeRunningTooManyLines_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_FreeRunningInvalid( UT_GFXTIM_CLK_HZ, UT_GFXTIM_RATE_ONE_HZ, UT_GFXTIM_LINES_ABOVE_MAX );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects the free-running clock when the peripheral clock is not running.
 *
 * \details The RCC reports 0 Hz.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written.
 */
void Ut_GfxTim_Init_FreeRunningClockStopped_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_FreeRunningInvalid( UT_GFXTIM_ZERO, UT_GFXTIM_DEFAULT_FRAME_RATE, UT_GFXTIM_DEFAULT_LINES );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects the free-running clock when the RCC fails.
 *
 * \details Rcc_Get_PeriphClk() returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the clock of the peripheral is not activated, no register written.
 */
void Ut_GfxTim_Init_FreeRunningRccError_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );

    Rcc_Get_PeriphClk_ExpectAndReturn( RCC_PERIPH_GFXTIM, GFXTIM_NULL_PTR, RCC_REQUEST_ERROR );
    Rcc_Get_PeriphClk_IgnoreArg_periphClk();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects an invalid clock source.
 *
 * \details Initializes with the source one above the last.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no module called, no register written.
 */
void Ut_GfxTim_Init_InvalidClockSource_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    config.Clock.Source = GFXTIM_CLK_CNT;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects an invalid tearing-effect source and an invalid edge.
 *
 * \details Two initializations: the source one above the last, the edge one above the last.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR both times, no module called, no register written.
 */
void Ut_GfxTim_Init_InvalidTearingConfig_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    config.TearingEffect.Source = GFXTIM_TE_SOURCE_CNT;
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    config.TearingEffect.Source = GFXTIM_TE_SOURCE_PIN;
    config.TearingEffect.Edge   = GFXTIM_EDGE_CNT;
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() rejects HSYNC and VSYNC of the tearing effect with the free-running clock.
 *
 * \details Initializes the free-running clock with the tearing effect from HSYNC.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the clock of the peripheral is not activated, no register written.
 */
void Ut_GfxTim_Init_FreeRunningTearingFromSync_ReturnsErrorWithoutAccess( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );

    config.TearingEffect.Source = GFXTIM_TE_SOURCE_HSYNC;

    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_HZ );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() configures the tearing effect from VSYNC on the falling edge.
 *
 * \details Initializes the LTDC source with the tearing effect from VSYNC on the falling edge.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, CR: tearing-effect source VSYNC, falling edge polarity.
 */
void Ut_GfxTim_Init_TearingVsyncFalling_ConfiguresControlRegister( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    config.TearingEffect.Source = GFXTIM_TE_SOURCE_VSYNC;
    config.TearingEffect.Edge   = GFXTIM_EDGE_FALLING;

    UtGfxTim_Expect_Init( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( ( UT_GFXTIM_SYNCS_LTDC | UT_GFXTIM_TES_VSYNC | GFXTIM_CR_TEPOL ), GFXTIM->CR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() clears the stale state of the peripheral.
 *
 * \details Presets the interrupt enables, the event generators, the event selection and the flags.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, IER, EVCR and EVSR are zero, all flags were requested to be cleared.
 */
void Ut_GfxTim_Init_StaleRegisters_ClearsEventsAndInterrupts( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    GFXTIM->IER  = UT_GFXTIM_IER_ALL;
    GFXTIM->EVCR = UT_GFXTIM_ALL_BITS;
    GFXTIM->EVSR = UT_GFXTIM_ALL_BITS;
    UtGfxTim_Expect_Init( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVSR );
    TEST_ASSERT_BITS_HIGH( UT_GFXTIM_FLAGS_ALL, utGfxTim_IcrSeen );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() called twice starts from the cleared runtime data.
 *
 * \details Initializes the LTDC source with the event armed, then the free-running clock.
 *
 * \par Expected results
 * - Both calls GFXTIM_REQUEST_OK, the second call reports the achieved frame rate 60 Hz and the interrupts
 *   of the first call are disabled again.
 */
void Ut_GfxTim_Init_CalledTwice_ReinitializesModule( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t configLtdc = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );
    const gfxTim_Config_t configFree = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );
    gfxTim_FreqHz_t       frameRate  = UT_GFXTIM_ZERO;

    UtGfxTim_Expect_Init( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &configLtdc ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_BITS_HIGH( GFXTIM_IER_AFCC1IE, GFXTIM->IER );

    UtGfxTim_Expect_Init( GFXTIM_CLK_FREE_RUNNING );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &configFree ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ACHIEVED_RATE, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() fails when the clock of the peripheral can not be activated.
 *
 * \details Rcc_Set_PeriphActive() returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the interrupt is deactivated by the deinitialization, the clock was not activated so it
 *   is not deactivated, no register written.
 */
void Ut_GfxTim_Init_RccActivationFails_ReturnsError( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_ERROR );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() fails when the interrupt can not be deactivated.
 *
 * \details Nvic_Set_PeriphIrq_Inactive() returns the error at the configuration.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the module is deinitialized (clock deactivated), no counter runs.
 */
void Ut_GfxTim_Init_NvicDeactivationFails_ReturnsError( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_ERROR );
    UtGfxTim_Expect_Deinit();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() fails when the interrupt priority can not be set.
 *
 * \details Nvic_Set_PeriphIrq_Prio() returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the module is deinitialized.
 */
void Ut_GfxTim_Init_NvicPriorityFails_ReturnsError( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_ERROR );
    UtGfxTim_Expect_Deinit();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() fails when the interrupt can not be activated.
 *
 * \details Nvic_Set_PeriphIrq_Active() returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the module is deinitialized, the counters are stopped.
 */
void Ut_GfxTim_Init_NvicActivationFails_ReturnsError( void )
{
#if defined(GFXTIM)
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Active_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_ERROR );
    UtGfxTim_Expect_Deinit();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() verifies the control register by read-back.
 *
 * \details The HW model clears the synchronization source of CR after every store.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the module is deinitialized (the interrupt and the clock deactivated), the counters
 *   are stopped.
 */
void Ut_GfxTim_Init_ControlRegisterNotKept_ReturnsErrorAndDeinitializes( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Failing( UT_GFXTIM_FAIL_CR );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Init() verifies the start of the counters by their status bits.
 *
 * \details The HW model never sets the status bits of the counters.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the module is deinitialized.
 */
void Ut_GfxTim_Init_CounterNotStarted_ReturnsErrorAndDeinitializes( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Failing( UT_GFXTIM_FAIL_TSR );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================ DEINITIALIZATION ============================ */

/**
 * \brief   GfxTim_Deinit() of a module which is not initialized.
 *
 * \details Deinitializes before the initialization.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, only the interrupt is deactivated, the clock of the peripheral is not touched.
 */
void Ut_GfxTim_Deinit_NotInitialized_DeactivatesInterruptOnly( void )
{
#if defined(GFXTIM)
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Deinit() );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Deinit() stops the peripheral.
 *
 * \details Initializes, arms an event, configures and starts the watchdog and a relative counter, then
 *          deinitializes.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the interrupt and the clock are deactivated, all counters and the watchdog are stopped,
 *   IER, EVCR and EVSR are zero.
 * - The functions of the module return the error (not initialized).
 */
void Ut_GfxTim_Deinit_Running_StopsPeripheralAndClock( void )
{
#if defined(GFXTIM)
    gfxTim_Frame_t frame = UT_GFXTIM_ZERO;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_CONTINUOUS ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogActive() );

    UtGfxTim_Expect_Deinit();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Deinit() );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TSR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->WDGTCR & GFXTIM_WDGTCR_WDGS );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVSR );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_AbsoluteFrame( &frame ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Deinit() reports the failure of the RCC.
 *
 * \details Rcc_Set_PeriphInactive() returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the module is deinitialized anyway (the functions return the error).
 */
void Ut_GfxTim_Deinit_RccFails_ReturnsErrorAndDeinitializes( void )
{
#if defined(GFXTIM)
    gfxTim_FreqHz_t frameRate = UT_GFXTIM_ZERO;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Rcc_Set_PeriphInactive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_ERROR );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Deinit() );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_FrameRate( &frameRate ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Deinit() reports the failure of the NVIC.
 *
 * \details Nvic_Set_PeriphIrq_Inactive() returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the clock of the peripheral is still deactivated.
 */
void Ut_GfxTim_Deinit_NvicFails_ReturnsError( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_ERROR );
    Rcc_Set_PeriphInactive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Deinit() );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ================================== TASK ================================== */

/**
 * \brief   GfxTim_Task() does nothing.
 *
 * \details Calls the task after the initialization.
 *
 * \par Expected results
 * - No module is called (CMock), the registers are not changed.
 */
void Ut_GfxTim_Task_Initialized_DoesNothing( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    GFXTIM->IER = GFXTIM_IER_TEIE;

    GfxTim_Task();

    TEST_ASSERT_EQUAL_HEX32( GFXTIM_IER_TEIE, GFXTIM->IER );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================== CLOCK CONFIG ============================== */

/**
 * \brief   GfxTim_Set_ClockConfig() switches to the free-running clock.
 *
 * \details Initializes the LTDC source, then configures the free-running clock 60 Hz with 480 lines.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the reload values 3471 and 479, the counters of the clock generator are the sources,
 *   the synchronization source is cleared, the absolute counters run, the frame rate is 60 Hz.
 */
void Ut_GfxTim_Set_ClockConfig_FreeRunning_ConfiguresReloadAndFrameRate( void )
{
#if defined(GFXTIM)
    const gfxTim_ClockConfig_t clockConfig = { GFXTIM_CLK_FREE_RUNNING,
                                               UT_GFXTIM_DEFAULT_FRAME_RATE,
                                               UT_GFXTIM_DEFAULT_LINES      };
    gfxTim_FreqHz_t            frameRate   = UT_GFXTIM_ZERO;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_HZ );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_ClockConfig( &clockConfig ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->CR & GFXTIM_CR_SYNCS );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LINE_RELOAD, GFXTIM->LCCRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_FRAME_RELOAD, GFXTIM->FCCRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_CGCR_FREE_RUNNING, GFXTIM->CGCR & UT_GFXTIM_CGCR_SRC_MASK );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ABS_RUNNING, GFXTIM->TSR );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ACHIEVED_RATE, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_ClockConfig() switches from the free-running clock to the DCMI.
 *
 * \details Initializes the free-running clock, then configures the DCMI source.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, CR: synchronization source DCMI, CGCR: HSYNC and VSYNC, the frame rate is 0 Hz again,
 *   the relative counters are stopped.
 */
void Ut_GfxTim_Set_ClockConfig_Dcmi_ConfiguresSynchronization( void )
{
#if defined(GFXTIM)
    const gfxTim_ClockConfig_t clockConfig = { GFXTIM_CLK_DCMI, UT_GFXTIM_ZERO, UT_GFXTIM_ZERO };
    gfxTim_FreqHz_t            frameRate   = UT_GFXTIM_UNTOUCHED;

    UtGfxTim_Init_Running( GFXTIM_CLK_FREE_RUNNING );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_2, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_ClockConfig( &clockConfig ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SYNCS_DCMI, GFXTIM->CR & GFXTIM_CR_SYNCS );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_CGCR_HW_SYNC, GFXTIM->CGCR & UT_GFXTIM_CGCR_SRC_MASK );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ABS_RUNNING, GFXTIM->TSR );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_ClockConfig() rejects the null pointer and the not initialized module.
 *
 * \details Calls the function before the initialization and with a null pointer after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR both times, no module called.
 */
void Ut_GfxTim_Set_ClockConfig_InvalidState_ReturnsError( void )
{
#if defined(GFXTIM)
    const gfxTim_ClockConfig_t clockConfig = { GFXTIM_CLK_DCMI, UT_GFXTIM_ZERO, UT_GFXTIM_ZERO };

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_ClockConfig( &clockConfig ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_ClockConfig( GFXTIM_NULL_PTR ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_ClockConfig() rejects an invalid free-running clock without a write.
 *
 * \details Initializes the LTDC source, then configures 0 lines.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, CR and CGCR keep the values of the LTDC source, the frame rate stays 0 Hz.
 */
void Ut_GfxTim_Set_ClockConfig_InvalidFreeRunning_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    const gfxTim_ClockConfig_t clockConfig = { GFXTIM_CLK_FREE_RUNNING,
                                               UT_GFXTIM_DEFAULT_FRAME_RATE,
                                               UT_GFXTIM_ZERO               };
    gfxTim_FreqHz_t            frameRate   = UT_GFXTIM_UNTOUCHED;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_HZ );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_ClockConfig( &clockConfig ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SYNCS_LTDC, GFXTIM->CR & GFXTIM_CR_SYNCS );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_CGCR_HW_SYNC, GFXTIM->CGCR & UT_GFXTIM_CGCR_SRC_MASK );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_ClockConfig() rejects the free-running clock with the tearing effect from HSYNC.
 *
 * \details Initializes the LTDC source with the tearing effect from HSYNC, then configures the free-running clock.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, CR keeps the LTDC synchronization.
 */
void Ut_GfxTim_Set_ClockConfig_FreeRunningWithSyncTearing_ReturnsError( void )
{
#if defined(GFXTIM)
    gfxTim_Config_t            config      = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );
    const gfxTim_ClockConfig_t clockConfig = { GFXTIM_CLK_FREE_RUNNING,
                                               UT_GFXTIM_DEFAULT_FRAME_RATE,
                                               UT_GFXTIM_DEFAULT_LINES      };

    config.TearingEffect.Source = GFXTIM_TE_SOURCE_HSYNC;
    UtGfxTim_Expect_Init( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );
    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_HZ );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_ClockConfig( &clockConfig ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SYNCS_LTDC, GFXTIM->CR & GFXTIM_CR_SYNCS );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_ClockConfig() verifies the start of the counters.
 *
 * \details The HW model does not set the status bits of the counters after the initialization.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the frame rate keeps the previous value (0 Hz).
 */
void Ut_GfxTim_Set_ClockConfig_CounterNotStarted_ReturnsErrorKeepsFrameRate( void )
{
#if defined(GFXTIM)
    const gfxTim_ClockConfig_t clockConfig = { GFXTIM_CLK_FREE_RUNNING,
                                               UT_GFXTIM_DEFAULT_FRAME_RATE,
                                               UT_GFXTIM_DEFAULT_LINES      };
    gfxTim_FreqHz_t            frameRate   = UT_GFXTIM_UNTOUCHED;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    utGfxTim_Fail = UT_GFXTIM_FAIL_TSR;
    UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_HZ );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_ClockConfig( &clockConfig ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Get_FrameRate() rejects the null pointer and the not initialized module.
 *
 * \details Calls the getter before the initialization and with a null pointer after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR both times, the output is not changed.
 */
void Ut_GfxTim_Get_FrameRate_InvalidState_ReturnsErrorKeepsOutput( void )
{
#if defined(GFXTIM)
    gfxTim_FreqHz_t frameRate = UT_GFXTIM_UNTOUCHED;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, frameRate );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_FrameRate( GFXTIM_NULL_PTR ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ========================== ABSOLUTE COUNTERS ============================= */

/**
 * \brief   GfxTim_Set_AbsoluteCompare() writes the compare value.
 *
 * \details Sets a compare value of the absolute frame counter and the largest one.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, AFCC1R holds the value.
 */
void Ut_GfxTim_Set_AbsoluteCompare_ValidFrame_WritesRegister( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_AbsoluteCompare( UT_GFXTIM_FRAME_VALUE ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_FRAME_VALUE, GFXTIM->AFCC1R );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_AbsoluteCompare( UT_GFXTIM_ABS_FRAME_MAX ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ABS_FRAME_MAX, GFXTIM->AFCC1R );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_AbsoluteCompare() rejects a value above 20 bit and the not initialized module.
 *
 * \details Sets a value before the initialization and 0x100000 after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, AFCC1R is not written.
 */
void Ut_GfxTim_Set_AbsoluteCompare_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_AbsoluteCompare( UT_GFXTIM_FRAME_VALUE ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->AFCC1R );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_AbsoluteCompare( UT_GFXTIM_ABS_FRAME_ABOVE_MAX ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->AFCC1R );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Get_AbsoluteFrame() and GfxTim_Get_LinePosition() read the counters.
 *
 * \details Presets the absolute frame counter and the absolute line counter.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the values of the registers.
 */
void Ut_GfxTim_Get_Counters_Preset_ReturnsValues( void )
{
#if defined(GFXTIM)
    gfxTim_Frame_t frame = UT_GFXTIM_ZERO;
    gfxTim_Line_t  line  = UT_GFXTIM_ZERO;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    GFXTIM->AFCR = UT_GFXTIM_FRAME_VALUE;
    GFXTIM->ALCR = UT_GFXTIM_LINE_VALUE;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_AbsoluteFrame( &frame ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_LinePosition( &line ) );

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_FRAME_VALUE, frame );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_LINE_VALUE, line );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The counter getters reject the null pointer and the not initialized module.
 *
 * \details Calls both getters before the initialization and with a null pointer after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the outputs are not changed.
 */
void Ut_GfxTim_Get_Counters_InvalidState_ReturnsErrorKeepsOutput( void )
{
#if defined(GFXTIM)
    gfxTim_Frame_t frame = UT_GFXTIM_UNTOUCHED;
    gfxTim_Line_t  line  = UT_GFXTIM_UNTOUCHED;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_AbsoluteFrame( &frame ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_LinePosition( &line ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, frame );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, line );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_AbsoluteFrame( GFXTIM_NULL_PTR ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_LinePosition( GFXTIM_NULL_PTR ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_LineCompare() writes the compare values.
 *
 * \details Sets the compare channel 1 to 100 and the channel 2 to the largest line 4095.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, ALCC1R and ALCC2R hold the values.
 */
void Ut_GfxTim_Set_LineCompare_ValidLine_WritesRegisters( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_LineCompare( GFXTIM_COMPARE_1, UT_GFXTIM_LINE_VALUE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_LineCompare( GFXTIM_COMPARE_2, UT_GFXTIM_LINE_MAX ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LINE_VALUE, GFXTIM->ALCC1R );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_LINE_MAX, GFXTIM->ALCC2R );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_LineCompare() rejects an invalid channel, a line above 12 bit and the not initialized module.
 *
 * \details Calls before the initialization, with the channel one above the last and with the line 4096.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, no register written.
 */
void Ut_GfxTim_Set_LineCompare_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_LineCompare( GFXTIM_COMPARE_1, UT_GFXTIM_LINE_VALUE ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_LineCompare( GFXTIM_COMPARE_CNT, UT_GFXTIM_LINE_VALUE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_LineCompare( GFXTIM_COMPARE_1, UT_GFXTIM_LINE_ABOVE_MAX ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ALCC1R );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ALCC2R );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ========================== RELATIVE COUNTERS ============================= */

/**
 * \brief   GfxTim_Set_RelativeTimer() starts the counter 1 in the one-shot mode.
 *
 * \details Starts the counter 1 with 10 frames, a reload flag of the previous run is pending.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, RFC1RR holds 9 (10 frames - 1), the continuous mode bit is clear, the counter runs,
 *   the reload flag was requested to be cleared (not the flag of the counter 2).
 */
void Ut_GfxTim_Set_RelativeTimer_OneShot_StartsCounterWithReload( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    utGfxTim_IcrSeen = UT_GFXTIM_ZERO;
    GFXTIM->ISR      = GFXTIM_ISR_RFC1RF;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_REL_RELOAD, GFXTIM->RFC1RR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR & GFXTIM_TCR_RFC1CM );
    TEST_ASSERT_BITS_HIGH( GFXTIM_TSR_RFC1S, GFXTIM->TSR );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_ISR_RFC1RF, utGfxTim_IcrSeen );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_RelativeTimer() starts both counters independently.
 *
 * \details Starts the counter 1 in the continuous mode with the largest period, then the counter 2 in the
 *          one-shot mode.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK both times, RFC1RR 4095 and the continuous bit of the counter 1 kept set, RFC2RR holds
 *   the reload of the counter 2 and its continuous bit is clear, both counters and both absolute counters run.
 */
void Ut_GfxTim_Set_RelativeTimer_TwoCounters_KeepModesIndependent( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1,
                                                 UT_GFXTIM_REL_FRAMES_MAX,
                                                 GFXTIM_MODE_CONTINUOUS ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_2, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_REL_RELOAD_MAX, GFXTIM->RFC1RR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_REL_RELOAD, GFXTIM->RFC2RR );
    TEST_ASSERT_BITS_HIGH( GFXTIM_TCR_RFC1CM, GFXTIM->TCR );
    TEST_ASSERT_BITS_LOW( GFXTIM_TCR_RFC2CM, GFXTIM->TCR );
    TEST_ASSERT_EQUAL_HEX32( ( UT_GFXTIM_ABS_RUNNING | GFXTIM_TSR_RFC1S | GFXTIM_TSR_RFC2S ), GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_RelativeTimer() rejects invalid parameters.
 *
 * \details Calls before the initialization, with the counter one above the last, the mode one above the last,
 *          0 frames and 4097 frames.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, RFC1RR is not written, the relative counters do not run.
 */
void Ut_GfxTim_Set_RelativeTimer_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_CNT, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_CNT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, UT_GFXTIM_ZERO, GFXTIM_MODE_ONE_SHOT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1,
                                                 UT_GFXTIM_REL_FRAMES_ABOVE_MAX,
                                                 GFXTIM_MODE_ONE_SHOT ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->RFC1RR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ABS_RUNNING, GFXTIM->TSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_RelativeTimer() verifies the start of the counter.
 *
 * \details The HW model does not set the status bit of the counter.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR.
 */
void Ut_GfxTim_Set_RelativeTimer_CounterNotStarted_ReturnsError( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    utGfxTim_Fail = UT_GFXTIM_FAIL_TSR;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_2, UT_GFXTIM_REL_FRAMES, GFXTIM_MODE_CONTINUOUS ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================= TEARING EFFECT ============================= */

/**
 * \brief   GfxTim_Set_TearingEffectConfig() reconfigures the tearing effect.
 *
 * \details Initializes the LTDC source, then selects HSYNC on the falling edge, then the pad on the rising edge.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK both times, CR holds the source and the polarity, the synchronization source of CR is kept.
 */
void Ut_GfxTim_Set_TearingEffectConfig_ValidConfig_WritesControlRegister( void )
{
#if defined(GFXTIM)
    gfxTim_TearingConfig_t tearingConfig = { GFXTIM_TE_SOURCE_HSYNC, GFXTIM_EDGE_FALLING };

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );
    TEST_ASSERT_EQUAL_HEX32( ( UT_GFXTIM_SYNCS_LTDC | UT_GFXTIM_TES_HSYNC | GFXTIM_CR_TEPOL ), GFXTIM->CR );

    tearingConfig.Source = GFXTIM_TE_SOURCE_PIN;
    tearingConfig.Edge   = GFXTIM_EDGE_RISING;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_SYNCS_LTDC, GFXTIM->CR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TearingEffectConfig() rejects invalid configurations.
 *
 * \details Calls before the initialization, with the null pointer, with VSYNC on the free-running clock and
 *          with the source and the edge one above the last.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, CR is not changed.
 */
void Ut_GfxTim_Set_TearingEffectConfig_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    gfxTim_TearingConfig_t tearingConfig = { GFXTIM_TE_SOURCE_VSYNC, GFXTIM_EDGE_RISING };

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_FREE_RUNNING );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( GFXTIM_NULL_PTR ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );

    tearingConfig.Source = GFXTIM_TE_SOURCE_CNT;
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );

    tearingConfig.Source = GFXTIM_TE_SOURCE_PIN;
    tearingConfig.Edge   = GFXTIM_EDGE_CNT;
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->CR & ( GFXTIM_CR_TES | GFXTIM_CR_TEPOL ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TearingEffectConfig() verifies the control register by read-back.
 *
 * \details The HW model clears the tearing-effect fields of CR.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR.
 */
void Ut_GfxTim_Set_TearingEffectConfig_ControlRegisterNotKept_ReturnsError( void )
{
#if defined(GFXTIM)
    const gfxTim_TearingConfig_t tearingConfig = { GFXTIM_TE_SOURCE_VSYNC, GFXTIM_EDGE_FALLING };

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    utGfxTim_Fail = UT_GFXTIM_FAIL_CR;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The tearing-effect period is zero after the initialization and after a reconfiguration.
 *
 * \details Reads the period after the initialization, handles one tearing-effect event, reconfigures the
 *          tearing effect and reads the period again.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, 0 frames and line 0 at the first read, the line of the event, then 0 frames and line 0
 *   again.
 */
void Ut_GfxTim_Get_TearingEffectPeriod_AfterInitAndReconfig_ReturnsZero( void )
{
#if defined(GFXTIM)
    gfxTim_TearingPeriod_t       period;
    const gfxTim_TearingConfig_t tearingConfig = { GFXTIM_TE_SOURCE_PIN, GFXTIM_EDGE_FALLING };

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, period.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, period.Line );

    UtGfxTim_Set_Atr( UT_GFXTIM_TE_FRAME_A, UT_GFXTIM_TE_LINE_A );
    GFXTIM->IER = GFXTIM_IER_TEIE;
    GFXTIM->ISR = GFXTIM_ISR_TEF;
    utGfxTim_Isr();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_LINE_A, period.Line );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_TearingEffectConfig( &tearingConfig ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, period.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, period.Line );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Get_TearingEffectPeriod() rejects the null pointer and the not initialized module.
 *
 * \details Calls before the initialization and with the null pointer after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the output is not changed.
 */
void Ut_GfxTim_Get_TearingEffectPeriod_InvalidState_ReturnsErrorKeepsOutput( void )
{
#if defined(GFXTIM)
    gfxTim_TearingPeriod_t period;

    period.Frames = UT_GFXTIM_UNTOUCHED;
    period.Line   = UT_GFXTIM_UNTOUCHED;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, period.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, period.Line );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_TearingEffectPeriod( GFXTIM_NULL_PTR ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ================================ EVENTS ================================== */

/**
 * \brief   GfxTim_Set_EventActive() arms the interrupt of every event.
 *
 * \details Arms every event of the module (all callbacks configured) and disarms it again. A flag of the event is
 *          pending at the arming.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the interrupt enable bit of the event is set (only this one) and the flag of the event was
 *   cleared before; after GfxTim_Set_EventInactive() the bit is clear.
 */
void Ut_GfxTim_Set_EventActive_EveryEvent_SetsAndClearsInterruptEnable( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    for( uint32_t idx = 0u; ( UT_GFXTIM_EVENT_CNT > idx ); idx++ )
    {
        utGfxTim_IcrSeen = UT_GFXTIM_ZERO;
        GFXTIM->ISR      = utGfxTim_EventItems[idx].FlagMask;

        TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( utGfxTim_EventItems[idx].Event ) );
        TEST_ASSERT_EQUAL_HEX32( utGfxTim_EventItems[idx].IerMask, GFXTIM->IER );
        TEST_ASSERT_EQUAL_HEX32( utGfxTim_EventItems[idx].FlagMask, utGfxTim_IcrSeen );
        TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );

        TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventInactive( utGfxTim_EventItems[idx].Event ) );
        TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    }
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_EventActive() rejects an event without a callback and without a trigger output.
 *
 * \details Initializes without callbacks and arms every event.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR for every event, IER stays zero (nothing would be armed).
 */
void Ut_GfxTim_Set_EventActive_NoCallbackNoTrigger_ReturnsError( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_NoCallbacks();

    for( uint32_t idx = 0u; ( UT_GFXTIM_EVENT_CNT > idx ); idx++ )
    {
        TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventActive( utGfxTim_EventItems[idx].Event ) );
    }

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_EventActive() arms an event with a trigger output and without a callback.
 *
 * \details Initializes without callbacks, routes the absolute compare event to the trigger output 59 and arms it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the event generator 1 is enabled, the interrupt stays disabled.
 */
void Ut_GfxTim_Set_EventActive_TriggerWithoutCallback_EnablesGeneratorOnly( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_NoCallbacks();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );

    TEST_ASSERT_EQUAL_HEX32( GFXTIM_EVCR_EV1EN, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_EventInactive() disables the interrupt and the event generator.
 *
 * \details Routes the absolute compare event to the trigger output 59, arms it, then disarms it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, EVCR and IER are zero after the disarming, the selection of the generator is kept.
 */
void Ut_GfxTim_Set_EventInactive_ArmedWithTrigger_DisablesGeneratorAndInterrupt( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_EVCR_EV1EN, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_IER_AFCC1IE, GFXTIM->IER );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventInactive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    TEST_ASSERT_EQUAL_HEX32( UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_1, UT_GFXTIM_FES_ABS_COMPARE, UT_GFXTIM_ZERO ),
                             GFXTIM->EVSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The event functions reject an invalid event and the not initialized module.
 *
 * \details Calls GfxTim_Set_EventActive() and GfxTim_Set_EventInactive() before the initialization and with the
 *          event one above the last after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, IER and EVCR are not written.
 */
void Ut_GfxTim_Set_Event_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventInactive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventActive( GFXTIM_EVENT_CNT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventInactive( GFXTIM_EVENT_CNT ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->IER );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_EventActive() verifies the interrupt enable bit by read-back.
 *
 * \details The HW model clears IER after every store.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR.
 */
void Ut_GfxTim_Set_EventActive_InterruptEnableNotKept_ReturnsError( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    utGfxTim_Fail = UT_GFXTIM_FAIL_IER;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_EventActive( GFXTIM_EVENT_LINE_COMPARE_1 ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================== TRIGGER OUTPUTS =========================== */

/**
 * \brief   GfxTim_Set_TriggerOutput() selects the events of the event generators.
 *
 * \details Routes the absolute compare to the trigger 59, the relative reload 1 to 60, the relative reload 2 to 61
 *          and the line compare 2 to 62 (the events are not armed).
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, EVSR holds the frame event or the line event of every generator, EVCR stays zero (the
 *   events are not armed).
 */
void Ut_GfxTim_Set_TriggerOutput_FrameAndLineEvents_SelectsEventOfGenerator( void )
{
#if defined(GFXTIM)
    uint32_t expected = UT_GFXTIM_ZERO;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_RELATIVE_1_RELOAD, GFXTIM_TRIGGER_GPDMA_60 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_RELATIVE_2_RELOAD, GFXTIM_TRIGGER_GPDMA_61 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_LINE_COMPARE_2, GFXTIM_TRIGGER_GPDMA_62 ) );

    expected = ( UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_1, UT_GFXTIM_FES_ABS_COMPARE, UT_GFXTIM_ZERO ) |
                 UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_2, UT_GFXTIM_FES_REL_1, UT_GFXTIM_ZERO )       |
                 UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_3, UT_GFXTIM_FES_REL_2, UT_GFXTIM_ZERO )       |
                 UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_4, UT_GFXTIM_ZERO, UT_GFXTIM_LES_LINE_2 )      );

    TEST_ASSERT_EQUAL_HEX32( expected, GFXTIM->EVSR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TriggerOutput() routes the line events and the tearing effect.
 *
 * \details Routes the line compare 1 to the trigger 59 and the tearing effect to 60.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the line event selection of the generator 1 is the line compare 1, the one of the
 *   generator 2 is the tearing effect.
 */
void Ut_GfxTim_Set_TriggerOutput_LineAndTearingEvents_SelectsLineEvent( void )
{
#if defined(GFXTIM)
    uint32_t expected = UT_GFXTIM_ZERO;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_LINE_COMPARE_1, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_TEARING_EFFECT, GFXTIM_TRIGGER_GPDMA_60 ) );

    expected = ( UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_1, UT_GFXTIM_ZERO, UT_GFXTIM_LES_LINE_1 )  |
                 UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_2, UT_GFXTIM_ZERO, UT_GFXTIM_LES_TEARING ) );

    TEST_ASSERT_EQUAL_HEX32( expected, GFXTIM->EVSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TriggerOutput() moves an event to another trigger output.
 *
 * \details Routes the absolute compare to the trigger 59 and arms it, then routes it to 60.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the generator 1 is disabled and its selection cleared, the generator 2 selects the
 *   event and is enabled (the event is armed).
 */
void Ut_GfxTim_Set_TriggerOutput_ArmedEventMoved_ReleasesOldGenerator( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_60 ) );

    TEST_ASSERT_EQUAL_HEX32( GFXTIM_EVCR_EV2EN, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_2, UT_GFXTIM_FES_ABS_COMPARE, UT_GFXTIM_ZERO ),
                             GFXTIM->EVSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TriggerOutput() releases the trigger output with the unused item.
 *
 * \details Routes the relative reload 1 to the trigger 61, arms it, then routes it to the unused trigger.
 *          Releases an event which has no trigger output.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK both times, the generator 3 is disabled and its selection is cleared.
 */
void Ut_GfxTim_Set_TriggerOutput_Unused_ReleasesGenerator( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_RELATIVE_1_RELOAD, GFXTIM_TRIGGER_GPDMA_61 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_RELATIVE_1_RELOAD ) );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_EVCR_EV3EN, GFXTIM->EVCR );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_RELATIVE_1_RELOAD, GFXTIM_TRIGGER_UNUSED ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_LINE_COMPARE_1, GFXTIM_TRIGGER_UNUSED ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TriggerOutput() rejects a trigger output used by another event.
 *
 * \details Routes the absolute compare to the trigger 59, then the relative reload 1 to the same trigger.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the generator keeps the first selection.
 */
void Ut_GfxTim_Set_TriggerOutput_TriggerInUse_ReturnsError( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_RELATIVE_1_RELOAD, GFXTIM_TRIGGER_GPDMA_59 ) );

    TEST_ASSERT_EQUAL_HEX32( UtGfxTim_Get_EvsrValue( UT_GFXTIM_GEN_1, UT_GFXTIM_FES_ABS_COMPARE, UT_GFXTIM_ZERO ),
                             GFXTIM->EVSR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TriggerOutput() rejects the watchdog alarm and invalid parameters.
 *
 * \details Calls before the initialization, routes the watchdog alarm to a trigger output and uses an invalid
 *          event and an invalid trigger.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, EVSR and EVCR are not written.
 */
void Ut_GfxTim_Set_TriggerOutput_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_WATCHDOG, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_CNT, GFXTIM_TRIGGER_GPDMA_59 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_CNT ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVSR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_TriggerOutput() verifies the event selection by read-back.
 *
 * \details The HW model clears EVSR after every store.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the event generator is not enabled.
 */
void Ut_GfxTim_Set_TriggerOutput_SelectionNotKept_ReturnsErrorGeneratorDisabled( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    utGfxTim_Fail = UT_GFXTIM_FAIL_EVSR;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Set_TriggerOutput( GFXTIM_EVENT_ABSOLUTE_COMPARE, GFXTIM_TRIGGER_GPDMA_59 ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->EVCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ================================ WATCHDOG ================================ */

/**
 * \brief   GfxTim_Set_WatchdogConfig() configures the timeout.
 *
 * \details Configures 1000 frames and the largest timeout 65535 frames.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the clock source of the watchdog is the frame clock, WDGRR holds the number of frames.
 */
void Ut_GfxTim_Set_WatchdogConfig_ValidTimeout_WritesRegisters( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_WDG_FRAMES, GFXTIM->WDGRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_WDGCS_FRAME, GFXTIM->WDGTCR & ( GFXTIM_WDGTCR_WDGCS | GFXTIM_WDGTCR_WDGHRC ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES_MAX ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_WDG_FRAMES_MAX, GFXTIM->WDGRR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogConfig() rejects an invalid timeout and the not initialized module.
 *
 * \details Calls before the initialization, then configures 0 frames and 65536 frames.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, WDGRR and WDGTCR are not written.
 */
void Ut_GfxTim_Set_WatchdogConfig_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogConfig( UT_GFXTIM_ZERO ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES_ABOVE_MAX ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->WDGRR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->WDGTCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogActive() starts the watchdog and GfxTim_Set_WatchdogInactive() stops it.
 *
 * \details Configures, starts (an alarm of the previous run is pending), stops the watchdog.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the alarm and prealarm flags were requested to be cleared at the start, the status bit
 *   is set while the watchdog runs and clear after the stop.
 */
void Ut_GfxTim_Set_WatchdogActive_Configured_StartsAndStopsWatchdog( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );
    utGfxTim_IcrSeen = UT_GFXTIM_ZERO;
    GFXTIM->ISR      = GFXTIM_ISR_WDGAF;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogActive() );

    TEST_ASSERT_BITS_HIGH( GFXTIM_WDGTCR_WDGS, GFXTIM->WDGTCR );
    TEST_ASSERT_EQUAL_HEX32( ( GFXTIM_ISR_WDGAF | GFXTIM_ISR_WDGPF ), utGfxTim_IcrSeen );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogInactive() );

    TEST_ASSERT_BITS_LOW( GFXTIM_WDGTCR_WDGS, GFXTIM->WDGTCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogActive() rejects the start without a configuration.
 *
 * \details Starts the watchdog before the initialization and before the configuration of the timeout.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the watchdog does not run.
 */
void Ut_GfxTim_Set_WatchdogActive_NotConfigured_ReturnsError( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogActive() );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogActive() );

    TEST_ASSERT_BITS_LOW( GFXTIM_WDGTCR_WDGS, GFXTIM->WDGTCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogActive() verifies the start by the status bit.
 *
 * \details The HW model does not set the status bit of the watchdog.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR.
 */
void Ut_GfxTim_Set_WatchdogActive_StartNotConfirmed_ReturnsError( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );
    utGfxTim_Fail = UT_GFXTIM_FAIL_WDGS;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogActive() );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogInactive() rejects the not initialized module.
 *
 * \details Stops the watchdog before the initialization.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR.
 */
void Ut_GfxTim_Set_WatchdogInactive_NotInitialized_ReturnsError( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogInactive() );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogRefresh() reloads a running watchdog.
 *
 * \details Starts the watchdog and refreshes it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the force reload bit of the watchdog is set.
 */
void Ut_GfxTim_Set_WatchdogRefresh_Running_RequestsReload( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( UT_GFXTIM_WDG_FRAMES ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogActive() );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogRefresh() );

    TEST_ASSERT_BITS_HIGH( GFXTIM_WDGTCR_FWDGR, GFXTIM->WDGTCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Set_WatchdogRefresh() rejects a watchdog which does not run.
 *
 * \details Refreshes before the initialization and with the watchdog stopped.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the force reload bit is not set.
 */
void Ut_GfxTim_Set_WatchdogRefresh_NotRunning_ReturnsError( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogRefresh() );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_WatchdogRefresh() );

    TEST_ASSERT_BITS_LOW( GFXTIM_WDGTCR_FWDGR, GFXTIM->WDGTCR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================ IRQ PRIORITY ================================ */

/**
 * \brief   GfxTim_Set_IrqPriority() and GfxTim_Get_IrqPriority() use the NVIC.
 *
 * \details Sets the priority 5, reads the priority.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, the NVIC receives the priority, the getter returns the value of the NVIC.
 */
void Ut_GfxTim_IrqPriority_Initialized_UsesNvic( void )
{
#if defined(GFXTIM)
    gfxTim_IrqPrio_t prio     = UT_GFXTIM_ZERO;
    nvic_IrqPrio_t   nvicPrio = UT_GFXTIM_IRQ_PRIO_OTHER;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO_OTHER, NVIC_REQUEST_OK );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_IrqPriority( UT_GFXTIM_IRQ_PRIO_OTHER ) );

    Nvic_Get_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, GFXTIM_NULL_PTR, NVIC_REQUEST_OK );
    Nvic_Get_PeriphIrq_Prio_IgnoreArg_irqPrio();
    Nvic_Get_PeriphIrq_Prio_ReturnThruPtr_irqPrio( &nvicPrio );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_IrqPriority( &prio ) );

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_IRQ_PRIO_OTHER, prio );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The priority functions report the failure of the NVIC.
 *
 * \details The NVIC returns the error to the setter and to the getter.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR both times.
 */
void Ut_GfxTim_IrqPriority_NvicFails_ReturnsError( void )
{
#if defined(GFXTIM)
    gfxTim_IrqPrio_t prio = UT_GFXTIM_UNTOUCHED;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO_OTHER, NVIC_REQUEST_ERROR );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_IrqPriority( UT_GFXTIM_IRQ_PRIO_OTHER ) );

    Nvic_Get_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, GFXTIM_NULL_PTR, NVIC_REQUEST_ERROR );
    Nvic_Get_PeriphIrq_Prio_IgnoreArg_irqPrio();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_IrqPriority( &prio ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The priority functions reject the not initialized module and the null pointer.
 *
 * \details Calls both before the initialization and the getter with the null pointer after it.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the NVIC is not called (CMock), the output is not changed.
 */
void Ut_GfxTim_IrqPriority_InvalidState_ReturnsError( void )
{
#if defined(GFXTIM)
    gfxTim_IrqPrio_t prio = UT_GFXTIM_UNTOUCHED;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Set_IrqPriority( UT_GFXTIM_IRQ_PRIO_OTHER ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_IrqPriority( &prio ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_UNTOUCHED, prio );

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_IrqPriority( GFXTIM_NULL_PTR ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ================================== PINS ================================== */

/**
 * \brief   GfxTim_InitTearingEffectGpio() configures the tearing-effect pin.
 *
 * \details Initializes the pin PD11.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_OK, GPIO receives port D, pin 11, alternate function 5, alternate mode, no pull, very high
 *   speed, push-pull.
 */
void Ut_GfxTim_InitTearingEffectGpio_ValidPin_ConfiguresGpio( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_InitTearingEffectGpio( GFXTIM_TE_PIN_PD11 ) );

    TEST_ASSERT_EQUAL( GPIO_PORT_D, utGfxTim_GpioConfig.PortId );
    TEST_ASSERT_EQUAL( GPIO_PIN_ID_11, utGfxTim_GpioConfig.PinId );
    TEST_ASSERT_EQUAL( GPIO_ALT_FUNC_5, utGfxTim_GpioConfig.PinAltFunction );
    TEST_ASSERT_EQUAL( GPIO_PIN_MODE_ALTERNATE, utGfxTim_GpioConfig.PinMode );
    TEST_ASSERT_EQUAL( GPIO_PIN_PULL_NONE, utGfxTim_GpioConfig.PinPull );
    TEST_ASSERT_EQUAL( GPIO_PIN_SPEED_VERY_HIGH, utGfxTim_GpioConfig.PinSpeed );
    TEST_ASSERT_EQUAL( GPIO_PIN_OUTPUT_PUSHPULL, utGfxTim_GpioConfig.PinOutType );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_InitTearingEffectGpio() rejects the unused pin and the failure of GPIO.
 *
 * \details Initializes the unused pin and the pin PE3 while GPIO returns the error.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR both times, GPIO is not called for the unused pin.
 */
void Ut_GfxTim_InitTearingEffectGpio_UnusedOrGpioError_ReturnsError( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_InitTearingEffectGpio( GFXTIM_TE_PIN_UNUSED ) );

    utGfxTim_GpioResult = GPIO_REQUEST_ERROR;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_InitTearingEffectGpio( GFXTIM_TE_PIN_PE3 ) );
    TEST_ASSERT_EQUAL( GPIO_PORT_E, utGfxTim_GpioConfig.PortId );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ============================== INTERRUPT ================================= */

/**
 * \brief   The interrupt handler calls the event callback of an absolute compare event.
 *
 * \details Arms the event, presets AFCC1R and the flag, calls the handler.
 *
 * \par Expected results
 * - The callback is called once with the event and the compare value, the flag was requested to be cleared.
 */
void Ut_GfxTim_IsrHandler_AbsoluteCompare_CallsCallbackWithCompareValue( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_AbsoluteCompare( UT_GFXTIM_FRAME_VALUE ) );
    utGfxTim_IcrSeen = UT_GFXTIM_ZERO;
    GFXTIM->ISR      = GFXTIM_ISR_AFCC1F;

    utGfxTim_Isr();

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_CALLS_ONCE, utGfxTim_CbEventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_EVENT_ABSOLUTE_COMPARE, utGfxTim_CbEvent );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_FRAME_VALUE, utGfxTim_CbCounter );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_ISR_AFCC1F, utGfxTim_IcrSeen );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The interrupt handler calls the event callback of the relative counter and line compare events.
 *
 * \details Arms the relative reload 2 and the line compare 1, presets the counters and both flags, calls the
 *          handler.
 *
 * \par Expected results
 * - The callback is called twice, once for every event, the line event with the compare line, the relative event
 *   with the absolute frame counter; both flags cleared.
 */
void Ut_GfxTim_IsrHandler_RelativeAndLineEvents_CallsCallbackForEach( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_RELATIVE_2_RELOAD ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_LINE_COMPARE_1 ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_LineCompare( GFXTIM_COMPARE_1, UT_GFXTIM_LINE_VALUE ) );
    GFXTIM->AFCR = UT_GFXTIM_FRAME_VALUE;
    GFXTIM->ISR  = ( GFXTIM_ISR_RFC2RF | GFXTIM_ISR_ALCC1F );

    utGfxTim_Isr();

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_CALLS_TWICE, utGfxTim_CbEventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_EVENT_LINE_COMPARE_1, utGfxTim_CbEvent );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_LINE_VALUE, utGfxTim_CbCounter );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The interrupt handler ignores a flag of an event which is not armed.
 *
 * \details Sets the flag of the absolute compare without the interrupt enable bit.
 *
 * \par Expected results
 * - No callback is called, the flag is not cleared by the handler.
 */
void Ut_GfxTim_IsrHandler_EventNotArmed_DoesNotCallCallback( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    GFXTIM->ISR = GFXTIM_ISR_AFCC1F;

    utGfxTim_Isr();

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, utGfxTim_CbEventCnt );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_ISR_AFCC1F, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The interrupt handler measures the period of the tearing effect.
 *
 * \details Arms the tearing effect, handles three events: the first one, one 3 frames later and one after the
 *          wrap of the 20 bit frame counter.
 *
 * \par Expected results
 * - First event: 0 frames and the line of the event. Second event: 3 frames and its line. The wrap: 3 frames.
 *   The callback gets the same values as GfxTim_Get_TearingEffectPeriod(), the flag is cleared.
 */
void Ut_GfxTim_IsrHandler_TearingEffect_MeasuresPeriodAndCallsCallback( void )
{
#if defined(GFXTIM)
    gfxTim_TearingPeriod_t period;

    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_TEARING_EFFECT ) );

    UtGfxTim_Set_Atr( UT_GFXTIM_TE_FRAME_A, UT_GFXTIM_TE_LINE_A );
    GFXTIM->ISR = GFXTIM_ISR_TEF;
    utGfxTim_Isr();
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_CALLS_ONCE, utGfxTim_CbTearingCnt );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, utGfxTim_CbPeriod.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_LINE_A, utGfxTim_CbPeriod.Line );

    UtGfxTim_Set_Atr( UT_GFXTIM_TE_FRAME_B, UT_GFXTIM_TE_LINE_B );
    GFXTIM->ISR = GFXTIM_ISR_TEF;
    utGfxTim_Isr();
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_CALLS_TWICE, utGfxTim_CbTearingCnt );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_FRAMES_BETWEEN, utGfxTim_CbPeriod.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_LINE_B, utGfxTim_CbPeriod.Line );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_FRAMES_BETWEEN, period.Frames );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_LINE_B, period.Line );

    UtGfxTim_Set_Atr( UT_GFXTIM_TE_FRAME_WRAP_A, UT_GFXTIM_TE_LINE_A );
    GFXTIM->ISR = GFXTIM_ISR_TEF;
    utGfxTim_Isr();
    UtGfxTim_Set_Atr( UT_GFXTIM_TE_FRAME_WRAP_B, UT_GFXTIM_TE_LINE_B );
    GFXTIM->ISR = GFXTIM_ISR_TEF;
    utGfxTim_Isr();
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_FRAMES_BETWEEN, utGfxTim_CbPeriod.Frames );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The tearing effect is measured without a callback.
 *
 * \details Initializes without callbacks, enables the tearing-effect interrupt directly and handles an event.
 *
 * \par Expected results
 * - The position of the event is stored (GfxTim_Get_TearingEffectPeriod()), the flag is cleared, no callback.
 */
void Ut_GfxTim_IsrHandler_TearingEffectWithoutCallback_StoresPosition( void )
{
#if defined(GFXTIM)
    gfxTim_TearingPeriod_t period;

    UtGfxTim_Init_NoCallbacks();
    GFXTIM->IER = GFXTIM_IER_TEIE;
    UtGfxTim_Set_Atr( UT_GFXTIM_TE_FRAME_A, UT_GFXTIM_TE_LINE_A );
    GFXTIM->ISR = GFXTIM_ISR_TEF;

    utGfxTim_Isr();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_TearingEffectPeriod( &period ) );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_TE_LINE_A, period.Line );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, utGfxTim_CbTearingCnt );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The interrupt handler calls the watchdog callback.
 *
 * \details Arms the watchdog alarm, sets the alarm flag, calls the handler.
 *
 * \par Expected results
 * - The watchdog callback is called once, the flag is cleared.
 */
void Ut_GfxTim_IsrHandler_WatchdogAlarm_CallsWatchdogCallback( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_Running( GFXTIM_CLK_LTDC );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_WATCHDOG ) );
    GFXTIM->ISR = GFXTIM_ISR_WDGAF;

    utGfxTim_Isr();

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_CALLS_ONCE, utGfxTim_CbWatchdogCnt );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, utGfxTim_CbEventCnt );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The interrupt handler clears an armed flag without a callback.
 *
 * \details Initializes without callbacks, enables the interrupt of the absolute compare and of the watchdog
 *          directly, sets both flags.
 *
 * \par Expected results
 * - Both flags are cleared, no callback is called, no crash.
 */
void Ut_GfxTim_IsrHandler_WithoutCallbacks_ClearsFlags( void )
{
#if defined(GFXTIM)
    UtGfxTim_Init_NoCallbacks();
    GFXTIM->IER = ( GFXTIM_IER_AFCC1IE | GFXTIM_IER_WDGAIE );
    GFXTIM->ISR = ( GFXTIM_ISR_AFCC1F | GFXTIM_ISR_WDGAF );

    utGfxTim_Isr();

    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, utGfxTim_CbEventCnt );
    TEST_ASSERT_EQUAL_UINT32( UT_GFXTIM_ZERO, utGfxTim_CbWatchdogCnt );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->ISR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

/* ======================== REGISTER ACCESS (Reg) =========================== */

/**
 * \brief   The generic register accessors work on the selected register.
 *
 * \details Sets, reads, resets bits and writes a masked value of the register WDGRR and of the register AFCC1R.
 *
 * \par Expected results
 * - The bits and the masked value are changed in the selected register only, the getters return the masked value.
 */
void Ut_GfxTim_Reg_GenericAccessors_ValidRegister_ChangeSelectedRegister( void )
{
#if defined(GFXTIM)
    GfxTim_Set_RegBit( GFXTIM_REG_AFCC1R, GFXTIM_AFCC1R_FRAME_Msk );
    TEST_ASSERT_EQUAL_HEX32( GFXTIM_AFCC1R_FRAME_Msk, GFXTIM->AFCC1R );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->WDGRR );

    GfxTim_Reset_RegBit( GFXTIM_REG_AFCC1R, GFXTIM_AFCC1R_FRAME_Msk );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->AFCC1R );

    GfxTim_Set_RegVal( GFXTIM_REG_WDGRR, GFXTIM_WDGRR_RELOAD, UT_GFXTIM_WDG_FRAMES );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_WDG_FRAMES, GfxTim_Get_RegVal( GFXTIM_REG_WDGRR, GFXTIM_WDGRR_RELOAD ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_WDG_FRAMES, GfxTim_Get_RegBit( GFXTIM_REG_WDGRR, GFXTIM_WDGRR_RELOAD ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The generic register accessors ignore an invalid register identification.
 *
 * \details Calls all accessors with the register one above the last.
 *
 * \par Expected results
 * - The getters return 0, no register is written.
 */
void Ut_GfxTim_Reg_GenericAccessors_InvalidRegister_NoAccess( void )
{
#if defined(GFXTIM)
    GfxTim_Set_RegBit( GFXTIM_REG_CNT, UT_GFXTIM_ALL_BITS );
    GfxTim_Reset_RegBit( GFXTIM_REG_CNT, UT_GFXTIM_ALL_BITS );
    GfxTim_Set_RegVal( GFXTIM_REG_CNT, UT_GFXTIM_ALL_BITS, UT_GFXTIM_ALL_BITS );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GfxTim_Get_RegBit( GFXTIM_REG_CNT, UT_GFXTIM_ALL_BITS ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GfxTim_Get_RegVal( GFXTIM_REG_CNT, UT_GFXTIM_ALL_BITS ) );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->CR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->WDGRR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Reg_Set_Verified() rejects an invalid register and a value outside of the mask.
 *
 * \details Writes to the register one above the last and writes a value with a bit outside of the mask.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, nothing is written.
 */
void Ut_GfxTim_Reg_Set_Verified_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Reg_Set_Verified( GFXTIM_REG_CNT, UT_GFXTIM_ALL_BITS, UT_GFXTIM_ALL_BITS ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Reg_Set_Verified( GFXTIM_REG_WDGRR, GFXTIM_WDGRR_RELOAD, UT_GFXTIM_ALL_BITS ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->WDGRR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The timer functions of the register layer reject an invalid counter.
 *
 * \details Calls all functions with the counter one above the last, sets the mode of an absolute counter and an
 *          invalid mode of a relative counter.
 *
 * \par Expected results
 * - GFXTIM_REQUEST_ERROR, the state getter returns inactive, TCR and TDR are not written.
 */
void Ut_GfxTim_Reg_Timer_InvalidRequest_ReturnsErrorWithoutWrite( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Reg_Set_TimerEnable( GFXTIM_TIMER_CNT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Reg_Set_TimerDisable( GFXTIM_TIMER_CNT ) );
    TEST_ASSERT_EQUAL( GFXTIM_FUNCTION_INACTIVE, GfxTim_Reg_Get_TimerState( GFXTIM_TIMER_CNT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Reg_Set_TimerMode( GFXTIM_TIMER_CNT, GFXTIM_MODE_ONE_SHOT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR,
                       GfxTim_Reg_Set_TimerMode( GFXTIM_TIMER_ABS_FRAME, GFXTIM_MODE_ONE_SHOT ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Reg_Set_TimerMode( GFXTIM_TIMER_REL_1, GFXTIM_MODE_CNT ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TDR );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The timer state getter follows the status register.
 *
 * \details Starts and stops the relative counter 2 through the register layer.
 *
 * \par Expected results
 * - Inactive at the start, active after the start, inactive after the stop.
 */
void Ut_GfxTim_Reg_Timer_StartStop_StateFollowsStatus( void )
{
#if defined(GFXTIM)
    TEST_ASSERT_EQUAL( GFXTIM_FUNCTION_INACTIVE, GfxTim_Reg_Get_TimerState( GFXTIM_TIMER_REL_2 ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Reg_Set_TimerEnable( GFXTIM_TIMER_REL_2 ) );
    TEST_ASSERT_EQUAL( GFXTIM_FUNCTION_ACTIVE, GfxTim_Reg_Get_TimerState( GFXTIM_TIMER_REL_2 ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Reg_Set_TimerDisable( GFXTIM_TIMER_REL_2 ) );
    TEST_ASSERT_EQUAL( GFXTIM_FUNCTION_INACTIVE, GfxTim_Reg_Get_TimerState( GFXTIM_TIMER_REL_2 ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The flag functions of the register layer use the status and the clear register.
 *
 * \details Sets two flags, clears one of them.
 *
 * \par Expected results
 * - GfxTim_Reg_Get_Flags() returns both flags, after the clear the other flag only.
 */
void Ut_GfxTim_Reg_Flags_ClearOne_KeepsOther( void )
{
#if defined(GFXTIM)
    GFXTIM->ISR = ( GFXTIM_ISR_TEF | GFXTIM_ISR_WDGAF );
    TEST_ASSERT_EQUAL_HEX32( ( GFXTIM_ISR_TEF | GFXTIM_ISR_WDGAF ), GfxTim_Reg_Get_Flags() );

    GfxTim_Reg_Clear_Flags( GFXTIM_ISR_TEF );

    TEST_ASSERT_EQUAL_HEX32( GFXTIM_ISR_WDGAF, GfxTim_Reg_Get_Flags() );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

#if defined(GFXTIM)

/* =========================== LOCAL FUNCTIONS ============================== */

/** Stub of Nvic_Set_PeriphIrq_Handler - stores the registered GFXTIM ISR */
static nvic_RequestState_t UtGfxTim_NvicHandlerStub( nvic_PeriphIrqList_t irqId,
                                                     const nvic_IsrCallback_t irqHandler,
                                                     int callCnt )
{
    (void)callCnt;

    TEST_ASSERT_EQUAL( NVIC_PERIPH_IRQ_GFXTIM, irqId );

    utGfxTim_Isr = irqHandler;

    return ( NVIC_REQUEST_OK );
}


/** Stub of Gpio_Init - stores the configuration of the pin */
static gpio_RequestState_t UtGfxTim_GpioInitStub( gpio_Config_t *gpioConfig, int callCnt )
{
    (void)callCnt;

    utGfxTim_GpioConfig = *gpioConfig;

    return ( utGfxTim_GpioResult );
}


/** Event callback - stores the last call */
static void UtGfxTim_EventCallback( gfxTim_Event_t event, gfxTim_Frame_t counterValue )
{
    utGfxTim_CbEvent   = event;
    utGfxTim_CbCounter = counterValue;
    utGfxTim_CbEventCnt++;
}


/** Tearing-effect callback - stores the last call */
static void UtGfxTim_TearingCallback( const gfxTim_TearingPeriod_t * const period )
{
    utGfxTim_CbPeriod = *period;
    utGfxTim_CbTearingCnt++;
}


/** Watchdog callback - counts the calls */
static void UtGfxTim_WatchdogCallback( void )
{
    utGfxTim_CbWatchdogCnt++;
}


/** Expects the read of the peripheral clock frequency (every expectation has its own storage of the value) */
static void UtGfxTim_Expect_ClkHz( rcc_FreqHz_t clkHz )
{
    if( UT_GFXTIM_CLK_SLOT_CNT > utGfxTim_ClkSlot )
    {
        utGfxTim_ClkRet[ utGfxTim_ClkSlot ] = clkHz;

        Rcc_Get_PeriphClk_ExpectAndReturn( RCC_PERIPH_GFXTIM, GFXTIM_NULL_PTR, RCC_REQUEST_OK );
        Rcc_Get_PeriphClk_IgnoreArg_periphClk();
        Rcc_Get_PeriphClk_ReturnThruPtr_periphClk( &utGfxTim_ClkRet[ utGfxTim_ClkSlot ] );

        utGfxTim_ClkSlot++;
    }
    else
    {
        TEST_FAIL_MESSAGE( "Not enough storage for the frequencies of the RCC mock" );
    }
}


/** Expects the RCC and NVIC calls of a successful GfxTim_Init() with UtGfxTim_Get_Config() */
static void UtGfxTim_Expect_Init( gfxTim_ClockSource_t source )
{
    if( GFXTIM_CLK_FREE_RUNNING == source )
    {
        UtGfxTim_Expect_ClkHz( UT_GFXTIM_CLK_HZ );
    }
    else
    {
        /* The synchronization sources need no clock frequency */
    }

    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Active_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
}


/** Expects the NVIC and RCC calls of GfxTim_Deinit() of an initialized module */
static void UtGfxTim_Expect_Deinit( void )
{
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Rcc_Set_PeriphInactive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
}


/** Returns the configuration with all callbacks, tearing effect from the pad on the rising edge, 60 Hz, 480 lines */
static gfxTim_Config_t UtGfxTim_Get_Config( gfxTim_ClockSource_t source )
{
    gfxTim_Config_t config;

    config.Clock.Source          = source;
    config.Clock.FrameRate       = UT_GFXTIM_DEFAULT_FRAME_RATE;
    config.Clock.LinesPerFrame   = UT_GFXTIM_DEFAULT_LINES;
    config.TearingEffect.Source  = GFXTIM_TE_SOURCE_PIN;
    config.TearingEffect.Edge    = GFXTIM_EDGE_RISING;
    config.EventCallback         = UtGfxTim_EventCallback;
    config.TearingEffectCallback = UtGfxTim_TearingCallback;
    config.WatchdogCallback      = UtGfxTim_WatchdogCallback;
    config.IrqPriority           = UT_GFXTIM_IRQ_PRIO;

    return ( config );
}


/** Initializes the module (all callbacks) and expects success */
static void UtGfxTim_Init_Running( gfxTim_ClockSource_t source )
{
    const gfxTim_Config_t config = UtGfxTim_Get_Config( source );

    UtGfxTim_Expect_Init( source );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );
}


/** Initializes the LTDC source without any callback and expects success */
static void UtGfxTim_Init_NoCallbacks( void )
{
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    config.EventCallback         = GFXTIM_NULL_PTR;
    config.TearingEffectCallback = GFXTIM_NULL_PTR;
    config.WatchdogCallback      = GFXTIM_NULL_PTR;

    UtGfxTim_Expect_Init( GFXTIM_CLK_LTDC );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );
}


/** Initializes the free-running clock with an invalid configuration: error without the clock activation */
static void UtGfxTim_Init_FreeRunningInvalid( rcc_FreqHz_t clkHz,
                                              gfxTim_FreqHz_t frameRate,
                                              gfxTim_Line_t lines )
{
    gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_FREE_RUNNING );

    config.Clock.FrameRate     = frameRate;
    config.Clock.LinesPerFrame = lines;

    UtGfxTim_Expect_ClkHz( clkHz );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );

    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->TCR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->CR );
    TEST_ASSERT_EQUAL_HEX32( UT_GFXTIM_ZERO, GFXTIM->LCCRR );
}


/** Initializes the LTDC source while the HW model fails: error and deinitialization */
static void UtGfxTim_Init_Failing( uint32_t failBits )
{
    const gfxTim_Config_t config = UtGfxTim_Get_Config( GFXTIM_CLK_LTDC );

    utGfxTim_Fail = failBits;

    Rcc_Set_PeriphActive_ExpectAndReturn( RCC_PERIPH_GFXTIM, RCC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Inactive_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, NVIC_REQUEST_OK );
    Nvic_Set_PeriphIrq_Prio_ExpectAndReturn( NVIC_PERIPH_IRQ_GFXTIM, UT_GFXTIM_IRQ_PRIO, NVIC_REQUEST_OK );
    UtGfxTim_Expect_Deinit();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Init( &config ) );
}


/** Presets the absolute time register: frame and line of the last tearing-effect event */
static void UtGfxTim_Set_Atr( gfxTim_Frame_t frame, gfxTim_Line_t line )
{
    GFXTIM->ATR = ( ( frame << GFXTIM_ATR_FRAME_Pos ) | ( line << GFXTIM_ATR_LINE_Pos ) );
}


/** Returns the value of the selection fields of one event generator in EVSR */
static uint32_t UtGfxTim_Get_EvsrValue( uint32_t generator, uint32_t frameSel, uint32_t lineSel )
{
    return ( ( lineSel  << ( UT_GFXTIM_EVSR_LES_POS + ( generator * UT_GFXTIM_EVSR_GEN_STEP ) ) ) |
             ( frameSel << ( UT_GFXTIM_EVSR_FES_POS + ( generator * UT_GFXTIM_EVSR_GEN_STEP ) ) )   );
}

/* ============================== HW MODEL ================================== */

/** HW model of the GFXTIM registers (see the file header), the failure bits of utGfxTim_Fail disable parts of it */
static void UtGfxTim_HwModel( void )
{
    const uint32_t fail = utGfxTim_Fail;
    uint32_t       tcr  = GFXTIM->TCR;
    uint32_t       tsr  = GFXTIM->TSR;
    const uint32_t tdr  = GFXTIM->TDR;
    uint32_t       wdg  = GFXTIM->WDGTCR;
    const uint32_t icr  = GFXTIM->ICR;

    for( uint32_t idx = 0u; ( UT_GFXTIM_TIMER_ITEM_CNT > idx ); idx++ )
    {
        if( UT_GFXTIM_ZERO != ( tdr & utGfxTim_TimerItems[idx].DisableMask ) )
        {
            tcr &= ~utGfxTim_TimerItems[idx].EnableMask;
            tsr &= ~utGfxTim_TimerItems[idx].StatusMask;
        }
        else
        {
            /* Counter is not disabled */
        }

        if( ( UT_GFXTIM_ZERO != ( tcr & utGfxTim_TimerItems[idx].EnableMask ) ) &&
            ( UT_GFXTIM_ZERO == ( fail & UT_GFXTIM_FAIL_TSR )                 )    )
        {
            tsr |= utGfxTim_TimerItems[idx].StatusMask;
        }
        else
        {
            /* Counter is not enabled or the status does not follow */
        }
    }

    if( UT_GFXTIM_ZERO != ( wdg & GFXTIM_WDGTCR_WDGDIS ) )
    {
        wdg &= ~( GFXTIM_WDGTCR_WDGDIS | GFXTIM_WDGTCR_WDGEN | GFXTIM_WDGTCR_WDGS );
    }
    else
    {
        /* Watchdog is not disabled */
    }

    if( ( UT_GFXTIM_ZERO != ( wdg  & GFXTIM_WDGTCR_WDGEN ) ) &&
        ( UT_GFXTIM_ZERO == ( fail & UT_GFXTIM_FAIL_WDGS ) )    )
    {
        wdg |= GFXTIM_WDGTCR_WDGS;
    }
    else
    {
        /* Watchdog is not enabled or the status does not follow */
    }

    if( UT_GFXTIM_ZERO != icr )
    {
        utGfxTim_IcrSeen |= icr;
        GFXTIM->ISR      &= ~icr;
        GFXTIM->ICR       = UT_GFXTIM_ZERO;
    }
    else
    {
        /* No flag is requested to be cleared */
    }

    if( UT_GFXTIM_ZERO != tdr )
    {
        GFXTIM->TDR = UT_GFXTIM_ZERO;
    }
    else
    {
        /* No counter is requested to be disabled */
    }

    GFXTIM->TCR    = tcr;
    GFXTIM->TSR    = tsr;
    GFXTIM->WDGTCR = wdg;

    if( UT_GFXTIM_ZERO != ( fail & UT_GFXTIM_FAIL_CR ) )
    {
        GFXTIM->CR &= ~( GFXTIM_CR_SYNCS | GFXTIM_CR_TES | GFXTIM_CR_TEPOL );
    }
    else
    {
        /* Control register keeps the written value */
    }

    if( UT_GFXTIM_ZERO != ( fail & UT_GFXTIM_FAIL_EVSR ) )
    {
        GFXTIM->EVSR = UT_GFXTIM_ZERO;
    }
    else
    {
        /* Selection register keeps the written value */
    }

    if( UT_GFXTIM_ZERO != ( fail & UT_GFXTIM_FAIL_IER ) )
    {
        GFXTIM->IER = UT_GFXTIM_ZERO;
    }
    else
    {
        /* Interrupt enable register keeps the written value */
    }
}

#endif /* GFXTIM */
