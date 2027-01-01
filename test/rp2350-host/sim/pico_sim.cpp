/*
 *  pico_sim.cpp - Simulation of the Pico SDK functions for host unit tests, see pico_sim.h.
 *
 *  Alarms by register as on the RP2350 (TIMER: ALARMx, ARMED, INTR, INTE, INTF), interrupt
 *  handlers from the vector table (irq_set_exclusive_handler), NVIC priorities with preemption.
 *
 *  Time advances in sim::runUntil()/advance() and, with the busy wait model, while the code
 *  under test polls the time. Hardware events (bus level changes, sim::atHardware) happen in time
 *  order with the alarms, also during busy waiting; test callbacks (sim::at) only in runUntil().
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "pico_sim.h"

#include <algorithm>
#include <deque>
#include <stdexcept>
#include <string>

sim_timer_hw_t sim_timer_hw = {};
sim_pio_hw_t sim_pio0_hw = {};
sim_pio_hw_t sim_pio1_hw = {};
sim_pio_hw_t sim_pio2_hw = {};

namespace
{

    constexpr uint32_t AlarmCount = NUM_ALARMS; // the alarms of TIMER0
    constexpr uint32_t DefaultPoolAlarm = 3;    // PICO_TIME_DEFAULT_ALARM_POOL_HARDWARE_ALARM_NUM (pico/time.h)
    constexpr uint32_t GpioCount = NUM_BANK0_GPIOS;
    constexpr uint32_t MaxStepsWithoutTime = 100000; // more = interrupt storm
    constexpr uint32_t BusyWaitReads = 16;           // time reads without progress until +1 us
    constexpr uint32_t PollsWithoutTime = 100000;    // gpio_get() or interrupts() without progress: endless loop

    struct Alarm
    {
        bool claimed = false;
        bool armed = false;
        bool irqRaw = false;  // alarm fired (INTR)
        bool enabled = false; // INTE
        bool forced = false;  // forced IRQ (INTF)
        uint64_t target = 0;
        uint64_t releaseUs = 0; // interrupt latency: the interrupt runs from this time on
    };

    // Behaviour model of a state machine, chosen by its program (pio_sm_init)
    enum class SmModel : uint8_t
    {
        None,
        RxEdge, // timer.cpp RX program: one word into the RX FIFO per falling edge of the input pin
        TxEdge  // timer.cpp TX program: X counts microseconds, the pin toggles when X reaches ISR
    };

    constexpr uint32_t FifoDepth = 4;

    struct PioSm
    {
        bool claimed = false;
        bool enabled = false;
        uint pc = 0;
        pio_sm_config config = {};
        SmModel model = SmModel::None;
        std::deque<uint32_t> rxFifo;
        std::deque<uint32_t> txFifo;

        // TxEdge model
        uint32_t x = 0;   // X when enabled (counts down from enabledAtUs on)
        uint32_t isr = 0; // edge time, 0 = none
        uint32_t osr = 0;
        uint64_t enabledAtUs = 0;
        uint32_t starts = 0;        // times the state machine was enabled
        uint64_t lastCommandUs = 0; // time the last pair of the TX FIFO became the edge times
        uint32_t pendingPairs = 0;  // pairs in the TX FIFO with a scheduled take over
        bool halted = false;        // fault injection: executes nothing until pio_sm_restart()
        bool wrongConfirm = false;  // fault injection: the next confirmation is X + 1 instead of X
        uint64_t edgeToken = 0;     // changes with the edge time (a scheduled edge of an old one is void)
        uint64_t commandToken = 0;  // changes when the FIFO is cleared or the state machine stops
    };

    struct DmaChannel
    {
        bool claimed = false;
        dma_channel_config config = {};
        volatile void* writeAddr = nullptr;
        const volatile void* readAddr = nullptr;
        uint32_t reload = 0;    // transfer count copied on every trigger
        uint32_t remaining = 0; // transfers left in the running sequence
        bool busy = false;
        bool irq0Enabled = false;
        bool irq1Enabled = false;
    };

    // A PIO block: instruction memory, state machines, its outputs to the GPIOs
    struct PioBlock
    {
        uint16_t memory[PIO_INSTRUCTION_COUNT] = {};
        uint32_t memoryUsed = 0;                           // bit per instruction word
        uint8_t programLength[PIO_INSTRUCTION_COUNT] = {}; // length of the program loaded at an offset
        bool dir[NUM_BANK0_GPIOS] = {};                    // output direction (pindirs)
        bool out[NUM_BANK0_GPIOS] = {};                    // output value
        PioSm sms[NUM_PIO_STATE_MACHINES];
        std::vector<sim::PioPut> puts[NUM_PIO_STATE_MACHINES]; // sim::pioPutLog()
    };

    // A bus line (sim::connectBus(), sim::connectLine())
    struct Line
    {
        uint tx = 0;
        uint rx = 0;
        uint32_t echoDelayUs = 0;
        bool ownLow = false; // our transmitter pulls the bus low (after the echo delay)
        int remoteLows = 0;  // number of other senders pulling the bus low
        bool busLow = false;
        bool rxInverted = false; // the bus coupler gives the RX pin inverted (sim::invertLineRx())
        std::vector<sim::PinEvent> log;
    };

    struct Event
    {
        uint64_t timeUs;
        uint64_t seq;
        bool hardware; // hardware events also run during busy waiting
        std::function<void()> fn;
    };

    struct State
    {
        uint64_t nowUs = 0;
        uint32_t alarmLatencyUs = 0;
        bool globalEnabled = true;
        uint32_t wfiSpuriousReturns = 0;
        std::function<void(sim::InterruptBoundary)> interruptBoundaryHook;
        std::function<void(uint gpio, bool enabled)> gpioIrqEnableHook;
        bool gpioIrqEnableHookRunning = false;
        std::vector<uint> running; // IRQ numbers of the running handlers, innermost last
        uint32_t alarmIrqs = 0;    // alarm interrupts run (TIMER0_IRQ_x)
        Alarm alarms[AlarmCount];
        bool irqEnabled[IRQ_COUNT] = {};
        bool nvicPending[IRQ_COUNT] = {}; // stays set when the source is cleared before the handler runs
        uint8_t irqPrio[IRQ_COUNT] = {};
        irq_handler_t vector[IRQ_COUNT] = {};
        sim::PinConfig config[GpioCount];
        uint32_t gpioCalls = 0;
        bool level[GpioCount] = {};
        std::vector<sim::PinEvent> log[GpioCount];
        uint32_t latched[GpioCount] = {};
        uint32_t enabledEvents[GpioCount] = {};
        std::vector<std::pair<uint, irq_handler_t>> rawHandlers;
        std::vector<std::pair<uint, std::function<void(bool)>>> pinObservers;
        std::vector<std::pair<uint, std::function<void(bool)>>> directionObservers;
        std::function<bool()> inputModel[GpioCount];

        bool busyWaitAdvance = false;
        uint32_t pioPutStallUs = 0; // the next pio_sm_put() takes this long (sim::stallNextPioPut())
        uint32_t readsWithoutProgress = 0;
        uint32_t pollsWithoutProgress = 0; // gpio_get(), enable_interrupts() at one time without an interrupt
        bool processingEvents = false;
        uint32_t processingIsrLevel = 0; // insideIsr when the busy wait processing started

        std::vector<Event> events;
        uint64_t eventSeq = 0;

        std::vector<Line> lines; // line 0: sim::connectBus()

        uint32_t sysClockHz = SYS_CLK_HZ;
        PioBlock pios[NUM_PIOS];
        bool pioOwned[GpioCount] = {}; // GPIO with a PIO function
        uint pioOwner[GpioCount] = {}; // the PIO block of that function
        bool sioLatch[GpioCount] = {}; // SIO output of such a GPIO
        DmaChannel dma[NUM_DMA_CHANNELS];
        uint32_t dmaInts0 = 0;
        uint32_t dmaInts1 = 0;
    };

    State s;

    void interruptBoundary(const sim::InterruptBoundary boundary)
    {
        if (s.interruptBoundaryHook)
        {
            s.interruptBoundaryHook(boundary);
        }
    }

    void setNow(const uint64_t t)
    {
        if (t > s.nowUs)
        {
            s.nowUs = t;
            s.readsWithoutProgress = 0;
            s.pollsWithoutProgress = 0;
        }
    }

    // A polling loop that neither reads the time nor waits for an interrupt (WFI) would not end in the simulation,
    // where time only advances on such calls: end it with an exception instead of hanging
    void countPoll(const char* call)
    {
        if (++s.pollsWithoutProgress >= PollsWithoutTime)
        {
            throw std::runtime_error(std::string("pico_sim: ") + call + " 100000 times without the time advancing");
        }
    }

    bool gpioIrqAsserted()
    {
        for (uint32_t g = 0; g < GpioCount; ++g)
        {
            if (s.latched[g] & s.enabledEvents[g])
            {
                return true;
            }
        }
        return false;
    }

    uint32_t insideIsr()
    {
        return static_cast<uint32_t>(s.running.size());
    }

    // Interrupt source active and enabled in the NVIC
    bool irqAsserted(const uint num)
    {
        if (!s.irqEnabled[num])
        {
            return false;
        }
        if (num >= TIMER0_IRQ_0 && num < TIMER0_IRQ_0 + AlarmCount)
        {
            const Alarm& al = s.alarms[num - TIMER0_IRQ_0];
            return ((al.irqRaw && al.enabled) || al.forced) && s.nowUs >= al.releaseUs;
        }
        if (num == IO_IRQ_BANK0)
        {
            return gpioIrqAsserted();
        }
        if (num == DMA_IRQ_0)
        {
            uint32_t enabledMask = 0;
            for (uint32_t ch = 0; ch < NUM_DMA_CHANNELS; ++ch)
            {
                if (s.dma[ch].irq0Enabled)
                {
                    enabledMask |= 1u << ch;
                }
            }
            return (s.dmaInts0 & enabledMask) != 0;
        }
        if (num == DMA_IRQ_1)
        {
            uint32_t enabledMask = 0;
            for (uint32_t ch = 0; ch < NUM_DMA_CHANNELS; ++ch)
            {
                if (s.dma[ch].irq1Enabled)
                {
                    enabledMask |= 1u << ch;
                }
            }
            return (s.dmaInts1 & enabledMask) != 0;
        }
        return false;
    }

    // The interrupt may run now: interrupts enabled and a higher priority than the running handler
    bool canPreempt(const uint num)
    {
        return s.globalEnabled && (s.running.empty() || s.irqPrio[num] < s.irqPrio[s.running.back()]);
    }

    void runIrq(const uint num)
    {
        s.nvicPending[num] = false;
        s.running.push_back(num);
        if (num == IO_IRQ_BANK0)
        {
            const auto handlers = s.rawHandlers; // a handler may remove itself
            for (const auto& h: handlers)
            {
                if (s.latched[h.first] & s.enabledEvents[h.first])
                {
                    h.second();
                }
            }
        }
        else
        {
            if (!s.vector[num])
            {
                throw std::logic_error("pico_sim: interrupt without handler");
            }
            if (num >= TIMER0_IRQ_0 && num < TIMER0_IRQ_0 + AlarmCount)
            {
                ++s.alarmIrqs; // not the DMA interrupt (capture of the bus timer)
            }
            s.pollsWithoutProgress = 0;
            s.vector[num]();
        }
        s.running.pop_back();
    }

    // Execute all pending interrupts that may run now: highest priority first, then lowest number
    void deliverPending()
    {
        uint64_t lastTime = s.nowUs;
        uint32_t steps = 0;
        for (;;)
        {
            int next = -1;
            for (uint num = 0; num < IRQ_COUNT; ++num)
            {
                // Level sensitive: an active source makes an interrupt pending, but not while its handler
                // runs (pending again only if the source is still active after the handler)
                if (irqAsserted(num) && std::find(s.running.begin(), s.running.end(), num) == s.running.end())
                {
                    s.nvicPending[num] = true;
                }
                if (s.irqEnabled[num] && s.nvicPending[num] && (next < 0 || s.irqPrio[num] < s.irqPrio[next]))
                {
                    next = static_cast<int>(num);
                }
            }
            if (next < 0 || !canPreempt(static_cast<uint>(next)))
            {
                return;
            }
            runIrq(static_cast<uint>(next));

            if (s.nowUs != lastTime)
            {
                lastTime = s.nowUs;
                steps = 0;
            }
            else if (++steps > MaxStepsWithoutTime)
            {
                throw std::runtime_error("pico_sim: interrupt storm (100000 interrupts without time passing)");
            }
        }
    }

    void schedule(const uint64_t t, const bool hardware, std::function<void()> fn)
    {
        s.events.push_back({t, s.eventSeq++, hardware, std::move(fn)});
    }

    // Index of the next event due at or before endUs (hardware events only if hardwareOnly)
    int nextEvent(const uint64_t endUs, const bool hardwareOnly)
    {
        int best = -1;
        for (uint32_t i = 0; i < s.events.size(); ++i)
        {
            const Event& e = s.events[i];
            if (e.timeUs > endUs || (hardwareOnly && !e.hardware))
            {
                continue;
            }
            if (best < 0 || e.timeUs < s.events[best].timeUs ||
                (e.timeUs == s.events[best].timeUs && e.seq < s.events[best].seq))
            {
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    int nextAlarm(const uint64_t endUs)
    {
        int next = -1;
        for (uint32_t a = 0; a < AlarmCount; ++a)
        {
            const Alarm& al = s.alarms[a];
            if (al.armed && al.target <= endUs && (next < 0 || al.target < s.alarms[next].target))
            {
                next = static_cast<int>(a);
            }
        }
        return next;
    }

    /**
     * Process alarms and events up to endUs in time order. Events before alarms at the same time.
     * Returns when nothing is due anymore; the time is then <= endUs.
     */
    void processUntil(const uint64_t endUs, const bool hardwareOnly)
    {
        uint64_t lastTime = s.nowUs;
        uint32_t steps = 0;
        for (;;)
        {
            deliverPending();

            const int ev = nextEvent(endUs, hardwareOnly);
            const int al = nextAlarm(endUs);
            if (ev < 0 && al < 0)
            {
                return;
            }

            if (ev >= 0 && (al < 0 || s.events[ev].timeUs <= s.alarms[al].target))
            {
                Event e = std::move(s.events[ev]);
                s.events.erase(s.events.begin() + ev);
                setNow(e.timeUs);
                e.fn();
            }
            else
            {
                Alarm& alarm = s.alarms[al];
                setNow(alarm.target);
                alarm.armed = false;
                alarm.irqRaw = true;
                const uint num = TIMER0_IRQ_0 + static_cast<uint>(al);
                if (irqAsserted(num) && canPreempt(num) && s.alarmLatencyUs)
                {
                    // The interrupt runs later, hardware events (bus, PIO) go on meanwhile
                    alarm.releaseUs = s.nowUs + s.alarmLatencyUs;
                    schedule(alarm.releaseUs, true, []() {});
                }
            }

            if (s.nowUs != lastTime)
            {
                lastTime = s.nowUs;
                steps = 0;
            }
            else if (++steps > MaxStepsWithoutTime)
            {
                throw std::runtime_error("pico_sim: no progress (100000 steps without time passing)");
            }
        }
    }

    /**
     * The code under test polls the time: with the busy wait model the time moves on. An interrupt
     * that runs during the busy wait of the main context (e.g. Bus::pause()) may busy wait itself.
     */
    uint64_t readTime()
    {
        const bool mayProcess = !s.processingEvents || insideIsr() > s.processingIsrLevel;
        if (s.busyWaitAdvance && mayProcess && ++s.readsWithoutProgress >= BusyWaitReads)
        {
            const bool outerProcessing = s.processingEvents;
            const uint32_t outerIsrLevel = s.processingIsrLevel;
            s.processingEvents = true;
            s.processingIsrLevel = insideIsr();
            const uint64_t target = s.nowUs + 1;
            processUntil(target, true);
            setNow(target);
            s.processingEvents = outerProcessing;
            s.processingIsrLevel = outerIsrLevel;
            deliverPending();
        }
        return s.nowUs;
    }

    void pioFallingEdge(uint gpio);

    // The input of a GPIO to SIO and PIO: the pad level after the input override INOVER
    bool peripheralInput(const uint gpio)
    {
        return s.level[gpio] != s.config[gpio].inputInverted;
    }

    // The pad level of an input changes: the GPIO interrupt sees the pad, the RX state machines the input after INOVER
    void setPadLevel(const uint gpio, const bool high)
    {
        const bool inputBefore = peripheralInput(gpio);
        s.level[gpio] = high;
        uint32_t padEdge = GPIO_IRQ_EDGE_FALL;
        if (high)
        {
            padEdge = GPIO_IRQ_EDGE_RISE;
        }
        s.latched[gpio] |= padEdge;
        if (inputBefore && !peripheralInput(gpio))
        {
            pioFallingEdge(gpio);
        }
    }

    // INOVER of a GPIO on (INVERT) or off (NORMAL): a falling input reaches the RX state machines as an edge
    void setInputInverted(const uint gpio, const bool inverted)
    {
        const bool inputBefore = peripheralInput(gpio);
        if (s.config[gpio].inputInverted && !inverted)
        {
            ++s.config[gpio].inversionEnds;
        }
        s.config[gpio].inputInverted = inverted;
        if (inputBefore && !peripheralInput(gpio))
        {
            pioFallingEdge(gpio);
        }
    }

    void updateBus(const uint line)
    {
        Line& l = s.lines[line];
        const bool low = l.ownLow || l.remoteLows > 0;
        if (low == l.busLow)
        {
            return;
        }
        l.busLow = low;
        l.log.push_back({s.nowUs, !low});
        // The pad: HIGH when idle, LOW with an inverting bus coupler
        setPadLevel(l.rx, low == l.rxInverted);
    }

} // namespace

