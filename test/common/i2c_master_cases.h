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
 * Where the two transports differ, the case has one expectation per MCU and names the source. Sources of the
 * expectations (named in the cases):
 *  - [H]  sblib/inc/sblib/i2c_master.h: file comment (time limit, forced access, error handling, RP2350 and lost
 *         arbitration), comments of I2cMasterResult and of the functions
 *  - [L]  file comment of sblib/src/i2c_master.cpp: master states of the LPC111x with their action (UM10398
 *         Table 236, Table 237, Table 242)
 *  - [R]  file comment of sblib/src/rp2350/i2c_master.cpp: results of the Pico SDK and the I2cMasterResult they give,
 *         STOP after an abort, repeated START, recovery with STOP
 * A case that a model cannot show is marked as not mappable, with the reason.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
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
     * @brief Expected outcome of a case on one MCU.
     */
    struct Expect
    {
        bool mapped;               //!< false: the model cannot show the case, source holds the reason
        I2cMasterResult result;    //!< return value of the call
        uint32_t attempts;         //!< transfers started with a START (0: no bus access)
        uint32_t recoveries;       //!< recoverBus() runs of the error handling (write, read, writeRead only)
        uint32_t pulses;           //!< SCL pulses of all recovery runs
        Stop stop;                 //!< STOP at the end of the call
        bool repeatedStart;        //!< a repeated START was sent
        const char* source;        //!< source of the expectation, or why the case cannot be shown
    };

    /**
     * @brief One shared case. Parameters as in the call; txLength/rxLength 0 with txNull/rxNull false still pass a
     *        buffer.
     */
    struct Case
    {
        const char* name;
        Call call;
        bool withRetry;               //!< writeWithRetry(), readWithRetry(), writeReadWithRetry()
        bool initialized;             //!< init() called before
        uint8_t address;
        uint32_t txLength;
        uint32_t rxLength;
        bool txNull;                  //!< nullptr instead of the bytes to send
        bool rxNull;                  //!< nullptr instead of the receive buffer
        uint32_t timeoutMs;
        Bus attempts[MaxAttempts];    //!< bus per transfer attempt, Bus::None after the last prepared one
        uint32_t nakAt;               //!< Bus::DataNak: index of the byte that is not acknowledged
        uint32_t sdaReleasedAfter;    //!< the slave holds SDA low until this many recovery pulses (0: SDA free)
        bool sclHeld;                 //!< the slave holds SCL low during the recovery
        bool endsAtLimit;             //!< a Timeout ends at the time limit, not before and not much later
        Expect lpc;                   //!< LPC111x transport
        Expect rp;                    //!< RP2350 transport
    };

    /// Expectation of a case that the model can show
    constexpr Expect expect(const I2cMasterResult result, const uint32_t attempts, const uint32_t recoveries,
                            const uint32_t pulses, const Stop stop, const bool repeatedStart, const char* source)
    {
        return {true, result, attempts, recoveries, pulses, stop, repeatedStart, source};
    }

    /// Case the model cannot show
    constexpr Expect notMappable(const char* reason)
    {
        return {false, I2cMasterResult::Ok, 0, 0, 0, Stop::Unchecked, false, reason};
    }

    using R = I2cMasterResult;
    constexpr uint32_t Default = I2cMaster::DefaultTimeoutMs;
    constexpr uint32_t Limit = 20; //!< time limit of the cases with a stall, as in the tests of the LPC111x

    // Sources of the expectations, see the file comment
    constexpr const char* SrcOk = "[H] write/read/writeRead, Ok: transfer complete, STOP sent; [R] length -> Ok";
    constexpr const char* SrcWriteRead = "[H] writeRead: Sr, SLA+R; [L] 0x18/0x28, 0x10; [R] nostop, restart_on_next";
    constexpr const char* SrcAddressNak = "[H]/[L] 0x20/0x48 STOP -> AddressNak; [R] PICO_ERROR_GENERIC, STOP";
    constexpr const char* SrcDataNak = "[H]/[L] 0x30 STOP -> DataNak; [R] write returns 0 .. length - 1, STOP";
    constexpr const char* SrcTimeout = "[H] every transfer ends within the time limit, Timeout; [R] PICO_ERROR_TIMEOUT";
    constexpr const char* SrcAddressMax = "[H] 7-bit address, InvalidParameter only above 0x7F";
    constexpr const char* SrcInvalid = "[H] InvalidParameter: address, buffer, length 0, limit below MinTimeoutMs";
    constexpr const char* SrcNotInitialized = "[H] InvalidParameter: not initialized; isInitialized()";
    constexpr const char* SrcRetry = "[H] error handling: Timeout/BusError -> recoverBus() once, one more attempt";
    constexpr const char* SrcRetryNak = "[H] error handling: AddressNak/DataNak no further attempt";
    constexpr const char* SrcRecovery = "[H] recoverBus(): up to 9 pulses, Ok/BusError/Timeout, STOP only on RP2350";
    constexpr const char* SrcRecoveryRp = "[H] recoverBus(): RP2350 sends a STOP after the pulses; [R] recovery";
    // [R] recoverBus() sends the pulses "until the slave releases SDA and then a STOP (SDA rises while SCL is high)".
    // A STOP needs SDA to rise while SCL is high: with SDA still held after 9 pulses (BusError) or SCL held by a
    // slave (Timeout) the master cannot make one, so the RP2350 sends the STOP only after a recovery with Ok.
    constexpr const char* SrcRecoveryRpNoStop = "[H] recoverBus() BusError/Timeout; [R] STOP only once SDA is "
                                                "released: no STOP with SDA or SCL held";

    constexpr const char* SrcArbitrationLpc = "[H]/[L] 0x38 bus released -> ArbitrationLost, no retry";
    constexpr const char* SrcArbitrationRp = "[H] RP2350 never returns ArbitrationLost but AddressNak; [R] STOP";
    constexpr const char* SrcArbitrationRetryLpc = "[H] error handling: ArbitrationLost one more attempt, no recovery";
    constexpr const char* SrcArbitrationRetryRp = "[H] RP2350: AddressNak, ...WithRetry() no further attempt";
    constexpr const char* SrcBusErrorLpc = "[H]/[L] 0x00 (Table 242) STO, SI cleared -> BusError, no STOP on the bus";
    constexpr const char* SrcBusErrorRp = "[R] PICO_ERROR_GENERIC, STOP, master idle and SDA still low -> BusError";
    constexpr const char* SrcSdaHeldLpc = "not mappable: the LPC model ends every STOP, it has no line a slave can "
                                          "hold (cpu-emu/i2c_bus_model.h)";
    constexpr const char* SrcSdaHeldRp = "[R] a slave holds SDA, the STOP cannot end, no idle master -> Timeout";
    constexpr const char* SrcForcedLpc = "[H] no START within half the limit: forced access, then the transfer";
    constexpr const char* SrcForcedRp = "not mappable: [H] the RP2350 transport has no forced access, the model has "
                                        "no busy bus";

    /// The shared cases
    inline const Case Cases[]{
        // ---- successful transfers ----
        {"write two bytes", Call::Write, false, true, SlaveAddress, 2, 0, false, false, Default,
         {Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcOk), expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcOk)},
        {"read two bytes", Call::Read, false, true, SlaveAddress, 0, 2, false, false, Default,
         {Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcOk), expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcOk)},
        {"read one byte", Call::Read, false, true, SlaveAddress, 0, 1, false, false, Default,
         {Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcOk), expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcOk)},
        {"writeRead with repeated START", Call::WriteRead, false, true, SlaveAddress, 1, 2, false, false, Default,
         {Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, true, SrcWriteRead), expect(R::Ok, 1, 0, 0, Stop::Yes, true, SrcWriteRead)},
        {"write to the highest address", Call::Write, false, true, 0x7F, 1, 0, false, false, Default,
         {Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcAddressMax),
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcAddressMax)},

        // ---- NOT ACK ----
        {"write: address NAK", Call::Write, false, true, SlaveAddress, 2, 0, false, false, Default,
         {Bus::AddressNak}, 0, 0, false, false,
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcAddressNak),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcAddressNak)},
        {"read: address NAK", Call::Read, false, true, SlaveAddress, 0, 2, false, false, Default,
         {Bus::AddressNak}, 0, 0, false, false,
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcAddressNak),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcAddressNak)},
        {"writeRead: address NAK on SLA+W", Call::WriteRead, false, true, SlaveAddress, 1, 2, false, false, Default,
         {Bus::AddressNak}, 0, 0, false, false,
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcAddressNak),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcAddressNak)},
        {"writeRead: address NAK on SLA+R", Call::WriteRead, false, true, SlaveAddress, 1, 2, false, false, Default,
         {Bus::ReadAddressNak}, 0, 0, false, false,
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, true, SrcAddressNak),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, true, SrcAddressNak)},
        {"write: data NAK on the second byte", Call::Write, false, true, SlaveAddress, 3, 0, false, false, Default,
         {Bus::DataNak}, 1, 0, false, false,
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcDataNak),
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcDataNak)},
        {"write: data NAK on the first byte", Call::Write, false, true, SlaveAddress, 3, 0, false, false, Default,
         {Bus::DataNak}, 0, 0, false, false,
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcDataNak),
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcDataNak)},
        {"writeRead: data NAK, no read", Call::WriteRead, false, true, SlaveAddress, 1, 2, false, false, Default,
         {Bus::DataNak}, 0, 0, false, false,
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcDataNak),
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcDataNak)},

        // ---- time limit ----
        {"write: SCL stretched beyond the limit", Call::Write, false, true, SlaveAddress, 1, 0, false, false, Limit,
         {Bus::SclStretched}, 0, 0, false, true,
         expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcTimeout),
         expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcTimeout)},
        {"write: SCL stretched, smallest limit", Call::Write, false, true, SlaveAddress, 1, 0, false, false,
         I2cMaster::MinTimeoutMs, {Bus::SclStretched}, 0, 0, false, true,
         expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcTimeout),
         expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcTimeout)},
        {"read: SCL stretched beyond the limit", Call::Read, false, true, SlaveAddress, 0, 2, false, false, Limit,
         {Bus::SclStretched}, 0, 0, false, true,
         expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcTimeout),
         expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcTimeout)},
        {"writeRead: SCL stretched in the read", Call::WriteRead, false, true, SlaveAddress, 1, 2, false, false, Limit,
         {Bus::SclStretchedRead}, 0, 0, false, true,
         expect(R::Timeout, 1, 0, 0, Stop::No, true, SrcTimeout),
         expect(R::Timeout, 1, 0, 0, Stop::No, true, SrcTimeout)},

        // ---- bus error, SDA held, arbitration, busy bus ----
        {"write: bus error", Call::Write, false, true, SlaveAddress, 1, 0, false, false, Default,
         {Bus::BusError}, 0, 0, false, false,
         expect(R::BusError, 1, 0, 0, Stop::No, false, SrcBusErrorLpc),
         expect(R::BusError, 1, 0, 0, Stop::Yes, false, SrcBusErrorRp)},
        {"write: address NAK, the slave holds SDA", Call::Write, false, true, SlaveAddress, 1, 0, false, false,
         Default, {Bus::AddressNak}, 0, Never, false, true,
         notMappable(SrcSdaHeldLpc), expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcSdaHeldRp)},
        {"read: address NAK, the slave holds SDA", Call::Read, false, true, SlaveAddress, 0, 2, false, false,
         Default, {Bus::AddressNak}, 0, Never, false, true,
         notMappable(SrcSdaHeldLpc), expect(R::Timeout, 1, 0, 0, Stop::No, false, SrcSdaHeldRp)},
        {"write: arbitration lost", Call::Write, false, true, SlaveAddress, 1, 0, false, false, Default,
         {Bus::ArbitrationLost}, 0, 0, false, false,
         expect(R::ArbitrationLost, 1, 0, 0, Stop::No, false, SrcArbitrationLpc),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcArbitrationRp)},
        {"write: busy bus, forced access", Call::Write, false, true, SlaveAddress, 1, 0, false, false, Limit,
         {Bus::BusBusy}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcForcedLpc), notMappable(SrcForcedRp)},

        // ---- error handling of the ...WithRetry() functions ----
        {"retry: Ok, one attempt", Call::Write, true, true, SlaveAddress, 2, 0, false, false, Default,
         {Bus::Ack, Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcRetry), expect(R::Ok, 1, 0, 0, Stop::Yes, false, SrcRetry)},
        {"retry: Timeout, recovery, then Ok", Call::Write, true, true, SlaveAddress, 1, 0, false, false, Limit,
         {Bus::SclStretched, Bus::Ack, Bus::Ack}, 0, 1, false, false,
         expect(R::Ok, 2, 1, 1, Stop::Yes, false, SrcRetry), expect(R::Ok, 2, 1, 1, Stop::Yes, false, SrcRetry)},
        {"retry: Timeout twice, no third attempt", Call::Read, true, true, SlaveAddress, 0, 2, false, false, Limit,
         {Bus::SclStretched, Bus::SclStretched, Bus::Ack}, 0, Never, false, false,
         expect(R::Timeout, 2, 1, 9, Stop::No, false, SrcRetry),
         expect(R::Timeout, 2, 1, 9, Stop::No, false, SrcRetry)},
        {"retry: writeRead Timeout in the read, recovery, then Ok", Call::WriteRead, true, true, SlaveAddress, 1, 2,
         false, false, Limit, {Bus::SclStretchedRead, Bus::Ack, Bus::Ack}, 0, 2, false, false,
         expect(R::Ok, 2, 1, 2, Stop::Yes, true, SrcRetry), expect(R::Ok, 2, 1, 2, Stop::Yes, true, SrcRetry)},
        {"retry: bus error, recovery, then Ok", Call::Write, true, true, SlaveAddress, 1, 0, false, false, Default,
         {Bus::BusError, Bus::Ack, Bus::Ack}, 0, 1, false, false,
         expect(R::Ok, 2, 1, 1, Stop::Yes, false, SrcRetry), expect(R::Ok, 2, 1, 1, Stop::Yes, false, SrcRetry)},
        {"retry: address NAK with SDA held, recovery, then Ok", Call::WriteRead, true, true, SlaveAddress, 2, 2,
         false, false, Default, {Bus::AddressNak, Bus::Ack, Bus::Ack}, 0, 2, false, false,
         notMappable(SrcSdaHeldLpc), expect(R::Ok, 2, 1, 2, Stop::Yes, true, SrcSdaHeldRp)},
        {"retry: arbitration lost, then Ok", Call::Write, true, true, SlaveAddress, 1, 0, false, false, Default,
         {Bus::ArbitrationLost, Bus::Ack, Bus::Ack}, 0, 0, false, false,
         expect(R::Ok, 2, 0, 0, Stop::Yes, false, SrcArbitrationRetryLpc),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcArbitrationRetryRp)},
        {"retry: arbitration lost twice, no third attempt", Call::Write, true, true, SlaveAddress, 1, 0, false, false,
         Default, {Bus::ArbitrationLost, Bus::ArbitrationLost, Bus::Ack}, 0, 0, false, false,
         expect(R::ArbitrationLost, 2, 0, 0, Stop::No, false, SrcArbitrationRetryLpc),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcArbitrationRetryRp)},
        {"retry: address NAK, no further attempt", Call::Read, true, true, SlaveAddress, 0, 2, false, false, Default,
         {Bus::AddressNak, Bus::Ack, Bus::Ack}, 0, 0, false, false,
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcRetryNak),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, false, SrcRetryNak)},
        {"retry: writeRead address NAK on SLA+R, no further attempt", Call::WriteRead, true, true, SlaveAddress, 1, 2,
         false, false, Default, {Bus::ReadAddressNak, Bus::Ack, Bus::Ack}, 0, 0, false, false,
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, true, SrcRetryNak),
         expect(R::AddressNak, 1, 0, 0, Stop::Yes, true, SrcRetryNak)},
        {"retry: data NAK, no further attempt", Call::Write, true, true, SlaveAddress, 3, 0, false, false, Default,
         {Bus::DataNak, Bus::Ack, Bus::Ack}, 1, 0, false, false,
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcRetryNak),
         expect(R::DataNak, 1, 0, 0, Stop::Yes, false, SrcRetryNak)},

        // ---- bus recovery ----
        {"recovery: SDA free", Call::RecoverBus, false, true, SlaveAddress, 0, 0, false, false, Default,
         {Bus::None}, 0, 0, false, false,
         expect(R::Ok, 0, 0, 0, Stop::Unchecked, false, SrcRecovery),
         expect(R::Ok, 0, 0, 0, Stop::Yes, false, SrcRecoveryRp)},
        {"recovery: SDA released after 1 pulse", Call::RecoverBus, false, true, SlaveAddress, 0, 0, false, false,
         Default, {Bus::None}, 0, 1, false, false,
         expect(R::Ok, 0, 0, 1, Stop::Unchecked, false, SrcRecovery),
         expect(R::Ok, 0, 0, 1, Stop::Yes, false, SrcRecoveryRp)},
        {"recovery: SDA released after 9 pulses", Call::RecoverBus, false, true, SlaveAddress, 0, 0, false, false,
         Default, {Bus::None}, 0, 9, false, false,
         expect(R::Ok, 0, 0, 9, Stop::Unchecked, false, SrcRecovery),
         expect(R::Ok, 0, 0, 9, Stop::Yes, false, SrcRecoveryRp)},
        {"recovery: SDA released after 10 pulses", Call::RecoverBus, false, true, SlaveAddress, 0, 0, false, false,
         Default, {Bus::None}, 0, 10, false, false,
         expect(R::BusError, 0, 0, 9, Stop::Unchecked, false, SrcRecovery),
         expect(R::BusError, 0, 0, 9, Stop::No, false, SrcRecoveryRpNoStop)},
        {"recovery: SDA never released", Call::RecoverBus, false, true, SlaveAddress, 0, 0, false, false, Default,
         {Bus::None}, 0, Never, false, false,
         expect(R::BusError, 0, 0, 9, Stop::Unchecked, false, SrcRecovery),
         expect(R::BusError, 0, 0, 9, Stop::No, false, SrcRecoveryRpNoStop)},
        {"recovery: SCL held", Call::RecoverBus, false, true, SlaveAddress, 0, 0, false, false, 5,
         {Bus::None}, 0, Never, true, true,
         expect(R::Timeout, 0, 0, 0, Stop::Unchecked, false, SrcRecovery),
         expect(R::Timeout, 0, 0, 0, Stop::No, false, SrcRecoveryRpNoStop)},

        // ---- invalid parameters ----
