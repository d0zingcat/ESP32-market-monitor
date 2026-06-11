#include "lan_wake.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>

#include "cJSON.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/etharp.h"
#include "lwip/inet.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/sockets.h"

static const char *TAG = "lan_wake";

#define WAKE_TASK_STACK   (6 * 1024)
#define WAKE_TASK_PRIO    2
#define MAX_PAYLOAD       128
#define MAX_TARGET_IP     16

static const uint32_t APPLE_OUIS[] = {
    0x000393, 0x000502, 0x000a27, 0x000a95, 0x000d93, 0x0010fa, 0x001124,
    0x001451, 0x0016cb, 0x0017f2, 0x0019e3, 0x001b63, 0x001cb3, 0x001d4f,
    0x001e52, 0x001ec2, 0x001f5b, 0x001ff3, 0x0021e9, 0x002241, 0x002312,
    0x002332, 0x00236c, 0x0023df, 0x002436, 0x002500, 0x00254b, 0x0025bc,
    0x002608, 0x00264a, 0x0026b0, 0x0026bb, 0x003065, 0x003de8, 0x0050e4,
    0x0056cd, 0x006171, 0x006d52, 0x007d60, 0x008865, 0x008a76, 0x00a040,
    0x00c610, 0x00cdfe, 0x00f4b9, 0x040cce, 0x041552, 0x041e64, 0x04489a,
    0x0452f3, 0x045453, 0x0469f8, 0x04d3cf, 0x04db56, 0x04f7e4, 0x086698,
    0x086d41, 0x087045, 0x0c3e9f, 0x0c4de9, 0x0c74c2, 0x0cbc9f, 0x101c0c,
    0x1093e9, 0x14109f, 0x147dda, 0x148f40, 0x183451, 0x186590, 0x18af61,
    0x1c1ac0, 0x1caba7, 0x2078f0, 0x24a074, 0x280b5c, 0x283737, 0x28cfe9,
    0x28e02c, 0x28e7cf, 0x2c1f23, 0x2cbe08, 0x3010e4, 0x34159e, 0x34363b,
    0x34c059, 0x38cada, 0x3c0754, 0x3c15c2, 0x403004, 0x40331a, 0x40a6d9,
    0x44fb42, 0x48a91c, 0x4c3275, 0x503237, 0x542696, 0x54724f, 0x58b035,
    0x5c95ae, 0x5c97f3, 0x600308, 0x606944, 0x60f81d, 0x64209f, 0x64a3cb,
    0x64b9e8, 0x685b35, 0x68967b, 0x68a828, 0x6c4008, 0x6c9466, 0x705681,
    0x70700d, 0x70cd60, 0x74e2f5, 0x7831c1, 0x784f43, 0x7c0191, 0x7c6d62,
    0x7cd1c3, 0x80be05, 0x80e650, 0x843835, 0x848506, 0x84fcfe, 0x8863df,
    0x8c2daa, 0x8c8590, 0x90840d, 0x90b0ed, 0x94e96a, 0x9801a7, 0x9810e8,
    0x98ca33, 0x9c04eb, 0x9c207b, 0x9cf387, 0xa0999b, 0xa45e60, 0xa483e7,
    0xa4d18c, 0xa82066, 0xa85c2c, 0xa886dd, 0xa8be27, 0xac1f74, 0xac293a,
    0xacbc32, 0xb03495, 0xb065bd, 0xb4f0ab, 0xb817c2, 0xb853ac, 0xb8c75d,
    0xbc3baf, 0xbc52b7, 0xbc926b, 0xc06394, 0xc0cecd, 0xc82a14, 0xc8334b,
    0xc869cd, 0xc86f1d, 0xcc088d, 0xcc25ef, 0xcc29f5, 0xd0034b, 0xd023db,
    0xd0a637, 0xd4619d, 0xd81d72, 0xd83062, 0xd8a25e, 0xd8bb2c, 0xdc2b61,
    0xdc3745, 0xdc86d8, 0xe05f45, 0xe0accb, 0xe0b9ba, 0xe0c767, 0xe425e7,
    0xe48b7f, 0xe4ce8f, 0xe80688, 0xe8802e, 0xec3586, 0xf01898, 0xf099bf,
    0xf0b479, 0xf0c1f1, 0xf0d1a9, 0xf40f24, 0xf4f15a, 0xf4f951, 0xf81edf,
    0xf82793, 0xfc253f, 0xfcd848,
};

