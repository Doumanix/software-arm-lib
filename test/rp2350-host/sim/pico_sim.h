/*
 *  pico_sim.h - Simulation of the Pico SDK functions used by the RP2350 sources of the sblib
 *               (timer emulation with PIO and DMA, digital pins), for host unit tests.
 *
 *  Simulated: 64 bit microsecond time (TIMER0, timerawl = low 32 bits), the alarm registers of
 *  TIMER0 (ALARMx, ARMED, INTR, INTE, INTF), exclusive interrupt handlers in the vector table,
 *  GPIO output levels, the GPIO interrupt of the application pins (digital_pin.cpp, raw IRQ
 *  handlers), the global interrupt enable (save_and_disable_interrupts...).
 *
 *  PIO0, PIO1 and PIO2 with behaviour models of the state machines of the
 *  timer emulation (recognised by their program), and the DMA channels as far as the emulation uses
 *  them (32 bit single transfers, DREQ of a PIO RX FIFO or unpaced, chaining, IRQ 0 and IRQ 1). The RX state
 *  machine pushes one word per falling edge of its input pin. The TX state machine counts X down once per
 *  microsecond while enabled. Its TX FIFO takes pairs of edge times (ISR, OSR); a pair written in the
 *  microsecond w is compared from w + 2 on (worst case of the real program), at most one pair per microsecond.
 *  When X reaches ISR, the pin toggles, X is pushed as confirmation and OSR becomes the next edge time. An edge
 *  time that X already passed would wait for the 32 bit wrap of X (71 minutes): the simulation throws. A PIO block
 *  drives a GPIO only with its function (PIO0, PIO1, PIO2: pio_gpio_init, gpio_set_function) and its output direction
 *  (pio_sm_set_consecutive_pindirs); with a PIO function gpio_put() changes just the SIO output latch.
 *  Several bus lines (sim::connectLine()) each have their own pins and do not influence each other.
 *  The input of a GPIO to SIO and PIO (gpio_get(), the RX state machine) is the pad level after the input override
 *  INOVER of GPIOx_CTRL (gpio_set_inover(): NORMAL or INVERT); gpio_set_function() ends it, as the SDK writes the
 *  whole register. The GPIO interrupt takes the pad level (RP2350 datasheet, Figure 44: its own override IRQOVER,
 *  not simulated). The bus coupler of a line may give its RX pin inverted (sim::invertLineRx()). A write of
 *  io_bank0_hw->io[n].ctrl sets FUNCSEL and INOVER at once; the pad registers (pads_bank0_hw) are plain bits.
 *  sim::PinConfig::inversionEnds counts each end of an inversion, also one for a moment.
 *
 *  Interrupt model as the NVIC of the Cortex-M33: an interrupt runs if interrupts are enabled
 *  and its priority is higher (lower value) than the one of the running handler, so a higher
 *  priority interrupt interrupts a running handler, equal priorities never nest. Pending
 *  interrupts run as soon as possible, the highest priority first, at equal priority the lower
 *  IRQ number. Interrupt sources are level sensitive (an alarm with INTR and INTE or INTF, a
 *  latched GPIO edge): a handler must clear its source. The NVIC keeps an interrupt pending once
 *  its source was active, also if the source is cleared before the handler runs (irq_clear()
 *  drops it), so a handler can run for an old event. Time only advances in
 *  sim::advance()/runUntil() and in busy waits (handlers take no time otherwise). An optional
 *  interrupt latency delays alarm interrupts; hardware events go on meanwhile.
 *
 *  Limits of the model, so the tests show the behaviour against the model, not against the chip:
 *  - The PIO programs are not executed: the simulation recognises them by their words and reproduces their
 *    behaviour (the program words are checked cycle by cycle in test_timer_pio.cpp on pio_cycle_model.h).
 *  - The TX model takes a pair of edge times always in the next microsecond. The program on the chip does not
 *    check its TX FIFO in a microsecond with an edge, so an edge with the minimum lead has more reserve here.
 *  - A lost synchronisation and a full TX FIFO only come from the fault injection (sim::pioSmHalt(),
 *    sim::pioSmWrongConfirmation()); pio_sm_restart() only ends the halt.
 *  - mov pins, ~pins of the TX program inverts the output value of PIO0 here; on the chip it inverts the level read
 *    at the pad, which differs if the pad does not follow PIO0 (other function, input direction, a driven line).
 *  - Interrupt latency only for the alarm interrupts, not for the DMA interrupt of the capture.
 *  - Code takes no time; the phase between the code and the microsecond ticks is fixed.
 *  - The time has whole microseconds: a reserve for a phase or delay within a microsecond, such as the last
 *    microsecond of PioSyncLeadUs (timer_pio_tx.cpp), shows only on the chip.
 *  - __wfi() without a wake interrupt throws after 10 ms.
 *  - A polling loop without a time read and without WFI does not advance the time: after 100000 calls of gpio_get()
 *    or interrupts() at the same time without an interrupt the simulation throws.
 *  The timing on the chip is shown by logic analyser measurements on the test board.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_PICO_SIM_H_
#define SBLIB_TEST_RP2350_PICO_SIM_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

// ---- pico/types.h, pico/platform.h ----
typedef unsigned int uint;
typedef uint64_t absolute_time_t;

inline absolute_time_t from_us_since_boot(const uint64_t us)
{
    return us;
}

#define SYS_CLK_HZ 150000000u
#define XIP_BASE 0x10000000u
#define NUM_BANK0_GPIOS 48u

// pico/platform/compiler.h: the compiler keeps the order of the memory accesses before and after it
inline void __compiler_memory_barrier()
{
    std::atomic_signal_fence(std::memory_order_seq_cst);
}

// One iteration of a polling loop (waitForInterrupt() in Bus::pause()): counts like a time read
// for the busy wait model (sim::setBusyWaitAdvance), so the loop terminates
void __nop();
void __wfi();
inline void __dsb()
{}
inline void __isb()
{}
uint __get_current_exception();

#define VTABLE_FIRST_IRQ 16u

// ---- hardware/irq.h ----
typedef enum irq_num_rp2350
{
    TIMER0_IRQ_0 = 0,
    TIMER0_IRQ_1 = 1,
    TIMER0_IRQ_2 = 2,
    TIMER0_IRQ_3 = 3,
    TIMER1_IRQ_0 = 4,
    TIMER1_IRQ_1 = 5,
    TIMER1_IRQ_2 = 6,
    TIMER1_IRQ_3 = 7,
    DMA_IRQ_0 = 10,
    DMA_IRQ_1 = 11,
    IO_IRQ_BANK0 = 21,
    IRQ_COUNT = 52
} irq_num_t;

typedef void (*irq_handler_t)(void);

void irq_set_enabled(uint num, bool enabled);
bool irq_is_enabled(uint num);
void irq_set_priority(uint num, uint8_t hardware_priority);
void irq_clear(uint num);
void irq_set_pending(uint num);
void irq_set_exclusive_handler(uint num, irq_handler_t handler);
void irq_remove_handler(uint num, irq_handler_t handler);

// ---- hardware/sync.h ----
uint32_t save_and_disable_interrupts();
void restore_interrupts(uint32_t status);
void disable_interrupts();
void enable_interrupts();

// ---- hardware/gpio.h ----
enum gpio_irq_level
{
    GPIO_IRQ_LEVEL_LOW = 0x1u,
    GPIO_IRQ_LEVEL_HIGH = 0x2u,
    GPIO_IRQ_EDGE_FALL = 0x4u,
    GPIO_IRQ_EDGE_RISE = 0x8u,
};

enum gpio_function_rp2350
{
    GPIO_FUNC_SPI = 1,
    GPIO_FUNC_UART = 2,
    GPIO_FUNC_I2C = 3,
    GPIO_FUNC_SIO = 5,
    GPIO_FUNC_PIO0 = 6,
    GPIO_FUNC_PIO1 = 7,
    GPIO_FUNC_PIO2 = 8,
    GPIO_FUNC_NULL = 0x1f
};
typedef enum gpio_function_rp2350 gpio_function_t;

// Values of the overrides of GPIOx_CTRL (RP2350 datasheet, 9.11.1, GPIO0_CTRL)
enum gpio_override
{
    GPIO_OVERRIDE_NORMAL = 0,
    GPIO_OVERRIDE_INVERT = 1,
    GPIO_OVERRIDE_LOW = 2,
    GPIO_OVERRIDE_HIGH = 3,
};

void gpio_set_dir(uint gpio, bool output);
void gpio_set_pulls(uint gpio, bool up, bool down);
void gpio_disable_pulls(uint gpio);
void gpio_set_input_enabled(uint gpio, bool enabled);
uint32_t time_us_32();
void gpio_set_function(uint gpio, gpio_function_t fn);
// Input override INOVER of the GPIO, simulated: GPIO_OVERRIDE_NORMAL and GPIO_OVERRIDE_INVERT (others throw)
void gpio_set_inover(uint gpio, uint value);

// ---- hardware/structs/io_bank0.h, hardware/structs/pads_bank0.h (RP2350 datasheet 9.11.1, 9.11.3) ----
#define IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB 0u
#define IO_BANK0_GPIO0_CTRL_FUNCSEL_BITS 0x0000001fu
#define IO_BANK0_GPIO0_CTRL_INOVER_LSB 16u
#define IO_BANK0_GPIO0_CTRL_INOVER_BITS 0x00030000u
#define PADS_BANK0_GPIO0_IE_BITS 0x00000040u
#define PADS_BANK0_GPIO0_OD_BITS 0x00000080u
#define PADS_BANK0_GPIO0_ISO_BITS 0x00000100u

// GPIOx_CTRL: a write sets FUNCSEL and INOVER (NORMAL, INVERT) at once, as on the chip; other fields throw. Reading
// gives both back.
struct sim_gpio_ctrl_t
{
    uint gpio;
    sim_gpio_ctrl_t& operator=(uint32_t value);
    operator uint32_t() const;
};
struct sim_io_bank0_io_t
{
    sim_gpio_ctrl_t ctrl;
};
struct sim_io_bank0_hw_t
{
    sim_io_bank0_hw_t();
    sim_io_bank0_io_t io[NUM_BANK0_GPIOS];
};
extern sim_io_bank0_hw_t sim_io_bank0_hw;
#define io_bank0_hw (&sim_io_bank0_hw)

// The pad registers: plain bits, sim::reset() sets the reset state (ISO); gpio_set_function() and
// gpio_set_input_enabled() write them as the SDK does
struct sim_pads_bank0_hw_t
{
    volatile uint32_t io[NUM_BANK0_GPIOS];
};
extern sim_pads_bank0_hw_t sim_pads_bank0_hw;
#define pads_bank0_hw (&sim_pads_bank0_hw)
void hw_write_masked(volatile uint32_t* reg, uint32_t values, uint32_t mask);
void hw_clear_bits(volatile uint32_t* reg, uint32_t mask);
void gpio_put(uint gpio, bool value);
bool gpio_get(uint gpio);
// Output latch of the SIO (the value of gpio_put()), also while the pin is an input or driven by PIO0
bool gpio_get_out_level(uint gpio);
void gpio_set_mask64(uint64_t mask);
void gpio_clr_mask64(uint64_t mask);
uint32_t gpio_get_irq_event_mask(uint gpio);
void gpio_acknowledge_irq(uint gpio, uint32_t event_mask);
void gpio_set_irq_enabled(uint gpio, uint32_t event_mask, bool enabled);
void gpio_add_raw_irq_handler(uint gpio, irq_handler_t handler);
void gpio_remove_raw_irq_handler(uint gpio, irq_handler_t handler);

// ---- hardware/timer.h ----
#define NUM_GENERIC_TIMERS 2u
#define NUM_ALARMS 4u

// TIMERAWL: reads the simulated time (optionally advancing it in busy wait loops, see sim::setBusyWaitAdvance)
struct sim_timerawl_t
{
    operator uint32_t() const volatile;
};

/**
 * Alarm registers of TIMER0 (RP2350 datasheet, TIMER): writing ALARMx arms the alarm, it fires when
 * TIMERAWL reaches the value (a value already passed fires only after the 32 bit wrap), sets INTR and
 * disarms; ARMED reads the armed alarms, writing 1 disarms; INTR is cleared by writing 1; the alarm
 * interrupt is (INTR & INTE) | INTF. The simulation has the NUM_ALARMS alarms of TIMER0, the timer
 * hardware_alarm_claim_unused() takes them from (PICO_DEFAULT_TIMER 0). As on a build with pico_time, the
 * default alarm pool holds alarm 3 (PICO_TIME_DEFAULT_ALARM_POOL_HARDWARE_ALARM_NUM) from reset on, so three
 * alarms are free.
 */
