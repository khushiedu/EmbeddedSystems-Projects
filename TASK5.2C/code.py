import tkinter as tk
from gpiozero import PWMLED
#three LEDs on their GPIO pins
living_room_led = PWMLED(17)
# This function runs whenever the slider moves
def change_brightness(value):
    level = int(float(value))
    living_room_led.value = level / 100
# This function runs whenever a radio button is clicked
def turn_on_light():
    room = selected_room.get()
    if room == "Living Room":
        brightness_slider.config(state="normal")
        brightness_slider.set(100)
        change_brightness(100)
def exit_program():
    living_room_led.off()
    root.destroy()
# Build the window
root = tk.Tk()
root.title("Linda's Light Switch")
root.geometry("300x280")
selected_room = tk.StringVar()
tk.Label(root, text="Select a room:", font=("Arial", 12)).pack()
tk.Radiobutton(root, text="Living Room", variable=selected_room, value="Living Room", command=turn_on_light).pack()
brightness_slider = tk.Scale(root, from_=0, to=100, orient="horizontal", label="Living Room Brightness (%)", length=220, command=change_brightness, state="disabled")
brightness_slider.pack(pady=10)
tk.Button(root, text="Exit", command=exit_program).pack()
root.mainloop()

