/*
 * Tests of the group objects of SYSTEMB (com_objectsSYSTEMB.h) through their public interface: the tables are written
 * into the user memory like a download does, the effect is the value of a group object or the frame the bus sends.
 *
 * SYSTEMB address table: 2 octets count (big endian), then the group addresses, no individual address.
 * SYSTEMB association table: 2 octets count, then entries of 4 octets (address table index, object number),
 * both big endian. The address table index of the first group address is 1, like in indexOfAddr().
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <bus_line_model.h>
#include <iap_emu.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <cstring>
#include <iterator>
#include <memory>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint16_t FIRST_GROUP_ADDRESS = 0x0801; // 1/0/1, the address of the first object
    constexpr uint16_t OWN_ADDRESS = 0x1101; // 1.1.1, the source of the frames the bus sends
    constexpr uint64_t LINE_LIMIT = 2000000; // the longest time the line runs until it is quiet, in microseconds

    constexpr uint16_t ADDR_TABLE_ADDRESS = 0x3400;
    constexpr uint16_t ASSOC_TABLE_ADDRESS = 0x3800;
    constexpr uint16_t OBJECT_TABLE_ADDRESS = 0x3900;

    class SendLine;

    /// A frame the bus layer was given to send: its destination, APCI and the octet of the value of a 1 octet object
    struct SentGroupFrame
    {
        uint16_t destination;
        ApciCommand apci;
        uint8_t value;
    };

    /**
     * The SYSTEMB device. While recording, it keeps every frame given to the bus layer and releases the send buffer
     * at once, so that one request can send several frames without a line. Otherwise the frames go to the bus.
     */
    class RecordingBcu final : public SYSTEMB
    {
    public:
        bool recording = false;
        std::vector<std::vector<uint8_t>> sent;

    protected:
        void send(unsigned char* telegram, const unsigned short length) override
        {
            if (!recording)
            {
                SYSTEMB::send(telegram, length);
                return;
            }
            sent.emplace_back(telegram, telegram + length);
            finishedSendingTelegram(true);
        }
    };

    struct Fixture
    {
        RecordingBcu bcu;
        int objectsInTable = 0;         //!< the number of group objects the test wrote into the group object table
        std::unique_ptr<SendLine> line; //!< the line of sentAddress(), started on its first call

        Fixture()
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(ADDR_TABLE_ADDRESS));
            REQUIRE(bcu.userEeprom->setAssocTabAddr(ASSOC_TABLE_ADDRESS));
            bcu.userEeprom->setCommsTabAddr(OBJECT_TABLE_ADDRESS);
        }

        uint8_t* memory(const uint16_t address)
        {
            return &bcu.userEeprom->mirror()[address - bcu.userEeprom->startAddr()];
        }

        void putWord(uint8_t* ptr, const int value)
        {
            ptr[0] = value >> 8;
            ptr[1] = value & 255;
        }

        void setAddressCount(const int count) { putWord(memory(ADDR_TABLE_ADDRESS), count); }

        // index 1 is the first group address
        void putAddress(const int index, const int value) { putWord(memory(ADDR_TABLE_ADDRESS) + index * 2, value); }

        void setAssocCount(const int count) { putWord(memory(ASSOC_TABLE_ADDRESS), count); }

        void putAssoc(const int entry, const int addressIndex, const int objno)
        {
            uint8_t* ptr = memory(ASSOC_TABLE_ADDRESS) + 2 + entry * 4;
            putWord(ptr, addressIndex);
            putWord(ptr + 2, objno);
        }

        void setObjectCount(const int count)
        {
            putWord(memory(OBJECT_TABLE_ADDRESS), count);
            objectsInTable = count;
        }

        // one octet per object value, objects with transmit, write and communication enabled
        void setObjects(const int count)
        {
            setObjectCount(count);
            for (int i = 0; i < count; ++i)
            {
                memory(OBJECT_TABLE_ADDRESS)[2 + i * 2] = COMCONF_TRANS | COMCONF_WRITE_COMM;
                memory(OBJECT_TABLE_ADDRESS)[3 + i * 2] = BYTE_1;
            }
        }

        // SYSTEM B object type, the value size follows from it (ComObjectsSYSTEMB::objectSize())
        void setObjectType(const int objno, const uint8_t type) { memory(OBJECT_TABLE_ADDRESS)[3 + objno * 2] = type; }

        // object n is flagged with the configuration octet of its descriptor
        void setObjectFlags(const int objno, const uint8_t flags)
        {
            memory(OBJECT_TABLE_ADDRESS)[2 + objno * 2] = flags;
        }

        void receiveWrite(const int addr, const int value)
        {
            receiveWrite(addr, std::vector<uint8_t>{static_cast<uint8_t>(value)});
        }

        /// Let the group objects receive an A_GroupValue_Write or A_GroupValue_Response with a value of 1 octet
        void receiveGroup(const int addr, const ApciCommand apci, const uint8_t value)
        {
            std::vector<uint8_t> telegram = {0xBC, 0x11, 0x02, 0x00, 0x00, 0xE2, 0x00, 0x00, value};
            setApciCommand(telegram.data(), apci, 0);
            bcu.comObjects->processGroupTelegram(addr, apci, telegram.data());
        }

        /**
         * @brief Let the group objects receive an A_GroupValue_Read from the bus.
         * @param addr Group address
         * @return the frames the bus layer was given to send because of it, in the order of sending
         */
        std::vector<SentGroupFrame> readRequest(const int addr)
        {
            std::vector<uint8_t> telegram = {0xBC, 0x11, 0x02, 0x00, 0x00, 0xE1, 0x00, 0x00};
            setApciCommand(telegram.data(), APCI_GROUP_VALUE_READ_PDU, 0);
            bcu.sent.clear();
            bcu.recording = true;
            bcu.comObjects->processGroupTelegram(addr, APCI_GROUP_VALUE_READ_PDU, telegram.data());
            bcu.recording = false;

            std::vector<SentGroupFrame> frames;
            for (std::vector<uint8_t>& sent : bcu.sent)
            {
                SentGroupFrame frame{};
                frame.destination = lpduDestinationAddress(sent.data());
                frame.apci = apciCommand(sent.data());
                frame.value = sent[apciDataIndex(sent.data())];
                frames.push_back(frame);
            }
            return frames;
        }

        /**
         * @brief Let the group objects receive an A_GroupValue_Write with value octets.
         * @param addr       Group address
         * @param data       Value octets after the APCI octet
         * @param apduLength APDU length in the frame, -1 for the length of the data plus the APCI octet.
         *                   The frame is an extended frame above 15 octets, it always holds all data octets.
         */
        void receiveWrite(const int addr, const std::vector<uint8_t>& data, int apduLength = -1)
        {
            if (apduLength < 0)
            {
                apduLength = static_cast<int>(data.size()) + 1;
            }
            std::vector<uint8_t> telegram;
            if (apduLength > 15)
            {
                telegram = {0x3C, 0xE0, 0x11, 0x02, 0x00, 0x00, static_cast<uint8_t>(apduLength)};
            }
            else
            {
                // standard frame control byte, otherwise telegramTpciIndex() treats the telegram as an extended frame
                telegram = {0xBC, 0x11, 0x02, 0x00, 0x00, static_cast<uint8_t>(0xE0 | apduLength)};
            }
            telegram.push_back(0x00); // TPCI T_Data_Group
            telegram.push_back(0x80); // APCI A_GroupValue_Write
            telegram.insert(telegram.end(), data.begin(), data.end());
            bcu.comObjects->processGroupTelegram(addr, APCI_GROUP_VALUE_WRITE_PDU, telegram.data());
        }

        /**
         * The group address the object @p objno sends its value to, its first group address: objectWrite() requests
         * the transmission and the bus sends the A_GroupValue_Write on the line. 0 if the object sends nothing.
         */
        uint16_t sentAddress(int objno);
    };

    /** The bus of the fixture on a line with another device that acknowledges every frame the bus sends */
    class SendLine
    {
    public:
        explicit SendLine(Fixture& f) :
            model(startBus(f))
        {
            REQUIRE(model.runUntilQuiet(LINE_LIMIT)); // the bus waits for a quiet line after begin()
            model.answerWith(SB_BUS_ACK);
        }

        /** Forgets the frames sent so far */
        void clearSent() { model.clearSent(); }

        /** Runs the line until it is quiet. @return the frames the bus sent without the acknowledges */
        std::vector<BusLineModel::Bytes> sentFrames()
        {
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            std::vector<BusLineModel::Bytes> frames;
            for (const BusLineModel::Frame& sent: model.sent())
            {
                CHECK(sent.parityOk);
                if (sent.bytes.front() & SB_TEL_ACK_FRAME_FLAG)
                {
                    frames.push_back(sent.bytes);
                }
            }
            return frames;
        }

    private:
        static Bus& startBus(Fixture& f)
        {
            f.bcu.bus->begin(OWN_ADDRESS);
            return *f.bcu.bus;
        }

        BusLineModel model;
    };

    uint16_t Fixture::sentAddress(const int objno)
    {
        if (line == nullptr)
        {
            line = std::make_unique<SendLine>(*this);
        }
        line->clearSent();
        constexpr unsigned int SENT_VALUE = 0; // the initial value: the checks of received values stay valid
        bcu.comObjects->objectWrite(objno, SENT_VALUE);
        // every call searches the objects from the one behind the last one sent, so objectsInTable + 1 calls reach all
        bool sent = false;
        for (int call = 0; (call <= objectsInTable) && !sent; ++call)
        {
            sent = bcu.comObjects->sendNextGroupTelegram();
        }
        const std::vector<BusLineModel::Bytes> frames = line->sentFrames();
        if (!sent)
        {
            CHECK(frames.empty());
            return 0;
        }
        REQUIRE(frames.size() == 1);
        return lpduDestinationAddress(frames[0].data());
    }

    struct LongObject
    {
        uint8_t type; // SYSTEM B object type
        int size;     // value size in octets
    };

    // values above 14 octets need an APDU above 15 octets, that is an extended frame
    constexpr LongObject LONG_OBJECTS[] = {{21, 15}, {30, 24}};
    constexpr int LONG_OBJECT_COUNT = sizeof(LONG_OBJECTS) / sizeof(LONG_OBJECTS[0]);

    // object n has the group address 0x0801 + n
    void setLongObjects(Fixture& f)
    {
        f.setAddressCount(LONG_OBJECT_COUNT);
        f.setObjects(LONG_OBJECT_COUNT);
        f.setAssocCount(LONG_OBJECT_COUNT);
        for (int i = 0; i < LONG_OBJECT_COUNT; ++i)
        {
            f.putAddress(i + 1, 0x0801 + i);
            f.setObjectType(i, LONG_OBJECTS[i].type);
            f.putAssoc(i, i + 1, i + 1);
        }
    }

    std::vector<uint8_t> longValue(const int objno)
    {
        std::vector<uint8_t> value(LONG_OBJECTS[objno].size);
        for (size_t i = 0; i < value.size(); ++i)
        {
            value[i] = static_cast<uint8_t>(0x40 * objno + i + 1);
        }
        return value;
    }
} // namespace

