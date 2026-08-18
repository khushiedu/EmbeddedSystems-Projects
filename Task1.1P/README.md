# Task 1.1P: Switching ON Lights

## System Description

This system is created to assit Linda. When the push button is pressed, both the porch and hallway lights turn ON. The porch light stays ON for 30 seconds and then turns OFF. The hallway light also stays ON and is turned OFF after the required delay.

## Code Overview

The program first defines the pins used for the push button, porch light and hallway light. 
The `loop()` function continuously checks whether the button has been pressed. When the button is pressed, it calls separate functions to turn the lights ON and control how long they stay ON.

The `turnLightsOn()` function turns both the porch and hallway lights ON. The `holdPorchLight()` function keeps the porch light ON for 30 seconds before turning it OFF. The `holdHallwayLight()` function then keeps the hallway light ON for another 30 seconds before turning it OFF.