sim_timerawl_t::operator uint32_t() const volatile
{
    return static_cast<uint32_t>(readTime());
}

// ---- pico/platform.h ----
void __nop()
{
    interruptBoundary(sim::InterruptBoundary::BeforeWait);
    (void)readTime();
}

void __wfi()
{
    interruptBoundary(sim::InterruptBoundary::BeforeWait);
    // Bounded behavioural model for Thread mode, BASEPRI/FAULTMASK clear, normal sleep.
    // PRIMASK prevents dispatch, but does not prevent an enabled IRQ from waking WFI.
    // No clock gating, power states, security extensions or actual CPU sleep are modelled.
    if (s.globalEnabled || !s.running.empty())
    {
        throw std::logic_error("pico_sim: WFI model requires PRIMASK-set Thread mode");
    }
    if (s.wfiSpuriousReturns > 0)
    {
        --s.wfiSpuriousReturns;
        return;
    }
    const uint64_t deadline = s.nowUs + 10000;
    for (;;)
    {
        deliverPending();
        for (uint num = 0; num < IRQ_COUNT; ++num)
        {
            if (s.irqEnabled[num] && s.nvicPending[num])
            {
                return;
            }
        }
        if (s.nowUs >= deadline)
        {
            throw std::runtime_error("pico_sim: WFI without wake IRQ within 10000 us");
        }
        sim::advance(1);
    }
}

