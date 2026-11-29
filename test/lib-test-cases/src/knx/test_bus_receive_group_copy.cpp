/*
 * Group telegram reception in the bus interrupt with the RAM copy of the group addresses (AddrTablesBCU2)
 *
 * With a user EEPROM backend that can't be read in an interrupt (SPI EEPROM, store) the bus interrupt looks up the
 * group addresses in a copy in RAM. Whether the table has length 0 and accepts all group addresses comes from the
 * copy too, so a group telegram makes no access to the backend.
 *
 * The same holds for the other work of the bus interrupt: the reception of a telegram to the own address, to
 * another one and a broadcast, and the end of a transmission with the repetitions of the transport layer. These
 * tests count the calls of the store (BusIrqBackend, bus_irq_probe.h) and the accesses to the emulated SPI chip.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <sblib/eib/addr_tablesBCU2.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

namespace
{
    constexpr uint16_t UNKNOWN_GROUP_ADDRESS = 0x0803;
    constexpr uint16_t BROADCAST = 0x0000;
    constexpr uint16_t OUTSIDE_USER_MEMORY = 0xF000; //!< neither in the user EEPROM nor in the user RAM

    /** Address table with the count @p count, the own address and the two group addresses of the fixture */
    Data addressTable(const uint8_t count)
    {
        Data table = F::addressTableBytes();
        table[0] = count;
        return table;
    }

    /** Loads the address table @p table at @p address over the load state machine, like F::downloadTables */
    void loadAddressTable(F& f, const Data& table, const uint16_t address = F::ADDR_TABLE)
    {
        f.loadControlMem(OT_ADDR_TABLE, LC_START_LOADING);
        f.allocTaskSegmentMem(OT_ADDR_TABLE, address);
        f.memoryWriteChunked(address, table);
        f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
        REQUIRE(f.bcu->userEeprom->addrTabAddress() == address);
    }

    /** Download of the three tables, written to the backend, ready to receive group telegrams */
    void downloadAndFlush(F& f)
    {
        f.downloadTables();
        flush(f);
        REQUIRE(f.bcu->applicationRunning());
        f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    }

    /** @return true if the backend of the boot has the RAM copy of the group addresses */
    bool copyExpected()
    {
        return F::spiBackend() || F::storeBackend();
    }

    /** @return true if the bcu uses the RAM copy of the group addresses */
    bool copyActive(const F& f)
    {
        return static_cast<AddrTablesBCU2*>(f.bcu->addrTables)->groupAddresses != nullptr;
    }

    /**
     * @brief Lets the bus interrupt receive a group value write to @p destination.
     * @return true if the bus takes the telegram for the upper layers.
     */
    bool receive(const F& f, const uint16_t destination)
    {
        uint8_t frame[] = {0xBC, 0x12, 0x01,
                           static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination & 255),
                           0xE1, 0x00, 0x81, 0x00};
        uint8_t checksum = 0xff;
        for (unsigned int i = 0; i < sizeof(frame) - 1; ++i)
        {
            checksum ^= frame[i];
        }
        frame[sizeof(frame) - 1] = checksum;

        Bus* bus = f.bcu->bus;
        bus->telegramLen = 0;
        memcpy(bus->rx_telegram, frame, sizeof(frame));
        bus->nextByteIndex = sizeof(frame);
        bus->handleTelegram(true);
        const bool taken = (bus->telegramLen != 0);
        bus->telegramLen = 0;
        return taken;
    }

    /** Checks which group addresses the bus interrupt accepts with the address table of length @p count. */
    void checkAccepted(const F& f, const uint8_t count)
    {
        CAPTURE(count);
        CHECK(receive(f, BROADCAST));
        if (count == 0)
        {
            CHECK(receive(f, F::GROUP_ADDRESS_1));
            CHECK(receive(f, UNKNOWN_GROUP_ADDRESS));
        }
        else if (count == 1)
        {
            CHECK_FALSE(receive(f, F::GROUP_ADDRESS_1));
            CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
        }
        else
        {
            CHECK(receive(f, F::GROUP_ADDRESS_1));
            CHECK(receive(f, F::GROUP_ADDRESS_2));
            CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
            CHECK_FALSE(receive(f, F::PHANTOM_GROUP_ADDRESS)); // behind the counted table
        }
    }
} // namespace

TEST_CASE("Group address copy: the bus interrupt accepts the group addresses of a table of length 0, 1 and n",
          "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);
    CHECK(copyActive(f) == copyExpected());

    const uint8_t count = GENERATE(as<uint8_t>(), 0, 1, 3);
    loadAddressTable(f, addressTable(count));
    checkAccepted(f, count);
}

