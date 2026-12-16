/*
 * Counts the calls of a user EEPROM backend in the emulated bus interrupt
 *
 * On the device the bus interrupt reads only RAM: with the SPI EEPROM or the store as backend of the user EEPROM a
 * read in the interrupt would break into a transfer or a flash step of the foreground. On the host the interrupt is
 * a call of Bus::timerInterruptHandler(). busTimerInterrupt() makes this call inside a BusIrqScope, and a
 * BusIrqBackend counts the calls of its backend interface inside such a scope.
 *
 * Scope: busTimerInterrupt() makes every call of Bus::timerInterruptHandler() in test/lib-test-cases and in the
 * table driven tests (test/sblib/src/protocol.cpp). Bus::handleTelegram() is called directly only inside a
 * BusIrqScope (test_bus_receive_group_copy.cpp, test_bus_receive_no_pointer.cpp, test_bus_receive_systemb.cpp).
 * Outside of a scope, and so counted as foreground, is only test/rp2350-host/src/test_bus.cpp, a test program of
 * its own without a BusIrqBackend.
 * test/sblib/src/wrapper.cc also calls the handler, but isn't built (commented out in sblib-test.cmake).
 *
 * Limit: a BusIrqBackend counts the calls of the backend interface (UserEepromBackend), not what the backend does
 * below it, e.g. a read of the emulated flash or a FlashGuard::pauseForFlash(). The SPI EEPROM has counters of its
 * own in the emulated chip (SpiEepromEmulator::transactions, busBytes). A BusIrqMapper counts the calls of a
 * MemMapper the same way.
 *
 * Include it after protocol.h, which opens the private members of the bus and the bcu classes.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_BUS_IRQ_PROBE_H_
#define SBLIB_TEST_BUS_IRQ_PROBE_H_

#include <sblib/eib/bus.h>
#include <sblib/mem_mapper.h>

#include <cstdint>
#include <functional>
#include <utility>

/** Marks the emulated bus interrupt for its lifetime, also nested */
class BusIrqScope
{
public:
    BusIrqScope()
    {
        depth++;
    }
    ~BusIrqScope()
    {
        depth--;
    }
    BusIrqScope(const BusIrqScope&) = delete;
    BusIrqScope& operator=(const BusIrqScope&) = delete;

    /** @return true inside the emulated bus interrupt */
    static bool active()
    {
        return depth != 0;
    }

private:
    static inline uint32_t depth = 0;
};

/** Runs the timer interrupt handler of @p bus like the interrupt does, inside a @ref BusIrqScope */
inline void busTimerInterrupt(Bus& bus)
{
    const BusIrqScope interrupt;
    bus.timerInterruptHandler();
}

/** Calls of each function of the backend interface */
struct BackendCalls
{
    uint32_t begin = 0;
    uint32_t read = 0;
    uint32_t write = 0;
    uint32_t flush = 0;
    uint32_t busy = 0;
    uint32_t loop = 0;

    [[nodiscard]] uint32_t total() const
    {
        return begin + read + write + flush + busy + loop;
    }
};

/** The backend @p Backend, unchanged, it only counts the calls of its interface inside a @ref BusIrqScope */
template<class Backend>
class BusIrqBackend : public Backend
{
public:
    template<class... Args>
    explicit BusIrqBackend(Args&&... args)
        : Backend(std::forward<Args>(args)...)
    {
    }

    void begin() override
    {
        count(irqCalls.begin);
        Backend::begin();
    }

    void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
    {
        count(irqCalls.read);
        interruptForegroundRead();
        Backend::read(offset, buffer, length);
    }

    bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
    {
        count(irqCalls.write);
        return Backend::write(offset, buffer, length);
    }

    bool flush() override
    {
        count(irqCalls.flush);
        return Backend::flush();
    }

    [[nodiscard]] bool busy() const override
    {
        count(irqCalls.busy);
        return Backend::busy();
    }

    void loop() override
    {
        count(irqCalls.loop);
        Backend::loop();
    }

    mutable BackendCalls irqCalls; //!< calls inside the emulated bus interrupt

    /**
     * Called by each read() outside of a BusIrqScope, before the backend reads: a test lets the bus interrupt come
     * in between, e.g. while the foreground reads the address table for its RAM copy. Not called again while it runs.
     */
    std::function<void()> beforeForegroundRead;

private:
    void interruptForegroundRead() const
    {
        if (BusIrqScope::active() || !beforeForegroundRead || interrupting)
        {
            return;
        }
        interrupting = true;
        beforeForegroundRead();
        interrupting = false;
    }

    mutable bool interrupting = false; //!< beforeForegroundRead runs

    static void count(uint32_t& calls)
    {
        if (BusIrqScope::active())
        {
            calls++;
        }
    }
};

/** Calls of each virtual function of the MemMapper */
struct MapperCalls
{
    uint32_t isMapped = 0;
    uint32_t isMappedRange = 0;
    uint32_t read = 0;
    uint32_t write = 0;

    [[nodiscard]] uint32_t total() const { return isMapped + isMappedRange + read + write; }
};

/**
 * A MemMapper, unchanged, it only counts the calls of its virtual functions inside a @ref BusIrqScope.
 * Limit: the other functions of the MemMapper (getUInt8() and the like) aren't virtual and aren't counted; the bcu
 * reaches the MemMapper only through the counted ones (BCU2::readUserMemory(), BcuDefault::processApciMemory...).
 */
class BusIrqMapper : public MemMapper
{
public:
    using MemMapper::MemMapper;

    Error writeMemPtr(const uint32_t virtAddress, uint8_t* data, const uint32_t length) override
    {
        count(irqCalls.write);
        return MemMapper::writeMemPtr(virtAddress, data, length);
    }

    Error readMemPtr(const uint32_t virtAddress, uint8_t* data, const uint32_t length, const bool forceFlash) override
    {
        count(irqCalls.read);
        return MemMapper::readMemPtr(virtAddress, data, length, forceFlash);
    }

    bool isMapped(const uint32_t virtAddress) override
    {
        count(irqCalls.isMapped);
        return MemMapper::isMapped(virtAddress);
    }

    bool isMappedRange(const uint32_t virtStartAddress, const uint32_t virtEndAddress) override
    {
        count(irqCalls.isMappedRange);
        return MemMapper::isMappedRange(virtStartAddress, virtEndAddress);
    }

    MapperCalls irqCalls; //!< calls inside the emulated bus interrupt

private:
    static void count(uint32_t& calls)
    {
        if (BusIrqScope::active())
        {
            calls++;
        }
    }
};

#endif /* SBLIB_TEST_BUS_IRQ_PROBE_H_ */
