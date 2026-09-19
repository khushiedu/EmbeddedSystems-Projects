import tkinter as tk
from gpiozero import LED

# Set up the three LEDs on their GPIO pins
living_room_led = LED(17)
bathroom_led = LED(22)
closet_led = LED(27)

# This function runs whenever a radio button is clicked
def turn_on_light():
    room = selected_room.get()

    if room == "Living Room":
        living_room_led.on()
        bathroom_led.off()
        closet_led.off()
    elif room == "Bathroom":
        bathroom_led.on()
        living_room_led.off()
        closet_led.off()
    elif room == "Closet":
        closet_led.on()
        living_room_led.off()
        bathroom_led.off()

def exit_program():
    root.destroy()

# Build the window
root = tk.Tk()
root.title("Linda's Light Switch")
root.geometry("250x200")

selected_room = tk.StringVar()

tk.Label(root, text="Select a room:", font=("Arial", 12)).pack()

tk.Radiobutton(root, text="Living Room", variable=selected_room, value="Living Room", command=turn_on_light).pack()
tk.Radiobutton(root, text="Bathroom", variable=selected_room, value="Bathroom", command=turn_on_light).pack()
tk.Radiobutton(root, text="Closet", variable=selected_room, value="Closet", command=turn_on_light).pack()

tk.Button(root, text="Exit", command=exit_program).pack()

root.mainloop()