TEST_CASE("SYSTEMB group object sends to its first group address", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture f;

    SECTION("less than 256 group addresses")
    {
        f.setAddressCount(3);
        f.putAddress(1, 0x0801);
        f.putAddress(2, 0x0802);
        f.putAddress(3, 0x0803);
        f.putAddress(4, 0xa55a); // behind the table
        f.setAssocCount(4);
        f.putAssoc(0, 2, 5);
        f.putAssoc(1, 1, 5);
        f.putAssoc(2, 3, 6);
        f.putAssoc(3, 4, 7); // association behind the address table
        f.setObjects(7);

        uint16_t length = 0;
        REQUIRE(f.bcu.addrTables->tableLength(length));
        CHECK(length == 3);
        CHECK(f.sentAddress(4) == 0x0802);
        CHECK(f.sentAddress(5) == 0x0803);
        CHECK(f.sentAddress(6) == 0);
        CHECK(f.sentAddress(7) == 0);
    }

    SECTION("256 and more group addresses")
    {
        constexpr int ADDRESS_COUNT = 300;
        f.setAddressCount(ADDRESS_COUNT);
        for (int i = 1; i <= ADDRESS_COUNT; ++i)
        {
            f.putAddress(i, 0x2000 + i);
        }
        f.putAddress(ADDRESS_COUNT + 1, 0xa55a); // behind the table
        f.setAssocCount(4);
        f.putAssoc(0, 1, 2);
        f.putAssoc(1, 257, 0x0103);
        f.putAssoc(2, ADDRESS_COUNT, 9);
        f.putAssoc(3, ADDRESS_COUNT + 1, 10); // association behind the address table
        f.setObjects(0x0103);

        uint16_t length = 0;
        REQUIRE(f.bcu.addrTables->tableLength(length));
        CHECK(length == ADDRESS_COUNT);
        CHECK(f.sentAddress(1) == 0x2001);
        CHECK(f.sentAddress(0x0102) == 0x2000 + 257);
        CHECK(f.sentAddress(8) == 0x2000 + ADDRESS_COUNT);
        CHECK(f.sentAddress(9) == 0);
    }

    SECTION("ASAP starts at 1, the object number of the application at 0")
    {
        f.setAddressCount(2);
        f.putAddress(1, 0x0801);
        f.putAddress(2, 0x0802);
        f.setAssocCount(2);
        f.putAssoc(0, 1, 1);
        f.putAssoc(1, 2, 0); // ASAP 0 does not exist
        f.setObjects(2);
        CHECK(f.sentAddress(0) == 0x0801);
        CHECK(f.sentAddress(1) == 0);
    }

    SECTION("address table index zero is no group address")
    {
        f.setAddressCount(1);
        f.putAddress(1, 0x0801);
        f.setAssocCount(1);
        f.putAssoc(0, 0, 5);
        f.setObjects(5);
        CHECK(f.sentAddress(4) == 0);
    }
}

namespace
{
    /**
     * The group object table holds @p count objects: a group telegram reaches the last one, ASAP @p count, and not the
     * ASAP behind it
     */
    void checkObjectCount(Fixture& f, const int count)
    {
        constexpr unsigned int VALUE = 0x5A;
        f.setObjects(count);
        f.setAssocCount(2);
        f.putAssoc(0, 1, count);
        f.putAssoc(1, 1, count + 1); // behind the group object table
        f.receiveWrite(FIRST_GROUP_ADDRESS, VALUE);
        CHECK(f.bcu.comObjects->objectRead(count - 1) == VALUE);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == count - 1);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }
} // namespace

TEST_CASE("SYSTEMB number of group objects has two octets", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture f;
    f.setAddressCount(1);
    f.putAddress(1, FIRST_GROUP_ADDRESS);

    SECTION("empty table")
    {
        f.setObjects(0);
        f.setAssocCount(1);
        f.putAssoc(0, 1, 1);
        f.receiveWrite(FIRST_GROUP_ADDRESS, 0x5A);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }

    SECTION("less than 256 group objects")
    {
        checkObjectCount(f, 3);
    }

    SECTION("256 and more group objects")
    {
        checkObjectCount(f, 300);
    }
}

TEST_CASE("SYSTEMB group telegram is assigned to the object number ASAP minus one", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture f;

    f.setAddressCount(3);
    f.putAddress(1, 0x0801);
    f.putAddress(2, 0x0802);
    f.putAddress(3, 0x0803);
    f.setObjects(3);
    f.setAssocCount(3);
    f.putAssoc(0, 1, 1); // ASAP 1 is object 0
    f.putAssoc(1, 2, 2);
    f.putAssoc(2, 3, 3); // ASAP 3 is the last object

    SECTION("first object")
    {
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(0) == 0x11);
        CHECK(f.bcu.comObjects->objectRead(1) == 0);
        CHECK(f.bcu.comObjects->objectRead(2) == 0);
    }

    SECTION("last object")
    {
        f.receiveWrite(0x0803, 0x33);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
        CHECK(f.bcu.comObjects->objectRead(1) == 0);
        CHECK(f.bcu.comObjects->objectRead(2) == 0x33);
    }

    SECTION("ASAP behind the group object table is ignored")
    {
        f.putAssoc(2, 3, 4);
        f.receiveWrite(0x0803, 0x33);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
        CHECK(f.bcu.comObjects->objectRead(1) == 0);
        CHECK(f.bcu.comObjects->objectRead(2) == 0);
    }
}

// KNX 03_05_01 4.17.5.2.5: with the length 0 of the loaded association table the standard association table is used,
// the ASAP (object number + 1) is the TSAP (index in the group address table, the first group address is 1)
TEST_CASE("SYSTEMB association table of length 0 is the standard association table", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture f;

    f.setAddressCount(3);
    f.putAddress(1, 0x0801);
    f.putAddress(2, 0x0802);
    f.putAddress(3, 0x0803);
    f.setObjects(3);
    f.setAssocCount(0);
    f.bcu.userEeprom->setLoadState(OBJECT_IDX_ASSOCIATION_TABLE, LS_LOADED);

    SECTION("a received group telegram updates the object with the number of the index")
    {
        f.receiveWrite(0x0802, 0x22);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
        CHECK(f.bcu.comObjects->objectRead(1) == 0x22);
        CHECK(f.bcu.comObjects->objectRead(2) == 0);
        f.receiveWrite(0x0803, 0x33);
        CHECK(f.bcu.comObjects->objectRead(2) == 0x33);
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(0) == 0x11);
    }

    SECTION("an object is sent to the group address with its index")
    {
        CHECK(f.sentAddress(0) == 0x0801);
        CHECK(f.sentAddress(1) == 0x0802);
        CHECK(f.sentAddress(2) == 0x0803);
    }

    SECTION("more group addresses than group objects: the addresses behind the last object are ignored")
    {
        f.setAddressCount(4);
        f.putAddress(4, 0x0804);
        f.setObjects(2);
        f.receiveWrite(0x0803, 0x33);
        f.receiveWrite(0x0804, 0x44);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
        CHECK(f.bcu.comObjects->objectRead(1) == 0);
        CHECK(f.bcu.comObjects->objectRead(2) == 0);
        f.receiveWrite(0x0802, 0x22);
        CHECK(f.bcu.comObjects->objectRead(1) == 0x22);
    }

    SECTION("more group objects than group addresses: the objects behind the last address have no address")
    {
        f.setAddressCount(2);
        f.setObjects(4);
        CHECK(f.sentAddress(1) == 0x0802);
        CHECK(f.sentAddress(2) == 0);
        CHECK(f.sentAddress(3) == 0);
        f.receiveWrite(0x0802, 0x22);
        CHECK(f.bcu.comObjects->objectRead(1) == 0x22);
        CHECK(f.bcu.comObjects->objectRead(2) == 0);
    }

    SECTION("an empty group address table gives no association")
    {
        f.setAddressCount(0);
        CHECK(f.sentAddress(0) == 0);
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
    }

    SECTION("not in the load state Loaded the content of the table is not valid")
    {
        const uint8_t notLoadedStates[] = {LS_UNLOADED, LS_LOADING, LS_ERROR};
        for (const uint8_t state : notLoadedStates)
        {
            f.bcu.userEeprom->setLoadState(OBJECT_IDX_ASSOCIATION_TABLE, state);
            f.receiveWrite(0x0801, 0x11);
            CHECK(f.bcu.comObjects->objectRead(0) == 0);
            CHECK(f.sentAddress(0) == 0);
        }
    }

    SECTION("without an allocated table there is no association")
    {
        REQUIRE(f.bcu.userEeprom->setAssocTabAddr(0));
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
        CHECK(f.sentAddress(0) == 0);
    }

    SECTION("a table with entries replaces the standard association table")
    {
        f.setAssocCount(1);
        f.putAssoc(0, 3, 1); // the address 3 belongs to the object 0, the standard table is not used any more
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(0) == 0);
        f.receiveWrite(0x0803, 0x33);
        CHECK(f.bcu.comObjects->objectRead(0) == 0x33);
        CHECK(f.sentAddress(0) == 0x0803);
        CHECK(f.sentAddress(1) == 0);
    }
}

