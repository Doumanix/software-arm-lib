/*
 * The bus interrupt reads only RAM with a user EEPROM backend that can't be read in an interrupt (SPI EEPROM, store)
 *
 * The reception of a telegram to the own address, to another one, to a group address and as broadcast, and the end
 * of a transmission with the repetitions of the transport layer run in the bus interrupt. With the RAM copy of the
 * group addresses (AddrTablesBCU2) none of them may call the backend. The tests count the calls of the store
 * (BusIrqBackend, bus_irq_probe.h) and the accesses to the emulated SPI chip.
 * A MemMapper reads the flash and can't be read in an interrupt either: with a MemMapper the bus interrupt finds the
 * group addresses of a table in its range in the RAM copy too, without a call of the MemMapper (BusIrqMapper).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "group_address_helpers.h"

#include <bus_irq_probe.h>
#include <sblib/eib/bcu1.h>
#include <sblib/eib/userEepromBCU1.h>
#include <sblib/eib/userEepromStore.h>
#include <sblib/eib/userMemoryExtension.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;
using namespace group_addresses;

namespace
{
    constexpr uint16_t UNKNOWN_GROUP_ADDRESS = 0x0803;
    constexpr uint16_t BROADCAST = 0x0000;
    constexpr uint16_t OUTSIDE_USER_MEMORY = 0xF000; //!< neither in the user EEPROM nor in the user RAM

    /** Address table of length 0 (accepts all group addresses) with the own address and the group addresses of F */
    Data addressTableOfLength0()
    {
        Data table = F::addressTableBytes();
        table[0] = 0;
        return table;
    }
} // namespace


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
     * A standard frame from 1.2.1 with A_GroupValue_Write 1, to an individual @p destination if @p group is false
     * (address type bit 7 of the NPDU control byte, knx_npdu.h). The interrupt comes at the end of the telegram
     * (RECV_WAIT_FOR_STARTBIT_OR_TELEND in bus.cpp) and calls handleTelegram().
     */
    Reception receiveInInterrupt(Bus& bus, const uint16_t destination, const bool group)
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

    /** @ref receiveInInterrupt on the bus of the fixture @p f */
    Reception receiveInInterrupt(const F& f, const uint16_t destination, const bool group)
    {
        return receiveInInterrupt(*f.bcu->bus, destination, group);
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

TEST_CASE("Bus interrupt probe: a backend read in the interrupt is counted", "[bus][busIrqRam][no_eeprom_pointer]")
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

TEST_CASE("Bus interrupt with the RAM copy: reception reads only RAM", "[bus][busIrqRam][no_eeprom_pointer]")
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

    // Own address: taken (bus.cpp:551) and acknowledged, only a telegram to us gets an ACK (bus.cpp:556)
    const Reception own = receiveInInterrupt(f, F::OWN_ADDRESS, false);
    CHECK(own.accepted);
    CHECK(own.acknowledge == SB_BUS_ACK);
    // Another individual address: neither taken nor acknowledged
    const Reception other = receiveInInterrupt(f, F::OWN_ADDRESS + 1, false);
    CHECK_FALSE(other.accepted);
    CHECK(other.acknowledge == 0);
    // Transport layer off: every telegram is taken (bus.cpp:560), without ACK if it is not for us (bus.cpp:617)
    f.bcu->layerStatus() &= ~BCU_STATUS_TRANSPORT_LAYER;
    const Reception withoutTransportLayer = receiveInInterrupt(f, F::OWN_ADDRESS + 1, false);
    CHECK(withoutTransportLayer.accepted);
    CHECK(withoutTransportLayer.acknowledge == 0);
    f.bcu->layerStatus() |= BCU_STATUS_TRANSPORT_LAYER;
    // Link layer off (bus monitor): taken, but no ACK (bus.cpp:613)
    f.bcu->layerStatus() &= ~BCU_STATUS_LINK_LAYER;
    const Reception withoutLinkLayer = receiveInInterrupt(f, F::OWN_ADDRESS, false);
    CHECK(withoutLinkLayer.accepted);
    CHECK(withoutLinkLayer.acknowledge == 0);
    f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER;
    checkBackendUntouched(f, transactionsBeforeOwn, busBytesBeforeOwn);

    // Broadcast: always taken and acknowledged (bus.cpp:537). An address table of length 0 accepts every group
    // address, one outside of the user memory has no readable length and accepts none (bus.cpp:545-547)
    const bool readable = GENERATE(false, true);
    CAPTURE(readable);
    if (readable)
    {
        loadAddressTable(f, addressTableOfLength0());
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

TEST_CASE("Bus interrupt with the RAM copy: the end of a transmission reads only RAM", "[bus][busIrqRam][no_eeprom_pointer]")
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
        // The transport layer repeats the T_ACK after a failed transmission up to TL4_MAX_REPETITION_COUNT times
        // (knx_tlayer4.cpp:617), the bus reports the failure after its own repetitions (bus.cpp:641-645, :724)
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

namespace
{
    constexpr uint16_t NEW_GROUP_ADDRESS = 0x0901; //!< only in the address table loaded again

    /** Which of the group addresses of the old and the new address table the bus interrupt accepts */
    std::vector<bool> acceptedGroupAddresses(const F& f)
    {
        return {receiveInInterrupt(f, F::GROUP_ADDRESS_1, true).accepted,
                receiveInInterrupt(f, F::GROUP_ADDRESS_2, true).accepted,
                receiveInInterrupt(f, NEW_GROUP_ADDRESS, true).accepted,
                receiveInInterrupt(f, UNKNOWN_GROUP_ADDRESS, true).accepted};
    }
} // namespace

/*
 * The copy of the group addresses is renewed when the load of the address table completes
 * (AddrTablesBCU2::refreshGroupAddresses()). The foreground reads the new table from the backend for it, the bus
 * interrupt can come at each of these reads. It sees the old table or the new one, never the new length with old
 * addresses, and reads only RAM.
 */
TEST_CASE("Bus interrupt with the RAM copy: while the copy is renewed it sees the old or the new table",
          "[bus][busIrqRam][no_eeprom_pointer]")
{
    BackendChoice store("store"); // the store lets the interrupt come in between its reads
    F f;
    downloadAndFlush(f);
    REQUIRE(copyActive(f));
    REQUIRE(f.irqStore != nullptr);

    // The new table has one group address, the old one two
    const Data newTable = {2, HIGH_BYTE(F::OWN_ADDRESS), lowByte(F::OWN_ADDRESS), HIGH_BYTE(NEW_GROUP_ADDRESS),
                           lowByte(NEW_GROUP_ADDRESS)};
    f.loadControlMem(OT_ADDR_TABLE, LC_START_LOADING);
    f.allocTaskSegmentMem(OT_ADDR_TABLE, F::ADDR_TABLE);
    f.memoryWriteChunked(F::ADDR_TABLE, newTable);
    const std::vector<bool> oldTable = acceptedGroupAddresses(f);
    CHECK(oldTable == std::vector<bool>{true, true, false, false});

    std::vector<std::vector<bool>> duringRenewal;
    f.irqStore->beforeForegroundRead = [&f, &duringRenewal]()
    {
        duringRenewal.push_back(acceptedGroupAddresses(f));
    };
    f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
    f.irqStore->beforeForegroundRead = nullptr;
    REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);

    const std::vector<bool> renewed = acceptedGroupAddresses(f);
    CHECK(renewed == std::vector<bool>{false, false, true, false});
    REQUIRE_FALSE(duringRenewal.empty());
    for (const std::vector<bool>& accepted : duringRenewal)
    {
        CHECK(((accepted == oldTable) || (accepted == renewed)));
    }
    CHECK(f.irqBackendCalls->total() == 0);
}

/*
 * Known limit: set an extension before bcu.begin(). BCU2::setUserMemoryExtension() (bcu2.cpp) sets the extension,
 * calls its begin() and only then switches on the copy of the group addresses. Set after bcu.begin(), with the bus
 * running, a bus interrupt in between reads the address table from the backend of the extension. The case pins
 * this behaviour down: the interrupt during begin() of the store reads it. It fails as soon as the copy
 * covers this window, then the expectation becomes 0.
 * Set before bcu.begin() with the SPI EEPROM as user EEPROM, setUserMemoryExtension() reads the user EEPROM before
 * its begin() for the copy (UserEepromSpi::earlyReads(), zeros); bcu.begin() reads the copy again.
 */
TEST_CASE("Bus interrupt with the RAM copy: an extension set after bcu.begin() is read in the interrupt, set it before",
          "[bus][busIrqRam][bus-irq-late-extension]")
{
    BackendChoice mirror("mirror");
    F f(std::vector<F::Range>{});
    downloadAndFlush(f);

    // The address table outside of the user EEPROM, in the range the extension brings
    loadAddressTable(f, {}, OUTSIDE_USER_MEMORY);
    auto* store = new InterruptedStore(f); // lives as long as the test program, like the bcu
    f.bcu->setUserMemoryExtension(new UserMemoryExtension(OUTSIDE_USER_MEMORY, UserEepromStore::PageSize, store));
    REQUIRE(store->interrupted);
    // The erased store has a table of length 255: its length, its last byte, 16 chunks of up to 16 addresses for the
    // search and the length again for an unknown group address (AddrTables::indexOfAddr(), Bus::handleTelegram())
    CHECK(store->irqCalls.read == 19);
    CHECK(store->irqCalls.total() == 19);
}

namespace
{
    /** Sets the MemMapper of the fixtures booted during the lifetime of the object before begin() if @p before */
    class MapperOrder
    {
    public:
        explicit MapperOrder(const bool before) { F::memMapperBeforeBegin = before; }
        ~MapperOrder() { F::memMapperBeforeBegin = false; }
        MapperOrder(const MapperOrder&) = delete;
        MapperOrder& operator=(const MapperOrder&) = delete;
    };

    /** Sets the extension of the fixtures booted during the lifetime of the object before begin() if @p before */
    class ExtensionOrder
    {
    public:
        explicit ExtensionOrder(const bool before) { F::extensionBeforeBegin = before; }
        ~ExtensionOrder() { F::extensionBeforeBegin = false; }
        ExtensionOrder(const ExtensionOrder&) = delete;
        ExtensionOrder& operator=(const ExtensionOrder&) = delete;
    };

    /** Checks that neither the user EEPROM nor the extension in the SPI chip of @p f was read before its begin() */
    void checkNoEarlyReads(const F& f)
    {
        REQUIRE(f.spiUserEeprom != nullptr);
        REQUIRE(f.extension != nullptr);
        CHECK(f.spiUserEeprom->earlyReads() == 0);
        CHECK(static_cast<const UserEepromSpi*>(f.extension->backend())->earlyReads() == 0);
    }
} // namespace

/*
 * The user EEPROM and an extension in the SPI EEPROM, the extension set before or after bcu.begin(): nothing is read
 * from the chip before its begin(). The bus interrupt finds the group addresses of a table in the extension in the
 * RAM copy, also after a restart, when bcu.begin() reads the table from the extension.
 */
TEST_CASE("Bus interrupt with the RAM copy: a table in an extension set before or after begin() is found",
          "[.][bus][busIrqRam][bus-irq-extension-order]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    BackendChoice spi("spi"); // the range of the MemMapper becomes an extension in the chip
    const ExtensionOrder order(beforeBegin);
    F f;
    checkNoEarlyReads(f);
    downloadAndFlush(f);
    loadAddressTable(f, F::addressTableBytes(), F::MAPPER_START);
    mask07xx::flush(f);

    f.restart();
    checkNoEarlyReads(f);
    REQUIRE(f.bcu->userEeprom->addrTabAddr() == F::MAPPER_START);
    REQUIRE(copyActive(f));
    const uint64_t transactions = F::spiChip().transactions;
    const uint64_t busBytes = F::spiChip().busBytes;
    CHECK(receiveInInterrupt(f, F::GROUP_ADDRESS_1, true).accepted);
    CHECK(receiveInInterrupt(f, F::GROUP_ADDRESS_2, true).accepted);
    CHECK_FALSE(receiveInInterrupt(f, UNKNOWN_GROUP_ADDRESS, true).accepted);
    checkBackendUntouched(f, transactions, busBytes);
}

TEST_CASE("Bus interrupt with a MemMapper: a table in the MemMapper is found without reading it",
          "[bus][busIrqRam][no_eeprom_pointer]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    BackendChoice mirror("mirror"); // the fixture has a MemMapper only with the RAM mirror
    const MapperOrder order(beforeBegin);
    F f;
    REQUIRE(f.irqMapperCalls != nullptr);
    downloadAndFlush(f);

    // The address table in the range of the MemMapper, loaded like ETS does it
    loadAddressTable(f, F::addressTableBytes(), F::MAPPER_START);
    uint8_t length = 0;
    REQUIRE_FALSE(f.bcu->BcuDefault::readUserMemory(F::MAPPER_START, &length, 1));
    REQUIRE(f.bcu->readUserMemory(F::MAPPER_START, &length, 1));

    const Reception known1 = receiveInInterrupt(f, F::GROUP_ADDRESS_1, true);
    const Reception known2 = receiveInInterrupt(f, F::GROUP_ADDRESS_2, true);
    const Reception unknown = receiveInInterrupt(f, UNKNOWN_GROUP_ADDRESS, true);
    const Reception phantom = receiveInInterrupt(f, F::PHANTOM_GROUP_ADDRESS, true); // behind the counted table
    CHECK(known1.accepted);
    CHECK(known1.acknowledge == SB_BUS_ACK);
    CHECK(known2.accepted);
    CHECK(known2.acknowledge == SB_BUS_ACK);
    CHECK_FALSE(unknown.accepted);
    CHECK_FALSE(phantom.accepted);
    CHECK(f.irqMapperCalls->total() == 0);

    // A new table loaded into the MemMapper replaces the group addresses
    Data table = F::addressTableBytes();
    table[0] = 2; // only GROUP_ADDRESS_1
    loadAddressTable(f, table, F::MAPPER_START);
    CHECK(receiveInInterrupt(f, F::GROUP_ADDRESS_1, true).accepted);
    CHECK_FALSE(receiveInInterrupt(f, F::GROUP_ADDRESS_2, true).accepted);
    CHECK(f.irqMapperCalls->total() == 0);
}

TEST_CASE("Bus interrupt with a MemMapper: a range added after setMemMapper() counts from the next loop()",
          "[bus][busIrqRam][no_eeprom_pointer]")
{
    BackendChoice mirror("mirror");
    F f(std::vector<F::Range>{}); // no MemMapper at the start
    downloadAndFlush(f);
    loadAddressTable(f, {}, F::MAPPER_START); // not in the user memory yet, the range comes later

    // Like an application that sets the MemMapper after begin() and adds its ranges after setMemMapper()
    BusIrqMapper late(F::MAPPER_FLASH, 0x1000, false);
    f.bcu->setMemMapper(&late);
    REQUIRE(late.addRange(F::MAPPER_START, F::MAPPER_END - F::MAPPER_START + 1) == MemMapper::Error::Success);
    Data table = F::addressTableBytes();
    REQUIRE(late.writeMemPtr(F::MAPPER_START, table.data(), table.size()) == MemMapper::Error::Success);
    f.bcu->loop();

    CHECK(receiveInInterrupt(f, F::GROUP_ADDRESS_1, true).accepted);
    CHECK(receiveInInterrupt(f, F::GROUP_ADDRESS_2, true).accepted);
    CHECK_FALSE(receiveInInterrupt(f, UNKNOWN_GROUP_ADDRESS, true).accepted);
    CHECK(late.irqCalls.total() == 0);
    f.bcu->setMemMapper(nullptr); // the MemMapper of the test ends before the bcu
}

TEST_CASE("Bus interrupt with a MemMapper: a table over the end of the user EEPROM into a range of the MemMapper",
          "[bus][busIrqRam][no_eeprom_pointer]")
{
    BackendChoice mirror("mirror");
    // A range right behind the user EEPROM, like the one out-cs-bim112 adds at 0x4b00
    constexpr uint32_t behindUserEeprom = F::USER_EEPROM_LAST + 1;
    F f(std::vector<F::Range>{{behindUserEeprom, 0x100}});
    REQUIRE(f.irqMapperCalls != nullptr);
    downloadAndFlush(f);

    // 20 entries from 16 bytes before the end: the second half of the table is in the MemMapper
    constexpr uint16_t nearEnd = behindUserEeprom - 16;
    Data table = F::addressTableBytes();
    table[0] = 20;
    loadAddressTable(f, table, nearEnd);
    CHECK_FALSE(receiveInInterrupt(f, F::GROUP_ADDRESS_1, true).accepted);
    CHECK_FALSE(receiveInInterrupt(f, UNKNOWN_GROUP_ADDRESS, true).accepted);
    CHECK(receiveInInterrupt(f, BROADCAST, true).accepted);
    CHECK(f.irqMapperCalls->total() == 0);
}

namespace
{
    constexpr uint16_t OTHER_OWN_ADDRESS = 0x1105; //!< own address of the BCU1 and the SYSTEMB below

    /** Lets the bus interrupt of @p bcu receive a group value write to @p destination, @return true if taken */
    bool receiveGroupInInterrupt(BcuDefault& bcu, const uint16_t destination)
    {
        return receiveInInterrupt(*bcu.bus, destination, true).accepted;
    }

    /** Boots @p bcu with an address table of the count @p count (with the own address), the group addresses of F */
    void setupBcu1(BCU1& bcu, const uint8_t count)
    {
        bcu.begin(0x0004, 0x2060, 0x01);
        bcu.setOwnAddress(OTHER_OWN_ADDRESS);
        const Data table = {count, HIGH_BYTE(OTHER_OWN_ADDRESS), lowByte(OTHER_OWN_ADDRESS),
                            HIGH_BYTE(F::GROUP_ADDRESS_1), lowByte(F::GROUP_ADDRESS_1),
                            HIGH_BYTE(F::GROUP_ADDRESS_2), lowByte(F::GROUP_ADDRESS_2)};
        REQUIRE(bcu.userEeprom->write(bcu.userEeprom->startAddr() + UserEepromBCU1::addrTableOffset(), table.data(),
                                      table.size()));
        bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    }
} // namespace

/*
 * The BCU1 searches its address table in the RAM mirror of the user EEPROM, it has no copy. Over the bus handler,
 * like the bus interrupt does, it doesn't call the MemMapper either.
 */
TEST_CASE("Bus interrupt of a BCU1: group telegrams over the bus handler read neither backend nor MemMapper",
          "[bus][busIrqRam]")
{
    const uint8_t count = GENERATE(as<uint8_t>(), 0, 1, 3);
    CAPTURE(count);
    IAP_Init_Flash(0xff);
    BCU1 bcu;
    setupBcu1(bcu, count);
    REQUIRE(bcu.userEeprom->backend() == nullptr); // the RAM mirror
    BusIrqMapper mapper(F::MAPPER_FLASH, 0x1000, false);
    REQUIRE(mapper.addRange(F::MAPPER_START, F::MAPPER_END - F::MAPPER_START + 1) == MemMapper::Error::Success);
    bcu.setMemMapper(&mapper);

    // Count 0 accepts every group address, count 1 holds only the own address (KNX 03_05_01 4.16.3.3.1)
    CHECK(receiveGroupInInterrupt(bcu, BROADCAST));
    CHECK(receiveGroupInInterrupt(bcu, F::GROUP_ADDRESS_1) == (count != 1));
    CHECK(receiveGroupInInterrupt(bcu, F::GROUP_ADDRESS_2) == (count != 1));
    CHECK(receiveGroupInInterrupt(bcu, UNKNOWN_GROUP_ADDRESS) == (count == 0));
    CHECK(mapper.irqCalls.total() == 0);
    bcu.setMemMapper(nullptr); // the MemMapper of the test ends before the bcu
}

namespace
{
    constexpr uint16_t SYSTEMB_TABLE = 0x3400;      //!< inside the user EEPROM 0x3300..0x3eff (userEepromSYSTEMB.h)
    constexpr uint32_t SYSTEMB_EXTENSION = 0x3f00;  //!< right behind the user EEPROM
    constexpr uint32_t SYSTEMB_MAPPER_FLASH = 0xe000;
    constexpr uint16_t SYSTEMB_MAPPER_START = 0x6000; //!< neither in the user EEPROM nor in the user RAM

    /** Address table of SYSTEMB: a count of 2 octets, high octet first, no own address (addr_tablesSYSTEMB.h) */
    Data systembAddressTable(const uint16_t count, const std::vector<uint16_t>& groupAddresses)
    {
        Data table = {static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count & 255)};
        for (const uint16_t address : groupAddresses)
        {
            table.push_back(static_cast<uint8_t>(address >> 8));
            table.push_back(static_cast<uint8_t>(address & 255));
        }
        return table;
    }
} // namespace

