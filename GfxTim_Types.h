/**
 * \author Mr.Nobody
 * \file GfxTim_Types.h
 * \ingroup GfxTim
 * \brief GfxTim module global types definition
 *
 * This file contains the types definitions used across the module and are
 * available for other modules through Port file.
 *
 */

/**
 * \defgroup GfxTim GfxTim
 * \brief Graphic timer (GFXTIM) module
 */

#ifndef GFXTIM_GFXTIM_TYPES_H
#define GFXTIM_GFXTIM_TYPES_H
/* ============================== INCLUDES ================================== */
#include "stdint.h"                         /* Standard integer types         */
/* ========================== SYMBOLIC CONSTANTS ============================ */

/** Null pointer definition */
#define GFXTIM_NULL_PTR                      ( ( void* ) 0u )

/** Port identification bit offset in an encoded pin value */
#define GFXTIM_BIT_MASK_PORT_BIT_OFFSET      ( 10u )

/** Pin identification bit offset in an encoded pin value */
#define GFXTIM_BIT_MASK_PIN_BIT_OFFSET       ( 5u )

/** Alternate function identification bit offset in an encoded pin value */
#define GFXTIM_BIT_MASK_AF_BIT_OFFSET        ( 0u )

/** Mask of the port identification in an encoded pin value (after the shift) */
#define GFXTIM_BIT_MASK_PORT_MASK            ( 0x1Fu )

/** Mask of the pin identification in an encoded pin value (after the shift) */
#define GFXTIM_BIT_MASK_PIN_MASK             ( 0x1Fu )

/** Mask of the alternate function identification in an encoded pin value */
#define GFXTIM_BIT_MASK_AF_MASK              ( 0x1Fu )

/* ========================== EXPORTED MACROS =============================== */

/** Encodes a pin configuration (port, pin, alternate function) into a single bit-mask */
#define GFXTIM_PIN_BIT_MASK_ENCODE( PORT_ID, PIN_ID, AF_ID ) \
            ( ( (uint32_t)(PORT_ID) << GFXTIM_BIT_MASK_PORT_BIT_OFFSET ) | \
              ( (uint32_t)(PIN_ID)  << GFXTIM_BIT_MASK_PIN_BIT_OFFSET  ) | \
              ( (uint32_t)(AF_ID)   << GFXTIM_BIT_MASK_AF_BIT_OFFSET   )   )

/** Extracts the port identification from an encoded pin value */
#define GFXTIM_BIT_MASK_DECODE_PORT( CODED_VAL ) \
            ( ( (uint32_t)(CODED_VAL) >> GFXTIM_BIT_MASK_PORT_BIT_OFFSET ) & GFXTIM_BIT_MASK_PORT_MASK )

/** Extracts the pin identification from an encoded pin value */
#define GFXTIM_BIT_MASK_DECODE_PIN( CODED_VAL ) \
            ( ( (uint32_t)(CODED_VAL) >> GFXTIM_BIT_MASK_PIN_BIT_OFFSET ) & GFXTIM_BIT_MASK_PIN_MASK )

/** Extracts the alternate function identification from an encoded pin value */
#define GFXTIM_BIT_MASK_DECODE_AF( CODED_VAL ) \
            ( ( (uint32_t)(CODED_VAL) >> GFXTIM_BIT_MASK_AF_BIT_OFFSET ) & GFXTIM_BIT_MASK_AF_MASK )

/* ============================== TYPEDEFS ================================== */

/** \brief Type signaling major version of SW module */
typedef uint8_t gfxTim_MajorVersion_t;


/** \brief Type signaling minor version of SW module */
typedef uint8_t gfxTim_MinorVersion_t;


/** \brief Type signaling patch version of SW module */
typedef uint8_t gfxTim_PatchVersion_t;


/** \brief Type signaling actual version of SW module */
typedef struct
{
    gfxTim_MajorVersion_t Major; /**< Major version */
    gfxTim_MinorVersion_t Minor; /**< Minor version */
    gfxTim_PatchVersion_t Patch; /**< Patch version */
}   gfxTim_ModuleVersion_t;


/** Function status enumeration */
typedef enum
{
    GFXTIM_FUNCTION_INACTIVE = 0u, /**< Function status is inactive */
    GFXTIM_FUNCTION_ACTIVE         /**< Function status is active   */
}   gfxTim_FunctionState_t;


/** Enumeration used to signal request processing state */
typedef enum
{
    GFXTIM_REQUEST_ERROR = 0u, /**< Processing request failed  */
    GFXTIM_REQUEST_OK          /**< Processing request succeed */
}   gfxTim_RequestState_t;