TEST_CASE("SYSTEMB RAM flags of the group objects", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture f;

    f.setAddressCount(2);
    f.putAddress(1, 0x0801);
    f.putAddress(2, 0x0802);
    f.setObjects(3);
    f.setAssocCount(2);
    f.putAssoc(0, 1, 1);
    f.putAssoc(1, 2, 3);

    const uint8_t* flags = f.bcu.comObjects->objectFlagsTable();
    uint8_t* valueEnd = f.bcu.comObjects->objectValuePtr(3);

    SECTION("the flags follow the values and start cleared")
    {
        REQUIRE(flags != nullptr);
        CHECK(flags == valueEnd);
        CHECK(flags[0] == 0);
        CHECK(flags[1] == 0);
    }

    SECTION("objectWrite sets the transmit request and the first group address is sent")
    {
        SendLine line(f);
        f.bcu.comObjects->objectWrite(0, 0x5a);
        CHECK((flags[0] & 0x0f) == COMFLAG_TRANSREQ);
        CHECK((flags[0] & 0xf0) == 0);

        CHECK(f.bcu.comObjects->sendNextGroupTelegram());
        const std::vector<BusLineModel::Bytes> sent = line.sentFrames();
        REQUIRE(sent.size() == 1);
        CHECK(lpduDestinationAddress(sent[0].data()) == FIRST_GROUP_ADDRESS);
    }

    SECTION("the odd object uses the high nibble")
    {
        f.bcu.comObjects->objectWrite(2, 0x5a);
        CHECK(flags[0] == 0);
        CHECK((flags[1] & 0x0f) == COMFLAG_TRANSREQ);
    }

    SECTION("a received group telegram sets the update flag")
    {
        f.receiveWrite(0x0802, 0x77);
        CHECK(f.bcu.comObjects->objectRead(2) == 0x77);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == 2);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }

    SECTION("too many group objects for the user RAM have no flags")
    {
        f.setObjects(520); // 520 values and 260 flag octets do not fit into 770 octets
        CHECK(f.bcu.comObjects->objectFlagsTable() == nullptr);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
        f.bcu.comObjects->objectWrite(0, 1);
        CHECK(f.bcu.comObjects->objectRead(0) == 1);
    }
}

// Current behaviour, the spec leaves it open: after the bus took the frame, KNX 03_05_01 Table 33 knows the
// transmission status "Transmitting" (10b, optional) and the result of the confirmation "Idle; OK" (00b) or
// "Idle; Error" (01b). The library does not evaluate the confirmation (com_objects.cpp, sendNextGroupTelegram()) and
// shows "Idle; Error" until the next request.
TEST_CASE("SYSTEMB transmission status of a group object after the send",
          "[com_objects_systemb][systemb][interpretation]")
{
    IAP_Init_Flash(0xff);
    Fixture f;
    f.setAddressCount(1);
    f.putAddress(1, FIRST_GROUP_ADDRESS);
    f.setObjects(1);
    f.setAssocCount(1);
    f.putAssoc(0, 1, 1);
    const uint8_t* flags = f.bcu.comObjects->objectFlagsTable();
    REQUIRE(flags != nullptr);

    SendLine line(f);
    f.bcu.comObjects->objectWrite(0, 0x5a);
    REQUIRE(f.bcu.comObjects->sendNextGroupTelegram());
    CHECK((flags[0] & COMFLAG_TRANS_MASK) == COMFLAG_ERROR);
    CHECK(line.sentFrames().size() == 1);
}

TEST_CASE("SYSTEMB group object values above 14 octets are sent only in an extended frame",
          "[systemb][com_objects_systemb]")
{
    for (int objno = 0; objno < LONG_OBJECT_COUNT; ++objno)
    {
        const int size = LONG_OBJECTS[objno].size;
        INFO("objno " << objno << ", " << size << " octets");
        IAP_Init_Flash(0xff);
        Fixture f;
        setLongObjects(f);
        REQUIRE(f.bcu.comObjects->objectSize(objno) == size);

        // mark the send buffer, it is free again afterwards
        uint8_t* sendBuffer = f.bcu.acquireSendBuffer();
        memset(sendBuffer, 0xa5, TelegramBufferSize);
        f.bcu.finishedSendingTelegram(true);

        const std::vector<uint8_t> value = longValue(objno);
        f.bcu.comObjects->objectWrite(objno, value.data());
        CHECK(f.bcu.comObjects->sendNextGroupTelegram());
#if SBLIB_MAX_APDU_LENGTH > 15
        // BusLineModel decodes standard frames only: the extended frame is read from the send buffer the bus sends from
        REQUIRE(f.bcu.bus->sendingFrame());
        const uint8_t* sent = sendBuffer;
        CHECK(sent[0] == 0x30); // extended frame, priority system
        CHECK(sent[1] == 0xE0); // group address, hop count 6
        CHECK(sent[4] == 0x08);
        CHECK(sent[5] == 0x01 + objno);
        CHECK(sent[6] == size + 1);
        CHECK(sent[7] == 0x00);
        CHECK(sent[8] == 0x80);
        for (int i = 0; i < size; ++i)
        {
            INFO("octet " << i);
            CHECK(sent[9 + i] == value[size - 1 - i]);
        }
#else
        // the APDU does not fit into a standard frame: nothing is written into the send buffer and nothing is sent
        CHECK_FALSE(f.bcu.bus->sendingFrame());
        for (int i = 0; i < TelegramBufferSize; ++i)
        {
            INFO("octet " << i);
            CHECK(sendBuffer[i] == 0xa5);
        }
#endif
    }
}

TEST_CASE("SYSTEMB group object values above 14 octets need the exact APDU length", "[systemb][com_objects_systemb]")
{
    // receive a telegram with the given APDU length and check value and update flag of the object
    const auto receive = [](const int objno, const int apduLength, const bool updated)
    {
        const int size = LONG_OBJECTS[objno].size;
        INFO("objno " << objno << ", " << size << " octets, APDU length " << apduLength);
        IAP_Init_Flash(0xff);
        Fixture f;
        setLongObjects(f);
        const std::vector<uint8_t> value = longValue(objno);
        std::vector<uint8_t> data = value;
        while (static_cast<int>(data.size()) + 1 < apduLength)
        {
            data.push_back(0xee); // octets of a value that is too long
        }
        f.receiveWrite(0x0801 + objno, data, apduLength);

        const uint8_t* objectValue = f.bcu.comObjects->objectValuePtr(objno);
        for (int i = 0; i < size; ++i)
        {
            INFO("octet " << i);
            if (updated)
            {
                CHECK(objectValue[i] == value[size - 1 - i]);
            }
            else
            {
                CHECK(objectValue[i] == 0);
            }
        }
        if (updated)
        {
            CHECK(f.bcu.comObjects->nextUpdatedObject() == objno);
        }
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    };

    SECTION("a standard frame changes neither value nor update flag")
    {
        for (int objno = 0; objno < LONG_OBJECT_COUNT; ++objno)
        {
            receive(objno, 15, false);
        }
    }

#if SBLIB_MAX_APDU_LENGTH > 15
    SECTION("an extended frame one octet too short changes neither value nor update flag")
    {
        for (int objno = 0; objno < LONG_OBJECT_COUNT; ++objno)
        {
            receive(objno, LONG_OBJECTS[objno].size, false);
        }
    }

    SECTION("an extended frame with the whole value updates the object")
    {
        for (int objno = 0; objno < LONG_OBJECT_COUNT; ++objno)
        {
            receive(objno, LONG_OBJECTS[objno].size + 1, true);
        }
    }

    SECTION("an extended frame one octet too long changes neither value nor update flag")
    {
        for (int objno = 0; objno < LONG_OBJECT_COUNT; ++objno)
        {
            receive(objno, LONG_OBJECTS[objno].size + 2, false);
        }
    }
#endif
}