static const uint16_t SCAN_PORTS[] = {9, 22};
static const uint16_t WAKE_PORTS[] = {9, 22, 80, 445, 548, 5900, 7000};
#define SCAN_YIELD_EVERY 8

typedef struct {
    char payload[MAX_PAYLOAD];
} wake_job_t;

static TaskHandle_t s_wake_task;
static volatile bool s_busy;
static char s_default_target[MAX_TARGET_IP];

void lan_wake_set_default_target(const char *ip)
{
    if (!ip || !ip[0]) {
        s_default_target[0] = '\0';
        return;
    }
    strncpy(s_default_target, ip, sizeof(s_default_target) - 1);
    s_default_target[sizeof(s_default_target) - 1] = '\0';
}

static bool is_apple_mac(const uint8_t mac[6])
{
    uint32_t oui = ((uint32_t) mac[0] << 16) | ((uint32_t) mac[1] << 8) | mac[2];
    for (size_t i = 0; i < sizeof(APPLE_OUIS) / sizeof(APPLE_OUIS[0]); i++) {
        if (APPLE_OUIS[i] == oui) {
            return true;
        }
    }
    return false;
}

static bool lookup_mac(struct netif *netif, uint32_t ip_be, uint8_t mac_out[6])
{
    ip4_addr_t ipaddr;
    ipaddr.addr = ip_be;
    struct eth_addr *eth_ret = NULL;
    const ip4_addr_t *ip_ret = NULL;

    if (etharp_find_addr(netif, &ipaddr, &eth_ret, &ip_ret) < 0 || !eth_ret) {
        return false;
    }
    memcpy(mac_out, eth_ret->addr, 6);
    return true;
}

static void tcp_syn_nudge(uint32_t ip_be, uint16_t port)
{
    int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock < 0) {
        return;
    }

    int flags = fcntl(sock, F_GETFL, 0);
    fcntl(sock, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port   = htons(port),
        .sin_addr   = { .s_addr = ip_be },
    };
    connect(sock, (struct sockaddr *) &addr, sizeof(addr));
    close(sock);
}

static void send_magic_packet(const uint8_t mac[6])
{
    uint8_t pkt[6 + 16 * 6];
    memset(pkt, 0xff, 6);
    for (int i = 0; i < 16; i++) {
        memcpy(pkt + 6 + i * 6, mac, 6);
    }

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        return;
    }

    int yes = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));

    struct sockaddr_in bcast = {
        .sin_family = AF_INET,
        .sin_port   = htons(9),
        .sin_addr   = { .s_addr = IPADDR_BROADCAST },
    };
    sendto(sock, pkt, sizeof(pkt), 0, (struct sockaddr *) &bcast, sizeof(bcast));
    close(sock);
}

static void nudge_host(uint32_t ip_be, const uint8_t *mac)
{
    if (mac) {
        send_magic_packet(mac);
    }
    for (size_t i = 0; i < sizeof(WAKE_PORTS) / sizeof(WAKE_PORTS[0]); i++) {
        tcp_syn_nudge(ip_be, WAKE_PORTS[i]);
    }
}

static void parse_target(const char *payload, char *target_out, size_t n, bool *wake_all)
{
    target_out[0] = '\0';
    *wake_all = false;
    if (!payload || !payload[0]) {
        return;
    }

    cJSON *root = cJSON_Parse(payload);
    if (!root) {
        return;
    }

    const cJSON *target = cJSON_GetObjectItemCaseSensitive(root, "target");
    if (!target) {
        target = cJSON_GetObjectItemCaseSensitive(root, "ip");
    }
    if (cJSON_IsString(target) && target->valuestring) {
        strncpy(target_out, target->valuestring, n - 1);
    }

    const cJSON *all = cJSON_GetObjectItemCaseSensitive(root, "wake_all");
    if (cJSON_IsTrue(all)) {
        *wake_all = true;
    }

    cJSON_Delete(root);
}