struct sim_timer_reg_t
{
    enum Kind : uint8_t
    {
        Alarm,
        Armed,
        Intr,
        Inte,
        Intf,
        Ints
    };
    Kind kind;
    uint8_t index; // alarm number of ALARMx

    sim_timer_reg_t& operator=(uint32_t value);
    operator uint32_t() const;
};

struct sim_timer_hw_t
{
    sim_timerawl_t timerawl;
    sim_timer_reg_t alarm[NUM_ALARMS] = {{sim_timer_reg_t::Alarm, 0}, {sim_timer_reg_t::Alarm, 1},
                                         {sim_timer_reg_t::Alarm, 2}, {sim_timer_reg_t::Alarm, 3}};
    sim_timer_reg_t armed = {sim_timer_reg_t::Armed, 0};
    sim_timer_reg_t intr = {sim_timer_reg_t::Intr, 0};
    sim_timer_reg_t inte = {sim_timer_reg_t::Inte, 0};
    sim_timer_reg_t intf = {sim_timer_reg_t::Intf, 0};
    sim_timer_reg_t ints = {sim_timer_reg_t::Ints, 0};
};
extern sim_timer_hw_t sim_timer_hw;
#define timer_hw (&sim_timer_hw)

// hardware/address_mapped.h: atomic set/clear of register bits
void hw_set_bits(sim_timer_reg_t* reg, uint32_t mask);
void hw_clear_bits(sim_timer_reg_t* reg, uint32_t mask);