TEST_CASE("SYSTEMB group object value one octet too long in a standard frame", "[systemb][com_objects_systemb]")
{
    // values above 14 octets need an extended frame, so a standard frame is checked with 13 octets (type 20)
    IAP_Init_Flash(0xff);
    Fixture f;
    setLongObjects(f);
    f.setObjectType(0, 20);
    REQUIRE(f.bcu.comObjects->objectSize(0) == 13);
    const uint8_t* objectValue = f.bcu.comObjects->objectValuePtr(0);
    std::vector<uint8_t> value(14, 0x5a);

    SECTION("an APDU of 15 octets changes neither value nor update flag")
    {
        f.receiveWrite(0x0801, value);
        for (int i = 0; i < 13; ++i)
        {
            INFO("octet " << i);
            CHECK(objectValue[i] == 0);
        }
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }

    SECTION("an APDU of 14 octets updates the object")
    {
        value.pop_back();
        f.receiveWrite(0x0801, value);
        for (int i = 0; i < 13; ++i)
        {
            INFO("octet " << i);
            CHECK(objectValue[i] == 0x5a);
        }
        CHECK(f.bcu.comObjects->nextUpdatedObject() == 0);
    }
}

TEST_CASE("SYSTEMB group object value is not read behind the received octets", "[systemb][com_objects_systemb]")
{
    // The data link layer passes a correct frame whatever its length field says (KNX 03_02_02 2.4.2 p. 38,
    // example 1), the telegram length is the number of received octets including the checksum. A pattern lies
    // behind them in the buffer; the length field matches the object, the value octets are 0x5a.
    const auto receive = [](const uint8_t type, const int receivedValueOctets, const bool updated)
    {
        constexpr uint8_t PATTERN = 0xa5;
        IAP_Init_Flash(0xff);
        Fixture f;
        setLongObjects(f);
        f.setObjectType(0, type);
        const int size = f.bcu.comObjects->objectSize(0);
        const auto apduLength = static_cast<uint8_t>(size + 1);
        INFO("object of " << size << " octets, " << receivedValueOctets << " value octets received");
        std::vector<uint8_t> frame;
        if (apduLength > 15)
        {
            frame = {0x3C, 0xE0, 0x11, 0x02, 0x08, 0x01, apduLength};
        }
        else
        {
            frame = {0xBC, 0x11, 0x02, 0x08, 0x01, static_cast<uint8_t>(0xE0 | apduLength)};
        }
        frame.push_back(0x00); // TPCI T_Data_Group
        frame.push_back(0x80); // APCI A_GroupValue_Write
        frame.insert(frame.end(), receivedValueOctets, 0x5a);
        uint8_t checksum = 0xff;
        for (const uint8_t octet : frame)
        {
            checksum ^= octet;
        }
        frame.push_back(checksum);

        Bus* bus = f.bcu.bus;
        REQUIRE(frame.size() <= TelegramBufferSize);
        memset(bus->telegram, PATTERN, TelegramBufferSize);
        memcpy(bus->telegram, frame.data(), frame.size());
        bus->telegramLen = static_cast<TelegramLength>(frame.size());
        f.bcu.processTelegram(bus->telegram, bus->telegramLen);
        CHECK(bus->telegramLen == 0);

        const uint8_t* objectValue = f.bcu.comObjects->objectValuePtr(0);
        for (int i = 0; i < size; ++i)
        {
            INFO("octet " << i);
            if (updated)
            {
                CHECK(objectValue[i] == 0x5a);
            }
            else
            {
                CHECK(objectValue[i] == 0);
            }
        }
        if (updated)
        {
            CHECK(f.bcu.comObjects->nextUpdatedObject() == 0);
        }
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    };

    // type 20: 13 octets in a standard frame, type 30: 24 octets in an extended frame
    SECTION("standard frame, only the APCI octet received")
    {
        receive(20, 0, false);
    }
    SECTION("standard frame, value one octet short")
    {
        receive(20, 12, false);
    }
    SECTION("standard frame, whole value")
    {
        receive(20, 13, true);
    }
#if SBLIB_MAX_APDU_LENGTH > 15
    SECTION("extended frame, only the APCI octet received")
    {
        receive(30, 0, false);
    }
    SECTION("extended frame, value one octet short")
    {
        receive(30, 23, false);
    }
    SECTION("extended frame, whole value")
    {
        receive(30, 24, true);
    }
#endif
}

namespace
{
    /// The association table reaches into the third chunk: two octets count, four octets per entry
    constexpr int ASSOCIATIONS_TO_THE_END = 2 * AddrTables::TableReadChunk + 1;
    constexpr int ASSOCIATION_TABLE_SIZE = 2 + 4 * ASSOCIATIONS_TO_THE_END;
    /// Behind the user EEPROM, whose last octet is not part of the allocation range
    constexpr uint32_t EEPROM_END = UserEepromSYSTEMB::USER_EEPROM_START + UserEepromSYSTEMB::USER_EEPROM_SIZE;
    constexpr uint16_t LAST_EEPROM_BYTE = EEPROM_END - 1;
    constexpr uint16_t ASSOCIATION_TABLE_TO_THE_END = LAST_EEPROM_BYTE + 1 - ASSOCIATION_TABLE_SIZE;

    /**
     * Association table at @p tableAddress: the entry @p connectedEntry connects the group address 1 with its object
     * (the entry n holds the ASAP n + 1, object n), the others no group address. Entries behind the user EEPROM are not
     * written.
     */
    void putAssociationTableAt(Fixture& f, const uint16_t tableAddress, const int connectedEntry)
    {
        REQUIRE(f.bcu.userEeprom->setAssocTabAddr(tableAddress));
        uint8_t* table = f.memory(tableAddress);
        f.putWord(table, ASSOCIATIONS_TO_THE_END);
        for (int entry = 0; entry < ASSOCIATIONS_TO_THE_END; ++entry)
        {
            if (tableAddress + 2 + 4 * (entry + 1) > LAST_EEPROM_BYTE + 1)
            {
                break;
            }
            uint8_t* assoc = table + 2 + 4 * entry;
            if (entry == connectedEntry)
            {
                f.putWord(assoc, 1);
            }
            else
            {
                f.putWord(assoc, 0);
            }
            f.putWord(assoc + 2, entry + 1);
        }
    }
} // namespace

TEST_CASE("SYSTEMB association table over the end of the EEPROM updates no object", "[systemb][com_objects_systemb]")
{
    // the association in the first chunk and in the second one
    const int connectedEntry = GENERATE(0, AddrTables::TableReadChunk);
    CAPTURE(connectedEntry);
    IAP_Init_Flash(0xff);
    Fixture f;
    f.setAddressCount(1);
    f.putAddress(1, 0x0801);
    f.setObjects(AddrTables::TableReadChunk + 1);

    SECTION("the table ends at the last byte of the EEPROM")
    {
        putAssociationTableAt(f, ASSOCIATION_TABLE_TO_THE_END, connectedEntry);
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(connectedEntry) == 0x11);
    }

    SECTION("the table ends one byte behind the EEPROM, the first chunk is not processed either")
    {
        putAssociationTableAt(f, ASSOCIATION_TABLE_TO_THE_END + 1, connectedEntry);
        f.receiveWrite(0x0801, 0x11);
        CHECK(f.bcu.comObjects->objectRead(connectedEntry) == 0);
    }
}

namespace
{
    /**
     * SYSTEM B object types with the size of their value in octets, as ComObjectsSYSTEMB::objectSize()
     * (com_objectsSYSTEMB.cpp, KNX spec v2.1 3/5/1 section 4.12.5.2.4.1.4). Three sizes, so the order of the sizes
     * differs from chunk to chunk of the descriptors.
     */
    struct SizedObject
    {
        uint8_t type; // SYSTEM B object type
        int size;     // value size in octets
    };

    constexpr SizedObject MIXED_OBJECTS[] = {{BIT_1, 1}, {BYTE_2, 2}, {BYTE_4, 4}};
    constexpr int MIXED_OBJECT_KINDS = sizeof(MIXED_OBJECTS) / sizeof(MIXED_OBJECTS[0]);

    /// The group objects reach into the third chunk of descriptors
    constexpr int OBJECTS_OVER_CHUNKS = 2 * ComObjectsSYSTEMB::DESCRIPTOR_READ_CHUNK + 3;

    /// A descriptor that can't be read has the type 0, its value has one octet (ComObjectsSYSTEMB::objectConfig())
    constexpr int UNREADABLE_DESCRIPTOR_SIZE = 1;

    /// Group object table at the end of the user EEPROM, with room for the descriptors of the first two chunks
    constexpr int DESCRIPTORS_IN_EEPROM = ComObjectsSYSTEMB::DESCRIPTOR_READ_CHUNK + 4;
    constexpr uint16_t OBJECT_TABLE_TO_THE_END = EEPROM_END - 2 - 2 * DESCRIPTORS_IN_EEPROM;

