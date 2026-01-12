# LINFO2146 : Greenhouse field

Michal IDZKOWSKI  
Ali TAZRIBINE  
JUNIOR LOLE LOMBE

## Server
To run the server:
```
python3 server.py --ip 172.17.0.2 --port 60001
```

To change the timing when the irrigation command is sent change the line 12 of server.py:
```
TARGET_TIME = datetime_time(15, 6) # To send the command at 3:06 PM
```

## Node types

| type |             Node             |
|:----:|:----------------------------:|
|**S** |           Server             |
|**LS**|         Light Sensor         |
|**GW**|           Gateway            |
|**SG**|         Sub-Gateway          |
|**IR**|          Irrigation          |
|**LB**|          Light bulb          |
|**MT**|     Mobile terminal          |

## Message types  

|  type  |               description               |                    comment                    |
|:------:|:---------------------------------------:|:---------------------------------------------:|
| **1**  |      Broadcasting gateway presence      |                                               |
| **2**  | Acknowledgment for gateway registration |                                               |
| **3**  |            Sending new data             |                                               |
| **4**  |    Broadcasting sub-gateway presence    |                                               |
| **5**  |      Broadcasting sensor presence       |           used for parent research            |
| **6**  |    Acknowledgment for parent search     |     answer that this node can be a parent     |
| **7**  |                Not used                 |                                               |
| **8**  |                Not used                 |                                               |
| **9**  |       Irrigation system response        |         value: 0 - finished, 1 - ack          |
| **10** |            Is parent active?            |     value: 0 - are you active? , 1 - ack      |
| **11** |           Command from server           |     value: 0 - LIGHT_ON, 1- Irrigation ON     |
| **12** |        I selected you as parent         |                                               |
| **13** |        Mobile terminal checking         | Message from mobile terminal to check devices |
| **14** |   Answer for Mobile Terminal message    |                                               |
| **15** |          Update Routing Table           |                                               |
| **16** |        Remove from routing table        |     src_addr is the address to be removed     |
| **17** |    Reset timer of specified address     | src_addr is the address of timer to be reset  |

## Screenshots

### Research phase 

Initial parent research phase (60 seconds) : broadcasting presence and getting ACKs (unicasting).  
Parents are added for each node into a potential parents table. They are added only if they are not already in the table.  

![parent research broadcasting and acks](./pictures/parent_research.png)


### Parent selection

Once potential parents are discovered, they are selected from the potential parents table. Priority goes to a sub-gateway.
If multiple sub-gateways are present, the closest one is selected. 
If no sub-gateway is present in the list of potential parents, the closest node (light bulb, light sensor, irrigation system) will be selected as the parent.
**The mobile station can only have a sub-gateway as a parent.** 
Bellow example shows the node 11 (irrigation node), selecting his parent. As it is out of range of the sub-gateway, it picks between a LB (7) and a LS (12).  

Once the parent is selected, in order to make sure that it is still connected, and thus the rest of the network reachable, messages of type 10 (is parent active?) are sent every 10 seconds.

![parent selection](./pictures/parent_selection.png)

### Parent verification and research of a new one

Once 3 "Is parent active?" (type 10) messages are not acknowledged, the parent research phase is launched once again and a new parent is selected.
It implies that the routing table will also be updated in the new respective parent node.

Bellow, the parent (node 12) of node 11 disappeared, and it had to select a new parent (node 7). 

![new parent selected](./pictures/new_parent.png)

### Routing table

Nodes store a routing table in order to keep track of their direct and indirect children.  

In order to have access to indirect children, the sub-node that we have to contact is given in the "First Child" column. 
For instance, in the picture bellow, in order to reach node 11 (address 0b:00), we have to go through node 12 (address 0c:00).
Thus, the child to contact first is node 12.  

Moreover, a timer is stored for each child node. Similarly to the "Is parent alive?" case, the child is regularly challenged in order to verify if it is still alive or the table should be updated.
In this example, only the indirect child timer reset is printed, but it happens well for each child node. 

Bellow is routing table of the sub-gateway with number 3. We can also see that is commands the light bulbs to turn ON only once, even though 2 bulbs are present - perfect example of multicasting.

![routing](./pictures/routing.png)

### Irrigation

Once the irrigation command is received from the server by the irrigation node, the irrigation system is turned on for a given period of time. 
For demo purposes, this period was set to 1 minute. 
The irrigation node sends an ACK to the server once the irrigation ON message is received. 
It does also send a message to the server once the irrigation system turned OFF when the time has elapsed.

![irrigation](./pictures/irrigation.png)

### Mobile terminal

The mobile terminal sends few messages to the light sensor located in the same sub-gateway. It receives an answer for each of these messages.
Picture bellow shows messages sent and received by the mobile terminal.

![mobile terminal](./pictures/mobile_terminal.png)

### Server

The server processes received data. It is in charge of evaluating when to turn on the lights based on the received light level.
It does turn on the light only in a specific greenhouse based on the light level received from the sensor of this greenhouse. 
In our case, light sensors from both greenhouses send the same value, however in the server print we can clearly see that it commands to turn on the light in a specific greenhouse by sending the message to a specific sub-gateway.

Irrigation system is turned once a specific time comes (to be set up in the server.py file). 
It will send one irrigation ON command (multicasting), and receive an ACK from each irrigation system node. 
Once the irrigation time has run out, it does also receive the update that the irrigation system has finished.

![server](./pictures/server.png)