uint __get_current_exception()
{
    if (s.running.empty())
    {
        return 0u;
    }
    return VTABLE_FIRST_IRQ + s.running.back();
}

// ---- hardware/irq.h ----
void irq_set_enabled(const uint num, const bool enabled)
{
    if (enabled && !s.irqEnabled[num])
    {
        s.nvicPending[num] = false; // the SDK clears the pending state before enabling
    }
    s.irqEnabled[num] = enabled;
    deliverPending();
}

bool irq_is_enabled(const uint num)
{
    return s.irqEnabled[num];
}

void irq_set_priority(const uint num, const uint8_t hardware_priority)
{
    s.irqPrio[num] = hardware_priority;
}

void irq_clear(const uint num)
{
    s.nvicPending[num] = false;
}
void irq_set_pending(const uint num)
{
    s.nvicPending[num] = true;
    deliverPending();
}

void irq_set_exclusive_handler(const uint num, const irq_handler_t handler)
{
    if (s.vector[num] && s.vector[num] != handler)
    {
        throw std::logic_error("pico_sim: interrupt handler already set");
    }
    s.vector[num] = handler;
}

void irq_remove_handler(const uint num, const irq_handler_t handler)
{
    if (s.vector[num] == handler)
    {
        s.vector[num] = nullptr;
    }
}

// ---- hardware/sync.h ----
uint32_t save_and_disable_interrupts()
{
    uint32_t status = 1u; // PRIMASK
    if (s.globalEnabled)
    {
        interruptBoundary(sim::InterruptBoundary::BeforeSaveAndDisable);
        status = 0u;
    }
    s.globalEnabled = false;
    return status;
}

void restore_interrupts(const uint32_t status)
{
    s.globalEnabled = (status == 0u);
    deliverPending();
}

void disable_interrupts()
{
    interruptBoundary(sim::InterruptBoundary::BeforeDisable);
    s.globalEnabled = false;
    interruptBoundary(sim::InterruptBoundary::Disabled);
}

void enable_interrupts()
{
    interruptBoundary(sim::InterruptBoundary::BeforeEnable);
    countPoll("interrupts()");
    s.globalEnabled = true;
    deliverPending();
}

// ---- hardware/gpio.h ----
namespace
{

    // Output level of a GPIO (SIO or PIO): log, observers, bus
    void driveLevel(const uint gpio, const bool value)
    {
        const bool changed = (s.level[gpio] != value);
        if (changed)
        {
            s.log[gpio].push_back({s.nowUs, value});
        }
        s.level[gpio] = value;
        if (changed)
        {
            for (const auto& o: s.pinObservers)
            {
                if (o.first == gpio)
                {
                    o.second(value);
                }
            }
        }

        for (uint line = 0; line < s.lines.size(); ++line)
        {
            if (gpio != s.lines[line].tx)
            {
                continue;
            }
            auto apply = [line, value]()
            {
                s.lines[line].ownLow = value;
                updateBus(line);
            };
            if (s.lines[line].echoDelayUs == 0)
            {
                apply();
            }
            else
            {
                schedule(s.nowUs + s.lines[line].echoDelayUs, true, apply);
            }
        }
    }

    // A PIO block drives a GPIO only with its function (PIO0, PIO1, PIO2) and its output direction (pindirs)
    bool pioDrives(const uint gpio)
    {
        return s.pioOwned[gpio] && s.pios[s.pioOwner[gpio]].dir[gpio];
    }

    // Output of a PIO block to a GPIO: the pin follows only if this block drives it
    void pioWrite(const uint block, const uint gpio, const bool value)
    {
        s.pios[block].out[gpio] = value;
        if (pioDrives(gpio) && s.pioOwner[gpio] == block)
        {
            driveLevel(gpio, value);
        }
    }

} // namespace

namespace
{

    // A write of GPIOx_CTRL: the function and the input override at once
    void writeControl(const uint gpio, const gpio_function_t fn, const bool inputInverted)
    {
        ++s.gpioCalls;
        ++s.config[gpio].calls;
        setInputInverted(gpio, inputInverted);
        s.config[gpio].function = fn;
        s.pioOwned[gpio] = (fn == GPIO_FUNC_PIO0 || fn == GPIO_FUNC_PIO1 || fn == GPIO_FUNC_PIO2);
        s.pioOwner[gpio] = 0;
        if (s.pioOwned[gpio])
        {
            s.pioOwner[gpio] = static_cast<uint>(fn - GPIO_FUNC_PIO0);
        }
        if (pioDrives(gpio))
        {
            driveLevel(gpio, s.pios[s.pioOwner[gpio]].out[gpio]);
        }
    }

} // namespace

sim_io_bank0_hw_t sim_io_bank0_hw;
sim_pads_bank0_hw_t sim_pads_bank0_hw;

sim_io_bank0_hw_t::sim_io_bank0_hw_t()
{
    for (uint gpio = 0; gpio < NUM_BANK0_GPIOS; ++gpio)
    {
        io[gpio].ctrl.gpio = gpio;
    }
}

sim_gpio_ctrl_t& sim_gpio_ctrl_t::operator=(const uint32_t value)
{
    constexpr uint32_t SIMULATED_BITS = IO_BANK0_GPIO0_CTRL_FUNCSEL_BITS | IO_BANK0_GPIO0_CTRL_INOVER_BITS;
    const uint32_t inover = (value & IO_BANK0_GPIO0_CTRL_INOVER_BITS) >> IO_BANK0_GPIO0_CTRL_INOVER_LSB;
    if ((value & ~SIMULATED_BITS) != 0 || inover > GPIO_OVERRIDE_INVERT)
    {
        throw std::logic_error("pico_sim: GPIOx_CTRL simulates only FUNCSEL and INOVER NORMAL or INVERT");
    }
    const uint32_t funcsel = (value & IO_BANK0_GPIO0_CTRL_FUNCSEL_BITS) >> IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB;
    writeControl(gpio, static_cast<gpio_function_t>(funcsel), inover == GPIO_OVERRIDE_INVERT);
    s.config[gpio].inputEnabled = (sim_pads_bank0_hw.io[gpio] & PADS_BANK0_GPIO0_IE_BITS) != 0;
    return *this;
}