    /// Group object table at @p tableAddress with @p count objects of the MIXED_OBJECTS, descriptors behind the user
    /// EEPROM are not written
    void putMixedObjectsAt(Fixture& f, const uint16_t tableAddress, const int count)
    {
        f.bcu.userEeprom->setCommsTabAddr(tableAddress);
        f.putWord(f.memory(tableAddress), count);
        for (int objno = 0; objno < count; ++objno)
        {
            if (tableAddress + 2 + 2 * (objno + 1) > static_cast<int>(EEPROM_END))
            {
                break;
            }
            f.memory(tableAddress)[2 + objno * 2] = COMCONF_TRANS | COMCONF_WRITE_COMM;
            f.memory(tableAddress)[3 + objno * 2] = MIXED_OBJECTS[objno % MIXED_OBJECT_KINDS].type;
        }
    }

    /// The values follow each other behind the first two octets of the user RAM (ComObjectsSYSTEMB::objectValueAddr())
    void checkValueAddresses(Fixture& f, const int count, const int readableDescriptors)
    {
        uint32_t address = f.bcu.userRam->startAddr() + 2;
        for (int objno = 0; objno < count; ++objno)
        {
            INFO("group object " << objno);
            CHECK(f.bcu.comObjects->objectValuePtr(objno) == &(*f.bcu.userRam)[address]);
            if (objno < readableDescriptors)
            {
                address += MIXED_OBJECTS[objno % MIXED_OBJECT_KINDS].size;
            }
            else
            {
                address += UNREADABLE_DESCRIPTOR_SIZE;
            }
        }
        // the RAM flags follow the value of the last object
        CHECK(f.bcu.comObjects->objectFlagsTable() == &(*f.bcu.userRam)[address]);
    }
} // namespace

TEST_CASE("SYSTEMB values of group objects of different sizes over the chunks of descriptors",
          "[com_objects_systemb][systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture f;

    SECTION("all descriptors in the user EEPROM")
    {
        putMixedObjectsAt(f, OBJECT_TABLE_ADDRESS, OBJECTS_OVER_CHUNKS);
        checkValueAddresses(f, OBJECTS_OVER_CHUNKS, OBJECTS_OVER_CHUNKS);
    }

    SECTION("the second chunk of descriptors reaches behind the user EEPROM")
    {
        putMixedObjectsAt(f, OBJECT_TABLE_TO_THE_END, DESCRIPTORS_IN_EEPROM + 3);
        checkValueAddresses(f, DESCRIPTORS_IN_EEPROM + 3, DESCRIPTORS_IN_EEPROM);
    }
}

TEST_CASE("SYSTEMB value of a 1 bit object above 6 bit does not change the APCI of the sent group value",
          "[systemb][com_objects_systemb]")
{
    // the value of an object up to 6 bit is sent in the 6 lower bits of the second APCI octet, bits 7 and 6 are
    // the APCI of A_GroupValue_Write (KNX 03_03_07 v02.01.01: A_GroupValue_Write 3.1.3 Figure 8 p. 17 (6 bit or less);
    // A_GroupValue_Response 3.1.2 Figure 6 p. 14 (6 bit or less) is built the same way)
    IAP_Init_Flash(0xff);
    Fixture f;

    f.setAddressCount(1);
    f.putAddress(1, 0x0801);
    f.setObjects(1);
    f.setObjectType(0, BIT_1);
    f.setAssocCount(1);
    f.putAssoc(0, 1, 1);

    SendLine line(f);
    f.bcu.comObjects->objectWrite(0, 0xC1);

    REQUIRE(f.bcu.comObjects->sendNextGroupTelegram());
    const std::vector<BusLineModel::Bytes> sent = line.sentFrames();
    REQUIRE(sent.size() == 1);
    BusLineModel::Bytes frame = sent.front();
    uint8_t* telegram = frame.data();
    CHECK(apciCommand(telegram) == (APCI_GROUP_VALUE_WRITE_PDU | 0x01));
    CHECK((telegram[telegramTpciIndex(telegram) + 1] & 0xC0) == 0x80);
    CHECK((telegram[telegramTpciIndex(telegram) + 1] & 0x3F) == 0x01);
}

namespace
{
    constexpr uint8_t ERASED_FLASH = 0xff;

    // KNX spec v2.1 3/5/1 section 4.12.5.2.4.1.4: type 14 has 14 octets, types 21 to 254 have type - 6 octets,
    // type 255 has 252 octets
    constexpr uint8_t TYPE_WITH_14_OCTETS = MAXDATA;
    constexpr uint8_t TYPE_WITH_15_OCTETS = 21;
    constexpr uint8_t TYPE_WITH_17_OCTETS = 23;
    constexpr uint8_t TYPE_WITH_252_OCTETS = 255;
    constexpr int OCTETS_OF_LARGEST_TYPE = 252;

    /// The values of the first three objects of the largest type fill the user RAM up to 14 octets before its end
    constexpr int OBJECTS_BEFORE_END_OF_RAM = 3;
    constexpr int OCTETS_FREE = 14;
    constexpr int VALUE_OBJECT = OBJECTS_BEFORE_END_OF_RAM;

    /// Octets that a value of the shadow bytes size reaches behind the user RAM
    constexpr uint32_t OCTETS_BEHIND_END_OF_RAM = UserRam::ShadowSize;

    constexpr uint8_t RUN_STATE_MARKER = 0x11;
    constexpr uint8_t DEVICE_CONTROL_MARKER = 0x22;
    constexpr uint8_t PEI_TYPE_MARKER = 0x33;
    constexpr unsigned int WRITTEN_INTEGER = 0xFFFFFFFFu;
    constexpr uint8_t WRITTEN_OCTET = 0xFF;

    /// Object 3 has the type @p type, the objects before it have the largest type
    void setObjectsBeforeEndOfRam(Fixture& f, const uint8_t type)
    {
        f.setObjects(VALUE_OBJECT + 1);
        for (int objno = 0; objno < VALUE_OBJECT; ++objno)
        {
            f.setObjectType(objno, TYPE_WITH_252_OCTETS);
        }
        f.setObjectType(VALUE_OBJECT, type);
    }

    void setMarkers(Fixture& f)
    {
        f.bcu.userRam->runState() = RUN_STATE_MARKER;
        f.bcu.userRam->deviceControl() = DEVICE_CONTROL_MARKER;
        f.bcu.userRam->peiType() = PEI_TYPE_MARKER;
    }

    void checkMarkers(Fixture& f)
    {
        CHECK(f.bcu.userRam->runState() == RUN_STATE_MARKER);
        CHECK(f.bcu.userRam->deviceControl() == DEVICE_CONTROL_MARKER);
        CHECK(f.bcu.userRam->peiType() == PEI_TYPE_MARKER);
    }
} // namespace

TEST_CASE("SYSTEMB value pointer of a group object is null if the value does not fit into the user RAM",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    const uint32_t valueStart = f.bcu.userRam->startAddr() + 2 + OBJECTS_BEFORE_END_OF_RAM * OCTETS_OF_LARGEST_TYPE;
    REQUIRE(f.bcu.userRam->endAddr() + 1 - valueStart == OCTETS_FREE);

    SECTION("a value that ends at the last octet of the user RAM is valid")
    {
        setObjectsBeforeEndOfRam(f, TYPE_WITH_14_OCTETS);
        REQUIRE(f.bcu.comObjects->objectSize(VALUE_OBJECT) == OCTETS_FREE);
        CHECK(f.bcu.comObjects->objectValuePtr(VALUE_OBJECT) == &(*f.bcu.userRam)[valueStart]);
    }

    SECTION("a value that ends one octet behind the user RAM has no pointer")
    {
        setObjectsBeforeEndOfRam(f, TYPE_WITH_15_OCTETS);
        REQUIRE(f.bcu.comObjects->objectSize(VALUE_OBJECT) == OCTETS_FREE + 1);
        CHECK(f.bcu.comObjects->objectValuePtr(VALUE_OBJECT) == nullptr);
    }

    SECTION("a value that starts in the user RAM and ends far behind it has no pointer")
    {
        setObjectsBeforeEndOfRam(f, TYPE_WITH_252_OCTETS);
        CHECK(f.bcu.comObjects->objectValuePtr(VALUE_OBJECT) == nullptr);
    }

    SECTION("the values in front of it are valid")
    {
        setObjectsBeforeEndOfRam(f, TYPE_WITH_252_OCTETS);
        for (int objno = 0; objno < VALUE_OBJECT; ++objno)
        {
            INFO("group object " << objno);
            CHECK(f.bcu.comObjects->objectValuePtr(objno) ==
                  &(*f.bcu.userRam)[f.bcu.userRam->startAddr() + 2 + objno * OCTETS_OF_LARGEST_TYPE]);
        }
    }

    SECTION("a value that starts in the user EEPROM has no pointer")
    {
        // the 51st object of the largest type starts at 0x3736, behind the user RAM and in the user EEPROM
        constexpr int OBJECTS_UP_TO_EEPROM = 51;
        f.setObjects(OBJECTS_UP_TO_EEPROM);
        for (int objno = 0; objno < OBJECTS_UP_TO_EEPROM; ++objno)
        {
            f.setObjectType(objno, TYPE_WITH_252_OCTETS);
        }
        const uint32_t lastValue = f.bcu.userRam->startAddr() + 2 + (OBJECTS_UP_TO_EEPROM - 1) * OCTETS_OF_LARGEST_TYPE;
        REQUIRE(f.bcu.userEeprom->inRange(lastValue));
        CHECK(f.bcu.comObjects->objectValuePtr(OBJECTS_UP_TO_EEPROM - 1) == nullptr);
    }
}