#define TIMER_ALARM_NUM_FROM_IRQ(irq_num) ((irq_num) - TIMER0_IRQ_0)

uint64_t time_us_64();
// Busy wait: the simulated time runs on by delay_us like sim::advance()
void busy_wait_us_32(uint32_t delay_us);
void busy_wait_us(uint64_t delay_us);
int hardware_alarm_claim_unused(bool required);
void hardware_alarm_unclaim(uint alarm_num);
uint hardware_alarm_get_irq_num(uint alarm_num);

// ---- hardware/clocks.h ----
enum clock_num_rp2350
{
    clk_sys = 5
};
typedef enum clock_num_rp2350 clock_handle_t;
uint32_t clock_get_hz(clock_handle_t clock);

// ---- hardware/pio.h ----
// Addresses of the FIFO registers (DMA source/destination); the contents are held by the simulation
struct sim_pio_hw_t
{
    uint32_t txf[4];
    uint32_t rxf[4];
};
extern sim_pio_hw_t sim_pio0_hw;
extern sim_pio_hw_t sim_pio1_hw;
extern sim_pio_hw_t sim_pio2_hw;
typedef sim_pio_hw_t* PIO;
#define pio0 (&sim_pio0_hw)
#define pio1 (&sim_pio1_hw)
#define pio2 (&sim_pio2_hw)
#define NUM_PIOS 3u
#define NUM_PIO_STATE_MACHINES 4u
#define PIO_INSTRUCTION_COUNT 32u