/** Flag states enumeration */
typedef enum
{
    GFXTIM_FLAG_INACTIVE = 0u, /**< Inactive flag state */
    GFXTIM_FLAG_ACTIVE         /**< Active flag state   */
}   gfxTim_FlagState_t;


/** \brief Type used to store a number of frames (absolute frame counter 20 bit, relative counters 12 bit,
 *         watchdog 16 bit) */
typedef uint32_t gfxTim_Frame_t;


/** \brief Type used to store a number of lines (line counter and the compare channels 12 bit, line period
 *         of the clock generator 22 bit) */
typedef uint32_t gfxTim_Line_t;


/** \brief Type used to store a frequency in Hz */
typedef uint32_t gfxTim_FreqHz_t;


/** \brief Interrupt priority type definition */
typedef uint32_t gfxTim_IrqPrio_t;


/** \brief Source of the frame clock and the line clock */
typedef enum
{
    GFXTIM_CLK_LTDC = 0u,    /**< LTDC: the line clock is HSYNC, the frame clock is VSYNC (real display frame) */
    GFXTIM_CLK_DCMI,         /**< DCMI: the line clock is HSYNC, the frame clock is VSYNC                     */
    GFXTIM_CLK_FREE_RUNNING, /**< Free-running clock of the peripheral (virtual frame rate and line period)   */
    GFXTIM_CLK_CNT           /**< Number of the clock sources                                                 */
}   gfxTim_ClockSource_t;


/** \brief Relative frame counter identification */
typedef enum
{
    GFXTIM_RELATIVE_1 = 0u, /**< Relative frame counter 1 */
    GFXTIM_RELATIVE_2,      /**< Relative frame counter 2 */
    GFXTIM_RELATIVE_CNT     /**< Number of the relative frame counters */
}   gfxTim_RelativeId_t;


/** \brief Line compare channel identification */
typedef enum
{
    GFXTIM_COMPARE_1 = 0u, /**< Line compare channel 1 */
    GFXTIM_COMPARE_2,      /**< Line compare channel 2 */
    GFXTIM_COMPARE_CNT     /**< Number of the line compare channels */
}   gfxTim_CompareId_t;


/** \brief Mode of a relative frame counter */
typedef enum
{
    GFXTIM_MODE_CONTINUOUS = 0u, /**< The counter reloads itself and keeps counting (periodic events) */
    GFXTIM_MODE_ONE_SHOT,        /**< The counter stops after the first reload event                  */
    GFXTIM_MODE_CNT              /**< Number of the modes                                             */
}   gfxTim_Mode_t;


/** \brief Events of the module */
typedef enum
{
    GFXTIM_EVENT_ABSOLUTE_COMPARE = 0u, /**< The absolute frame counter equals the compare value        */
    GFXTIM_EVENT_RELATIVE_1_RELOAD,     /**< The relative frame counter 1 reloaded                      */
    GFXTIM_EVENT_RELATIVE_2_RELOAD,     /**< The relative frame counter 2 reloaded                      */
    GFXTIM_EVENT_LINE_COMPARE_1,        /**< The absolute line counter equals the line compare 1 value  */
    GFXTIM_EVENT_LINE_COMPARE_2,        /**< The absolute line counter equals the line compare 2 value  */
    GFXTIM_EVENT_TEARING_EFFECT,        /**< The tearing-effect edge was detected                       */
    GFXTIM_EVENT_WATCHDOG,              /**< The watchdog expired (alarm)                               */
    GFXTIM_EVENT_CNT                    /**< Number of the events                                       */
}   gfxTim_Event_t;


/** \brief Trigger outputs of the event generators (the events are routed to the trigger inputs of the GPDMA1 and
 *         the GPDMA2, the same trigger number on both controllers) */
typedef enum
{
    GFXTIM_TRIGGER_GPDMA_59 = 0u, /**< Event generator 1 (gfxtim_ev1) to GPDMA1 / GPDMA2 TRIGSEL 59 */
    GFXTIM_TRIGGER_GPDMA_60,      /**< Event generator 2 (gfxtim_ev2) to GPDMA1 / GPDMA2 TRIGSEL 60 */
    GFXTIM_TRIGGER_GPDMA_61,      /**< Event generator 3 (gfxtim_ev3) to GPDMA1 / GPDMA2 TRIGSEL 61 */
    GFXTIM_TRIGGER_GPDMA_62,      /**< Event generator 4 (gfxtim_ev4) to GPDMA1 / GPDMA2 TRIGSEL 62 */
    GFXTIM_TRIGGER_UNUSED,        /**< No trigger output assigned                                    */
    GFXTIM_TRIGGER_CNT            /**< Number of the trigger items                                   */
}   gfxTim_Trigger_t;