TEST_CASE("SYSTEMB writing a group object over the end of the user RAM changes no shadow octets",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    // the value ends three octets behind the user RAM, that is on the shadow octets and not on the heap
    setObjectsBeforeEndOfRam(f, TYPE_WITH_17_OCTETS);
    REQUIRE(f.bcu.comObjects->objectSize(VALUE_OBJECT) == OCTETS_FREE + OCTETS_BEHIND_END_OF_RAM);
    setMarkers(f);

    SECTION("objectWrite() with an integer")
    {
        f.bcu.comObjects->objectWrite(VALUE_OBJECT, WRITTEN_INTEGER);
        checkMarkers(f);
        CHECK(f.bcu.comObjects->objectRead(VALUE_OBJECT) == 0);
    }

    SECTION("objectWrite() with octets")
    {
        const std::vector<uint8_t> value(OCTETS_FREE + OCTETS_BEHIND_END_OF_RAM, WRITTEN_OCTET);
        f.bcu.comObjects->objectWrite(VALUE_OBJECT, value.data());
        checkMarkers(f);
        CHECK(f.bcu.comObjects->objectRead(VALUE_OBJECT) == 0);
    }

    SECTION("the object in front of it is written as before")
    {
        f.bcu.comObjects->objectWrite(VALUE_OBJECT - 1, WRITTEN_INTEGER);
        checkMarkers(f);
        CHECK(f.bcu.comObjects->objectRead(VALUE_OBJECT - 1) == WRITTEN_INTEGER);
    }
}

namespace
{
    // A group object table with 277 objects, the numbers counted from 1 as the ASAP of the association table: the first
    // LARGE_VALUE_OBJECTS objects have values of up to 4 octets, the object 217 has a value of one octet, the last
    // object has 14 octets, all others have the descriptor 0 (type 0, flags 0) and a value of one octet
    constexpr int LARGE_OBJECT_COUNT = 277;
    constexpr int LARGE_VALUE_OBJECTS = 60;
    constexpr int LARGE_IN_OPERATION_NUMBER = 217;
    constexpr int LARGE_PLACEHOLDER_NUMBER = LARGE_OBJECT_COUNT;
    constexpr int LARGE_IN_OPERATION_OBJECT = LARGE_IN_OPERATION_NUMBER - 1;
    constexpr int LARGE_PLACEHOLDER_OBJECT = LARGE_PLACEHOLDER_NUMBER - 1;
    constexpr int UNUSED_OBJECT_VALUE_SIZE = 1;
    constexpr int PLACEHOLDER_VALUE_SIZE = 14;
    constexpr int RAM_FLAGS_PER_OCTET = 2; //!< one nibble per group object
    constexpr uint16_t IN_OPERATION_ADDRESS = 0x0801;
    constexpr uint16_t PLACEHOLDER_ADDRESS = 0x0802;
    constexpr uint8_t DESCRIPTOR_FLAGS = COMCONF_TRANS | COMCONF_WRITE_COMM;
    constexpr uint8_t FIRST_PLACEHOLDER_OCTET = 0x31;

    constexpr SizedObject LARGE_VALUE_TYPES[] = {{BIT_1, 1}, {BYTE_1, 1}, {BYTE_2, 2}, {BYTE_4, 4}};
    constexpr int LARGE_VALUE_TYPE_COUNT = std::size(LARGE_VALUE_TYPES);

    /// Octets of the value of the group object @p objno (counted from 0) in the table above
    int largeValueSize(const int objno)
    {
        if (objno < LARGE_VALUE_OBJECTS)
        {
            return LARGE_VALUE_TYPES[objno % LARGE_VALUE_TYPE_COUNT].size;
        }
        if (objno == LARGE_IN_OPERATION_OBJECT)
        {
            return 1;
        }
        if (objno == LARGE_PLACEHOLDER_OBJECT)
        {
            return PLACEHOLDER_VALUE_SIZE;
        }
        return UNUSED_OBJECT_VALUE_SIZE;
    }

    void setLargeObjectTable(Fixture& f)
    {
        f.setObjectCount(LARGE_OBJECT_COUNT);
        for (int objno = 0; objno < LARGE_OBJECT_COUNT; ++objno)
        {
            f.memory(OBJECT_TABLE_ADDRESS)[2 + objno * 2] = 0;
            f.memory(OBJECT_TABLE_ADDRESS)[3 + objno * 2] = 0;
        }
        for (int objno = 0; objno < LARGE_VALUE_OBJECTS; ++objno)
        {
            f.memory(OBJECT_TABLE_ADDRESS)[2 + objno * 2] = DESCRIPTOR_FLAGS;
            f.setObjectType(objno, LARGE_VALUE_TYPES[objno % LARGE_VALUE_TYPE_COUNT].type);
        }
        f.memory(OBJECT_TABLE_ADDRESS)[2 + LARGE_IN_OPERATION_OBJECT * 2] = DESCRIPTOR_FLAGS;
        f.setObjectType(LARGE_IN_OPERATION_OBJECT, BYTE_1);
        f.memory(OBJECT_TABLE_ADDRESS)[2 + LARGE_PLACEHOLDER_OBJECT * 2] = DESCRIPTOR_FLAGS;
        f.setObjectType(LARGE_PLACEHOLDER_OBJECT, TYPE_WITH_14_OCTETS);

        // the objects 217 and 277 have their own group address
        f.setAddressCount(2);
        f.putAddress(1, IN_OPERATION_ADDRESS);
        f.putAddress(2, PLACEHOLDER_ADDRESS);
        f.setAssocCount(2);
        f.putAssoc(0, 1, LARGE_IN_OPERATION_NUMBER);
        f.putAssoc(1, 2, LARGE_PLACEHOLDER_NUMBER);
    }

    std::vector<uint8_t> placeholderValue()
    {
        std::vector<uint8_t> value(PLACEHOLDER_VALUE_SIZE);
        for (size_t i = 0; i < value.size(); ++i)
        {
            value[i] = static_cast<uint8_t>(FIRST_PLACEHOLDER_OCTET + i);
        }
        return value;
    }
} // namespace

TEST_CASE("SYSTEMB 277 group objects keep their values and flags in the user RAM",
          "[systemb][com_objects_systemb][largeObjectTable]")
{
    IAP_Init_Flash(0xff);
    Fixture f;
    setLargeObjectTable(f);

    // the values follow each other behind the first two octets, then come the flags of all objects
    uint32_t address = f.bcu.userRam->startAddr() + 2;
    for (int objno = 0; objno < LARGE_OBJECT_COUNT; ++objno)
    {
        INFO("group object " << objno);
        REQUIRE(f.bcu.comObjects->objectSize(objno) == largeValueSize(objno));
        REQUIRE(f.bcu.comObjects->objectValuePtr(objno) == &(*f.bcu.userRam)[address]);
        address += largeValueSize(objno);
    }
    const uint32_t flagsOctets = (LARGE_OBJECT_COUNT + 1) / RAM_FLAGS_PER_OCTET;
    REQUIRE(f.bcu.comObjects->objectFlagsTable() == &(*f.bcu.userRam)[address]);
    CHECK(address + flagsOctets - 1 <= f.bcu.userRam->endAddr());
}

TEST_CASE("SYSTEMB receives and sends the objects 217 and 277 of a table with 277 group objects",
          "[systemb][com_objects_systemb][largeObjectTable]")
{
    IAP_Init_Flash(0xff);
    Fixture f;
    setLargeObjectTable(f);

    SECTION("the object 217 receives a value")
    {
        constexpr unsigned int VALUE = 1;
        f.receiveWrite(IN_OPERATION_ADDRESS, VALUE);
        CHECK(f.bcu.comObjects->objectRead(LARGE_IN_OPERATION_OBJECT) == VALUE);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == LARGE_IN_OPERATION_OBJECT);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }

    SECTION("the object 277 receives 14 octets")
    {
        const std::vector<uint8_t> value = placeholderValue();
        f.receiveWrite(PLACEHOLDER_ADDRESS, value);
        const uint8_t* objectValue = f.bcu.comObjects->objectValuePtr(LARGE_PLACEHOLDER_OBJECT);
        REQUIRE(objectValue != nullptr);
        for (int i = 0; i < PLACEHOLDER_VALUE_SIZE; ++i)
        {
            INFO("octet " << i);
            CHECK(objectValue[i] == value[PLACEHOLDER_VALUE_SIZE - 1 - i]);
        }
        CHECK(f.bcu.comObjects->nextUpdatedObject() == LARGE_PLACEHOLDER_OBJECT);
        CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }

    SECTION("the object 217 sends to its group address")
    {
        CHECK(f.sentAddress(LARGE_IN_OPERATION_OBJECT) == IN_OPERATION_ADDRESS);
    }

    SECTION("the object 277 sends its 14 octets to its group address")
    {
        const std::vector<uint8_t> value = placeholderValue();
        SendLine line(f);
        f.bcu.comObjects->objectWrite(LARGE_PLACEHOLDER_OBJECT, value.data());
        bool sent = false;
        for (int call = 0; (call <= LARGE_OBJECT_COUNT) && !sent; ++call)
        {
            sent = f.bcu.comObjects->sendNextGroupTelegram();
        }
        REQUIRE(sent);
        const std::vector<BusLineModel::Bytes> frames = line.sentFrames();
        REQUIRE(frames.size() == 1);
        const uint8_t* telegram = frames[0].data();
        CHECK(lpduDestinationAddress(telegram) == PLACEHOLDER_ADDRESS);
        const size_t dataIndex = telegramTpciIndex(telegram) + 2;
        for (int i = 0; i < PLACEHOLDER_VALUE_SIZE; ++i)
        {
            INFO("octet " << i);
            CHECK(telegram[dataIndex + i] == value[PLACEHOLDER_VALUE_SIZE - 1 - i]);
        }
    }
}

