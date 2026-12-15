import asyncio
import speech_recognition as sr
from bleak import BleakClient, BleakScanner

DEVICE_NAME = "VoiceLights"
CHAR_UUID = "19B10001-E8F2-537E-4F6C-D104768A1214"
# Scan until a device called "VoiceLights" is found 
async def send_ble(cmd):
    device = await BleakScanner.find_device_by_name(DEVICE_NAME, timeout=10)
    if device is None:
        print("Arduino not found")
        return False
    async with BleakClient(device) as client:
        await client.write_gatt_char(CHAR_UUID, cmd.encode())
    return True
# interpret the recognised sentenceS
def match_command(text):
    text = text.lower()
    if "off" in text or "stop" in text:
        return "OFF"
    if "bathroom" in text:
        return "BATHROOM"
    if "hallway" in text or "hall way" in text:
        return "HALLWAY"
    if "fan" in text or "exhaust" in text:
        return "FAN"
    return None
#listen and recognise
def main():
    r = sr.Recognizer()
    with sr.Microphone(device_index=2, sample_rate=16000) as source:
        print("Calibrating for background noise...")
        r.adjust_for_ambient_noise(source, duration=1)
        print("Ready. Say a command (Ctrl+C to quit)")
#Keep listening forever, so the system stays voice-activated
        while True:
            try:
                audio = r.listen(source, timeout=10, phrase_time_limit=5)
                text = r.recognize_google(audio)
                print("Heard:", text)
                 # Turn the sentence into one of the fixed commands.
                cmd = match_command(text)
                if cmd is None:
                    print("No matching command")
                    continue

                print("Sending:", cmd)
                asyncio.run(send_ble(cmd))
                 # Error handling
            except sr.WaitTimeoutError:
                pass
            except sr.UnknownValueError:
                print("Could not understand")
            except sr.RequestError as e:
                print("Speech service error:", e)
            except KeyboardInterrupt:
                print("Stopped")
                break
main()