typedef struct pio_program
{
    const uint16_t* instructions;
    uint8_t length;
    int8_t origin;
    uint8_t pio_version;
} pio_program_t;

enum pio_mov_status_type
{
    STATUS_TX_LESSTHAN = 0,
    STATUS_RX_LESSTHAN = 1
};

// State machine configuration: the fields the simulation uses, not the register layout
typedef struct
{
    uint wrapTarget;
    uint wrap;
    uint inBase;
    uint outBase;
    uint outCount;
    uint setBase;
    uint setCount;
    uint16_t clkdivInt;
    uint8_t clkdivFrac;
    enum pio_mov_status_type statusSel;
    uint statusN;
} pio_sm_config;

uint pio_get_index(PIO pio);
uint pio_get_funcsel(PIO pio);
int pio_claim_unused_sm(PIO pio, bool required);
void pio_sm_unclaim(PIO pio, uint sm);
int pio_add_program(PIO pio, const pio_program_t* program);
void pio_remove_program(PIO pio, const pio_program_t* program, uint loaded_offset);
pio_sm_config pio_get_default_sm_config();
void sm_config_set_wrap(pio_sm_config* c, uint wrap_target, uint wrap);
void sm_config_set_in_pins(pio_sm_config* c, uint in_base);
void sm_config_set_out_pins(pio_sm_config* c, uint out_base, uint out_count);
void sm_config_set_set_pins(pio_sm_config* c, uint set_base, uint set_count);
void sm_config_set_clkdiv_int_frac(pio_sm_config* c, uint16_t div_int, uint8_t div_frac8);
void sm_config_set_mov_status(pio_sm_config* c, enum pio_mov_status_type status_sel, uint status_n);
int pio_sm_init(PIO pio, uint sm, uint initial_pc, const pio_sm_config* config);
void pio_sm_set_enabled(PIO pio, uint sm, bool enabled);
void pio_enable_sm_mask_in_sync(PIO pio, uint32_t mask);
int pio_sm_set_consecutive_pindirs(PIO pio, uint sm, uint pins_base, uint pin_count, bool is_out);
void pio_gpio_init(PIO pio, uint pin);
uint pio_get_dreq(PIO pio, uint sm, bool is_tx);
void pio_sm_exec(PIO pio, uint sm, uint instr);
void pio_sm_put(PIO pio, uint sm, uint32_t data);
uint32_t pio_sm_get(PIO pio, uint sm);
void pio_sm_restart(PIO pio, uint sm);
bool pio_sm_is_rx_fifo_empty(PIO pio, uint sm);
uint pio_sm_get_tx_fifo_level(PIO pio, uint sm);
void pio_sm_clear_fifos(PIO pio, uint sm);