// A_GroupValue_Read from the bus: KNX 03_03_07 v02.01.01 3.1.1 p. 12, the response goes to the group address from the
// association table of the object, like the write; 08 TSSJ Data Security Tests v1.11 3.2.1: read on 1/1/1, response on
// 2/2/2, the sending address
namespace
{
    constexpr uint16_t FIRST_ADDRESS = 0x0801;  // 1/0/1, index 1 in the group address table
    constexpr uint16_t SECOND_ADDRESS = 0x0802; // 1/0/2, index 2
    constexpr uint16_t THIRD_ADDRESS = 0x0803;  // 1/0/3, index 3
    constexpr int FIRST_INDEX = 1;
    constexpr int SECOND_INDEX = 2;
    constexpr int THIRD_INDEX = 3;

    constexpr uint8_t RESPONDER_FLAGS = COMCONF_TRANS | COMCONF_READ_COMM;
    constexpr uint8_t RESPONDER_WRITE_FLAGS = RESPONDER_FLAGS | COMCONF_WRITE_COMM;
    constexpr uint8_t NO_TRANSMIT_FLAGS = COMCONF_READ_COMM;
    constexpr uint8_t WRITER_FLAGS = COMCONF_TRANS | COMCONF_WRITE_COMM;

    constexpr uint8_t FIRST_VALUE = 0x11;
    constexpr uint8_t UNCHANGED_VALUE = 0;

    /// Object @p objno answers an A_GroupValue_Read: it can be read, communicates and has the value @p value
    void setResponder(Fixture& f, const int objno, const uint8_t value)
    {
        f.setObjectFlags(objno, RESPONDER_FLAGS);
        f.bcu.comObjects->objectWrite(objno, value);
    }

    void checkResponse(const SentGroupFrame& frame, const uint16_t destination, const uint8_t value)
    {
        CHECK(frame.destination == destination);
        CHECK(frame.apci == APCI_GROUP_VALUE_RESPONSE_PDU);
        CHECK(frame.value == value);
    }
} // namespace

TEST_CASE("SYSTEMB read request is answered on the sending address of the object", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(2);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.putAddress(SECOND_INDEX, SECOND_ADDRESS);
    f.setObjects(1);
    setResponder(f, 0, FIRST_VALUE);
    f.setAssocCount(2);

    SECTION("asked on the second address of the object")
    {
        f.putAssoc(0, FIRST_INDEX, 1);
        f.putAssoc(1, SECOND_INDEX, 1);
        const std::vector<SentGroupFrame> frames = f.readRequest(SECOND_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), FIRST_ADDRESS, FIRST_VALUE);
    }

    SECTION("asked on the first address of the object")
    {
        f.putAssoc(0, FIRST_INDEX, 1);
        f.putAssoc(1, SECOND_INDEX, 1);
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), FIRST_ADDRESS, FIRST_VALUE);
    }

    SECTION("the association of the asked address is not the first one of the object")
    {
        f.putAssoc(0, SECOND_INDEX, 1);
        f.putAssoc(1, FIRST_INDEX, 1);
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), SECOND_ADDRESS, FIRST_VALUE);
    }
}

TEST_CASE("SYSTEMB read request is answered on the sending address across the chunks of the association table",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(THIRD_INDEX);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.putAddress(SECOND_INDEX, SECOND_ADDRESS);
    f.putAddress(THIRD_INDEX, THIRD_ADDRESS);
    f.setObjects(2);
    setResponder(f, 0, FIRST_VALUE);
    f.setObjectFlags(1, WRITER_FLAGS);

    // the sending address of the object is in the first chunk, the association of the asked address in the second one
    constexpr int FILLER_ENTRIES = AddrTables::TableReadChunk;
    constexpr int ASKED_ENTRY = 1 + FILLER_ENTRIES;
    f.setAssocCount(ASKED_ENTRY + 1);
    f.putAssoc(0, SECOND_INDEX, 1);
    for (int entry = 1; entry <= FILLER_ENTRIES; ++entry)
    {
        f.putAssoc(entry, THIRD_INDEX, 2);
    }
    f.putAssoc(ASKED_ENTRY, FIRST_INDEX, 1);

    const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
    REQUIRE(frames.size() == 1);
    checkResponse(frames.front(), SECOND_ADDRESS, FIRST_VALUE);
}

TEST_CASE("SYSTEMB read request is answered on the address of the standard association table",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(THIRD_INDEX);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.putAddress(SECOND_INDEX, SECOND_ADDRESS);
    f.putAddress(THIRD_INDEX, THIRD_ADDRESS);
    f.setObjects(THIRD_INDEX);
    f.setAssocCount(0);
    f.bcu.userEeprom->setLoadState(OBJECT_IDX_ASSOCIATION_TABLE, LS_LOADED);
    setResponder(f, 1, FIRST_VALUE);

    SECTION("the object with the index of the asked address answers")
    {
        const std::vector<SentGroupFrame> frames = f.readRequest(SECOND_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), SECOND_ADDRESS, FIRST_VALUE);
    }

    SECTION("an address of an object that cannot answer gets no response")
    {
        CHECK(f.readRequest(FIRST_ADDRESS).empty());
        CHECK(f.readRequest(THIRD_ADDRESS).empty());
    }
}

// 08_03_07 1.4.1.2: an object without "transmit" answers, one without "read" or "communication" does not
TEST_CASE("SYSTEMB read request is answered by an object without transmit", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(1);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.setObjects(1);
    f.setObjectFlags(0, NO_TRANSMIT_FLAGS);
    f.bcu.comObjects->objectWrite(0, FIRST_VALUE);
    f.setAssocCount(1);
    f.putAssoc(0, FIRST_INDEX, 1);

    const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
    REQUIRE(frames.size() == 1);
    checkResponse(frames.front(), FIRST_ADDRESS, FIRST_VALUE);
}

// KNX 03_03_07 v02.01.01 3.1.1 p. 12: after the response the own objects on the address of the response are updated
TEST_CASE("SYSTEMB response to a read request updates the objects on the address of the response",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(2);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.putAddress(SECOND_INDEX, SECOND_ADDRESS);
    f.setObjects(4);
    setResponder(f, 0, FIRST_VALUE);
    for (int objno = 1; objno < 4; ++objno)
    {
        f.setObjectFlags(objno, WRITER_FLAGS);
    }
    f.setAssocCount(6);
    f.putAssoc(0, SECOND_INDEX, 1); // the responder sends to the second address, is asked on the first
    f.putAssoc(1, FIRST_INDEX, 1);
    f.putAssoc(2, SECOND_INDEX, 2); // object 1: only on the address of the response
    f.putAssoc(3, FIRST_INDEX, 3);  // object 2: only on the asked address
    f.putAssoc(4, SECOND_INDEX, 4); // object 3: on both addresses
    f.putAssoc(5, FIRST_INDEX, 4);

    const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
    REQUIRE(frames.size() == 1);
    checkResponse(frames.front(), SECOND_ADDRESS, FIRST_VALUE);
    CHECK(f.bcu.comObjects->objectRead(0) == FIRST_VALUE);
    CHECK(f.bcu.comObjects->objectRead(1) == FIRST_VALUE);
    CHECK(f.bcu.comObjects->objectRead(2) == UNCHANGED_VALUE);
    CHECK(f.bcu.comObjects->objectRead(3) == FIRST_VALUE);
    CHECK(f.bcu.comObjects->nextUpdatedObject() == 1);
    CHECK(f.bcu.comObjects->nextUpdatedObject() == 3);
    CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
}

