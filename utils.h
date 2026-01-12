#ifndef PROJECT_UTILS_H
#define PROJECT_UTILS_H

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "linkaddr.h"
#include "net/linkaddr.h"
#include "sys/log.h"
#include "net/packetbuf.h"
#include "net/netstack.h"
#include "net/nullnet/nullnet.h"
#include "sys/etimer.h"
#include "sys/clock.h"
#include "sys/log.h"
#include <math.h>


#define CHILD_TIMEOUT CLOCK_SECOND * 60     // Child timeout counter
#define MAX_LIGHT_BULBS 20                  // Max number of light bulbs per node
#define MAX_LIGHT_SENSORS 10                // Max number of light sensors per node
#define MAX_IRRIGATION 10                   // Max number of irrigation systems per node
#define MAX_MOBILE_TERMINALS 4              // Max number of mobile terminals per node

#define MAX_JSON_LEN 256                    // Maximum size of JSON message
#define MAX_MISSED_ACKS 3                   // Maximum allowed missed acknowledgments from the parent

#define MAX_CHILD_NODES 20                  // Max number of children in a node

#define LIGHT_SENSOR_SPEED 8                // 1/12 is normal speed
#define LIGHT_ON 0                          // Current light status. 0 - OFF, 1 - ON


typedef struct {
    linkaddr_t addr;
    char type[3];  // LS, SG, IR, or LB
    int8_t rssi;
} parent_candidate_t;

typedef struct {
    int message_type;
    char src_addr_str[20];
    char dest_addr_str[20];
    char node_type[4];
    int value;
} ParsedData;

typedef struct {
    linkaddr_t node_address;  // Address of the node
    char node_type[4];        // Type of the node: "LB" (Light Bulb), "LS" (Light Sensor), "IR" (Irrigation)
    linkaddr_t first_child;   // the first child of the path to reach the node
    struct etimer timer;      // timer before dead (TTL)
} RoutingEntry;

typedef struct {
    RoutingEntry entries[MAX_CHILD_NODES];  // Array of routing entries
    int num_entries;                        // Number of active entries
} RoutingTable;

void create_json_message(char *buffer, int message_type, const char *src_addr, const char *dest_addr, const char *node_type, int value);

void extract_substring(char* dest, char* start, char* end, int max_len);

ParsedData parse_json(const char *json_string);

void linkaddr_to_str(const linkaddr_t *addr, char *str, size_t size);

const char* select_parent(parent_candidate_t *candidates, int num_candidates, linkaddr_t *selected_parent, const char *caller_type);

int find_parent_candidate(const linkaddr_t *addr, const parent_candidate_t *candidates, int num_candidates);

void send_unicast(const linkaddr_t *src, const char* json_msg);

void send_broadcast(char* json_msg);

void send_multicast(RoutingEntry entries[], int num_entries, char* node_type, int message_type, int value);

void format_addr(char *buf, size_t buf_size, const uint8_t *addr);

void handle_parent_search(const linkaddr_t *src, const char *node_type);

void add_parent_candidate(const linkaddr_t *src, const char *node_type, int rssi, parent_candidate_t *candidates, int *parent_count);

void handle_parent_alive_check(const linkaddr_t *src, const char *node_type);

void update_child_addresses(const linkaddr_t *src, const char *node_type, linkaddr_t *addresses, int count);

void add_to_routing_table(RoutingTable *routing_table, const linkaddr_t *addr, const char *type, const linkaddr_t *first_child);

void remove_from_routing_table(RoutingTable *routing_table, int index);

void reset_routing_entry_timer(RoutingTable *routing_table, const linkaddr_t *addr);

void check_and_remove_dead_routing_entries(RoutingTable *routing_table, linkaddr_t *parent_addr, char* node_type, int value);

void string_to_linkaddr(const char *str, linkaddr_t *addr) ;

void display_routing_table(RoutingTable *table);

int is_linkaddr_null(const linkaddr_t *addr);

int contains_direct_child(const RoutingTable *table, const linkaddr_t *node_address);

int get_entries(const RoutingTable *table, RoutingEntry entries[], int max_entries, char* node_type);

void print_etimer_remaining(struct etimer *et);

int get_light_level(int speed);

int oscillatingValue(int increment);

int generate_random_value(int a, int b);
#endif //PROJECT_UTILS_H