static void wake_subnet(struct netif *netif, uint32_t self_ip, uint32_t net, uint32_t bcast,
                        bool wake_all)
{
    int probed = 0;
    int magic = 0;

    for (uint32_t host = net + 1; host < bcast; host++) {
        if (host == self_ip) {
            continue;
        }
        for (size_t i = 0; i < sizeof(SCAN_PORTS) / sizeof(SCAN_PORTS[0]); i++) {
            tcp_syn_nudge(host, SCAN_PORTS[i]);
        }
        probed++;
        if ((probed % SCAN_YIELD_EVERY) == 0) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

    for (uint32_t host = net + 1; host < bcast; host++) {
        if (host == self_ip) {
            continue;
        }

        uint8_t mac[6];
        bool have_mac = lookup_mac(netif, host, mac);
        bool apple = have_mac && is_apple_mac(mac);

        if (!have_mac || (!wake_all && !apple)) {
            continue;
        }

        send_magic_packet(mac);
        magic++;
        ip4_addr_t host_addr = { .addr = host };
        ESP_LOGI(TAG, "magic " IPSTR " %02x:%02x:%02x:%02x:%02x:%02x%s",
                 IP2STR(&host_addr),
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                 apple ? " [apple]" : "");
    }

    ESP_LOGI(TAG, "subnet sweep done: syn_hosts=%d magic=%d", probed, magic);
}

static void wake_target(struct netif *netif, const char *target_ip)
{
    ip4_addr_t ipaddr;
    if (!ip4addr_aton(target_ip, &ipaddr)) {
        ESP_LOGW(TAG, "invalid target ip: %s", target_ip);
        return;
    }

    uint8_t mac[6];
    bool have_mac = lookup_mac(netif, ipaddr.addr, mac);
    if (!have_mac) {
        for (size_t i = 0; i < sizeof(WAKE_PORTS) / sizeof(WAKE_PORTS[0]); i++) {
            tcp_syn_nudge(ipaddr.addr, WAKE_PORTS[i]);
        }
        have_mac = lookup_mac(netif, ipaddr.addr, mac);
    }

    nudge_host(ipaddr.addr, have_mac ? mac : NULL);
    ESP_LOGI(TAG, "target wake sent to %s", target_ip);
}

static void wake_task(void *arg)
{
    wake_job_t *job = (wake_job_t *) arg;
    char target[MAX_TARGET_IP] = {0};
    bool wake_all = false;

    parse_target(job->payload, target, sizeof(target), &wake_all);
    if (!target[0] && s_default_target[0]) {
        strncpy(target, s_default_target, sizeof(target) - 1);
    }
    free(job);

    esp_netif_t *esp_net = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!esp_net) {
        ESP_LOGE(TAG, "no WIFI_STA_DEF netif");
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(esp_net, &ip_info) != ESP_OK) {
        ESP_LOGE(TAG, "failed to read ip info");
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    struct netif *lwip_netif = (struct netif *) esp_netif_get_netif_impl(esp_net);
    if (!lwip_netif) {
        ESP_LOGE(TAG, "no lwip netif");
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    uint32_t self_ip = ip_info.ip.addr;
    uint32_t mask    = ip_info.netmask.addr;
    uint32_t net     = self_ip & mask;
    uint32_t bcast   = net | ~mask;

    ESP_LOGI(TAG, "wake start target='%s' wake_all=%d subnet=" IPSTR,
             target[0] ? target : "*", wake_all, IP2STR(&ip_info.ip));

    if (target[0]) {
        wake_target(lwip_netif, target);
    } else {
        wake_subnet(lwip_netif, self_ip, net, bcast, wake_all);
    }

    s_busy = false;
    vTaskDelete(NULL);
}

void lan_wake_request(const char *payload, size_t len)
{
    if (s_busy) {
        ESP_LOGW(TAG, "skip: wake already running");
        return;
    }

    wake_job_t *job = calloc(1, sizeof(*job));
    if (!job) {
        ESP_LOGE(TAG, "no mem for wake job");
        return;
    }

    if (payload && len > 0) {
        size_t copy = len < (MAX_PAYLOAD - 1) ? len : (MAX_PAYLOAD - 1);
        memcpy(job->payload, payload, copy);
        job->payload[copy] = '\0';
    }

    s_busy = true;
    if (xTaskCreate(wake_task, "lan_wake", WAKE_TASK_STACK, job, WAKE_TASK_PRIO, &s_wake_task) != pdPASS) {
        ESP_LOGE(TAG, "failed to create wake task");
        free(job);
        s_busy = false;
    }
}