TEST_CASE("Group address copy: a table outside of the user memory accepts only the known group addresses",
          "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    // Without a readable length the table is no table of length 0
    loadAddressTable(f, addressTable(0));
    loadAddressTable(f, {}, OUTSIDE_USER_MEMORY);
    CHECK_FALSE(receive(f, F::GROUP_ADDRESS_1));
    CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
    CHECK(receive(f, BROADCAST));
}

TEST_CASE("Group address copy: a table over the end of the user memory accepts no group address",
          "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    // The length 255 reaches behind the user EEPROM, the copy drops the addresses but keeps the length
    constexpr uint16_t nearEnd = F::USER_EEPROM_LAST + 1 - 40;
    loadAddressTable(f, addressTable(0));
    loadAddressTable(f, addressTable(255), nearEnd);
    CHECK_FALSE(receive(f, F::GROUP_ADDRESS_1));
    CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
    CHECK(receive(f, BROADCAST));
}

TEST_CASE("Group address copy: length 0 -> n -> 0 over BCU2::storeLoadState", "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    loadAddressTable(f, addressTable(0));
    checkAccepted(f, 0);
    loadAddressTable(f, addressTable(3));
    checkAccepted(f, 3);
    loadAddressTable(f, addressTable(0));
    checkAccepted(f, 0);

    // A change without load control: the copy follows only at the next storeLoadState of the address table
    f.memoryWrite(F::ADDR_TABLE, {3});
    REQUIRE(f.mirrorByte(F::ADDR_TABLE) == 3);
    if (copyExpected())
    {
        checkAccepted(f, 0);
    }
    else
    {
        checkAccepted(f, 3);
    }
    CHECK(f.bcu->storeLoadState(OT_ADDR_TABLE, LS_LOADED));
    checkAccepted(f, 3);
    f.memoryWrite(F::ADDR_TABLE, {0});
    CHECK(f.bcu->storeLoadState(OT_ADDR_TABLE, LS_LOADED));
    checkAccepted(f, 0);
}

TEST_CASE("Group address copy: 1000 group telegrams make no access to the SPI chip", "[groupAddressCopy]")
{
    BackendChoice backend("spi");
    F f;
    downloadAndFlush(f);
    REQUIRE(copyActive(f));

    const struct
    {
        uint8_t count;
        uint16_t destination;
        const char* kind;
    } cases[] = {
        {0, F::GROUP_ADDRESS_1, "length 0, address in the table"},
        {0, UNKNOWN_GROUP_ADDRESS, "length 0, unknown address"},
        {1, F::GROUP_ADDRESS_1, "length 1, address behind the table"},
        {1, UNKNOWN_GROUP_ADDRESS, "length 1, unknown address"},
        {3, F::GROUP_ADDRESS_1, "length 3, known address"},
        {3, UNKNOWN_GROUP_ADDRESS, "length 3, unknown address"},
    };
    for (const auto& [count, destination, kind] : cases)
    {
        CAPTURE(kind);
        loadAddressTable(f, addressTable(count));
        const uint64_t transactions = F::spiChip().transactions;
        const uint64_t busBytes = F::spiChip().busBytes;
        int taken = 0;
        for (int i = 0; i < 1000; i++)
        {
            if (receive(f, destination))
            {
                taken++;
            }
        }
        const uint64_t telegramTransactions = F::spiChip().transactions - transactions;
        const uint64_t telegramBusBytes = F::spiChip().busBytes - busBytes;
        printf("1000 group telegrams, %-36s taken %4d, SPI transactions %6llu, bus bytes %6llu\n", kind, taken,
               static_cast<unsigned long long>(telegramTransactions),
               static_cast<unsigned long long>(telegramBusBytes));
        CHECK(telegramTransactions == 0);
        CHECK(telegramBusBytes == 0);
    }
}

namespace
{
    constexpr uint16_t REMOTE_ADDRESS = 0x1201; //!< partner of the transport layer connection, not the own address

    /** What the bus interrupt makes of a received telegram */
    struct Reception
    {
        bool accepted;       //!< handed to the upper layers
        uint8_t acknowledge; //!< the acknowledge the bus sends, 0 for none
    };

    /** Runs the bus interrupt at a timeout: no capture event, as in mask07xx::finishSending() */
    void timeoutInterrupt(Bus& bus)
    {
        LPC_TMR16B1->IR = 0;
        busTimerInterrupt(bus);
    }

