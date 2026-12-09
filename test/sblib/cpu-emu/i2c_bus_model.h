/**
 * Host model of the LPC111x I2C-bus controller in master mode, for the unit tests of the I2C drivers
 *
 * The model works on the emulated register block _LPC_I2C (LPC_I2C_TypeDef from lpc11xx_registers.h, UM10398
 * chapter 15, Table 219). The driver under test runs in the test thread and polls the registers as on the target;
 * the model plays the controller hardware. It takes one step in each wait of the driver (elapsed() in its wait loops,
 * delay()), in the test thread (see wait_hook.h), so the driver never waits for a thread that does not get the CPU:
 *  - it waits for the driver's action (START request in CONSET, or SIC in CONCLR after a state was handled),
 *  - it records the written CONSET, CONCLR and DAT values and the resulting control bits,
 *  - it presents the next status code of the scenario in STAT (with SI set in CONSET).
 * The status codes of a scenario come from a table in the test (Table 236 master transmitter, Table 237 master
 * receiver, Table 242 miscellaneous states). The model does not check the sequence, the test compares the records.
 *
 * Handshake: on the host, CONSET and CONCLR are plain memory, so the model sees only the last written value.
 *  - A START request is complete when CONSET holds STA; the driver writes CONCLR before CONSET.
 *  - A state is handled when CONCLR holds SIC; the driver writes DAT and CONSET before CONCLR.
 * After that the driver waits for SI or for STO to be cleared, so the model answers in that wait.
 * After arbitration lost the driver does not wait; the model then writes nothing but STAT. Model values carry the
 * marker bit 31 (reserved in Table 220) in CONSET and the bits 31:16 (reserved in Table 222) in DAT, to tell them
 * apart from driver writes.
 *
 * Step limit: the driver call between start() and stop() may wait in loops that only the model or the simulated time
 * can end. If the model and the driver lose step while the simulated time stands still, such a loop would never end.
 * The model therefore counts its waits from start() on, in the test thread. More than StepLimitWaits waits, or more
 * than StepLimitMs of simulated time (millis()), throw a std::runtime_error with the message (test case, waits,
 * scenario, last status, millis()). Catch2 reports the running test case or section as failed and goes on with the
 * next one; model and wait hooks end with the exception. A loop of the driver without any wait is not seen here; the
 * time limit of the CTest test (test/lib-test-cases/CMakeLists.txt) ends it.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_CPU_EMU_I2C_BUS_MODEL_H_
#define SBLIB_TEST_CPU_EMU_I2C_BUS_MODEL_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "wait_hook.h"

/**
 * @brief One state change of the controller as presented to the driver.
 */
struct I2cModelStep
{
    uint8_t status; //!< status code in STAT (Table 236/237/242) or one of the pseudo codes below
    uint8_t rxByte; //!< byte in DAT for the receive states 0x50 and 0x58
};

/**
 * @brief Pseudo status: the controller makes no further state change (SCL held low by a slave, clock stretching
 *        without end). SI is not set again, the driver has to time out. A new START request of the driver after
 *        that (I2EN and STA in CONSET, a retry) continues with the next step.
 */
constexpr uint8_t I2cModelStall = 0xFF;

/**
 * @brief Pseudo status: the bus is busy and the START condition is delayed until the driver forces the access
 *        (UM10398 15.10.6.3, Fig 59: STO set while STA is set). The next step is presented after that.
 */
constexpr uint8_t I2cModelBusBusy = 0xFE;

/**
 * @brief Status code of the START request record (no state information, Table 242 0xF8).
 */
constexpr uint8_t I2cModelNoState = 0xF8;

/**
 * @brief One recorded driver action.
 */
struct I2cModelRecord
{
    uint8_t status;     //!< status code the driver answered, I2cModelNoState for a START request
    bool consetWritten; //!< driver wrote CONSET in this step
    uint32_t conset;    //!< value written to CONSET
    uint32_t conclr;    //!< value in CONCLR
    bool datWritten;    //!< driver wrote DAT in this step
    uint8_t dat;        //!< value written to DAT
    uint32_t control;   //!< control bits I2EN, STA, STO, AA after the action (before the hardware clears STO)
    bool forced;        //!< STO with STA while the bus was busy (forced access, Fig 59)
};

