import socket
import argparse
import sys
import time
import json
from datetime import datetime, time as datetime_time

LIGHT_DATA_TYPE = 3
IRRIGATION_DATA_TYPE = 9
COMMAND_TYPE = 11
LIGHT_THRESHOLD = 30
TARGET_TIME = datetime_time(20, 2)  # <- CHANGE IRRIGATION TIME HERE

# COMMANDS
LIGHT_ON = 0
IRRIGATION_ON= 1

def recv(sock):
    data = sock.recv(1)
    buf = b""
    while data.decode("utf-8") != "\n":
        buf += data
        data = sock.recv(1)
    return buf

def main(ip, port):
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect((ip, port))

    message_sent_today = False

    while True: 
        current_time = datetime.now().time()
        formatted_time = current_time.strftime("%H:%M:%S")
        
        # Check if current time is close to target time and message not sent today
        if current_time.hour == TARGET_TIME.hour and current_time.minute == TARGET_TIME.minute and not message_sent_today:
            if IRRIGATION_ON > 0 :
                dict_msg = {
                                "message_type": COMMAND_TYPE,
                                "src_addr": "S_addr",
                                "dest_addr": "GW_addr",
                                "node_type": "S",
                                "value": IRRIGATION_ON
                            }
                json_msg = json.dumps(dict_msg) + "\n"
                json_bytes = json_msg.encode("utf-8")
                sock.send(json_bytes)
                print("Sent irrigation time on command")
                message_sent_today = True

        # Reset the flag after the target time
        if current_time.hour == TARGET_TIME.hour and current_time.minute > TARGET_TIME.minute:
            message_sent_today = False

        # Non-blocking check for new data
        sock.settimeout(0.1)
        try:
            data = recv(sock).decode("utf-8")
            if "INFO" not in data:
                try:
                    parsed_msg = json.loads(data)
                    # If we receive a light sensor value
                    if parsed_msg["message_type"] == LIGHT_DATA_TYPE and parsed_msg["dest_addr"] == "Server" and parsed_msg["node_type"] == "GW":
                        if parsed_msg["value"] < LIGHT_THRESHOLD:
                            dict_msg = {
                                "message_type": COMMAND_TYPE,
                                "src_addr": "S_addr",
                                "dest_addr": parsed_msg["src_addr"],
                                "node_type": "S",
                                "value": LIGHT_ON
                            }
                            json_msg = json.dumps(dict_msg) + "\n"
                            json_bytes = json_msg.encode("utf-8")
                            sock.send(json_bytes)
                            print(f"{formatted_time} - Sent light command to sub-gateway {parsed_msg['src_addr']} after receiving light level {str(parsed_msg['value'])}")
                    # If we receive an irrigation response
                    elif parsed_msg["message_type"] == IRRIGATION_DATA_TYPE and parsed_msg["dest_addr"] == "Server" and parsed_msg["node_type"] == "GW":
                        if parsed_msg["value"] == 0:
                            print(f"{formatted_time} - END : Irrigation device {parsed_msg['src_addr']} finished his job")
                        elif parsed_msg["value"] == 1:
                            print(f"{formatted_time} - ACK : Irrigation device {parsed_msg['src_addr']} turned on")
                except Exception as e:
                    print(data)
        except socket.timeout:
            # No data received, continue loop
            pass

        time.sleep(1)  # Sleep to reduce busy-waiting

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--ip", dest="ip", type=str)
    parser.add_argument("--port", dest="port", type=int)
    args = parser.parse_args()

    main(args.ip, args.port)