// ---- hardware/dma.h ----
#define NUM_DMA_CHANNELS 16u
#define DREQ_PIO0_TX0 0u
#define DREQ_PIO0_RX0 4u
#define DREQ_PIO1_TX0 8u
#define DREQ_PIO1_RX0 12u
#define DREQ_PIO2_TX0 16u
#define DREQ_PIO2_RX0 20u
#define DREQ_FORCE 63u

typedef enum dma_channel_transfer_size
{
    DMA_SIZE_8 = 0,
    DMA_SIZE_16 = 1,
    DMA_SIZE_32 = 2
} dma_channel_transfer_size_t;

typedef struct
{
    dma_channel_transfer_size_t size;
    bool readIncrement;
    bool writeIncrement;
    uint dreq;
    uint chainTo;
    bool highPriority;
} dma_channel_config;

int dma_claim_unused_channel(bool required);
void dma_channel_unclaim(uint channel);
dma_channel_config dma_channel_get_default_config(uint channel);
dma_channel_config dma_get_channel_config(uint channel);
void channel_config_set_transfer_data_size(dma_channel_config* c, dma_channel_transfer_size_t size);
void channel_config_set_read_increment(dma_channel_config* c, bool incr);
void channel_config_set_write_increment(dma_channel_config* c, bool incr);
void channel_config_set_dreq(dma_channel_config* c, uint dreq);
void channel_config_set_chain_to(dma_channel_config* c, uint chain_to);
void channel_config_set_high_priority(dma_channel_config* c, bool high_priority);
void dma_channel_configure(uint channel, const dma_channel_config* config, volatile void* write_addr,
                           const volatile void* read_addr, uint transfer_count, bool trigger);