TEST_CASE("SYSTEMB write and response from the bus update every object of the address",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(1);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.setObjects(3);
    f.setObjectFlags(0, WRITER_FLAGS);
    f.setObjectFlags(1, WRITER_FLAGS);
    f.setObjectFlags(2, RESPONDER_WRITE_FLAGS); // can answer a read request and still takes the values
    f.setAssocCount(3);
    f.putAssoc(0, FIRST_INDEX, 1);
    f.putAssoc(1, FIRST_INDEX, 2);
    f.putAssoc(2, FIRST_INDEX, 3);

    SECTION("A_GroupValue_Write")
    {
        f.receiveGroup(FIRST_ADDRESS, APCI_GROUP_VALUE_WRITE_PDU, FIRST_VALUE);
    }

    SECTION("A_GroupValue_Response")
    {
        f.receiveGroup(FIRST_ADDRESS, APCI_GROUP_VALUE_RESPONSE_PDU, FIRST_VALUE);
    }

    for (int objno = 0; objno < 3; ++objno)
    {
        INFO("group object " << objno);
        CHECK(f.bcu.comObjects->objectRead(objno) == FIRST_VALUE);
    }
    CHECK(f.bcu.comObjects->nextUpdatedObject() == 0);
    CHECK(f.bcu.comObjects->nextUpdatedObject() == 1);
    CHECK(f.bcu.comObjects->nextUpdatedObject() == 2);
    CHECK(f.bcu.comObjects->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
}

// KNX 03_03_07 v02.01.01 3.1.1 p. 12: one response per request; with a response the other objects are not asked
// any more. 3.1.2 p. 13: one A_GroupValue_Response is recommended.
namespace
{
    constexpr uint8_t SECOND_VALUE = 0x22;
    constexpr int OCTETS_OF_TYPE_15 = 15; //!< the size of TYPE_WITH_15_OCTETS

    /// Two objects with the value FIRST_VALUE and SECOND_VALUE, both associated with the first address, object 0 first
    void setTwoObjectsOnFirstAddress(Fixture& f)
    {
        f.setAddressCount(1);
        f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
        f.setObjects(2);
        setResponder(f, 0, FIRST_VALUE);
        setResponder(f, 1, SECOND_VALUE);
        f.setAssocCount(2);
        f.putAssoc(0, FIRST_INDEX, 1);
        f.putAssoc(1, FIRST_INDEX, 2);
    }
} // namespace

TEST_CASE("SYSTEMB read request is answered once by the first object of the association table",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    setTwoObjectsOnFirstAddress(f);

    SECTION("object 0 is first in the table")
    {
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), FIRST_ADDRESS, FIRST_VALUE);
    }

    SECTION("object 1 is first in the table")
    {
        f.putAssoc(0, FIRST_INDEX, 2);
        f.putAssoc(1, FIRST_INDEX, 1);
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), FIRST_ADDRESS, SECOND_VALUE);
    }
}

TEST_CASE("SYSTEMB read request: the next object answers if the first one cannot", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    setTwoObjectsOnFirstAddress(f);

    SECTION("the first object cannot be read")
    {
        f.setObjectFlags(0, WRITER_FLAGS);
    }

    SECTION("the first object does not communicate")
    {
        f.setObjectFlags(0, COMCONF_TRANS | COMCONF_READ);
    }

    SECTION("the first object is not in the group object table")
    {
        // the ASAP 3 is behind the two objects of the group object table, object 0 has no association
        f.setAssocCount(2);
        f.putAssoc(0, FIRST_INDEX, 3);
        f.putAssoc(1, FIRST_INDEX, 2);
    }

    SECTION("the first object has no sending address")
    {
        // the first association of object 0 is the group address 0, which is no address to send to; the address
        // table is sorted
        f.putAddress(FIRST_INDEX, 0);
        f.putAddress(SECOND_INDEX, FIRST_ADDRESS);
        f.setAddressCount(2);
        f.setAssocCount(3);
        f.putAssoc(0, FIRST_INDEX, 1);
        f.putAssoc(1, SECOND_INDEX, 1);
        f.putAssoc(2, SECOND_INDEX, 2);
    }

// a value of 15 octets needs an APDU of 16 octets, which does not fit into a standard frame
#if SBLIB_MAX_APDU_LENGTH <= 15
    SECTION("the value of the first object is too long for the frame")
    {
        f.setObjectType(0, TYPE_WITH_15_OCTETS);
        REQUIRE(f.bcu.comObjects->objectSize(0) == OCTETS_OF_TYPE_15);
        f.bcu.comObjects->objectWrite(1, SECOND_VALUE); // the value of object 1 follows the longer one of object 0
    }
#endif

    const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
    REQUIRE(frames.size() == 1);
    checkResponse(frames.front(), FIRST_ADDRESS, SECOND_VALUE);
}

TEST_CASE("SYSTEMB read request: the value of the first object is not in the user RAM",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;

    // object 0 answers; the objects 1 to 3 fill the user RAM, so the value of object 4 does not fit into it
    constexpr int ANSWERING_OBJECT = 0;
    constexpr int NO_VALUE_OBJECT = 4;
    f.setAddressCount(1);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.setObjects(NO_VALUE_OBJECT + 1);
    for (int objno = 1; objno < NO_VALUE_OBJECT; ++objno)
    {
        f.setObjectType(objno, TYPE_WITH_252_OCTETS);
    }
    f.setObjectType(NO_VALUE_OBJECT, TYPE_WITH_15_OCTETS);
    f.setObjectFlags(ANSWERING_OBJECT, RESPONDER_FLAGS);
    f.setObjectFlags(NO_VALUE_OBJECT, RESPONDER_FLAGS);
    REQUIRE(f.bcu.comObjects->objectValuePtr(NO_VALUE_OBJECT) == nullptr);
    uint8_t* answeringValue = f.bcu.comObjects->objectValuePtr(ANSWERING_OBJECT);
    REQUIRE(answeringValue != nullptr);
    *answeringValue = FIRST_VALUE;
    f.setAssocCount(2);
    f.putAssoc(0, FIRST_INDEX, NO_VALUE_OBJECT + 1);
    f.putAssoc(1, FIRST_INDEX, ANSWERING_OBJECT + 1);

    const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
    REQUIRE(frames.size() == 1);
    checkResponse(frames.front(), FIRST_ADDRESS, FIRST_VALUE);
}

TEST_CASE("SYSTEMB read request without an object that can answer gets no response", "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    setTwoObjectsOnFirstAddress(f);

    SECTION("no object can be read")
    {
        f.setObjectFlags(0, WRITER_FLAGS);
        f.setObjectFlags(1, WRITER_FLAGS);
    }

    SECTION("no object communicates")
    {
        f.setObjectFlags(0, COMCONF_TRANS | COMCONF_READ);
        f.setObjectFlags(1, COMCONF_TRANS | COMCONF_READ);
    }

    SECTION("the objects are not in the group object table")
    {
        f.setObjectCount(0);
    }

    CHECK(f.readRequest(FIRST_ADDRESS).empty());
}

TEST_CASE("SYSTEMB read request with different sending addresses is answered by the first object",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(THIRD_INDEX);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.putAddress(SECOND_INDEX, SECOND_ADDRESS);
    f.putAddress(THIRD_INDEX, THIRD_ADDRESS);
    f.setObjects(2);
    setResponder(f, 0, FIRST_VALUE);
    setResponder(f, 1, SECOND_VALUE);
    f.setAssocCount(4);

    // both objects are asked on the first address, object 0 sends to the second, object 1 to the third address
    SECTION("object 0 is first in the table")
    {
        f.putAssoc(0, SECOND_INDEX, 1);
        f.putAssoc(1, THIRD_INDEX, 2);
        f.putAssoc(2, FIRST_INDEX, 1);
        f.putAssoc(3, FIRST_INDEX, 2);
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), SECOND_ADDRESS, FIRST_VALUE);
    }

    SECTION("object 1 is first in the table for the asked address")
    {
        f.putAssoc(0, SECOND_INDEX, 1);
        f.putAssoc(1, THIRD_INDEX, 2);
        f.putAssoc(2, FIRST_INDEX, 2);
        f.putAssoc(3, FIRST_INDEX, 1);
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), THIRD_ADDRESS, SECOND_VALUE);
    }
}

TEST_CASE("SYSTEMB read request across the chunks of the association table is answered once",
          "[systemb][com_objects_systemb]")
{
    IAP_Init_Flash(ERASED_FLASH);
    Fixture f;
    f.setAddressCount(THIRD_INDEX);
    f.putAddress(FIRST_INDEX, FIRST_ADDRESS);
    f.putAddress(SECOND_INDEX, SECOND_ADDRESS);
    f.putAddress(THIRD_INDEX, THIRD_ADDRESS);
    f.setObjects(3);
    setResponder(f, 0, FIRST_VALUE);
    setResponder(f, 1, SECOND_VALUE);
    f.setObjectFlags(2, WRITER_FLAGS);

    // the entries of the asked address are the last one of the first chunk and the first one of the second chunk
    constexpr int LAST_ENTRY_OF_CHUNK = AddrTables::TableReadChunk - 1;
    f.setAssocCount(LAST_ENTRY_OF_CHUNK + 2);
    for (int entry = 0; entry < LAST_ENTRY_OF_CHUNK; ++entry)
    {
        f.putAssoc(entry, THIRD_INDEX, 3);
    }
    f.putAssoc(LAST_ENTRY_OF_CHUNK, FIRST_INDEX, 1);
    f.putAssoc(LAST_ENTRY_OF_CHUNK + 1, FIRST_INDEX, 2);

    SECTION("the object in the first chunk answers")
    {
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), FIRST_ADDRESS, FIRST_VALUE);
    }

    SECTION("the object in the second chunk answers if the first one cannot")
    {
        f.setObjectFlags(0, WRITER_FLAGS);
        const std::vector<SentGroupFrame> frames = f.readRequest(FIRST_ADDRESS);
        REQUIRE(frames.size() == 1);
        checkResponse(frames.front(), FIRST_ADDRESS, SECOND_VALUE);
    }
}