/** \brief Source of the tearing-effect signal */
typedef enum
{
    GFXTIM_TE_SOURCE_PIN = 0u, /**< The tearing-effect input pad (GFXTIM_TE)                                  */
    GFXTIM_TE_SOURCE_HSYNC,    /**< HSYNC of the synchronization source (not with the free-running clock)     */
    GFXTIM_TE_SOURCE_VSYNC,    /**< VSYNC of the synchronization source (not with the free-running clock)     */
    GFXTIM_TE_SOURCE_CNT       /**< Number of the tearing-effect sources                                      */
}   gfxTim_TearingSource_t;


/** \brief Active edge of the tearing-effect signal */
typedef enum
{
    GFXTIM_EDGE_RISING = 0u, /**< The tearing effect is active on the rising edge  */
    GFXTIM_EDGE_FALLING,     /**< The tearing effect is active on the falling edge */
    GFXTIM_EDGE_CNT          /**< Number of the edges                              */
}   gfxTim_Edge_t;

/* ========================= PIN ENUMERATIONS, EARLY ========================= */
/* GfxTim_Pins.h uses the bit-mask encode macros defined above and its item list gfxTim_TePin_t is
 * used by the interface below. */
#include "GfxTim_Pins.h"                    /* Generated pin enumeration      */


/** \brief Configuration of the clock generator */
typedef struct
{
    /** Source of the frame clock and the line clock */
    gfxTim_ClockSource_t Source;

    /** Required frame rate in Hz of the free-running clock (the achieved rate is read by
     *  \ref GfxTim_Get_FrameRate), ignored for the other sources */
    gfxTim_FreqHz_t      FrameRate;

    /** Number of the lines of a frame (1 ... 4096) of the free-running clock, ignored for the other sources */
    gfxTim_Line_t        LinesPerFrame;
}   gfxTim_ClockConfig_t;


/** \brief Configuration of the tearing-effect detection */
typedef struct
{
    gfxTim_TearingSource_t Source; /**< Source of the tearing-effect signal                    */
    gfxTim_Edge_t          Edge;   /**< Active edge of the tearing-effect signal               */
}   gfxTim_TearingConfig_t;


/** \brief Position of the last tearing-effect event measured by the absolute counters */
typedef struct
{
    gfxTim_Frame_t Frames; /**< Number of the frames between the last two tearing-effect events (0 at the first) */
    gfxTim_Line_t  Line;   /**< Line of the frame, at which the last tearing-effect event occurred             */
}   gfxTim_TearingPeriod_t;


/** \brief Callback of a timer event (called from interrupt context).
 *
 * \param event        [in]: The event (not the tearing effect and not the watchdog)
 * \param counterValue [in]: Absolute frame counter value of the compare value (absolute compare) or of the
 *                           reload (relative counter reload), line compare value of a line compare event
 */
typedef void ( gfxTim_EventIsr_t )( gfxTim_Event_t event, gfxTim_Frame_t counterValue );


/** \brief Callback of the tearing-effect event (called from interrupt context).
 *
 * \param period [in]: Position of the tearing-effect event, valid during the call only
 */
typedef void ( gfxTim_TearingEffectIsr_t )( const gfxTim_TearingPeriod_t * const period );


/** \brief Callback of the watchdog alarm (called from interrupt context) */
typedef void ( gfxTim_WatchdogIsr_t )( void );


/** \brief Type used to store the GFXTIM configuration */
typedef struct
{
    /** Clock generator */
    gfxTim_ClockConfig_t       Clock;

    /** Tearing-effect detection */
    gfxTim_TearingConfig_t     TearingEffect;

    /** Callback of the timer events, \ref GFXTIM_NULL_PTR - no interrupt of these events */
    gfxTim_EventIsr_t         *EventCallback;

    /** Callback of the tearing effect, \ref GFXTIM_NULL_PTR - no interrupt of the tearing effect */
    gfxTim_TearingEffectIsr_t *TearingEffectCallback;

    /** Callback of the watchdog alarm, \ref GFXTIM_NULL_PTR - no interrupt of the alarm */
    gfxTim_WatchdogIsr_t      *WatchdogCallback;

    /** Interrupt priority (0 - highest priority) */
    gfxTim_IrqPrio_t           IrqPriority;
}   gfxTim_Config_t;

/* ========================== EXPORTED VARIABLES ============================ */

/* ========================= EXPORTED FUNCTIONS ============================= */


#endif /* GFXTIM_GFXTIM_TYPES_H */