#define I2C_CASE_INVALID(name, call, retry, address, tx, rx, txNull, rxNull, timeout)                                  \
    {name, call, retry, true, address, tx, rx, txNull, rxNull, timeout, {Bus::None}, 0, 0, false, false,           \
     expect(R::InvalidParameter, 0, 0, 0, Stop::No, false, SrcInvalid),                                            \
     expect(R::InvalidParameter, 0, 0, 0, Stop::No, false, SrcInvalid)}
        I2C_CASE_INVALID("invalid: write address 0x80", Call::Write, false, 0x80, 1, 0, false, false, Default),
        I2C_CASE_INVALID("invalid: read address 0x80", Call::Read, false, 0x80, 0, 1, false, false, Default),
        I2C_CASE_INVALID("invalid: writeRead address 0x80", Call::WriteRead, false, 0x80, 1, 1, false, false, Default),
        I2C_CASE_INVALID("invalid: write no bytes", Call::Write, false, SlaveAddress, 1, 0, true, false, Default),
        I2C_CASE_INVALID("invalid: write length 0", Call::Write, false, SlaveAddress, 0, 0, false, false, Default),
        I2C_CASE_INVALID("invalid: read no buffer", Call::Read, false, SlaveAddress, 0, 1, false, true, Default),
        I2C_CASE_INVALID("invalid: read length 0", Call::Read, false, SlaveAddress, 0, 0, false, false, Default),
        I2C_CASE_INVALID("invalid: writeRead no bytes", Call::WriteRead, false, SlaveAddress, 1, 1, true, false,
                         Default),
        I2C_CASE_INVALID("invalid: writeRead tx length 0", Call::WriteRead, false, SlaveAddress, 0, 1, false, false,
                         Default),
        I2C_CASE_INVALID("invalid: writeRead no buffer", Call::WriteRead, false, SlaveAddress, 1, 1, false, true,
                         Default),
        I2C_CASE_INVALID("invalid: writeRead rx length 0", Call::WriteRead, false, SlaveAddress, 1, 0, false, false,
                         Default),
        I2C_CASE_INVALID("invalid: write limit 0", Call::Write, false, SlaveAddress, 1, 0, false, false, 0),
        I2C_CASE_INVALID("invalid: write limit below the smallest", Call::Write, false, SlaveAddress, 1, 0, false,
                         false, I2cMaster::MinTimeoutMs - 1),
        I2C_CASE_INVALID("invalid: read limit below the smallest", Call::Read, false, SlaveAddress, 0, 1, false,
                         false, I2cMaster::MinTimeoutMs - 1),
        I2C_CASE_INVALID("invalid: writeRead limit below the smallest", Call::WriteRead, false, SlaveAddress, 1, 1,
                         false, false, I2cMaster::MinTimeoutMs - 1),
        I2C_CASE_INVALID("invalid: recoverBus limit 0", Call::RecoverBus, false, SlaveAddress, 0, 0, false, false, 0),
        I2C_CASE_INVALID("invalid: recoverBus limit below the smallest", Call::RecoverBus, false, SlaveAddress, 0, 0,
                         false, false, I2cMaster::MinTimeoutMs - 1),
        I2C_CASE_INVALID("invalid: writeWithRetry address 0x80", Call::Write, true, 0x80, 1, 0, false, false,
                         Default),
        I2C_CASE_INVALID("invalid: writeWithRetry no bytes", Call::Write, true, SlaveAddress, 1, 0, true, false,
                         Default),
        I2C_CASE_INVALID("invalid: readWithRetry length 0", Call::Read, true, SlaveAddress, 0, 0, false, false,
                         Default),
        I2C_CASE_INVALID("invalid: writeReadWithRetry no buffer", Call::WriteRead, true, SlaveAddress, 1, 1, false,
                         true, Default),
        I2C_CASE_INVALID("invalid: writeWithRetry limit below the smallest", Call::Write, true, SlaveAddress, 1, 0,
                         false, false, I2cMaster::MinTimeoutMs - 1),
        I2C_CASE_INVALID("invalid: readWithRetry limit below the smallest", Call::Read, true, SlaveAddress, 0, 1,
                         false, false, I2cMaster::MinTimeoutMs - 1),
        I2C_CASE_INVALID("invalid: writeReadWithRetry limit below the smallest", Call::WriteRead, true, SlaveAddress,
                         1, 1, false, false, I2cMaster::MinTimeoutMs - 1),
