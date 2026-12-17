/**
 * \author Mr.Nobody
 * \file ItTest_GfxTim.c
 * \ingroup GfxTim
 * \brief Integration tests of the graphic timer (GFXTIM) module on target.
 *
 * The GfxTim module runs on the MCU together with the real RCC and NVIC modules and the hardware. The tests use the
 * free-running clock (no LTDC or DCMI needed): 100 Hz with 100 lines of a frame (frame 10 ms, line 100 us) and check
 * the behavior which the unit tests (emulated registers) can not check: the frame rate, the counting of the frames,
 * the reload events of the relative counters, the compare events of the absolute counters and the watchdog alarm.
 *
 * Used resources:
 * - GFXTIM (peripheral clock, interrupt)
 * - TIM2 - reference time base 10 kHz (ItGfxTim_Get_Time_ms), no external wiring
 *
 * \note The peripheral exists on the STM32H5E4, H5E5, H5F4 and H5F5 lines only, no board of the integration test
 *       set has it: the tests are compiled and linked, they were not run on a device. On the other lines they are
 *       ignored.
 * \note Not covered (needs an external tearing-effect source or a display synchronization): the tearing-effect
 *       detection and the clock sources LTDC and DCMI.
 * \note The times are measured by the reference time base, the tolerances cover the rounding of the line period and
 *       the interrupt latency.
 */

/* ============================= INCLUDES =================================== */
#include "unity.h"                          /* Unity testing framework        */
#include "IntegrationTesting.h"             /* Integration testing on target  */
#include "GfxTim_Port.h"                    /* Module under test              */
#include "Tim_Port.h"                       /* Reference time base            */

/* ========================= SYMBOLIC CONSTANTS ============================= */

/** Value of a counter or a count which is zero */
#define IT_GFXTIM_ZERO                      ( 0u )

/** Number of milliseconds in one second */
#define IT_GFXTIM_MS_IN_SECOND              ( 1000u )

/** Reference timer (32-bit), its counter frequency [Hz] and the counts per millisecond */
#define IT_GFXTIM_REF_TIM                   ( TIM_PERIPH_2 )
#define IT_GFXTIM_REF_FREQ_HZ               ( 10000u )
#define IT_GFXTIM_REF_COUNTS_PER_MS         ( IT_GFXTIM_REF_FREQ_HZ / IT_GFXTIM_MS_IN_SECOND )
#define IT_GFXTIM_REF_PERIOD                ( 0xFFFFFFFFu )
#define IT_GFXTIM_REF_REFRESH_HZ            ( 1u )

/** Maximal count of the iterations of a wait loop (the loops end by the reference time) */
#define IT_GFXTIM_LOOP_MAX                  ( 0xFFFFFFFFu )

/** Free-running clock of the tests: frame rate [Hz], lines of a frame, frame duration [ms] */
#define IT_GFXTIM_FRAME_RATE_HZ             ( 100u )
#define IT_GFXTIM_LINES                     ( 100u )
#define IT_GFXTIM_FRAME_MS                  ( 10u )

/** Tolerance of the frame rate [Hz] (rounding of the line period) */
#define IT_GFXTIM_RATE_TOL_HZ               ( 2u )

/** Relative tolerance of the counted events [%] and the number of percent in one */
#define IT_GFXTIM_TOL_PCT                   ( 30u )
#define IT_GFXTIM_PCT_100                   ( 100u )

/** Measuring time of the counting tests [ms] and the number of the frames in it */
#define IT_GFXTIM_MEASURE_MS                ( 200u )
#define IT_GFXTIM_MEASURE_FRAMES            ( 20u )

/** Period of the relative counter [frames], the events in the measuring time */
#define IT_GFXTIM_REL_FRAMES                ( 5u )
#define IT_GFXTIM_REL_EVENTS                ( 4u )
#define IT_GFXTIM_REL_TOL_EVENTS            ( 1u )

/** Distance of the absolute compare value from the current frame [frames] and the time to wait [ms] */
#define IT_GFXTIM_COMPARE_DISTANCE          ( 5u )
#define IT_GFXTIM_COMPARE_WAIT_MS           ( 150u )

/** Line of the line compare event and the events in the measuring time */
#define IT_GFXTIM_COMPARE_LINE              ( 50u )

/** Watchdog timeout [frames], earliest and latest time of the alarm [ms] */
#define IT_GFXTIM_WDG_FRAMES                ( 5u )
#define IT_GFXTIM_WDG_ALARM_MIN_MS          ( 30u )
#define IT_GFXTIM_WDG_ALARM_MAX_MS          ( 120u )