sim_gpio_ctrl_t::operator uint32_t() const
{
    uint32_t inover = GPIO_OVERRIDE_NORMAL;
    if (s.config[gpio].inputInverted)
    {
        inover = GPIO_OVERRIDE_INVERT;
    }
    return (static_cast<uint32_t>(s.config[gpio].function) << IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB) |
           (inover << IO_BANK0_GPIO0_CTRL_INOVER_LSB);
}

void hw_write_masked(volatile uint32_t* reg, const uint32_t values, const uint32_t mask)
{
    *reg = (*reg & ~mask) | (values & mask);
}

void hw_clear_bits(volatile uint32_t* reg, const uint32_t mask)
{
    *reg = *reg & ~mask;
}

void gpio_set_function(const uint gpio, const gpio_function_t fn)
{
    // Input enable on, output disable off, the CTRL register with the function only (the input override ends), the
    // pad isolation off (hardware_gpio/gpio.c)
    hw_write_masked(&sim_pads_bank0_hw.io[gpio], PADS_BANK0_GPIO0_IE_BITS,
                    PADS_BANK0_GPIO0_IE_BITS | PADS_BANK0_GPIO0_OD_BITS);
    writeControl(gpio, fn, false);
    s.config[gpio].inputEnabled = true;
    hw_clear_bits(&sim_pads_bank0_hw.io[gpio], PADS_BANK0_GPIO0_ISO_BITS);
}

void gpio_set_inover(const uint gpio, const uint value)
{
    ++s.gpioCalls;
    if (value != GPIO_OVERRIDE_NORMAL && value != GPIO_OVERRIDE_INVERT)
    {
        throw std::logic_error("pico_sim: gpio_set_inover() simulates only NORMAL and INVERT");
    }
    setInputInverted(gpio, value == GPIO_OVERRIDE_INVERT);
}

void gpio_put(const uint gpio, const bool value)
{
    ++s.gpioCalls;
    if (s.pioOwned[gpio])
    {
        s.sioLatch[gpio] = value; // the pin is driven by PIO
        return;
    }
    driveLevel(gpio, value);
}

bool gpio_get(const uint gpio)
{
    ++s.gpioCalls;
    countPoll("gpio_get()");
    if (s.inputModel[gpio])
    {
        return s.inputModel[gpio]() != s.config[gpio].inputInverted;
    }
    return peripheralInput(gpio);
}

bool gpio_get_out_level(const uint gpio)
{
    ++s.gpioCalls;
    if (s.pioOwned[gpio])
    {
        return s.sioLatch[gpio];
    }
    return s.level[gpio];
}

void gpio_set_mask64(const uint64_t mask)
{
    for (uint g = 0; g < GpioCount; ++g)
    {
        if (mask & (static_cast<uint64_t>(1) << g))
        {
            gpio_put(g, true);
        }
    }
}

void gpio_clr_mask64(const uint64_t mask)
{
    for (uint g = 0; g < GpioCount; ++g)
    {
        if (mask & (static_cast<uint64_t>(1) << g))
        {
            gpio_put(g, false);
        }
    }
}

uint32_t gpio_get_irq_event_mask(const uint gpio)
{
    return s.latched[gpio] & s.enabledEvents[gpio];
}

void gpio_acknowledge_irq(const uint gpio, const uint32_t event_mask)
{
    ++s.gpioCalls;
    s.latched[gpio] &= ~event_mask;
}

void gpio_set_irq_enabled(const uint gpio, const uint32_t event_mask, const bool enabled)
{
    ++s.gpioCalls;
    if (enabled)
    {
        s.enabledEvents[gpio] |= event_mask;
    }
    else
    {
        s.enabledEvents[gpio] &= ~event_mask;
    }
    if (s.gpioIrqEnableHook && !s.gpioIrqEnableHookRunning)
    {
        // Like an interrupt right after the register write; switches inside the hook do not call it again
        s.gpioIrqEnableHookRunning = true;
        s.gpioIrqEnableHook(gpio, enabled);
        s.gpioIrqEnableHookRunning = false;
    }
    deliverPending();
}

void gpio_add_raw_irq_handler(const uint gpio, const irq_handler_t handler)
{
    ++s.gpioCalls;
    s.rawHandlers.emplace_back(gpio, handler);
}

void gpio_remove_raw_irq_handler(const uint gpio, const irq_handler_t handler)
{
    ++s.gpioCalls;
    s.rawHandlers.erase(std::remove(s.rawHandlers.begin(), s.rawHandlers.end(), std::make_pair(gpio, handler)),
                        s.rawHandlers.end());
}

// ---- hardware/timer.h ----
uint64_t time_us_64()
{
    return readTime();
}

void busy_wait_us_32(const uint32_t delay_us)
{
    sim::advance(delay_us);
}

void busy_wait_us(const uint64_t delay_us)
{
    sim::advance(delay_us);
}

namespace
{

    uint32_t alarmMask(const uint32_t a)
    {
        return 1u << a;
    }

    // ALARMx written: arm the alarm, it fires when TIMERAWL reaches the value (32 bit wrap)
    void writeAlarm(const uint32_t a, const uint32_t value)
    {
        Alarm& al = s.alarms[a];
        uint64_t delta = static_cast<uint32_t>(value - static_cast<uint32_t>(s.nowUs));
        if (delta == 0)
        {
            delta = static_cast<uint64_t>(1) << 32; // the time is reached already: after the wrap
        }
        al.target = s.nowUs + delta;
        al.armed = true;
    }

    uint32_t readAlarmBits(bool Alarm::* bit)
    {
        uint32_t value = 0;
        for (uint32_t a = 0; a < AlarmCount; ++a)
        {
            if (s.alarms[a].*bit)
            {
                value |= alarmMask(a);
            }
        }
        return value;
    }

    void writeAlarmBits(bool Alarm::* bit, const uint32_t value)
    {
        for (uint32_t a = 0; a < AlarmCount; ++a)
        {
            s.alarms[a].*bit = (value & alarmMask(a)) != 0;
        }
    }

    // Write 1 clears
    void clearAlarmBits(bool Alarm::* bit, const uint32_t mask)
    {
        for (uint32_t a = 0; a < AlarmCount; ++a)
        {
            if (mask & alarmMask(a))
            {
                s.alarms[a].*bit = false;
            }
        }
    }

} // namespace

sim_timer_reg_t& sim_timer_reg_t::operator=(const uint32_t value)
{
    switch (kind)
    {
        case Alarm:
            writeAlarm(index, value);
            break;
        case Armed:
            clearAlarmBits(&::Alarm::armed, value);
            break;
        case Intr:
            clearAlarmBits(&::Alarm::irqRaw, value);
            break;
        case Inte:
            writeAlarmBits(&::Alarm::enabled, value);
            break;
        case Intf:
            writeAlarmBits(&::Alarm::forced, value);
            break;
        case Ints:
            break; // read only
    }
    deliverPending();
    return *this;
}

sim_timer_reg_t::operator uint32_t() const
{
    switch (kind)
    {
        case Alarm:
            return static_cast<uint32_t>(s.alarms[index].target);
        case Armed:
            return readAlarmBits(&::Alarm::armed);
        case Intr:
            return readAlarmBits(&::Alarm::irqRaw);
        case Inte:
            return readAlarmBits(&::Alarm::enabled);
        case Intf:
            return readAlarmBits(&::Alarm::forced);
        case Ints:
        {
            uint32_t value = 0;
            for (uint32_t a = 0; a < AlarmCount; ++a)
            {
                const ::Alarm& al = s.alarms[a];
                if ((al.irqRaw && al.enabled) || al.forced)
                {
                    value |= alarmMask(a);
                }
            }
            return value;
        }
    }
    return 0;
}

void hw_set_bits(sim_timer_reg_t* reg, const uint32_t mask)
{
    *reg = static_cast<uint32_t>(*reg) | mask;
}

void hw_clear_bits(sim_timer_reg_t* reg, const uint32_t mask)
{
    *reg = static_cast<uint32_t>(*reg) & ~mask;
}

int hardware_alarm_claim_unused(const bool required)
{
    for (uint32_t a = 0; a < AlarmCount; ++a)
    {
        if (!s.alarms[a].claimed)
        {
            s.alarms[a].claimed = true;
            return static_cast<int>(a);
        }
    }
    if (required)
    {
        throw std::runtime_error("pico_sim: No alarms available"); // panic of the SDK
    }
    return -1;
}

