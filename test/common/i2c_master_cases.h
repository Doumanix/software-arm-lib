/**
 * Shared behaviour cases of the I2C master (sblib/inc/sblib/i2c_master.h) for all transports
 *
 * Each case describes a call (write, read, writeRead, recoverBus, with or without the error handling of the
 * ...WithRetry() functions), what the slave and the bus do in each transfer attempt and in the recovery, and the
 * expected outcome per MCU: result, transfers started, recovery runs, clock pulses, STOP at the end. The cases do not
 * name a model. Each host test target has an adapter that turns a case into the scenario of its model and returns an
 * Observed:
 *  - LPC111x: test/lib-test-cases/src/test_i2c_master.cpp, status codes for cpu-emu/i2c_bus_model.h
 *  - RP2350:  test/rp2350-host/src/test_i2c_master.cpp, replies and line levels of sim/hardware/i2c.h
 * The header lies in test/common because both targets use it and neither owns it.
 *
 * A case is written with named setters on top of default values (C++17, no designated initializers), for example
 * Case("write two bytes").write(2).bus(Bus::Ack).expect(...). Each case has one expectation for both MCUs, expect().
 * Where a transport differs, lpcOnly() or rpOnly() replaces it for that MCU. Each expectation names its source (the
 * Src... strings below) in the manuals:
 *  - UM10204  I2C-bus specification and user manual, Rev. 7.0, 1 October 2021: 3.1.4 START and STOP conditions,
 *             3.1.6 ACK and NACK, 3.1.8 arbitration, 3.1.9 clock stretching, 3.1.10 target address and R/W bit
 *             (Figure 13 combined format with repeated START), 3.1.16 bus clear
 *  - UM10398  LPC111x user manual, Rev. 12.4: chapter 15, Table 236 (master transmitter), Table 237 (master
 *             receiver), Table 242 (bus error), 15.10.6.3 forced access (Fig 59), 15.10.6.4 obstructed bus (Fig 60)
 *  - DS       RP2350 datasheet (RP-008373-DS-3): 12.2.5.2 combined formats, 12.2.7 RESTART and STOP generation,
 *             12.2.8 arbitration, 12.2.13.1 bus clear, 12.2.17 registers IC_TX_ABRT_SOURCE and IC_STATUS
 *  - SDK      Pico SDK 2.2.0 hardware_i2c, functions i2c_write_blocking_until() and i2c_read_blocking_until()
 * Where no manual prescribes the behaviour, the source says "driver decision, i2c_master.h": the result follows from
 * the choices documented in sblib/inc/sblib/i2c_master.h (time limit, parameter checks, error handling).
 * A case that a model cannot show is marked as not mappable, with the reason.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_COMMON_I2C_MASTER_CASES_H_
#define SBLIB_TEST_COMMON_I2C_MASTER_CASES_H_

#include "sblib/i2c_master.h"
#include <catch.hpp>
#include <cstdint>

namespace i2c_master_cases
{
    /// 7-bit address of the slave in all cases
    constexpr uint8_t SlaveAddress = 0x23;

    /// Bytes the master sends (the first txLength of them)
    constexpr uint8_t TxBytes[]{0x01, 0x10, 0x7E};

    /// Bytes the slave sends on a read (the first rxLength of them)
    constexpr uint8_t RxBytes[]{0xAB, 0xCD, 0x5A};

    /// SDA is never released by the slave
    constexpr uint32_t Never = UINT32_MAX;

    /// Most transfer attempts of a case: the first one and the one more attempt of the error handling, and one
    /// attempt more that must not happen
    constexpr uint32_t MaxAttempts = 3;

    enum class Call : uint8_t
    {
        Write,
        Read,
        WriteRead,
        RecoverBus,
    };

    /**
     * @brief What the slave and the bus do in one transfer attempt.
     */
    enum class Bus : uint8_t
    {
        None,             //!< no further attempt is prepared
        Ack,              //!< address and every byte acknowledged, the slave sends RxBytes
        AddressNak,       //!< the first address (SLA+W, or SLA+R of read()) is not acknowledged
        ReadAddressNak,   //!< writeRead(): the bytes are acknowledged, the SLA+R after the repeated START is not
        DataNak,          //!< the byte nakAt of the bytes to send is not acknowledged
        SclStretched,     //!< after the first address the slave holds SCL low beyond the time limit
        SclStretchedRead, //!< writeRead(): after the SLA+R the slave holds SCL low beyond the time limit
        ArbitrationLost,  //!< another master wins the bus during the first address
        BusError,         //!< after the first address the bus is disturbed: the LPC111x controller sees an illegal
                          //!< START or STOP; on the RP2350 the transfer aborts and a slave holds SDA low after the
                          //!< STOP (until sdaReleasedAfter recovery pulses, 0: never)
        BusBusy,          //!< the bus is busy, no START is possible until the master forces it; then as Ack
    };

    /**
     * @brief STOP on the bus at the end of the call.
     */
    enum class Stop : uint8_t
    {
        No,
        Yes,
        Unchecked, //!< the model has no line level for it; the reason is in the source of the expectation
    };

    /**
     * @brief Expected outcome of a case on one MCU: the result and its source, the rest by the setters (default:
     *        no transfer, no recovery, no pulse, no STOP, no repeated START).
     */
    struct Expect
    {
        bool mapped = true;                           //!< false: the model cannot show the case, source holds why
        I2cMasterResult result = I2cMasterResult::Ok; //!< return value of the call
        uint32_t attempts = 0;                        //!< transfers started with a START (0: no bus access)
        uint32_t recoveries = 0;                      //!< recoverBus() runs of the error handling (not recoverBus())
        uint32_t pulses = 0;                          //!< SCL pulses of all recovery runs
        Stop stop = Stop::No;                         //!< STOP at the end of the call
        bool repeatedStart = false;                   //!< a repeated START was sent
        const char* source;                           //!< source of the expectation, or why the case cannot be shown

        constexpr Expect(const I2cMasterResult expectedResult, const char* sourceText) :
            result(expectedResult),
            source(sourceText)
        {}

        constexpr Expect transfers(const uint32_t count) const { return with(&Expect::attempts, count); }
        constexpr Expect recoveryRuns(const uint32_t count) const { return with(&Expect::recoveries, count); }
        constexpr Expect clockPulses(const uint32_t count) const { return with(&Expect::pulses, count); }
        constexpr Expect withStop() const { return with(&Expect::stop, Stop::Yes); }
        constexpr Expect withRepeatedStart() const { return with(&Expect::repeatedStart, true); }

        /// @return A copy with one field set, for the setters above.
        template<typename T>
        constexpr Expect with(T Expect::*field, const T value) const
        {
            Expect e = *this;
            e.*field = value;
            return e;
        }
    };

    /// Case the model cannot show
    constexpr Expect notMappable(const char* reason)
    {
        Expect e(I2cMasterResult::Ok, reason);
        e.mapped = false;
        e.stop = Stop::Unchecked;
        return e;
    }

    /**
     * @brief One shared case: the name and the setters below, see the file comment. Parameters as in the call;
     *        txLength/rxLength 0 without noTxBuffer()/noRxBuffer() still pass a buffer.
     */
    struct Case
    {
        const char* name;
        Call call = Call::Write;
        bool withRetry = false;                            //!< writeWithRetry(), readWithRetry(), writeReadWithRetry()
        bool initialized = true;                           //!< init() called before
        uint8_t address = SlaveAddress;
        uint32_t txLength = 0;
        uint32_t rxLength = 0;
        bool txNull = false;                               //!< nullptr instead of the bytes to send
        bool rxNull = false;                               //!< nullptr instead of the receive buffer
        uint32_t timeoutMs = I2cMaster::DefaultTimeoutMs;
        Bus attempts[MaxAttempts]{};                       //!< bus per transfer attempt, Bus::None after the last one
        uint32_t nakAt = 0;                                //!< Bus::DataNak: index of the byte that is not acknowledged
        uint32_t sdaReleasedAfter = 0;                     //!< the slave holds SDA low until this many recovery pulses
        bool sclHeld = false;                              //!< the slave holds SCL low during the recovery
        bool endsAtLimit = false;                          //!< a Timeout ends right at the time limit
        Expect expected{I2cMasterResult::Ok, ""};          //!< both MCUs, unless replaced below
        bool lpcDiffers = false;
        Expect lpcExpected{I2cMasterResult::Ok, ""};       //!< LPC111x transport, if lpcDiffers
        bool rpDiffers = false;
        Expect rpExpected{I2cMasterResult::Ok, ""};        //!< RP2350 transport, if rpDiffers

        constexpr explicit Case(const char* caseName) :
            name(caseName)
        {}

        constexpr Case write(const uint32_t length) const
        {
            return with(&Case::call, Call::Write).with(&Case::txLength, length);
        }

        constexpr Case read(const uint32_t length) const
        {
            return with(&Case::call, Call::Read).with(&Case::rxLength, length);
        }

        constexpr Case writeRead(const uint32_t sendLength, const uint32_t receiveLength) const
        {
            return with(&Case::call, Call::WriteRead).with(&Case::txLength, sendLength)
                    .with(&Case::rxLength, receiveLength);
        }

        constexpr Case recoverBus() const { return with(&Case::call, Call::RecoverBus); }
        constexpr Case retry() const { return with(&Case::withRetry, true); }
        constexpr Case notInitialized() const { return with(&Case::initialized, false); }
        constexpr Case to(const uint8_t slaveAddress) const { return with(&Case::address, slaveAddress); }
        constexpr Case noTxBuffer() const { return with(&Case::txNull, true); }
        constexpr Case noRxBuffer() const { return with(&Case::rxNull, true); }
        constexpr Case limit(const uint32_t ms) const { return with(&Case::timeoutMs, ms); }
        constexpr Case nakOnByte(const uint32_t index) const { return with(&Case::nakAt, index); }
        /// The slave holds SDA low until this many recovery pulses (Never: held)
        constexpr Case sdaHeldFor(const uint32_t pulses) const { return with(&Case::sdaReleasedAfter, pulses); }
        constexpr Case sclHeldLow() const { return with(&Case::sclHeld, true); }
        constexpr Case timeoutAtLimit() const { return with(&Case::endsAtLimit, true); }
        constexpr Case expect(const Expect& e) const { return with(&Case::expected, e); }

        constexpr Case lpcOnly(const Expect& e) const
        {
            return with(&Case::lpcDiffers, true).with(&Case::lpcExpected, e);
        }

        constexpr Case rpOnly(const Expect& e) const
        {
            return with(&Case::rpDiffers, true).with(&Case::rpExpected, e);
        }

        /// Bus of the first, second and third transfer attempt
        constexpr Case bus(const Bus first, const Bus second = Bus::None, const Bus third = Bus::None) const
        {
            Case c = *this;
            c.attempts[0] = first;
            c.attempts[1] = second;
            c.attempts[2] = third;
            return c;
        }

        /// @return A copy with one field set, for the setters above.
        template<typename T>
        constexpr Case with(T Case::*field, const T value) const
        {
            Case c = *this;
            c.*field = value;
            return c;
        }

        /// @return Expectation for the LPC111x transport.
        constexpr const Expect& lpc() const
        {
            if (lpcDiffers)
            {
                return lpcExpected;
            }
            return expected;
        }

        /// @return Expectation for the RP2350 transport.
        constexpr const Expect& rp() const
        {
            if (rpDiffers)
            {
                return rpExpected;
            }
            return expected;
        }
    };

    using R = I2cMasterResult;
    constexpr uint32_t Limit = 20; //!< time limit of the cases with a stall, as in the tests of the LPC111x

    // Sources of the expectations, see the file comment
    constexpr const char* SrcOk = "UM10204 3.1.10, Figure 9: transfer ends with a STOP; UM10398 Table 236 0x28, "
                                  "Table 237 0x58: STOP; SDK: return value = length";
    constexpr const char* SrcWriteRead = "UM10204 3.1.10, Figure 13: repeated START, SLA+R; UM10398 Table 236 0x28 "
                                         "STA, Table 237 0x10; DS 12.2.5.2, 12.2.7 RESTART";
    constexpr const char* SrcAddressNak = "UM10204 3.1.6: NACK, STOP; UM10398 Table 236 0x20, Table 237 0x48: STOP; "
                                          "DS 12.2.17 ABRT_7B_ADDR_NOACK; SDK: PICO_ERROR_GENERIC";
    constexpr const char* SrcDataNak = "UM10204 3.1.6: NACK, STOP; UM10398 Table 236 0x30: STOP; DS 12.2.17 "
                                       "ABRT_TXDATA_NOACK; SDK i2c_write_blocking_until(): bytes sent";
    constexpr const char* SrcTimeout = "UM10204 3.1.9: clock stretching without limit; Timeout at the limit, reset "
                                       "without STOP: driver decision, i2c_master.h";
    constexpr const char* SrcAddressMax = "UM10204 3.1.10: 7-bit address; reserved addresses (3.1.12) not checked: "
                                          "driver decision, i2c_master.h";
    constexpr const char* SrcInvalid = "driver decision, i2c_master.h: InvalidParameter for address, buffer, length 0 "
                                       "and limit below MinTimeoutMs";
    constexpr const char* SrcNotInitialized = "driver decision, i2c_master.h: InvalidParameter if not initialized";
    constexpr const char* SrcRetry = "driver decision, i2c_master.h: Timeout/BusError -> recoverBus() once, one more "
                                     "attempt";
    constexpr const char* SrcRetryNak = "driver decision, i2c_master.h: AddressNak/DataNak no further attempt";
    constexpr const char* SrcRecovery = "DS 12.2.13.1 steps 1 and 2: up to nine pulses, then STOP; UM10398 "
                                        "15.10.6.4, Fig 60; UM10204 3.1.16, 3.1.4";
    constexpr const char* SrcRecoveryNoStop = "DS 12.2.13.1 step 3, UM10204 3.1.16: SDA low after nine pulses, no "
                                              "STOP; SCL held: UM10398 15.10.6.4, DS 12.2.13.2; BusError/Timeout: "
                                              "driver decision, i2c_master.h";

    constexpr const char* SrcArbitrationLpc = "UM10204 3.1.8; UM10398 Table 236/237 0x38: bus released, no STOP -> "
                                              "ArbitrationLost";
    constexpr const char* SrcArbitrationRp = "DS 12.2.8, 12.2.17 ARB_LOST; SDK: every abort PICO_ERROR_GENERIC, STOP "
                                             "after it; AddressNak: driver decision, i2c_master.h";
    constexpr const char* SrcArbitrationRetryLpc = "driver decision, i2c_master.h: ArbitrationLost one more attempt, "
                                                   "no recovery";
    constexpr const char* SrcArbitrationRetryRp = "driver decision, i2c_master.h: AddressNak, no further attempt";
    constexpr const char* SrcBusErrorLpc = "UM10398 Table 242 0x00, 15.10.6.5: STO set, SI cleared, no STOP on the "
                                           "bus -> BusError";
    constexpr const char* SrcBusErrorRp = "SDK: PICO_ERROR_GENERIC, STOP; DS 12.2.17 IC_STATUS MST_ACTIVITY 0 and "
                                          "SDA low -> BusError: driver decision, i2c_master.h";
    constexpr const char* SrcSdaHeldLpc = "not mappable: the LPC model ends every STOP, it has no line a slave can "
                                          "hold (cpu-emu/i2c_bus_model.h)";
    constexpr const char* SrcSdaHeldRp = "UM10204 3.1.4: no STOP while a slave holds SDA; Timeout: driver decision, "
                                         "i2c_master.h (behaviour of the controller not in DS 12.2)";
    constexpr const char* SrcForcedLpc = "UM10398 15.10.6.3, Fig 59: forced access, then the transfer; after half "
                                         "the limit: driver decision, i2c_master.h";
    constexpr const char* SrcForcedRp = "not mappable: the RP2350 transport has no forced access (i2c_master.h), the "
                                        "model has no busy bus";

    // Expectations of the invalid calls
    constexpr Expect Invalid{R::InvalidParameter, SrcInvalid};
    constexpr Expect NotInitialized{R::InvalidParameter, SrcNotInitialized};
    constexpr uint32_t BelowMin = I2cMaster::MinTimeoutMs - 1; //!< the largest limit that is too small

    /// The shared cases
    inline const Case Cases[]{
        // ---- successful transfers ----
        Case("write two bytes").write(2).bus(Bus::Ack).expect(Expect(R::Ok, SrcOk).transfers(1).withStop()),
        Case("read two bytes").read(2).bus(Bus::Ack).expect(Expect(R::Ok, SrcOk).transfers(1).withStop()),
        Case("read one byte").read(1).bus(Bus::Ack).expect(Expect(R::Ok, SrcOk).transfers(1).withStop()),
        Case("writeRead with repeated START").writeRead(1, 2).bus(Bus::Ack)
                .expect(Expect(R::Ok, SrcWriteRead).transfers(1).withStop().withRepeatedStart()),
        Case("write to the highest address").write(1).to(0x7F).bus(Bus::Ack)
                .expect(Expect(R::Ok, SrcAddressMax).transfers(1).withStop()),

        // ---- NOT ACK ----
        Case("write: address NAK").write(2).bus(Bus::AddressNak)
                .expect(Expect(R::AddressNak, SrcAddressNak).transfers(1).withStop()),
        Case("read: address NAK").read(2).bus(Bus::AddressNak)
                .expect(Expect(R::AddressNak, SrcAddressNak).transfers(1).withStop()),
        Case("writeRead: address NAK on SLA+W").writeRead(1, 2).bus(Bus::AddressNak)
                .expect(Expect(R::AddressNak, SrcAddressNak).transfers(1).withStop()),
        Case("writeRead: address NAK on SLA+R").writeRead(1, 2).bus(Bus::ReadAddressNak)
                .expect(Expect(R::AddressNak, SrcAddressNak).transfers(1).withStop().withRepeatedStart()),
        Case("write: data NAK on the second byte").write(3).bus(Bus::DataNak).nakOnByte(1)
                .expect(Expect(R::DataNak, SrcDataNak).transfers(1).withStop()),
        Case("write: data NAK on the first byte").write(3).bus(Bus::DataNak).nakOnByte(0)
                .expect(Expect(R::DataNak, SrcDataNak).transfers(1).withStop()),
        Case("writeRead: data NAK, no read").writeRead(1, 2).bus(Bus::DataNak).nakOnByte(0)
                .expect(Expect(R::DataNak, SrcDataNak).transfers(1).withStop()),

        // ---- time limit ----
        Case("write: SCL stretched beyond the limit").write(1).limit(Limit).bus(Bus::SclStretched).timeoutAtLimit()
                .expect(Expect(R::Timeout, SrcTimeout).transfers(1)),
        Case("write: SCL stretched, smallest limit").write(1).limit(I2cMaster::MinTimeoutMs).bus(Bus::SclStretched)
                .timeoutAtLimit().expect(Expect(R::Timeout, SrcTimeout).transfers(1)),
        Case("read: SCL stretched beyond the limit").read(2).limit(Limit).bus(Bus::SclStretched).timeoutAtLimit()
                .expect(Expect(R::Timeout, SrcTimeout).transfers(1)),
        Case("writeRead: SCL stretched in the read").writeRead(1, 2).limit(Limit).bus(Bus::SclStretchedRead)
                .timeoutAtLimit().expect(Expect(R::Timeout, SrcTimeout).transfers(1).withRepeatedStart()),

        // ---- bus error, arbitration, busy bus ----
        Case("write: bus error").write(1).bus(Bus::BusError)
                .expect(Expect(R::BusError, SrcBusErrorLpc).transfers(1))
                .rpOnly(Expect(R::BusError, SrcBusErrorRp).transfers(1).withStop()),
        Case("write: arbitration lost").write(1).bus(Bus::ArbitrationLost)
                .expect(Expect(R::ArbitrationLost, SrcArbitrationLpc).transfers(1))
                .rpOnly(Expect(R::AddressNak, SrcArbitrationRp).transfers(1).withStop()),
        Case("write: busy bus, forced access").write(1).limit(Limit).bus(Bus::BusBusy)
                .expect(Expect(R::Ok, SrcForcedLpc).transfers(1).withStop()).rpOnly(notMappable(SrcForcedRp)),

        // ---- error handling of the ...WithRetry() functions without recovery ----
        Case("retry: Ok, one attempt").write(2).retry().bus(Bus::Ack, Bus::Ack)
                .expect(Expect(R::Ok, SrcRetry).transfers(1).withStop()),
        Case("retry: arbitration lost, then Ok").write(1).retry().bus(Bus::ArbitrationLost, Bus::Ack, Bus::Ack)
                .expect(Expect(R::Ok, SrcArbitrationRetryLpc).transfers(2).withStop())
                .rpOnly(Expect(R::AddressNak, SrcArbitrationRetryRp).transfers(1).withStop()),
        Case("retry: arbitration lost twice, no third attempt").write(1).retry()
                .bus(Bus::ArbitrationLost, Bus::ArbitrationLost, Bus::Ack)
                .expect(Expect(R::ArbitrationLost, SrcArbitrationRetryLpc).transfers(2))
                .rpOnly(Expect(R::AddressNak, SrcArbitrationRetryRp).transfers(1).withStop()),
        Case("retry: address NAK, no further attempt").read(2).retry().bus(Bus::AddressNak, Bus::Ack, Bus::Ack)
                .expect(Expect(R::AddressNak, SrcRetryNak).transfers(1).withStop()),
        Case("retry: writeRead address NAK on SLA+R, no further attempt").writeRead(1, 2).retry()
                .bus(Bus::ReadAddressNak, Bus::Ack, Bus::Ack)
                .expect(Expect(R::AddressNak, SrcRetryNak).transfers(1).withStop().withRepeatedStart()),
        Case("retry: data NAK, no further attempt").write(3).retry().bus(Bus::DataNak, Bus::Ack, Bus::Ack)
                .nakOnByte(1).expect(Expect(R::DataNak, SrcRetryNak).transfers(1).withStop()),

        // ---- invalid parameters ----
        Case("invalid: write address 0x80").write(1).to(0x80).expect(Invalid),
        Case("invalid: read address 0x80").read(1).to(0x80).expect(Invalid),
        Case("invalid: writeRead address 0x80").writeRead(1, 1).to(0x80).expect(Invalid),
        Case("invalid: write no bytes").write(1).noTxBuffer().expect(Invalid),
        Case("invalid: write length 0").write(0).expect(Invalid),
        Case("invalid: read no buffer").read(1).noRxBuffer().expect(Invalid),
        Case("invalid: read length 0").read(0).expect(Invalid),
        Case("invalid: writeRead no bytes").writeRead(1, 1).noTxBuffer().expect(Invalid),
        Case("invalid: writeRead tx length 0").writeRead(0, 1).expect(Invalid),
        Case("invalid: writeRead no buffer").writeRead(1, 1).noRxBuffer().expect(Invalid),
        Case("invalid: writeRead rx length 0").writeRead(1, 0).expect(Invalid),
        Case("invalid: write limit 0").write(1).limit(0).expect(Invalid),
        Case("invalid: write limit below the smallest").write(1).limit(BelowMin).expect(Invalid),
        Case("invalid: read limit below the smallest").read(1).limit(BelowMin).expect(Invalid),
        Case("invalid: writeRead limit below the smallest").writeRead(1, 1).limit(BelowMin).expect(Invalid),
        Case("invalid: recoverBus limit 0").recoverBus().limit(0).expect(Invalid),
        Case("invalid: recoverBus limit below the smallest").recoverBus().limit(BelowMin).expect(Invalid),
        Case("invalid: writeWithRetry address 0x80").write(1).retry().to(0x80).expect(Invalid),
        Case("invalid: writeWithRetry no bytes").write(1).retry().noTxBuffer().expect(Invalid),
        Case("invalid: readWithRetry length 0").read(0).retry().expect(Invalid),
        Case("invalid: writeReadWithRetry no buffer").writeRead(1, 1).retry().noRxBuffer().expect(Invalid),
        Case("invalid: writeWithRetry limit below the smallest").write(1).retry().limit(BelowMin).expect(Invalid),
        Case("invalid: readWithRetry limit below the smallest").read(1).retry().limit(BelowMin).expect(Invalid),
        Case("invalid: writeReadWithRetry limit below the smallest").writeRead(1, 1).retry().limit(BelowMin)
                .expect(Invalid),

        // ---- not initialized ----
        Case("not initialized: write").write(1).notInitialized().expect(NotInitialized),
        Case("not initialized: read").read(1).notInitialized().expect(NotInitialized),
        Case("not initialized: writeRead").writeRead(1, 1).notInitialized().expect(NotInitialized),
        Case("not initialized: recoverBus").recoverBus().notInitialized().expect(NotInitialized),
        Case("not initialized: writeWithRetry").write(1).retry().notInitialized().expect(NotInitialized),
        Case("not initialized: readWithRetry").read(1).retry().notInitialized().expect(NotInitialized),
        Case("not initialized: writeReadWithRetry").writeRead(1, 1).retry().notInitialized().expect(NotInitialized),

        // ---- bus recovery ----
        Case("recovery: SDA free").recoverBus().bus(Bus::None).expect(Expect(R::Ok, SrcRecovery).withStop()),
        Case("recovery: SDA released after 1 pulse").recoverBus().bus(Bus::None).sdaHeldFor(1)
                .expect(Expect(R::Ok, SrcRecovery).clockPulses(1).withStop()),
        Case("recovery: SDA released after 9 pulses").recoverBus().bus(Bus::None).sdaHeldFor(9)
                .expect(Expect(R::Ok, SrcRecovery).clockPulses(9).withStop()),
        Case("recovery: SDA released after 10 pulses").recoverBus().bus(Bus::None).sdaHeldFor(10)
                .expect(Expect(R::BusError, SrcRecoveryNoStop).clockPulses(9)),
        Case("recovery: SDA never released").recoverBus().bus(Bus::None).sdaHeldFor(Never)
                .expect(Expect(R::BusError, SrcRecoveryNoStop).clockPulses(9)),
        Case("recovery: SCL held").recoverBus().limit(5).bus(Bus::None).sdaHeldFor(Never).sclHeldLow()
                .timeoutAtLimit().expect(Expect(R::Timeout, SrcRecoveryNoStop)),

        // ---- error handling with recovery ----
        Case("retry: Timeout, recovery, then Ok").write(1).retry().limit(Limit)
                .bus(Bus::SclStretched, Bus::Ack, Bus::Ack).sdaHeldFor(1)
                .expect(Expect(R::Ok, SrcRetry).transfers(2).recoveryRuns(1).clockPulses(1).withStop()),
        Case("retry: Timeout twice, no third attempt").read(2).retry().limit(Limit)
                .bus(Bus::SclStretched, Bus::SclStretched, Bus::Ack).sdaHeldFor(Never)
                .expect(Expect(R::Timeout, SrcRetry).transfers(2).recoveryRuns(1).clockPulses(9)),
        Case("retry: writeRead Timeout in the read, recovery, then Ok").writeRead(1, 2).retry().limit(Limit)
                .bus(Bus::SclStretchedRead, Bus::Ack, Bus::Ack).sdaHeldFor(2)
                .expect(Expect(R::Ok, SrcRetry).transfers(2).recoveryRuns(1).clockPulses(2).withStop()
                                .withRepeatedStart()),
        Case("retry: bus error, recovery, then Ok").write(1).retry().bus(Bus::BusError, Bus::Ack, Bus::Ack)
                .sdaHeldFor(1)
                .expect(Expect(R::Ok, SrcRetry).transfers(2).recoveryRuns(1).clockPulses(1).withStop()),

        // ---- a slave holds SDA after the STOP of a transfer ----
        Case("write: address NAK, the slave holds SDA").write(1).bus(Bus::AddressNak).sdaHeldFor(Never)
                .timeoutAtLimit().expect(Expect(R::Timeout, SrcSdaHeldRp).transfers(1))
                .lpcOnly(notMappable(SrcSdaHeldLpc)),
        Case("read: address NAK, the slave holds SDA").read(2).bus(Bus::AddressNak).sdaHeldFor(Never)
                .timeoutAtLimit().expect(Expect(R::Timeout, SrcSdaHeldRp).transfers(1))
                .lpcOnly(notMappable(SrcSdaHeldLpc)),
        Case("retry: address NAK with SDA held, recovery, then Ok").writeRead(2, 2).retry()
                .bus(Bus::AddressNak, Bus::Ack, Bus::Ack).sdaHeldFor(2)
                .expect(Expect(R::Ok, SrcSdaHeldRp).transfers(2).recoveryRuns(1).clockPulses(2).withStop()
                                .withRepeatedStart())
                .lpcOnly(notMappable(SrcSdaHeldLpc)),
    };

    /**
     * @brief What an adapter observed in its model for one case.
     */
    struct Observed
    {
        I2cMasterResult result;
        uint32_t attempts;   //!< transfers started with a START
        uint32_t recoveries; //!< recoverBus() runs of the error handling
        uint32_t pulses;     //!< SCL pulses of all recovery runs
        bool stop;           //!< STOP at the end of the call
        bool repeatedStart;  //!< a repeated START was sent
        bool received;       //!< the buffer holds the first rxLength bytes of RxBytes
        bool endedAtLimit;   //!< the call ended at its time limit, in the time base of the MCU
        bool resetAtEnd;     //!< the controller was reset to idle after the last transfer of the call
    };

    /**
     * @brief Call the master as the case says.
     */
    inline I2cMasterResult callMaster(I2cMaster& master, const Case& c, uint8_t* rxBuffer)
    {
        const uint8_t* tx = TxBytes;
        if (c.txNull)
        {
            tx = nullptr;
        }
        uint8_t* rx = rxBuffer;
        if (c.rxNull)
        {
            rx = nullptr;
        }
        if (c.call == Call::Write)
        {
            if (c.withRetry)
            {
                return master.writeWithRetry(c.address, tx, c.txLength, c.timeoutMs);
            }
            return master.write(c.address, tx, c.txLength, c.timeoutMs);
        }
        if (c.call == Call::Read)
        {
            if (c.withRetry)
            {
                return master.readWithRetry(c.address, rx, c.rxLength, c.timeoutMs);
            }
            return master.read(c.address, rx, c.rxLength, c.timeoutMs);
        }
        if (c.call == Call::WriteRead)
        {
            if (c.withRetry)
            {
                return master.writeReadWithRetry(c.address, tx, c.txLength, rx, c.rxLength, c.timeoutMs);
            }
            return master.writeRead(c.address, tx, c.txLength, rx, c.rxLength, c.timeoutMs);
        }
        return master.recoverBus(c.timeoutMs);
    }

    /**
     * @return true if the buffer holds the first length bytes of RxBytes.
     */
    inline bool receivedAll(const uint8_t* buffer, const uint32_t length)
    {
        for (uint32_t i = 0; i < length; ++i)
        {
            if (buffer[i] != RxBytes[i])
            {
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Compare the observation with the expectation of the MCU.
     */
    inline void requireExpected(const Case& c, const Expect& e, const Observed& o)
    {
        INFO("case \"" << c.name << "\", source " << e.source);
        REQUIRE(e.mapped);
        REQUIRE(static_cast<int>(o.result) == static_cast<int>(e.result));
        REQUIRE(o.attempts == e.attempts);
        if (c.call != Call::RecoverBus)
        {
            REQUIRE(o.recoveries == e.recoveries);
            // Driver decision, i2c_master.h: I2cMasterResult::Timeout resets the controller to idle (on the RP2350 with
            // i2c_init()). No other result of a transfer ends with a reset.
            REQUIRE(o.resetAtEnd == (e.result == I2cMasterResult::Timeout));
        }
        REQUIRE(o.pulses == e.pulses);
        if (e.stop != Stop::Unchecked)
        {
            REQUIRE(o.stop == (e.stop == Stop::Yes));
        }
        REQUIRE(o.repeatedStart == e.repeatedStart);
        if ((e.result == I2cMasterResult::Ok) && (c.call != Call::RecoverBus) && (c.rxLength > 0))
        {
            REQUIRE(o.received);
        }
        if (c.endsAtLimit && (e.result == I2cMasterResult::Timeout))
        {
            REQUIRE(o.endedAtLimit);
        }
    }
} // namespace i2c_master_cases

#endif /* SBLIB_TEST_COMMON_I2C_MASTER_CASES_H_ */