/** Time of the watchdog refresh test [ms] and the period of the refresh [ms] */
#define IT_GFXTIM_WDG_REFRESH_TEST_MS       ( 300u )
#define IT_GFXTIM_WDG_REFRESH_PERIOD_MS     ( 20u )

/** Number of calls */
#define IT_GFXTIM_CALLS_ONCE                ( 1u )

/* ======================== FORWARD DECLARATIONS ============================ */

#if defined(GFXTIM)

static void             ItGfxTim_Init_RefTime       ( void );
static uint32_t         ItGfxTim_Get_Time_ms        ( void );
static void             ItGfxTim_Wait_Until_ms      ( uint32_t time_ms );
static void             ItGfxTim_Init_Running       ( void );
static uint32_t         ItGfxTim_Get_Tolerance      ( uint32_t expected );

static void             ItGfxTim_EventCallback      ( gfxTim_Event_t event, gfxTim_Frame_t counterValue );
static void             ItGfxTim_WatchdogCallback   ( void );

/* ========================== LOCAL VARIABLES =============================== */

/** Count of the event callback calls, the last event and its counter value */
static volatile uint32_t        itGfxTim_EventCnt       = IT_GFXTIM_ZERO;
static volatile gfxTim_Event_t  itGfxTim_LastEvent      = GFXTIM_EVENT_CNT;
static volatile gfxTim_Frame_t  itGfxTim_LastCounter    = IT_GFXTIM_ZERO;

/** Count of the watchdog callback calls and the reference time of the first call [ms] */
static volatile uint32_t        itGfxTim_WatchdogCnt    = IT_GFXTIM_ZERO;
static volatile uint32_t        itGfxTim_WatchdogTime   = IT_GFXTIM_ZERO;

#endif /* GFXTIM */

/* ============================= TEST SETUP ================================= */

void setUp( void )
{
#if defined(GFXTIM)
    itGfxTim_EventCnt     = IT_GFXTIM_ZERO;
    itGfxTim_LastEvent    = GFXTIM_EVENT_CNT;
    itGfxTim_LastCounter  = IT_GFXTIM_ZERO;
    itGfxTim_WatchdogCnt  = IT_GFXTIM_ZERO;
    itGfxTim_WatchdogTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_RefTime();
#endif /* GFXTIM */
}


void tearDown( void )
{
    /* Running peripheral is stopped by the system reset after the test case */
}

/* =============================== TESTS ==================================== */

/**
 * \brief   GfxTim_Init() with the free-running clock reports the achieved frame rate.
 *
 * \details Initializes 100 Hz with 100 lines and reads the frame rate.
 *
 * \par Expected results
 * - GfxTim_Init() returns GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate() returns 100 Hz +- 2 Hz.
 */
void It_GfxTim_Init_FreeRunning_ReportsFrameRate( void )
{
#if defined(GFXTIM)
    gfxTim_FreqHz_t frameRate = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_FrameRate( &frameRate ) );
    TEST_ASSERT_UINT32_WITHIN( IT_GFXTIM_RATE_TOL_HZ, IT_GFXTIM_FRAME_RATE_HZ, frameRate );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The absolute frame counter counts with the frame rate.
 *
 * \details Initializes 100 Hz, reads the absolute frame counter, waits 200 ms and reads it again.
 *
 * \par Expected results
 * - The counter advanced by 20 frames +- 30 %.
 */