void hardware_alarm_unclaim(const uint alarm_num)
{
    s.alarms[alarm_num] = Alarm{};
}

uint hardware_alarm_get_irq_num(const uint alarm_num)
{
    return TIMER0_IRQ_0 + alarm_num;
}

// ---- hardware/clocks.h ----
uint32_t clock_get_hz(const clock_handle_t clock)
{
    if (clock != clk_sys)
    {
        throw std::logic_error("pico_sim: clock not simulated");
    }
    return s.sysClockHz;
}

// ---- hardware/pio.h, hardware/dma.h ----
namespace
{

    constexpr uint16_t RxEdgeProgram[] = {0x20a0, 0x2020, 0x8000}; // wait 1 pin 0, wait 0 pin 0, push noblock

    // A state machine is named by its slot: PIO block * NUM_PIO_STATE_MACHINES + state machine
    uint slotOf(const uint block, const uint sm)
    {
        return block * NUM_PIO_STATE_MACHINES + sm;
    }

    uint blockOfSlot(const uint slot)
    {
        return slot / NUM_PIO_STATE_MACHINES;
    }

    PioSm& smOfSlot(const uint slot)
    {
        return s.pios[blockOfSlot(slot)].sms[slot % NUM_PIO_STATE_MACHINES];
    }

    uint blockOf(const PIO pio)
    {
        if (pio == pio0)
        {
            return 0;
        }
        if (pio == pio1)
        {
            return 1;
        }
        if (pio == pio2)
        {
            return 2;
        }
        throw std::logic_error("pico_sim: no PIO block");
    }

    PioSm& smOf(const PIO pio, const uint sm)
    {
        const uint block = blockOf(pio);
        if (sm >= NUM_PIO_STATE_MACHINES)
        {
            throw std::logic_error("pico_sim: only SM 0..3 of a PIO block simulated");
        }
        return s.pios[block].sms[sm];
    }

    bool programAt(const PioBlock& block, const uint pc, const uint16_t* words, const uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            if (pc + i >= PIO_INSTRUCTION_COUNT || block.memory[pc + i] != words[i])
            {
                return false;
            }
        }
        return true;
    }

    // Source of a DMA read: TIMERAWL, a PIO RX FIFO (pops it) or plain memory
    uint32_t dmaRead(const volatile void* addr)
    {
        if (addr == static_cast<const volatile void*>(&sim_timer_hw.timerawl))
        {
            return static_cast<uint32_t>(s.nowUs);
        }
        const PIO blocks[NUM_PIOS] = {pio0, pio1, pio2};
        for (uint block = 0; block < NUM_PIOS; ++block)
        {
            for (uint sm = 0; sm < NUM_PIO_STATE_MACHINES; ++sm)
            {
                if (addr != static_cast<const volatile void*>(&blocks[block]->rxf[sm]))
                {
                    continue;
                }
                PioSm& st = s.pios[block].sms[sm];
                if (st.rxFifo.empty())
                {
                    throw std::logic_error("pico_sim: DMA read of an empty PIO RX FIFO");
                }
                const uint32_t value = st.rxFifo.front();
                st.rxFifo.pop_front();
                return value;
            }
        }
        return *static_cast<const volatile uint32_t*>(addr);
    }

    void dmaWrite(volatile void* addr, const uint32_t value)
    {
        *static_cast<volatile uint32_t*>(addr) = value;
    }

    // The RX DREQs of the PIO blocks: DREQ_PIO0_RX0, DREQ_PIO1_RX0, DREQ_PIO2_RX0 + state machine
    bool dreqActive(const uint dreq)
    {
        if (dreq == DREQ_FORCE)
        {
            return true;
        }
        const uint rxDreqs[NUM_PIOS] = {DREQ_PIO0_RX0, DREQ_PIO1_RX0, DREQ_PIO2_RX0};
        for (uint block = 0; block < NUM_PIOS; ++block)
        {
            if (dreq >= rxDreqs[block] && dreq < rxDreqs[block] + NUM_PIO_STATE_MACHINES)
            {
                return !s.pios[block].sms[dreq - rxDreqs[block]].rxFifo.empty();
            }
        }
        return false;
    }

    // Run the DMA channels until none can transfer anymore (transfers take no time)
    void dmaService()
    {
        bool progress = true;
        while (progress)
        {
            progress = false;
            for (uint ch = 0; ch < NUM_DMA_CHANNELS; ++ch)
            {
                DmaChannel& c = s.dma[ch];
                if (!c.busy || !dreqActive(c.config.dreq))
                {
                    continue;
                }
                if (c.config.size != DMA_SIZE_32 || c.config.readIncrement || c.config.writeIncrement)
                {
                    throw std::logic_error("pico_sim: only 32 bit DMA without address increment simulated");
                }
                dmaWrite(c.writeAddr, dmaRead(c.readAddr));
                progress = true;
                if (--c.remaining != 0)
                {
                    continue;
                }
                c.busy = false;
                if (c.irq0Enabled)
                {
                    s.dmaInts0 |= 1u << ch;
                }
                if (c.irq1Enabled)
                {
                    s.dmaInts1 |= 1u << ch;
                }
                if (c.config.chainTo != ch)
                {
                    DmaChannel& next = s.dma[c.config.chainTo];
                    next.busy = true;
                    next.remaining = next.reload;
                }
            }
        }
        deliverPending();
    }

    constexpr uint16_t TxEdgeLoopWord = 0xa046;   // mov y, isr
    constexpr uint16_t TxEdgeToggleWord = 0xa008; // mov pins, ~pins
    constexpr uint32_t TxEdgeLength = 17;
    constexpr uint32_t TxEdgeStart = 4;
    constexpr uint32_t TxEdgeWrap = 12;
    constexpr uint32_t MaxEdgeWaitUs = 60000000; // more: an edge time X passed already (wait for the wrap)

    uint32_t txX(const PioSm& st, const uint64_t atUs)
    {
        return st.x - static_cast<uint32_t>(atUs - st.enabledAtUs);
    }

    // The edge time ISR is compared from the microsecond fromUs on
    void txScheduleEdge(const uint slot, const uint64_t fromUs)
    {
        PioSm& st = smOfSlot(slot);
        ++st.edgeToken;
        if (st.isr == 0)
        {
            return;
        }
        const uint32_t waitUs = txX(st, fromUs) - st.isr;
        if (waitUs > MaxEdgeWaitUs)
        {
            throw std::logic_error("pico_sim: PIO TX edge time already passed (the state machine would wait 71 min)");
        }
        const uint64_t token = st.edgeToken;
        schedule(fromUs + waitUs, true,
                 [slot, token]()
                 {
                     PioSm& t = smOfSlot(slot);
                     if (!t.enabled || t.halted || t.edgeToken != token)
                     {
                         return;
                     }
                     const uint block = blockOfSlot(slot);
                     const uint pin = t.config.outBase;
                     pioWrite(block, pin, !s.pios[block].out[pin]); // mov pins, ~pins
                     if (t.rxFifo.size() < FifoDepth)
                     {
                         uint32_t confirmation = t.isr;
                         if (t.wrongConfirm)
                         {
                             confirmation = t.isr + 1;
                             t.wrongConfirm = false;
                         }
                         t.rxFifo.push_back(confirmation);
                     }
                     t.isr = t.osr; // the edge after it, compared from the next microsecond on
                     t.osr = 0;
                     txScheduleEdge(slot, s.nowUs + 1);
                 });
    }

    /**
     * The next pair of the TX FIFO becomes the edge times. Worst case of the real program: a pair written in the
     * microsecond w after the FIFO check of that microsecond is pulled in w + 1 (after its edge compare) and
     * compared from w + 2 on. One pair per microsecond.
     */
    void txScheduleCommand(const uint slot)
    {
        PioSm& st = smOfSlot(slot);
        uint64_t atUs = s.nowUs + 1;
        if (atUs <= st.lastCommandUs)
        {
            atUs = st.lastCommandUs + 1;
        }
        st.lastCommandUs = atUs;
        ++st.pendingPairs;
        const uint64_t token = st.commandToken;
        schedule(atUs, true,
                 [slot, token]()
                 {
                     PioSm& t = smOfSlot(slot);
                     if (!t.enabled || t.halted || t.commandToken != token || t.txFifo.size() < 2)
                     {
                         return;
                     }
                     --t.pendingPairs;
                     t.isr = t.txFifo.front();
                     t.txFifo.pop_front();
                     t.osr = t.txFifo.front();
                     t.txFifo.pop_front();
                     txScheduleEdge(slot, s.nowUs + 1);
                 });
    }

    // Schedule the take over of the complete pairs in the TX FIFO
    void txScheduleCommands(const uint slot)
    {
        PioSm& st = smOfSlot(slot);
        while (st.txFifo.size() >= 2 * (st.pendingPairs + 1))
        {
            txScheduleCommand(slot);
        }
    }

    void txEnable(const uint slot)
    {
        PioSm& st = smOfSlot(slot);
        st.enabled = true;
        st.enabledAtUs = s.nowUs;
        ++st.starts;
        st.lastCommandUs = 0;
        st.pendingPairs = 0;
        ++st.commandToken;
        txScheduleCommands(slot);
        txScheduleEdge(slot, s.nowUs);
    }

    void txDisable(const uint slot)
    {
        PioSm& st = smOfSlot(slot);
        st.x = txX(st, s.nowUs);
        st.enabled = false;
        ++st.edgeToken;
        ++st.commandToken;
        st.pendingPairs = 0;
    }

    void pioFallingEdge(const uint gpio)
    {
        bool pushed = false;
        for (auto& block: s.pios)
        {
            for (auto& st: block.sms)
            {
                if (st.enabled && st.model == SmModel::RxEdge && st.config.inBase == gpio &&
                    st.rxFifo.size() < FifoDepth)
                {
                    st.rxFifo.push_back(0);
                    pushed = true;
                }
            }
        }
        if (pushed)
        {
            dmaService();
        }
    }

} // namespace