/*
 * The SYSTEMB keeps no copy of the group addresses, the bus interrupt searches the user EEPROM. Over the bus handler
 * it calls neither the MemMapper nor an extension in the store, also with a count over 255.
 */
TEST_CASE("Bus interrupt of a SYSTEMB: group telegrams over the bus handler read neither MemMapper nor extension",
          "[bus][systemb][busIrqRam]")
{
    const uint16_t count = GENERATE(as<uint16_t>(), 0, 1, 2, 300);
    CAPTURE(count);
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    std::vector<uint16_t> groupAddresses;
    if (count > 0)
    {
        groupAddresses.push_back(F::GROUP_ADDRESS_1);
    }
    for (uint16_t index = 2; index < count; index++)
    {
        groupAddresses.push_back(0x2000 + index);
    }
    if (count > 1)
    {
        groupAddresses.push_back(F::GROUP_ADDRESS_2); // the last entry
    }
    const Data table = systembAddressTable(count, groupAddresses);
    bcu.begin(0x0004, 0x0001, 0x01);
    bcu.setOwnAddress(OTHER_OWN_ADDRESS);
    REQUIRE(bcu.userEeprom->setAddrTabAddr(SYSTEMB_TABLE));
    REQUIRE(bcu.userEeprom->write(SYSTEMB_TABLE, table.data(), table.size()));
    bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    BusIrqMapper mapper(SYSTEMB_MAPPER_FLASH, 0x1000, false);
    REQUIRE(mapper.addRange(SYSTEMB_MAPPER_START, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    bcu.setMemMapper(&mapper);
    auto* store = new BusIrqBackend<UserEepromStore>(UserEepromStore::PageSize, 0); // lives as long as the program
    UserMemoryExtension extension(SYSTEMB_EXTENSION, UserEepromStore::PageSize, store);
    bcu.setUserMemoryExtension(&extension);

    // Length 0 accepts every group address, the table of SYSTEMB has no own address (KNX 03_05_01 4.16.8.2.4)
    CHECK(receiveGroupInInterrupt(bcu, BROADCAST));
    CHECK(receiveGroupInInterrupt(bcu, F::GROUP_ADDRESS_1));
    CHECK(receiveGroupInInterrupt(bcu, F::GROUP_ADDRESS_2) == (count != 1));
    CHECK(receiveGroupInInterrupt(bcu, UNKNOWN_GROUP_ADDRESS) == (count == 0));
    CHECK(mapper.irqCalls.total() == 0);
    CHECK(store->irqCalls.total() == 0);
    bcu.setUserMemoryExtension(nullptr);
    bcu.setMemMapper(nullptr); // the MemMapper of the test ends before the bcu
}