    /**
     * @brief Lets the bus interrupt end the reception of a group value write to @p destination.
     *
     * The frame is the one of receive(), with an individual @p destination if @p group is false. The interrupt
     * comes at the end of the telegram (RECV_WAIT_FOR_STARTBIT_OR_TELEND in bus.cpp) and calls handleTelegram().
     */
    Reception receiveInInterrupt(const F& f, const uint16_t destination, const bool group)
    {
        uint8_t frame[] = {0xBC, 0x12, 0x01,
                           static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination & 255),
                           0x61, 0x00, 0x81, 0x00};
        if (group)
        {
            frame[NPDU_CONTROL_BYTE] |= T_GROUP_ADDRESS_FLAG_Msk;
        }
        uint8_t checksum = 0xff;
        for (unsigned int i = 0; i < sizeof(frame) - 1; ++i)
        {
            checksum ^= frame[i];
        }
        frame[sizeof(frame) - 1] = checksum;

        Bus& bus = *f.bcu->bus;
        bus.telegramLen = 0;
        memcpy(bus.rx_telegram, frame, sizeof(frame));
        bus.nextByteIndex = sizeof(frame);
        bus.valid = true;
        bus.checksum = 0;
        bus.rx_error = RX_OK;
        bus.state = Bus::RECV_WAIT_FOR_STARTBIT_OR_TELEND;
        timeoutInterrupt(bus);
        const Reception result{bus.telegramLen != 0, bus.sendAck};
        bus.telegramLen = 0;
        return result;
    }

    /**
     * Checks that the bus interrupt made no call of the store (BusIrqBackend) and no access to the SPI chip since
     * the counters of the chip were @p transactions and @p busBytes.
     * Limit: for the store only the calls of its interface count, not its reads of the emulated flash and not
     * FlashGuard::pauseForFlash() (bus_irq_probe.h).
     */
    void checkBackendUntouched(const F& f, const uint64_t transactions, const uint64_t busBytes)
    {
        if (f.irqBackendCalls != nullptr)
        {
            CHECK(f.irqBackendCalls->total() == 0);
        }
        CHECK(F::spiChip().transactions == transactions);
        CHECK(F::spiChip().busBytes == busBytes);
    }

    /**
     * Lets the bus interrupt receive the acknowledge of the telegram it sent, a positive one if @p successful,
     * after the last repetition of the link layer (RECV_WAIT_FOR_STARTBIT_OR_TELEND in bus.cpp).
     */
    void completeTransmission(Bus& bus, const bool successful)
    {
        bus.wait_for_ack_from_remote = true;
        bus.currentByte = SB_BUS_NACK;
        if (successful)
        {
            bus.currentByte = SB_BUS_ACK;
        }
        bus.sendRetries = bus.sendRetriesMax;
        bus.parity = 1;
        bus.nextByteIndex = 1;
        bus.rx_error = RX_OK;
        bus.tx_error = TX_OK;
        bus.valid = true;
        bus.checksum = 0;
        bus.state = Bus::RECV_WAIT_FOR_STARTBIT_OR_TELEND;
        timeoutInterrupt(bus);
    }

    /** A store that receives a group telegram in the bus interrupt while its begin() runs */
    class InterruptedStore final : public BusIrqBackend<UserEepromStore>
    {
    public:
        explicit InterruptedStore(const F& f)
            : BusIrqBackend<UserEepromStore>(UserEepromStore::PageSize, 0),
              f(f)
        {
        }

        void begin() override
        {
            if (!interrupted)
            {
                interrupted = true;
                receiveInInterrupt(f, F::GROUP_ADDRESS_1, true);
            }
            BusIrqBackend<UserEepromStore>::begin();
        }

        bool interrupted = false;

    private:
        const F& f;
    };
} // namespace

TEST_CASE("Bus interrupt probe: a backend read in the interrupt is counted", "[bus][busIrqRam]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    const UserEepromBackend* storage = f.bcu->userEeprom->backend();
    uint8_t value = 0;
    storage->read(0, &value, 1);
    if (f.irqBackendCalls != nullptr)
    {
        CHECK(f.irqBackendCalls->total() == 0);
    }
    const uint64_t transactions = F::spiChip().transactions;
    {
        const BusIrqScope outer;
        {
            const BusIrqScope inner;
        }
        storage->read(0, &value, 1); // still inside the outer scope
    }
    CHECK_FALSE(BusIrqScope::active());
    if (F::spiBackend())
    {
        CHECK(F::spiChip().transactions > transactions);
    }
    else
    {
        REQUIRE(f.irqBackendCalls != nullptr);
        CHECK(f.irqBackendCalls->read == 1);
        CHECK(f.irqBackendCalls->total() == 1);
    }
}