void dma_channel_set_config(uint channel, const dma_channel_config* config, bool trigger);
void dma_channel_start(uint channel);
void dma_channel_cleanup(uint channel);
void dma_channel_set_irq0_enabled(uint channel, bool enabled);
void dma_channel_acknowledge_irq0(uint channel);
// INTS0 bit of the channel: its transfer ended with the interrupt 0 enabled
bool dma_channel_get_irq0_status(uint channel);
void dma_channel_set_irq1_enabled(uint channel, bool enabled);
void dma_channel_acknowledge_irq1(uint channel);
// INTS1 bit of the channel: its transfer ended with the interrupt 1 enabled
bool dma_channel_get_irq1_status(uint channel);

// ---- simulation control for the tests ----
namespace sim
{

    struct PinConfig
    {
        gpio_function_t function = GPIO_FUNC_NULL;
        bool output = false;
        bool pullUp = false;
        bool pullDown = false;
        bool inputEnabled = false;
        bool inputInverted = false; // INOVER INVERT (gpio_set_inover(), GPIOx_CTRL), ended by gpio_set_function()
        uint32_t inversionEnds = 0; // times the inversion ended (INVERT -> NORMAL), e.g. for a moment in pinMode()
        uint32_t calls = 0;
    };
    const PinConfig& pinConfig(uint gpio);
    uint32_t pinIrqEvents(uint gpio);
    uint32_t gpioCalls();

    // Test boundaries in the real Bus::pause() calls, not a replacement pause loop, and in
    // save_and_disable_interrupts() while interrupts are enabled (an interrupt into a call of the code under test).
    enum class InterruptBoundary : uint8_t
    {
        BeforeDisable,
        Disabled,
        BeforeEnable,
        BeforeWait,
        BeforeSaveAndDisable
    };
    void setInterruptBoundaryHook(std::function<void(InterruptBoundary)> hook);
    // Call hook(gpio, enabled) in each gpio_set_irq_enabled() right after the register changed, like an interrupt
    // at that point; calls inside the hook do not call it again. reset() removes it.
    void setGpioIrqEnableHook(std::function<void(uint gpio, bool enabled)> hook);
    // WFI is a hint: exercise a finite number of returns without any pending interrupt.
    void setWfiSpuriousReturns(uint32_t count);

    struct PinEvent
    {
        uint64_t timeUs;
        bool level;
    };

    // Reset the simulation: time = startUs, only the alarm of the default alarm pool claimed, all GPIOs LOW, no
    // handlers.
    void reset(uint64_t startUs = 1000000);
    uint64_t now();
    // Run the simulated time forward by us microseconds, executing due interrupts.
    void advance(uint64_t us);
    // Run the simulated time forward to the absolute time endUs (>= now()).
    void runUntil(uint64_t endUs);
    // Delay of alarm interrupts after their alarm time (e.g. interrupt entry from flash, a blocked core).
    // Hardware events (bus, PIO) and other interrupts go on meanwhile.
    void setAlarmLatency(uint32_t us);
    // A falling edge on a GPIO now (latched, interrupt if enabled)
    void fallingEdge(uint gpio);
    // Output level changes of a GPIO written with gpio_put()
    const std::vector<PinEvent>& pinLog(uint gpio);
    bool pinLevel(uint gpio);
    // Number of alarm interrupt handler calls (TIMER0_IRQ_x) since reset(), without the DMA and GPIO interrupts
    uint32_t alarmIrqCount();
    // Alarm armed (ARMED)
    bool alarmArmed(uint alarm_num);
    // Interrupts globally enabled (not inside save_and_disable_interrupts...)
    bool interruptsEnabled();
    bool insideInterrupt();
    // Hardware priority last set with irq_set_priority()
    uint8_t irqPriority(uint num);

    /**
     * Busy wait model: if enabled, every 16th read of the time (TIMERAWL, time_us_64) without the
     * time having advanced moves the time on by 1 us, so polling loops in the code under test
     * terminate. Interrupts that become due meanwhile run (or are pending inside a handler).
     */
    void setBusyWaitAdvance(bool enabled);

    // Run fn at the simulated time atUs (>= now), in main context between interrupts.
    void at(uint64_t atUs, std::function<void()> fn);

    /**
     * Run fn at the simulated time atUs (>= now) like a hardware event: in time order with the
     * alarms, also while the code under test busy waits. For models of other bus devices.
     */
    void atHardware(uint64_t atUs, std::function<void()> fn);

