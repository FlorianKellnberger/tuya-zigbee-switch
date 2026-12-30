# Debugging

[3D_model]: https://www.printables.com/model/763948-tuya-cbu-flashing-jig


Currently, debugging is very rudimentary.  

It consists of adding **prints in the code** and building with the DEBUG flag enabled.  
(See [`make_scripts/make_debug_single.sh`](/make_scripts/make_debug_single.sh).)  

After you flash the debug build, the device will output messages to the **UART TX pin**.  
The script asks for the TX pin, offers the pins the device does not use itself and tells where to connect it:

```bash
make_scripts/make_debug_single.sh SWITCH_ZEMISMART_2_TS0012      # asks for the pin
make_scripts/make_debug_single.sh SWITCH_ZEMISMART_2_TS0012 A6   # without asking
```

"Free" means: not used in the device config. Other parts on the board may still be connected to the pin.  
Without the script, the default is B1. Set `DEBUG_TX_PIN` to change it. See also the [diagrams/](../diagrams/).  
RX stays at its default, it is not needed to read the output.  

You can safely power and use the device with 3.3V DC from the programmer.  
It behaves exactly the same way it does when powered with 220V AC.

> [!WARNING]  
> Do not open the device while connected to mains!  
> Do not connect both mains voltage and 3.3V at the same time!  

Attach a probe to the TX pin of the switch and connect it to the RX pin of the receiver.  
(You no longer need the SWS and RST connections. These are only for flashing.)  

There are multiple options available for keeping the wires connected:  
soldering, pogo-pins, [3D printed jig][3D_model], laser cut jig, PCBite kit, holding them with your hand.  
You might need to desolder some components to access the pins.

Use this command to find the port:

```bash
ls -l /dev/serial/by-id
```

Make sure the port is not already in use (stop the flasher) and  
start the serial monitor with this command (update the port):

```bash
sudo minicom -b 115200 -o -D /dev/ttyUSB0
```