void It_GfxTim_Get_AbsoluteFrame_FreeRunning_CountsFrames( void )
{
#if defined(GFXTIM)
    gfxTim_Frame_t firstFrame  = IT_GFXTIM_ZERO;
    gfxTim_Frame_t secondFrame = IT_GFXTIM_ZERO;
    uint32_t       startTime   = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();

    startTime = ItGfxTim_Get_Time_ms();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_AbsoluteFrame( &firstFrame ) );

    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_MEASURE_MS );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_AbsoluteFrame( &secondFrame ) );

    TEST_ASSERT_UINT32_WITHIN( ItGfxTim_Get_Tolerance( IT_GFXTIM_MEASURE_FRAMES ),
                               IT_GFXTIM_MEASURE_FRAMES,
                               ( secondFrame - firstFrame ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The absolute frame counter and the line counter reset at the frame start.
 *
 * \details Initializes 100 Hz with 100 lines and reads the line counter repeatedly during 200 ms.
 *
 * \par Expected results
 * - The line counter is always below the number of the lines of a frame.
 */
void It_GfxTim_Get_LinePosition_FreeRunning_StaysInFrame( void )
{
#if defined(GFXTIM)
    gfxTim_Line_t line      = IT_GFXTIM_ZERO;
    uint32_t      startTime = IT_GFXTIM_ZERO;
    uint32_t      nowTime   = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    startTime = ItGfxTim_Get_Time_ms();
    nowTime   = startTime;

    for( uint32_t loopCnt = 0u;
         ( IT_GFXTIM_LOOP_MAX                   > loopCnt ) &&
         ( ( startTime + IT_GFXTIM_MEASURE_MS ) > nowTime );
         loopCnt++ )
    {
        TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_LinePosition( &line ) );
        TEST_ASSERT_LESS_THAN_UINT32( IT_GFXTIM_LINES, line );

        nowTime = ItGfxTim_Get_Time_ms();
    }
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The relative frame counter in the continuous mode calls the callback periodically.
 *
 * \details Starts the relative counter 1 with 5 frames (50 ms) in the continuous mode, arms its reload event and
 *          waits 200 ms.
 *
 * \par Expected results
 * - 4 +- 1 calls of the event callback with the event GFXTIM_EVENT_RELATIVE_1_RELOAD.
 */
void It_GfxTim_Set_RelativeTimer_Continuous_CallsCallbackPeriodically( void )
{
#if defined(GFXTIM)
    uint32_t startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_RELATIVE_1_RELOAD ) );

    startTime = ItGfxTim_Get_Time_ms();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, IT_GFXTIM_REL_FRAMES, GFXTIM_MODE_CONTINUOUS ) );
    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_MEASURE_MS );

    TEST_ASSERT_UINT32_WITHIN( IT_GFXTIM_REL_TOL_EVENTS, IT_GFXTIM_REL_EVENTS, itGfxTim_EventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_EVENT_RELATIVE_1_RELOAD, itGfxTim_LastEvent );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The relative frame counter in the one-shot mode calls the callback once.
 *
 * \details Starts the relative counter 2 with 5 frames in the one-shot mode, arms its reload event and waits 200 ms.
 *
 * \par Expected results
 * - One call of the event callback with the event GFXTIM_EVENT_RELATIVE_2_RELOAD.
 */
void It_GfxTim_Set_RelativeTimer_OneShot_CallsCallbackOnce( void )
{
#if defined(GFXTIM)
    uint32_t startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_RELATIVE_2_RELOAD ) );

    startTime = ItGfxTim_Get_Time_ms();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_2, IT_GFXTIM_REL_FRAMES, GFXTIM_MODE_ONE_SHOT ) );
    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_MEASURE_MS );

    TEST_ASSERT_EQUAL_UINT32( IT_GFXTIM_CALLS_ONCE, itGfxTim_EventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_EVENT_RELATIVE_2_RELOAD, itGfxTim_LastEvent );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The absolute compare event is called when the frame counter reaches the compare value.
 *
 * \details Sets the compare value 5 frames ahead of the counter, arms the event and waits 150 ms.
 *
 * \par Expected results
 * - One call of the event callback with GFXTIM_EVENT_ABSOLUTE_COMPARE and the compare value.
 */
void It_GfxTim_Set_AbsoluteCompare_FrameReached_CallsCallbackOnce( void )
{
#if defined(GFXTIM)
    gfxTim_Frame_t frame     = IT_GFXTIM_ZERO;
    uint32_t       startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_AbsoluteFrame( &frame ) );
    frame += IT_GFXTIM_COMPARE_DISTANCE;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_AbsoluteCompare( frame ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_ABSOLUTE_COMPARE ) );

    startTime = ItGfxTim_Get_Time_ms();
    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_COMPARE_WAIT_MS );

    TEST_ASSERT_EQUAL_UINT32( IT_GFXTIM_CALLS_ONCE, itGfxTim_EventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_EVENT_ABSOLUTE_COMPARE, itGfxTim_LastEvent );
    TEST_ASSERT_EQUAL_UINT32( frame, itGfxTim_LastCounter );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The line compare event is called once in every frame.
 *
 * \details Sets the line compare 1 to the line 50, arms the event and waits 200 ms.
 *
 * \par Expected results
 * - 20 +- 30 % calls of the event callback with GFXTIM_EVENT_LINE_COMPARE_1 and the line 50.
 */
