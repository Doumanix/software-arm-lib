/*
 *  pin_interrupt_pause.h - Disable the interrupt of a pin for a scope
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_INTERNAL_PIN_INTERRUPT_PAUSE_H_
#define SBLIB_INTERNAL_PIN_INTERRUPT_PAUSE_H_

#include <sblib/digital_pin.h>

#include <cstdint>

// Internal linkage in each file that includes it, as for a class in the file itself: the compiler may then fit the
// constructor and the destructor to the calls in that file.
namespace
{
    /**
     * @brief Disables the interrupt of a pin for its lifetime, so timing critical code is not interrupted by it, and
     *        restores the state from before when it ends, also on an early return.
     */
    class PinInterruptPause
    {
    public:
        explicit PinInterruptPause(const uint32_t pin) :
            pin(pin),
            wasEnabled(pinInterruptEnabled(pin))
        {
            pinDisableInterrupt(pin);
        }

        ~PinInterruptPause()
        {
            if (wasEnabled)
            {
                pinEnableInterrupt(pin);
            }
        }

        PinInterruptPause(const PinInterruptPause&) = delete;
        PinInterruptPause& operator=(const PinInterruptPause&) = delete;

    private:
        const uint32_t pin;
        const bool wasEnabled;
    };
} // namespace

#endif /* SBLIB_INTERNAL_PIN_INTERRUPT_PAUSE_H_ */