uint pio_get_index(const PIO pio)
{
    return blockOf(pio);
}

uint pio_get_funcsel(const PIO pio)
{
    return GPIO_FUNC_PIO0 + blockOf(pio);
}

int pio_claim_unused_sm(const PIO pio, const bool required)
{
    for (uint sm = 0; sm < NUM_PIO_STATE_MACHINES; ++sm)
    {
        PioSm& st = smOf(pio, sm);
        if (!st.claimed)
        {
            st = PioSm{};
            st.claimed = true;
            return static_cast<int>(sm);
        }
    }
    if (required)
    {
        throw std::runtime_error("pico_sim: no free PIO state machine");
    }
    return -1;
}

void pio_sm_unclaim(const PIO pio, const uint sm)
{
    smOf(pio, sm) = PioSm{};
}

int pio_add_program(const PIO pio, const pio_program_t* program)
{
    PioBlock& block = s.pios[blockOf(pio)];
    const uint32_t mask = (1u << program->length) - 1u;
    // like the SDK: the highest free offset
    for (int offset = static_cast<int>(PIO_INSTRUCTION_COUNT - program->length); offset >= 0; --offset)
    {
        if (block.memoryUsed & (mask << offset))
        {
            continue;
        }
        for (uint32_t i = 0; i < program->length; ++i)
        {
            uint16_t instr = program->instructions[i];
            if ((instr & 0xe000u) == 0) // JMP: relocated like by the SDK
            {
                instr = static_cast<uint16_t>(instr + offset);
            }
            block.memory[offset + i] = instr;
        }
        block.memoryUsed |= mask << offset;
        block.programLength[offset] = program->length;
        return offset;
    }
    throw std::runtime_error("pico_sim: no space for the PIO program");
}

void pio_remove_program(const PIO pio, const pio_program_t* program, const uint loaded_offset)
{
    s.pios[blockOf(pio)].memoryUsed &= ~(((1u << program->length) - 1u) << loaded_offset);
}

pio_sm_config pio_get_default_sm_config()
{
    pio_sm_config c = {};
    c.wrap = PIO_INSTRUCTION_COUNT - 1;
    c.outCount = 32;
    c.clkdivInt = 1;
    return c;
}

void sm_config_set_wrap(pio_sm_config* c, const uint wrap_target, const uint wrap)
{
    c->wrapTarget = wrap_target;
    c->wrap = wrap;
}

void sm_config_set_in_pins(pio_sm_config* c, const uint in_base)
{
    c->inBase = in_base;
}

void sm_config_set_out_pins(pio_sm_config* c, const uint out_base, const uint out_count)
{
    c->outBase = out_base;
    c->outCount = out_count;
}

void sm_config_set_set_pins(pio_sm_config* c, const uint set_base, const uint set_count)
{
    c->setBase = set_base;
    c->setCount = set_count;
}

void sm_config_set_clkdiv_int_frac(pio_sm_config* c, const uint16_t div_int, const uint8_t div_frac8)
{
    c->clkdivInt = div_int;
    c->clkdivFrac = div_frac8;
}

void sm_config_set_mov_status(pio_sm_config* c, const enum pio_mov_status_type status_sel, const uint status_n)
{
    c->statusSel = status_sel;
    c->statusN = status_n;
}

int pio_sm_init(const PIO pio, const uint sm, const uint initial_pc, const pio_sm_config* config)
{
    PioSm& st = smOf(pio, sm);
    const PioBlock& block = s.pios[blockOf(pio)];
    st.enabled = false;
    st.pc = initial_pc;
    st.config = *config;
    st.rxFifo.clear();
    st.txFifo.clear();
    st.model = SmModel::None;
    if (programAt(block, initial_pc, RxEdgeProgram, 3) && config->wrapTarget == initial_pc &&
        config->wrap == initial_pc + 2)
    {
        st.model = SmModel::RxEdge;
    }
    if (initial_pc >= TxEdgeStart && block.programLength[initial_pc - TxEdgeStart] == TxEdgeLength &&
        block.memory[initial_pc] == TxEdgeLoopWord && block.memory[initial_pc + 3] == TxEdgeToggleWord &&
        config->wrapTarget == initial_pc && config->wrap == initial_pc - TxEdgeStart + TxEdgeWrap)
    {
        if (config->clkdivInt * 10000000ull != s.sysClockHz || config->clkdivFrac != 0 ||
            config->statusSel != STATUS_TX_LESSTHAN || config->statusN != 2 || config->outBase != config->inBase ||
            config->outCount != 1)
        {
            throw std::logic_error("pico_sim: TX state machine configuration not as the model assumes");
        }
        st.model = SmModel::TxEdge;
        st.x = 0;
        st.isr = 0;
        st.osr = 0;
    }
    return 0;
}

void pio_sm_set_enabled(const PIO pio, const uint sm, const bool enabled)
{
    PioSm& st = smOf(pio, sm);
    if (st.model == SmModel::TxEdge && enabled != st.enabled)
    {
        if (enabled)
        {
            txEnable(slotOf(blockOf(pio), sm));
        }
        else
        {
            txDisable(slotOf(blockOf(pio), sm));
        }
        return;
    }
    st.enabled = enabled;
}

void pio_enable_sm_mask_in_sync(const PIO pio, const uint32_t mask)
{
    for (uint sm = 0; sm < NUM_PIO_STATE_MACHINES; ++sm)
    {
        if (mask & (1u << sm))
        {
            pio_sm_set_enabled(pio, sm, true);
        }
    }
}

int pio_sm_set_consecutive_pindirs(const PIO pio, const uint sm, const uint pins_base, const uint pin_count,
                                   const bool is_out)
{
    (void)smOf(pio, sm);
    const uint block = blockOf(pio);
    for (uint gpio = pins_base; gpio < pins_base + pin_count; ++gpio)
    {
        s.pios[block].dir[gpio] = is_out;
        if (pioDrives(gpio) && s.pioOwner[gpio] == block)
        {
            driveLevel(gpio, s.pios[block].out[gpio]);
        }
    }
    return 0;
}

void pio_gpio_init(const PIO pio, const uint pin)
{
    gpio_set_function(pin, static_cast<gpio_function_t>(pio_get_funcsel(pio)));
}

uint pio_get_dreq(const PIO pio, const uint sm, const bool is_tx)
{
    (void)smOf(pio, sm);
    const uint block = blockOf(pio);
    const uint txDreqs[NUM_PIOS] = {DREQ_PIO0_TX0, DREQ_PIO1_TX0, DREQ_PIO2_TX0};
    const uint rxDreqs[NUM_PIOS] = {DREQ_PIO0_RX0, DREQ_PIO1_RX0, DREQ_PIO2_RX0};
    if (is_tx)
    {
        return txDreqs[block] + sm;
    }
    return rxDreqs[block] + sm;
}