void It_GfxTim_Set_LineCompare_EveryFrame_CallsCallbackWithLine( void )
{
#if defined(GFXTIM)
    uint32_t startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_LineCompare( GFXTIM_COMPARE_1, IT_GFXTIM_COMPARE_LINE ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_LINE_COMPARE_1 ) );

    startTime = ItGfxTim_Get_Time_ms();
    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_MEASURE_MS );

    TEST_ASSERT_UINT32_WITHIN( ItGfxTim_Get_Tolerance( IT_GFXTIM_MEASURE_FRAMES ),
                               IT_GFXTIM_MEASURE_FRAMES,
                               itGfxTim_EventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_EVENT_LINE_COMPARE_1, itGfxTim_LastEvent );
    TEST_ASSERT_EQUAL_UINT32( IT_GFXTIM_COMPARE_LINE, itGfxTim_LastCounter );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The watchdog without refresh calls the alarm callback.
 *
 * \details Configures the watchdog with 5 frames (50 ms), arms the alarm, starts the watchdog and waits 200 ms
 *          without the refresh.
 *
 * \par Expected results
 * - One call of the watchdog callback between 30 ms and 120 ms after the start.
 */
void It_GfxTim_Set_WatchdogActive_NoRefresh_CallsAlarmCallback( void )
{
#if defined(GFXTIM)
    uint32_t startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( IT_GFXTIM_WDG_FRAMES ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_WATCHDOG ) );

    startTime = ItGfxTim_Get_Time_ms();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogActive() );
    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_MEASURE_MS );

    TEST_ASSERT_EQUAL_UINT32( IT_GFXTIM_CALLS_ONCE, itGfxTim_WatchdogCnt );
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32( ( startTime + IT_GFXTIM_WDG_ALARM_MIN_MS ), itGfxTim_WatchdogTime );
    TEST_ASSERT_LESS_OR_EQUAL_UINT32( ( startTime + IT_GFXTIM_WDG_ALARM_MAX_MS ), itGfxTim_WatchdogTime );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   The refreshed watchdog does not call the alarm callback.
 *
 * \details Configures the watchdog with 5 frames (50 ms), arms the alarm, starts the watchdog and refreshes it
 *          every 20 ms during 300 ms.
 *
 * \par Expected results
 * - GfxTim_Set_WatchdogRefresh() returns GFXTIM_REQUEST_OK every time, no call of the watchdog callback.
 */
void It_GfxTim_Set_WatchdogRefresh_Periodic_NoAlarm( void )
{
#if defined(GFXTIM)
    uint32_t startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogConfig( IT_GFXTIM_WDG_FRAMES ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_WATCHDOG ) );

    startTime = ItGfxTim_Get_Time_ms();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogActive() );

    for( uint32_t nextTime = ( startTime + IT_GFXTIM_WDG_REFRESH_PERIOD_MS );
         ( startTime + IT_GFXTIM_WDG_REFRESH_TEST_MS ) > nextTime;
         nextTime += IT_GFXTIM_WDG_REFRESH_PERIOD_MS )
    {
        ItGfxTim_Wait_Until_ms( nextTime );
        TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_WatchdogRefresh() );
    }

    TEST_ASSERT_EQUAL_UINT32( IT_GFXTIM_ZERO, itGfxTim_WatchdogCnt );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}


/**
 * \brief   GfxTim_Deinit() stops the module.
 *
 * \details Initializes, arms the relative counter event, deinitializes and waits 200 ms.
 *
 * \par Expected results
 * - GfxTim_Deinit() returns GFXTIM_REQUEST_OK, the functions return GFXTIM_REQUEST_ERROR, no event callback
 *   is called after the deinitialization.
 */
void It_GfxTim_Deinit_Running_StopsEventsAndModule( void )
{
#if defined(GFXTIM)
    gfxTim_Frame_t frame     = IT_GFXTIM_ZERO;
    uint32_t       startTime = IT_GFXTIM_ZERO;

    ItGfxTim_Init_Running();
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Set_EventActive( GFXTIM_EVENT_RELATIVE_1_RELOAD ) );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK,
                       GfxTim_Set_RelativeTimer( GFXTIM_RELATIVE_1, IT_GFXTIM_REL_FRAMES, GFXTIM_MODE_CONTINUOUS ) );

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Deinit() );
    itGfxTim_EventCnt = IT_GFXTIM_ZERO;

    startTime = ItGfxTim_Get_Time_ms();
    ItGfxTim_Wait_Until_ms( startTime + IT_GFXTIM_MEASURE_MS );

    TEST_ASSERT_EQUAL_UINT32( IT_GFXTIM_ZERO, itGfxTim_EventCnt );
    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_ERROR, GfxTim_Get_AbsoluteFrame( &frame ) );
#else
    TEST_IGNORE_MESSAGE( "MCU without GFXTIM" );
#endif
}

#if defined(GFXTIM)