/**
 * @brief Register level model of the I2C controller, see the file comment.
 */
class I2cBusModel
{
public:
    /// Waits from start() on after which countWait() throws, see the file comment. A driver call of the tests takes
    /// fewer than a thousand.
    static constexpr uint32_t StepLimitWaits = 100000;

    /// Simulated time from start() on after which countWait() throws, see the file comment. The largest time limit of
    /// a driver call in the tests is 300 ms (SHT2x), the longest call about 500 ms.
    static constexpr uint32_t StepLimitMs = 10000;

    /**
     * @brief Reset the register block _LPC_I2C and the I2C related bits of the emulated SYSCON and IOCON.
     */
    static void resetRegisters();

    explicit I2cBusModel(std::vector<I2cModelStep> steps);
    ~I2cBusModel();

    I2cBusModel(const I2cBusModel&) = delete;
    I2cBusModel& operator=(const I2cBusModel&) = delete;

    /// Install the model in the waits and start counting them. The register block has to be in the state left by the
    /// driver's init.
    void start();

    /// Remove the model from the waits.
    void stop();

    /**
     * @brief After the driver call: let the model take its remaining steps until it is idle again (no transfer
     *        active) or until all steps are used.
     * @return true if idle, false if the model waits for a driver action.
     */
    bool waitIdle();

    /// @return Recorded driver actions.
    [[nodiscard]] std::vector<I2cModelRecord> records();

    /**
     * @brief Bus actions derived from the records, one string per record:
     *        "S" START request, "FORCE" forced access, "<st>:ADDR xx" SLA+R/W loaded, "<st>:TX xx" data loaded,
     *        "<st>:ACK" / "<st>:NACK" acknowledge for the next received byte (AA), "<st>:Sr" repeated START,
     *        "<st>:P" STOP (in 0x00: recovery without STOP on the bus), "<st>:P S" STOP and START,
     *        "<st>:REL" bus released (no STA, no STO), with <st> the status code in hex.
     */
    [[nodiscard]] std::vector<std::string> busActions();

    /// @return Number of scenario steps presented to the driver.
    [[nodiscard]] size_t stepsUsed();

    /// @return true if the driver acted after the last step (more steps expected than the scenario has).
    [[nodiscard]] bool overrun();

    /**
     * @brief Advance the simulated time (millis()) by this many milliseconds before each presented state. The driver
     *        then sees a time that depends on the scenario only, not on the real time.
     * @param ms Milliseconds per state, 0 (default): the model does not touch the time.
     */
    void setMillisPerState(uint32_t ms);

    /**
     * @brief Advance the simulated time (millis()) by this many milliseconds when the model enters a stall. With more
     *        than the driver's time limit the driver times out at once, in a time that depends on the scenario only.
     * @param ms Milliseconds per stall, 0 (default): the model does not touch the time.
     */
    void setMillisPerStall(uint32_t ms);

private:
    enum class Phase : uint8_t
    {
        Idle,    //!< wait for a START request
        Active,  //!< SI set, wait for the driver's step
        Busy,    //!< START delayed, wait for the forced access
        Stalled, //!< no further state change until a new START request
    };

    /// One step, in the waiting thread. @return true if the model acted.
    bool step();
    /// Count a wait of the driver, end the program beyond the step limit (see the file comment).
    void countWait();
    void handleStartRequest();
    void handleStep();
    void handleForcedAccess();
    void presentNext();
    void enterStall();
    void handleRestart();
    void endTransfer();
    void addRecord(const I2cModelRecord& record);

    std::vector<I2cModelStep> scenario;
    size_t nextStep;
    Phase phase;
    uint8_t lastStatus;
    uint32_t control;
    bool overrunSeen;
    uint32_t millisPerState;
    uint32_t millisPerStall;
    std::vector<I2cModelRecord> recorded;
    bool running;
    bool idle;
    uint32_t waits;         //!< waits of the driver since start()
    uint32_t millisAtStart; //!< millis() at start()
    std::unique_ptr<WaitHook> waitHook;
    std::string testName;
};

#endif /* SBLIB_TEST_CPU_EMU_I2C_BUS_MODEL_H_ */