#undef I2C_CASE_INVALID

        // ---- not initialized ----
#define I2C_CASE_NOT_INITIALIZED(name, call, retry, tx, rx)                                                            \
    {name, call, retry, false, SlaveAddress, tx, rx, false, false, Default, {Bus::None}, 0, 0, false, false,        \
     expect(R::InvalidParameter, 0, 0, 0, Stop::No, false, SrcNotInitialized),                                     \
     expect(R::InvalidParameter, 0, 0, 0, Stop::No, false, SrcNotInitialized)}
        I2C_CASE_NOT_INITIALIZED("not initialized: write", Call::Write, false, 1, 0),
        I2C_CASE_NOT_INITIALIZED("not initialized: read", Call::Read, false, 0, 1),
        I2C_CASE_NOT_INITIALIZED("not initialized: writeRead", Call::WriteRead, false, 1, 1),
        I2C_CASE_NOT_INITIALIZED("not initialized: recoverBus", Call::RecoverBus, false, 0, 0),
        I2C_CASE_NOT_INITIALIZED("not initialized: writeWithRetry", Call::Write, true, 1, 0),
        I2C_CASE_NOT_INITIALIZED("not initialized: readWithRetry", Call::Read, true, 0, 1),
        I2C_CASE_NOT_INITIALIZED("not initialized: writeReadWithRetry", Call::WriteRead, true, 1, 1),
#undef I2C_CASE_NOT_INITIALIZED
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
            // [H] I2cMasterResult::Timeout: the controller is reset to idle; [R] PICO_ERROR_TIMEOUT: reset to idle with
            // i2c_init(). No other result of a transfer ends with a reset.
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