void pio_sm_exec(const PIO pio, const uint sm, const uint instr)
{
    PioSm& st = smOf(pio, sm);
    if (st.model != SmModel::TxEdge || st.enabled)
    {
        throw std::logic_error("pico_sim: pio_sm_exec only on the stopped TX state machine");
    }
    if ((instr & 0xffe0u) == 0xe000u) // set pins, v
    {
        pioWrite(blockOf(pio), st.config.setBase, (instr & 1u) != 0);
    }
    else if (instr == 0xa0c3u) // mov isr, null
    {
        st.isr = 0;
    }
    else if ((instr & 0xffe0u) == 0x0000u) // jmp addr
    {
        st.pc = instr & 0x1fu;
    }
    else if (instr == 0x80a0u) // pull block
    {
        if (st.txFifo.empty())
        {
            throw std::logic_error("pico_sim: pull of an empty TX FIFO would stall");
        }
        st.osr = st.txFifo.front();
        st.txFifo.pop_front();
    }
    else if (instr == 0xa027u) // mov x, osr
    {
        st.x = st.osr;
    }
    else if (instr == 0xa0e3u) // mov osr, null
    {
        st.osr = 0;
    }
    else
    {
        throw std::logic_error("pico_sim: instruction not simulated for pio_sm_exec");
    }
}

void pio_sm_put(const PIO pio, const uint sm, const uint32_t data)
{
    PioSm& st = smOf(pio, sm);
    if (st.txFifo.size() >= FifoDepth)
    {
        throw std::logic_error("pico_sim: write to a full PIO TX FIFO (the word would be lost)");
    }
    st.txFifo.push_back(data);
    s.pios[blockOf(pio)].puts[sm].push_back({s.nowUs, data});
    if (st.model == SmModel::TxEdge && st.enabled)
    {
        txScheduleCommands(slotOf(blockOf(pio), sm));
    }
    if (s.pioPutStallUs > 0)
    {
        // The code is delayed after the write (busy wait model: the time moves on while it is read)
        if (!s.busyWaitAdvance)
        {
            throw std::logic_error("pico_sim: stallNextPioPut() needs the busy wait model");
        }
        const uint64_t endUs = s.nowUs + s.pioPutStallUs;
        s.pioPutStallUs = 0;
        while (readTime() < endUs)
        {
            // the code is stalled
        }
    }
}

void pio_sm_restart(const PIO pio, const uint sm)
{
    smOf(pio, sm).halted = false;
}

uint32_t pio_sm_get(const PIO pio, const uint sm)
{
    PioSm& st = smOf(pio, sm);
    if (st.rxFifo.empty())
    {
        return 0; // the hardware returns 0 from an empty FIFO
    }
    const uint32_t value = st.rxFifo.front();
    st.rxFifo.pop_front();
    return value;
}

bool pio_sm_is_rx_fifo_empty(const PIO pio, const uint sm)
{
    return smOf(pio, sm).rxFifo.empty();
}

uint pio_sm_get_tx_fifo_level(const PIO pio, const uint sm)
{
    // Polled until the state machine took words (timer.cpp pioTxSend()): with the busy wait model the time
    // moves on as for a time read, so the scheduled take over of the pairs can happen.
    if (!smOf(pio, sm).txFifo.empty())
    {
        readTime();
    }
    return static_cast<uint>(smOf(pio, sm).txFifo.size());
}

void pio_sm_clear_fifos(const PIO pio, const uint sm)
{
    PioSm& st = smOf(pio, sm);
    st.rxFifo.clear();
    st.txFifo.clear();
    ++st.commandToken;
    st.pendingPairs = 0;
}

int dma_claim_unused_channel(const bool required)
{
    for (uint ch = 0; ch < NUM_DMA_CHANNELS; ++ch)
    {
        if (!s.dma[ch].claimed)
        {
            s.dma[ch] = DmaChannel{};
            s.dma[ch].claimed = true;
            return static_cast<int>(ch);
        }
    }
    if (required)
    {
        throw std::runtime_error("pico_sim: no free DMA channel");
    }
    return -1;
}

void dma_channel_unclaim(const uint channel)
{
    s.dma[channel] = DmaChannel{};
}

dma_channel_config dma_channel_get_default_config(const uint channel)
{
    dma_channel_config c = {};
    c.size = DMA_SIZE_32;
    c.readIncrement = true;
    c.writeIncrement = false;
    c.dreq = DREQ_FORCE;
    c.chainTo = channel;
    return c;
}

dma_channel_config dma_get_channel_config(const uint channel)
{
    return s.dma[channel].config;
}

void channel_config_set_transfer_data_size(dma_channel_config* c, const dma_channel_transfer_size_t size)
{
    c->size = size;
}

void channel_config_set_read_increment(dma_channel_config* c, const bool incr)
{
    c->readIncrement = incr;
}

void channel_config_set_write_increment(dma_channel_config* c, const bool incr)
{
    c->writeIncrement = incr;
}

void channel_config_set_dreq(dma_channel_config* c, const uint dreq)
{
    c->dreq = dreq;
}

void channel_config_set_chain_to(dma_channel_config* c, const uint chain_to)
{
    c->chainTo = chain_to;
}

void channel_config_set_high_priority(dma_channel_config* c, const bool high_priority)
{
    c->highPriority = high_priority;
}

void dma_channel_configure(const uint channel, const dma_channel_config* config, volatile void* write_addr,
                           const volatile void* read_addr, const uint transfer_count, const bool trigger)
{
    DmaChannel& c = s.dma[channel];
    c.config = *config;
    c.writeAddr = write_addr;
    c.readAddr = read_addr;
    c.reload = transfer_count;
    if (trigger)
    {
        dma_channel_start(channel);
    }
}

void dma_channel_set_config(const uint channel, const dma_channel_config* config, const bool trigger)
{
    s.dma[channel].config = *config;
    if (trigger)
    {
        dma_channel_start(channel);
    }
}

void dma_channel_start(const uint channel)
{
    DmaChannel& c = s.dma[channel];
    c.busy = true;
    c.remaining = c.reload;
    dmaService();
}

void dma_channel_cleanup(const uint channel)
{
    DmaChannel& c = s.dma[channel];
    c.irq0Enabled = false;
    c.irq1Enabled = false;
    c.busy = false;
    s.dmaInts0 &= ~(1u << channel);
    s.dmaInts1 &= ~(1u << channel);
}

void dma_channel_set_irq0_enabled(const uint channel, const bool enabled)
{
    s.dma[channel].irq0Enabled = enabled;
    deliverPending();
}

void dma_channel_acknowledge_irq0(const uint channel)
{
    s.dmaInts0 &= ~(1u << channel);
}

bool dma_channel_get_irq0_status(const uint channel)
{
    return (s.dmaInts0 & (1u << channel)) != 0 && s.dma[channel].irq0Enabled;
}

void dma_channel_set_irq1_enabled(const uint channel, const bool enabled)
{
    s.dma[channel].irq1Enabled = enabled;
    deliverPending();
}

void dma_channel_acknowledge_irq1(const uint channel)
{
    s.dmaInts1 &= ~(1u << channel);
}

bool dma_channel_get_irq1_status(const uint channel)
{
    return (s.dmaInts1 & (1u << channel)) != 0 && s.dma[channel].irq1Enabled;
}

// ---- simulation control ----
namespace sim
{

    void setWfiSpuriousReturns(const uint32_t count)
    {
        s.wfiSpuriousReturns = count;
    }

    void setGpioIrqEnableHook(std::function<void(uint gpio, bool enabled)> hook)
    {
        s.gpioIrqEnableHook = std::move(hook);
    }

    void setInterruptBoundaryHook(std::function<void(InterruptBoundary)> hook)
    {
        s.interruptBoundaryHook = std::move(hook);
    }

    void reset(const uint64_t startUs)
    {
        s = State{};
        s.nowUs = startUs;
        for (auto& pad: sim_pads_bank0_hw.io)
        {
            pad = PADS_BANK0_GPIO0_ISO_BITS; // after reset: input buffer off, isolation latched (datasheet 9.3)
        }
        s.alarms[DefaultPoolAlarm].claimed = true; // runtime_init_default_alarm_pool() before main()
        for (auto& prio: s.irqPrio)
        {
            prio = 0x80; // PICO_DEFAULT_IRQ_PRIORITY
        }
    }

    uint64_t now()
    {
        return s.nowUs;
    }