    // Call fn(level) whenever gpio_put() changes the level of gpio (e.g. a model of another bus device)
    void onPinChange(uint gpio, std::function<void(bool level)> fn);

    // Call fn(output) whenever gpio_set_dir() changes the direction of gpio (e.g. an open-drain line)
    void onPinDirection(uint gpio, std::function<void(bool output)> fn);

    // gpio_get(gpio) returns fn() instead of the output level (e.g. a line with a pull-up and other devices)
    void setInputModel(uint gpio, std::function<bool()> fn);

    /**
     * KNX TP1 bus model. txPin HIGH pulls the bus low (0 bit) after echoDelayUs; rxPin reads
     * the bus (HIGH = idle / 1, LOW = 0 bit) and latches a falling edge. Other senders pull the
     * bus low with remoteLow().
     */
    void connectBus(uint txPin, uint rxPin, uint32_t echoDelayUs);
    // Another device pulls the bus low from startUs for durationUs
    void remoteLow(uint64_t startUs, uint32_t durationUs);
    // Times when the bus went low / high (all senders)
    const std::vector<PinEvent>& busLog();
    /**
     * Several lines, each a bus model as connectBus() above with its own pins (a device with several buses). The line
     * of connectBus() is line 0; connectLine() adds the next one and returns its number. The lines do not influence
     * each other.
     */
    uint connectLine(uint txPin, uint rxPin, uint32_t echoDelayUs);
    void remoteLow(uint line, uint64_t startUs, uint32_t durationUs);
    const std::vector<PinEvent>& busLog(uint line);
    /**
     * The bus coupler of the line gives its RX pin inverted: the pad is HIGH while the bus is low (0 bit) and LOW when
     * idle. Call it after connectBus() or connectLine() of the line, before the bus begins.
     */
    void invertLineRx(uint line);

    // PIO blocks and DMA (the functions without a PIO block: PIO0)
    bool pioSmClaimed(uint sm);
    bool pioSmClaimed(PIO pio, uint sm);
    bool pioSmEnabled(PIO pio, uint sm);
    // Pins of the configuration of a state machine (pio_sm_init): input pin and output pin
    uint pioSmInPin(PIO pio, uint sm);
    uint pioSmOutPin(PIO pio, uint sm);
    // Words of the instruction memory of a PIO block in use
    uint32_t pioProgramWordsUsed(PIO pio);
    // DREQ of a DMA channel and whether its interrupt 0 or 1 is enabled
    uint dmaChannelDreq(uint channel);
    bool dmaChannelIrq0Enabled(uint channel);
    bool dmaChannelIrq1Enabled(uint channel);
    // Handler of an interrupt in the vector table (irq_set_exclusive_handler), nullptr if none
    irq_handler_t irqHandler(uint num);
    bool pioSmEnabled(uint sm);
    // Times the TX state machine was started (pio_sm_set_enabled), e.g. 1 after begin() without a resynchronisation
    uint32_t pioSmStarts(uint sm);
    // Fault injection (not expected on the chip): the TX state machine stops executing, it takes no pair from its
    // TX FIFO and switches no edge, until pio_sm_restart()
    void pioSmHalt(uint sm);
    // Fault injection (not expected on the chip): the TX state machine confirms its next edge with a wrong time
    void pioSmWrongConfirmation(uint sm);
    // Delay of the code: the next pio_sm_put() returns us microseconds later (e.g. a slow memory access after it)
    void stallNextPioPut(uint32_t us);

    // A word written to the TX FIFO of a state machine (pio_sm_put) and the time of the write
    struct PioPut
    {
        uint64_t timeUs;
        uint32_t word;
    };
    // The words written to the TX FIFO of a state machine since reset()
    const std::vector<PioPut>& pioPutLog(uint sm);
    uint32_t pioProgramWordsUsed();
    bool dmaChannelClaimed(uint channel);
    // System clock returned by clock_get_hz(clk_sys)
    void setSysClockHz(uint32_t hz);

} // namespace sim

#endif /* SBLIB_TEST_RP2350_PICO_SIM_H_ */
