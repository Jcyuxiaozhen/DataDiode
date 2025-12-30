#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pcap/pcap.h>
#include <pthread.h>
#include <signal.h>
#include "cJSON.h"

#define MAX_INTERFACES 10
#define CONFIG_FILE "filter_rule.json"

typedef struct {
    int index;
    char interface[32];
    char rule[256];
    pcap_t *handle;
    pthread_t thread_id;
    int running;
} interface_binding_t;

typedef struct {
    interface_binding_t bindings[MAX_INTERFACES];
    int count;
    pcap_t *forward_handle;
    char forward_interface[32];
} capture_context_t;

capture_context_t g_ctx;

// 读取JSON配置文件
int read_config_file(const char *filename, capture_context_t *ctx) {
    FILE *file = fopen(filename, "r");
    if (!file) {
        fprintf(stderr, "Error opening config file: %s\n", filename);
        return -1;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char *json_data = malloc(file_size + 1);
    if (!json_data) {
        fclose(file);
        return -1;
    }

    fread(json_data, 1, file_size, file);
    json_data[file_size] = '\0';
    fclose(file);

    cJSON *root = cJSON_Parse(json_data);
    if (!root) {
        fprintf(stderr, "Error parsing JSON\n");
        free(json_data);
        return -1;
    }

    cJSON *bindings = cJSON_GetObjectItem(root, "bindings");
    if (!bindings) {
        fprintf(stderr, "No bindings found in config\n");
        cJSON_Delete(root);
        free(json_data);
        return -1;
    }

    ctx->count = 0;
    cJSON *binding;
    cJSON_ArrayForEach(binding, bindings) {
        if (ctx->count >= MAX_INTERFACES) {
            fprintf(stderr, "Too many bindings, maximum is %d\n", MAX_INTERFACES);
            break;
        }

        interface_binding_t *ib = &ctx->bindings[ctx->count];
        
        cJSON *index = cJSON_GetObjectItem(binding, "index");
        cJSON *interface = cJSON_GetObjectItem(binding, "interface");
        cJSON *rule = cJSON_GetObjectItem(binding, "rule");

        if (index && interface && rule) {
            ib->index = index->valueint;
            strncpy(ib->interface, interface->valuestring, sizeof(ib->interface) - 1);
            strncpy(ib->rule, rule->valuestring, sizeof(ib->rule) - 1);
            ib->handle = NULL;
            ib->running = 0;
            
            printf("Loaded binding %d: interface=%s, rule=%s\n", 
                   ib->index, ib->interface, ib->rule);
            ctx->count++;
        }
    }

    cJSON_Delete(root);
    free(json_data);
    return ctx->count;
}

// 转发数据包
void forward_packet(const u_char *packet, int length) {
    if (g_ctx.forward_handle) {
        if (pcap_sendpacket(g_ctx.forward_handle, packet, length) != 0) {
            fprintf(stderr, "Error forwarding packet: %s\n", pcap_geterr(g_ctx.forward_handle));
        }
    }
}

// 数据包处理回调函数
void packet_handler(u_char *user, const struct pcap_pkthdr *h, const u_char *packet) {
    interface_binding_t *binding = (interface_binding_t *)user;
    
    printf("[Binding %d] Captured packet from %s: %d bytes\n", 
           binding->index, binding->interface, h->len);
    
    // 转发数据包
    forward_packet(packet, h->len);
}

// 捕获线程函数
void *capture_thread(void *arg) {
    interface_binding_t *binding = (interface_binding_t *)arg;
    char errbuf[PCAP_ERRBUF_SIZE];
    struct bpf_program fp;
    bpf_u_int32 net, mask;
    
    printf("Starting capture on %s with filter: %s\n", 
           binding->interface, binding->rule);
    
    // 获取网络掩码
    if (pcap_lookupnet(binding->interface, &net, &mask, errbuf) == -1) {
        fprintf(stderr, "Couldn't get netmask for device %s: %s\n", 
                binding->interface, errbuf);
        net = 0;
        mask = 0;
    }
    
    // 打开网络接口
    binding->handle = pcap_open_live(binding->interface, BUFSIZ, 1, 1000, errbuf);
    if (!binding->handle) {
        fprintf(stderr, "Couldn't open device %s: %s\n", binding->interface, errbuf);
        return NULL;
    }
    
    // 编译和设置过滤器
    if (pcap_compile(binding->handle, &fp, binding->rule, 0, net) == -1) {
        fprintf(stderr, "Couldn't parse filter %s: %s\n", 
                binding->rule, pcap_geterr(binding->handle));
        pcap_close(binding->handle);
        return NULL;
    }
    
    if (pcap_setfilter(binding->handle, &fp) == -1) {
        fprintf(stderr, "Couldn't install filter %s: %s\n", 
                binding->rule, pcap_geterr(binding->handle));
        pcap_close(binding->handle);
        return NULL;
    }
    
    binding->running = 1;
    
    // 开始捕获数据包
    pcap_loop(binding->handle, 0, packet_handler, (u_char*)binding);
    
    pcap_close(binding->handle);
    binding->handle = NULL;
    return NULL;
}

// 初始化转发接口
int init_forward_interface(const char *interface) {
    char errbuf[PCAP_ERRBUF_SIZE];
    
    strncpy(g_ctx.forward_interface, interface, sizeof(g_ctx.forward_interface) - 1);
    
    g_ctx.forward_handle = pcap_open_live(interface, BUFSIZ, 1, 1000, errbuf);
    if (!g_ctx.forward_handle) {
        fprintf(stderr, "Couldn't open forward device %s: %s\n", interface, errbuf);
        return -1;
    }
    
    printf("Forward interface initialized: %s\n", interface);
    return 0;
}

// 启动所有捕获线程
int start_all_captures() {
    for (int i = 0; i < g_ctx.count; i++) {
        if (pthread_create(&g_ctx.bindings[i].thread_id, NULL, 
                          capture_thread, &g_ctx.bindings[i]) != 0) {
            fprintf(stderr, "Error creating thread for binding %d\n", i);
            return -1;
        }
    }
    return 0;
}

// 停止所有捕获
void stop_all_captures() {
    printf("\nStopping all captures...\n");
    
    for (int i = 0; i < g_ctx.count; i++) {
        if (g_ctx.bindings[i].handle && g_ctx.bindings[i].running) {
            pcap_breakloop(g_ctx.bindings[i].handle);
            g_ctx.bindings[i].running = 0;
        }
    }
    
    // 等待所有线程结束
    for (int i = 0; i < g_ctx.count; i++) {
        if (g_ctx.bindings[i].thread_id) {
            pthread_join(g_ctx.bindings[i].thread_id, NULL);
        }
    }
    
    if (g_ctx.forward_handle) {
        pcap_close(g_ctx.forward_handle);
        g_ctx.forward_handle = NULL;
    }
}

// 信号处理函数
void signal_handler(int sig) {
    printf("\nReceived signal %d, shutting down...\n", sig);
    stop_all_captures();
    exit(0);
}

int main() {
    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    // 初始化上下文
    memset(&g_ctx, 0, sizeof(g_ctx));
    
    // 读取配置文件
    if (read_config_file(CONFIG_FILE, &g_ctx) <= 0) {
        fprintf(stderr, "Failed to load configuration\n");
        return 1;
    }
    
    printf("Loaded %d binding rules\n", g_ctx.count);
    
    // 初始化转发接口
    if (init_forward_interface("fma-mac4") != 0) {
        fprintf(stderr, "Failed to initialize forward interface\n");
        return 1;
    }
    
    // 启动所有捕获
    if (start_all_captures() != 0) {
        fprintf(stderr, "Failed to start captures\n");
        stop_all_captures();
        return 1;
    }
    
    printf("All captures started. Press Ctrl+C to stop.\n");
    
    // 主线程等待
    while (1) {
        sleep(1);
        
        // 检查是否有线程异常退出
        int all_running = 1;
        for (int i = 0; i < g_ctx.count; i++) {
            if (!g_ctx.bindings[i].running && g_ctx.bindings[i].thread_id) {
                all_running = 0;
                break;
            }
        }
        
        if (!all_running) {
            fprintf(stderr, "Some capture threads have stopped unexpectedly\n");
            break;
        }
    }
    
    stop_all_captures();
    return 0;
}