    void advance(const uint64_t us)
    {
        runUntil(s.nowUs + us);
    }

    void runUntil(const uint64_t endUs)
    {
        if (endUs < s.nowUs)
        {
            throw std::logic_error("pico_sim: time must not run backwards");
        }
        processUntil(endUs, false);
        deliverPending();
        setNow(endUs);
    }

    void setAlarmLatency(const uint32_t us)
    {
        s.alarmLatencyUs = us;
    }

    void fallingEdge(const uint gpio)
    {
        s.latched[gpio] |= GPIO_IRQ_EDGE_FALL;
        pioFallingEdge(gpio);
        deliverPending();
    }

    const std::vector<PinEvent>& pinLog(const uint gpio)
    {
        return s.log[gpio];
    }

    bool pinLevel(const uint gpio)
    {
        return s.level[gpio];
    }

    uint32_t alarmIrqCount()
    {
        return s.alarmIrqs;
    }

    bool alarmArmed(const uint alarm_num)
    {
        return s.alarms[alarm_num].armed;
    }

    bool interruptsEnabled()
    {
        return s.globalEnabled;
    }

    bool insideInterrupt()
    {
        return insideIsr() != 0;
    }

    uint8_t irqPriority(const uint num)
    {
        return s.irqPrio[num];
    }

    void setBusyWaitAdvance(const bool enabled)
    {
        s.busyWaitAdvance = enabled;
    }

    void at(const uint64_t atUs, std::function<void()> fn)
    {
        schedule(atUs, false, std::move(fn));
    }

    void atHardware(const uint64_t atUs, std::function<void()> fn)
    {
        if (atUs < s.nowUs)
        {
            throw std::logic_error("pico_sim: hardware event in the past");
        }
        schedule(atUs, true, std::move(fn));
    }

    void onPinChange(const uint gpio, std::function<void(bool level)> fn)
    {
        s.pinObservers.emplace_back(gpio, std::move(fn));
    }

    void onPinDirection(const uint gpio, std::function<void(bool output)> fn)
    {
        s.directionObservers.emplace_back(gpio, std::move(fn));
    }

    void setInputModel(const uint gpio, std::function<bool()> fn)
    {
        s.inputModel[gpio] = std::move(fn);
    }

    void connectBus(const uint txPin, const uint rxPin, const uint32_t echoDelayUs)
    {
        Line line;
        line.tx = txPin;
        line.rx = rxPin;
        line.echoDelayUs = echoDelayUs;
        if (s.lines.empty())
        {
            s.lines.push_back(line);
        }
        else
        {
            s.lines[0] = line;
        }
        s.level[rxPin] = true; // idle bus
    }

    uint connectLine(const uint txPin, const uint rxPin, const uint32_t echoDelayUs)
    {
        if (s.lines.empty())
        {
            throw std::logic_error("pico_sim: connectBus() first, it is line 0");
        }
        Line line;
        line.tx = txPin;
        line.rx = rxPin;
        line.echoDelayUs = echoDelayUs;
        s.lines.push_back(line);
        s.level[rxPin] = true; // idle bus
        return static_cast<uint>(s.lines.size() - 1);
    }

    void remoteLow(const uint line, const uint64_t startUs, const uint32_t durationUs)
    {
        if (line >= s.lines.size())
        {
            throw std::logic_error("pico_sim: no such line");
        }
        schedule(startUs, true,
                 [line]()
                 {
                     ++s.lines[line].remoteLows;
                     updateBus(line);
                 });
        schedule(startUs + durationUs, true,
                 [line]()
                 {
                     --s.lines[line].remoteLows;
                     updateBus(line);
                 });
    }

    void remoteLow(const uint64_t startUs, const uint32_t durationUs)
    {
        remoteLow(0, startUs, durationUs);
    }

    void invertLineRx(const uint line)
    {
        if (line >= s.lines.size())
        {
            throw std::logic_error("pico_sim: no such line");
        }
        Line& l = s.lines[line];
        l.rxInverted = true;
        s.level[l.rx] = l.busLow; // the pad is HIGH while the bus is low
    }

    const std::vector<PinEvent>& busLog(const uint line)
    {
        if (line >= s.lines.size())
        {
            throw std::logic_error("pico_sim: no such line");
        }
        return s.lines[line].log;
    }

    const std::vector<PinEvent>& busLog()
    {
        return busLog(0);
    }

    bool pioSmClaimed(const uint sm)
    {
        return pioSmClaimed(pio0, sm);
    }

    bool pioSmClaimed(const PIO pio, const uint sm)
    {
        return smOf(pio, sm).claimed;
    }

    bool pioSmEnabled(const PIO pio, const uint sm)
    {
        return smOf(pio, sm).enabled;
    }

    uint pioSmInPin(const PIO pio, const uint sm)
    {
        return smOf(pio, sm).config.inBase;
    }

    uint pioSmOutPin(const PIO pio, const uint sm)
    {
        return smOf(pio, sm).config.outBase;
    }

    uint32_t pioProgramWordsUsed(const PIO pio)
    {
        const uint32_t used = s.pios[blockOf(pio)].memoryUsed;
        uint32_t count = 0;
        for (uint32_t i = 0; i < PIO_INSTRUCTION_COUNT; ++i)
        {
            if (used & (1u << i))
            {
                ++count;
            }
        }
        return count;
    }

    uint dmaChannelDreq(const uint channel)
    {
        return s.dma[channel].config.dreq;
    }

    bool dmaChannelIrq0Enabled(const uint channel)
    {
        return s.dma[channel].irq0Enabled;
    }

    bool dmaChannelIrq1Enabled(const uint channel)
    {
        return s.dma[channel].irq1Enabled;
    }

    irq_handler_t irqHandler(const uint num)
    {
        return s.vector[num];
    }

    bool pioSmEnabled(const uint sm)
    {
        return pioSmEnabled(pio0, sm);
    }

    uint32_t pioSmStarts(const uint sm)
    {
        return smOf(pio0, sm).starts;
    }

    void pioSmHalt(const uint sm)
    {
        smOf(pio0, sm).halted = true;
    }

    void pioSmWrongConfirmation(const uint sm)
    {
        smOf(pio0, sm).wrongConfirm = true;
    }

    void stallNextPioPut(const uint32_t us)
    {
        s.pioPutStallUs = us;
    }

    const std::vector<PioPut>& pioPutLog(const uint sm)
    {
        return s.pios[0].puts[sm];
    }

    uint32_t pioProgramWordsUsed()
    {
        return pioProgramWordsUsed(pio0);
    }

    bool dmaChannelClaimed(const uint channel)
    {
        return s.dma[channel].claimed;
    }

    void setSysClockHz(const uint32_t hz)
    {
        s.sysClockHz = hz;
    }

} // namespace sim

void gpio_set_dir(const uint gpio, const bool output)
{
    ++s.gpioCalls;
    ++s.config[gpio].calls;
    const bool changed = (s.config[gpio].output != output);
    s.config[gpio].output = output;
    if (changed)
    {
        for (const auto& o: s.directionObservers)
        {
            if (o.first == gpio)
            {
                o.second(output);
            }
        }
    }
}
void gpio_set_pulls(const uint gpio, const bool up, const bool down)
{
    ++s.gpioCalls;
    ++s.config[gpio].calls;
    s.config[gpio].pullUp = up;
    s.config[gpio].pullDown = down;
}
void gpio_disable_pulls(const uint gpio)
{
    gpio_set_pulls(gpio, false, false);
}
void gpio_set_input_enabled(const uint gpio, const bool enabled)
{
    ++s.gpioCalls;
    ++s.config[gpio].calls;
    s.config[gpio].inputEnabled = enabled;
    if (enabled)
    {
        sim_pads_bank0_hw.io[gpio] = sim_pads_bank0_hw.io[gpio] | PADS_BANK0_GPIO0_IE_BITS;
    }
    else
    {
        hw_clear_bits(&sim_pads_bank0_hw.io[gpio], PADS_BANK0_GPIO0_IE_BITS);
    }
}
uint32_t time_us_32()
{
    return static_cast<uint32_t>(time_us_64());
}
namespace sim
{
    const PinConfig& pinConfig(const uint gpio)
    {
        return s.config[gpio];
    }
    uint32_t pinIrqEvents(const uint gpio)
    {
        return s.enabledEvents[gpio];
    }
    uint32_t gpioCalls()
    {
        return s.gpioCalls;
    }
} // namespace sim
