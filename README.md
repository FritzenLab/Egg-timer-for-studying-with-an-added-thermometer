# Add a thermometer to the Egg timer project PCB

## Project description

Add an NTC-based analog reading thermometer to the Egg timer project [https://github.com/clovisf/FritzenLab-egg-timer](https://github.com/clovisf/FritzenLab-egg-timer "smartCard-inline")

When the device is “idle” (not counting time) the thermometer comes into action. The board’s single LED will blink to show temperature:

- For say 10 degrees Celsius, LED will blink once (300ms) to represent one and then a long blink (600ms) to represent zero.
- For say 27 degrees Celsius, LED will blink twice, then a pause then seven times. One second interval (LED OFF) and it will start over.

As soon as you press the “START” push button, the LED goes OFF and starts the timer procedure:

Wait up to 2.7 seconds → (CLICK\_IDLE\_STEPS + 1) × 300 = 3000 ticks, at roughly 0.9 ms per tick. Then light up the LED and remains ON for the duration of the timer. Resumes showing temperature as soon as the timer is up.

## Necessary materials and software

- Besides all materials for the Egg timer project, a 10k NTC thermistor and a SMD 10k resistor.
- MPLAB X IDE 6.20 (has to be this one to work with PICkit 3).
- I used Claude and ChatGPT to help me validade (not create) code.

## Schematic diagram and assembly

Added the 10k resistor + NTC thermistor set to pin 3 (GP4) of PIC12F675.

Other used pins are:

- Push buttons reading: pin 7 GP0
- Buzzer: pin 5 GP2
- LED: pin 2 GP5

![egg-timer-with-thermometer-schematic-snapshot.png](egg-timer-with-thermometer-schematic-snapshot.png)

![20261213_224406.jpg](20261213_224406.jpg)

## Firmware

Can be found on this Github. Modified from the original Egg timer here: [https://github.com/clovisf/FritzenLab-egg-timer](https://github.com/clovisf/FritzenLab-egg-timer "smartCard-inline")

There is adifference from the pure Egg timer firmware: now the “zero” (as in 10, 20, 07, etc) is represented by a long-er blink, instead of not at all.

## Software

- Kicad 10
- Microchip MPLAB X IDE + IPE 6.20

## Building details

Since the Egg timer was a project with its own custom-made PCB, I had to add components with solder and wire-up. See image attached where I soldered the 10k resistor and NTC thermistor together. Then connected their middle point to pin 3 of the PIC12F675.

The NTC is connected to 5V and the 10k resistor to GND.

## Testing details

In MPLAB IDE X 6.20, click “Production > Make and program device main project” and observe the bottom menu. Any errors will show up there. In the left panel “Dashboard” you can see the amount of memory the project used.

The timing (minutes counter) depends on this prescaler at the top of the code:

```
#define QTY_PER_MIN 456   //this is trimmed chip by chip
```

How to trim it: starting with 456 above, start a 15 minutes timer. When the buzzer goes ON and LED off (end of timing) keep note of the actual time passed.
Do 456 \* 900 / actual tracked time (e.g 15min10sec = 910), so 456 \* 900 / 910 = ~451. Finally 451 is your new QTY\_PER\_MIN above.

References: -

## References

_TODO_

---

## License

This project is provided for educational and personal use.

If you use or adapt it, a reference is always appreciated.

## Author

**Clóvis Fritzen**
[Linkedin](https://www.linkedin.com/in/clovis-fritzen-5a841220/)
