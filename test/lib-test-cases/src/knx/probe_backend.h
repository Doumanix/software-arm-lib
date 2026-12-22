/*
 * Host tests: a user EEPROM backend in RAM whose flush can fail, with busy() and loop() observable
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_PROBE_BACKEND_H_
#define TEST_SBLIB_KNX_PROBE_BACKEND_H_

#include <sblib/eib/userEepromBackend.h>
#include <cstring>
#include <vector>

/** RAM only backend, its flush can fail, busy() and loop() are observable. */
class ProbeBackend final : public UserEepromBackend
{
public:
    explicit ProbeBackend(const uint32_t size) :
        UserEepromBackend(size),
        content(size, 0)
    {}

    void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
    {
        memcpy(buffer, content.data() + offset, length);
    }

    bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
    {
        if (memcmp(content.data() + offset, buffer, length) == 0)
        {
            return false;
        }
        memcpy(content.data() + offset, buffer, length);
        return true;
    }

    bool flush() override
    {
        flushes++;
        return !failFlush;
    }

    [[nodiscard]] bool busy() const override { return isBusy; }

    void loop() override { loops++; }

    /** The backend fails like a chip that stops answering, see UserEepromBackend::failed() */
    void fail() { backendFailed = true; }

    bool failFlush = false; //!< flush() fails
    bool isBusy = false;    //!< returned by busy()
    uint32_t flushes = 0;   //!< calls of flush()
    uint32_t loops = 0;     //!< calls of loop()

private:
    std::vector<uint8_t> content; //!< the bytes of the user EEPROM
};

#endif /* TEST_SBLIB_KNX_PROBE_BACKEND_H_ */