/* ========================== LOCAL FUNCTIONS =============================== */

/**
 * \brief Initializes and starts the reference time base (TIM2, 10 kHz, free running 32-bit).
 */
static void ItGfxTim_Init_RefTime( void )
{
    tim_PeriphConfig_t timConfig;

    TEST_ASSERT_EQUAL( TIM_REQUEST_OK, Tim_Get_DefaultConfig( &timConfig ) );
    timConfig.PeriphId         = IT_GFXTIM_REF_TIM;
    timConfig.TimerFrequency   = IT_GFXTIM_REF_FREQ_HZ;
    timConfig.RefreshFrequency = IT_GFXTIM_REF_REFRESH_HZ;

    TEST_ASSERT_EQUAL( TIM_REQUEST_OK, Tim_Init( &timConfig ) );
    TEST_ASSERT_EQUAL( TIM_REQUEST_OK, Tim_Set_Period( IT_GFXTIM_REF_TIM, IT_GFXTIM_REF_PERIOD ) );
    TEST_ASSERT_EQUAL( TIM_REQUEST_OK, Tim_Start( IT_GFXTIM_REF_TIM ) );
}


/**
 * \brief Returns the reference time since ItGfxTim_Init_RefTime.
 *
 * \return Reference time [ms]
 */
static uint32_t ItGfxTim_Get_Time_ms( void )
{
    tim_Counter_t counter = IT_GFXTIM_ZERO;

    TEST_ASSERT_EQUAL( TIM_REQUEST_OK, Tim_Get_Counter( IT_GFXTIM_REF_TIM, &counter ) );

    return ( counter / IT_GFXTIM_REF_COUNTS_PER_MS );
}


/**
 * \brief Waits until the reference time is reached.
 *
 * \param time_ms [in]: Reference time [ms]
 */
static void ItGfxTim_Wait_Until_ms( uint32_t time_ms )
{
    uint32_t actualTime = ItGfxTim_Get_Time_ms();

    for( uint32_t loopCnt = 0u;
         ( IT_GFXTIM_LOOP_MAX > loopCnt   ) &&
         ( time_ms            > actualTime );
         loopCnt++ )
    {
        actualTime = ItGfxTim_Get_Time_ms();
    }
}


/**
 * \brief Initializes the free-running clock 100 Hz with 100 lines and the callbacks of the events and of the
 *        watchdog.
 */
static void ItGfxTim_Init_Running( void )
{
    gfxTim_Config_t config;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Get_DefaultConfig( &config ) );
    config.Clock.Source        = GFXTIM_CLK_FREE_RUNNING;
    config.Clock.FrameRate     = IT_GFXTIM_FRAME_RATE_HZ;
    config.Clock.LinesPerFrame = IT_GFXTIM_LINES;
    config.EventCallback       = ItGfxTim_EventCallback;
    config.WatchdogCallback    = ItGfxTim_WatchdogCallback;

    TEST_ASSERT_EQUAL( GFXTIM_REQUEST_OK, GfxTim_Init( &config ) );
}


/**
 * \brief Returns the tolerance of an expected count.
 *
 * \param expected [in]: Expected count
 *
 * \return Tolerance [count]
 */
static uint32_t ItGfxTim_Get_Tolerance( uint32_t expected )
{
    return ( ( expected * IT_GFXTIM_TOL_PCT ) / IT_GFXTIM_PCT_100 );
}


/**
 * \brief Event callback of the module: counts the calls and stores the last event.
 *
 * \param event        [in]: Event
 * \param counterValue [in]: Counter value of the event
 */
static void ItGfxTim_EventCallback( gfxTim_Event_t event, gfxTim_Frame_t counterValue )
{
    itGfxTim_LastEvent   = event;
    itGfxTim_LastCounter = counterValue;
    itGfxTim_EventCnt++;
}


/**
 * \brief Watchdog callback of the module: counts the calls and stores the reference time of the first call.
 */
static void ItGfxTim_WatchdogCallback( void )
{
    tim_Counter_t counter = IT_GFXTIM_ZERO;

    if( IT_GFXTIM_ZERO == itGfxTim_WatchdogCnt )
    {
        /* No Unity assertion in the interrupt context, an unread counter gives the time zero */
        (void)Tim_Get_Counter( IT_GFXTIM_REF_TIM, &counter );
        itGfxTim_WatchdogTime = ( counter / IT_GFXTIM_REF_COUNTS_PER_MS );
    }
    else
    {
        /* Only the first alarm is timed */
    }

    itGfxTim_WatchdogCnt++;
}

#endif /* GFXTIM */