TEST_CASE("Bus interrupt with the RAM copy: reception reads only RAM", "[bus][busIrqRam]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);
    REQUIRE(copyActive(f));
    f.bcu->setOwnAddress(F::OWN_ADDRESS);
    const uint64_t transactionsBeforeOwn = F::spiChip().transactions;
    const uint64_t busBytesBeforeOwn = F::spiChip().busBytes;

    const Reception own = receiveInInterrupt(f, F::OWN_ADDRESS, false);
    CHECK(own.accepted);
    CHECK(own.acknowledge == SB_BUS_ACK);
    const Reception other = receiveInInterrupt(f, F::OWN_ADDRESS + 1, false);
    CHECK_FALSE(other.accepted);
    CHECK(other.acknowledge == 0);
    f.bcu->layerStatus() &= ~BCU_STATUS_TRANSPORT_LAYER;
    const Reception withoutTransportLayer = receiveInInterrupt(f, F::OWN_ADDRESS + 1, false);
    CHECK(withoutTransportLayer.accepted);
    CHECK(withoutTransportLayer.acknowledge == 0);
    f.bcu->layerStatus() |= BCU_STATUS_TRANSPORT_LAYER;
    f.bcu->layerStatus() &= ~BCU_STATUS_LINK_LAYER;
    const Reception withoutLinkLayer = receiveInInterrupt(f, F::OWN_ADDRESS, false);
    CHECK(withoutLinkLayer.accepted);
    CHECK(withoutLinkLayer.acknowledge == 0);
    f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER;
    checkBackendUntouched(f, transactionsBeforeOwn, busBytesBeforeOwn);

    // An address table of length 0 accepts every group address, one outside of the user memory none
    const bool readable = GENERATE(false, true);
    CAPTURE(readable);
    if (readable)
    {
        loadAddressTable(f, addressTable(0));
    }
    else
    {
        loadAddressTable(f, {}, OUTSIDE_USER_MEMORY);
    }
    const uint64_t transactions = F::spiChip().transactions;
    const uint64_t busBytes = F::spiChip().busBytes;
    const Reception broadcast = receiveInInterrupt(f, BROADCAST, true);
    CHECK(broadcast.accepted);
    CHECK(broadcast.acknowledge == SB_BUS_ACK);
    const Reception unknownGroup = receiveInInterrupt(f, UNKNOWN_GROUP_ADDRESS, true);
    CHECK(unknownGroup.accepted == readable);
    if (readable)
    {
        CHECK(unknownGroup.acknowledge == SB_BUS_ACK);
    }
    else
    {
        CHECK(unknownGroup.acknowledge == 0);
    }
    checkBackendUntouched(f, transactions, busBytes);
}

TEST_CASE("Bus interrupt with the RAM copy: the end of a transmission reads only RAM", "[bus][busIrqRam]")
{
    const char* const name = GENERATE("spi", "store");
    const bool successful = GENERATE(false, true);
    BackendChoice backend(name);
    CAPTURE(name, successful);
    F f;
    downloadAndFlush(f);
    startBus(f);
    f.bcu->sendConControlTelegram(T_ACK_PDU, REMOTE_ADDRESS, 0);
    Bus& bus = *f.bcu->bus;
    REQUIRE(bus.sendCurTelegram != nullptr);
    const Data prepared = sending(f);
    const uint64_t transactions = F::spiChip().transactions;
    const uint64_t busBytes = F::spiChip().busBytes;
    if (!successful)
    {
        // The transport layer repeats the T_ACK after a failed transmission (TL4_MAX_REPETITION_COUNT, knx_tlayer4.h)
        for (int8_t repetition = 1; repetition <= TL4_MAX_REPETITION_COUNT; repetition++)
        {
            completeTransmission(bus, false);
            REQUIRE(bus.sendCurTelegram != nullptr);
            CHECK(f.bcu->conCtrlRepCount == repetition);
            CHECK(sending(f) == prepared);
        }
    }
    completeTransmission(bus, successful);
    CHECK(bus.sendCurTelegram == nullptr);
    CHECK(f.bcu->conCtrlRepCount == 0);
    checkBackendUntouched(f, transactions, busBytes);
}

/*
 * Known gap: BCU2::setUserMemoryExtension() (bcu2.cpp) sets the extension, calls its begin() and only then switches
 * on the copy of the group addresses. A bus interrupt in between, with the bus running since bcu.begin(), reads the
 * address table from the backend of the extension. Hidden until the copy covers this window, run it with
 * "[bus-irq-late-extension]".
 */
TEST_CASE("Bus interrupt with the RAM copy: an extension set after the start of the bus", "[.][bus-irq-late-extension]")
{
    BackendChoice mirror("mirror");
    F f(std::vector<F::Range>{});
    downloadAndFlush(f);

    // The address table outside of the user EEPROM, in the range the extension brings
    loadAddressTable(f, {}, OUTSIDE_USER_MEMORY);
    auto* store = new InterruptedStore(f); // lives as long as the test program, like the bcu
    f.bcu->setUserMemoryExtension(new UserMemoryExtension(OUTSIDE_USER_MEMORY, UserEepromStore::PageSize, store));
    REQUIRE(store->interrupted);
    CHECK(store->irqCalls.total() == 0);
}
