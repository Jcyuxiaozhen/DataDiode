#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "write_alert.h"
#include "write_log.h"

// CPU temperature threshold configuration
#define TEMP_CRITICAL_THRESHOLD 90  // Critical alert threshold (Celsius)

// Monitor interval (seconds)
#define MONITOR_INTERVAL 20

// Alert interval (seconds) - 10 minutes
#define ALERT_INTERVAL 600

// CPU temperature status
typedef enum {
    TEMP_STATUS_NORMAL = 0,
    TEMP_STATUS_CRITICAL = 1,
    TEMP_STATUS_UNKNOWN = -1
} temp_status_t;

// CPU temperature record
typedef struct {
    float temperature;
    temp_status_t status;
    temp_status_t last_status;
    time_t last_alert_time;
} cpu_temp_record_t;

static cpu_temp_record_t cpu_record = {0.0, TEMP_STATUS_UNKNOWN, TEMP_STATUS_UNKNOWN, 0};


float get_cpu_temperature() {
    FILE *fp;
    char temp_path[256];
    char buffer[64];
    float temperature = -1.0;
    int found = 0;
    
    // Try to find CPU temperature starting from thermal_zone0
    for (int i = 0; i < 10 && !found; i++) {
        snprintf(temp_path, sizeof(temp_path), "/sys/class/thermal/thermal_zone%d/temp", i);
        
        fp = fopen(temp_path, "r");
        if (fp != NULL) {
            if (fgets(buffer, sizeof(buffer), fp) != NULL) {
                // Temperature value is usually in millidegree Celsius
                long temp_millidegree = strtol(buffer, NULL, 10);
                if (temp_millidegree > 0) {
                    temperature = temp_millidegree / 1000.0;
                    found = 1;
                }
            }
            fclose(fp);
        }
    }
    
    // If thermal_zone method fails, try hwmon
    if (!found) {
        DIR *dir = opendir("/sys/class/hwmon");
        if (dir != NULL) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL && !found) {
                if (strncmp(entry->d_name, "hwmon", 5) == 0) {
                    snprintf(temp_path, sizeof(temp_path), 
                            "/sys/class/hwmon/%s/temp1_input", entry->d_name);
                    
                    fp = fopen(temp_path, "r");
                    if (fp != NULL) {
                        if (fgets(buffer, sizeof(buffer), fp) != NULL) {
                            long temp_millidegree = strtol(buffer, NULL, 10);
                            if (temp_millidegree > 0) {
                                temperature = temp_millidegree / 1000.0;
                                found = 1;
                            }
                        }
                        fclose(fp);
                    }
                }
            }
            closedir(dir);
        }
    }
    
    return temperature;
}

/*
 * Determine status based on temperature value
 * temperature: Temperature value
 * Return: Temperature status
 */
temp_status_t get_temperature_status(float temperature) {
    if (temperature >= TEMP_CRITICAL_THRESHOLD) {
        return TEMP_STATUS_CRITICAL;
    } else if (temperature >= 0) {
        return TEMP_STATUS_NORMAL;
    } else {
        return TEMP_STATUS_UNKNOWN;
    }
}

/*
 * Get status description string
 * status: Temperature status
 * Return: Status description
 */
const char* get_status_string(temp_status_t status) {
    switch (status) {
        case TEMP_STATUS_NORMAL:   return "Normal";
        case TEMP_STATUS_CRITICAL: return "Critical";
        case TEMP_STATUS_UNKNOWN:  return "Unknown";
        default:                   return "Unknown";
    }
}

/*
 * Get risk level string
 * status: Temperature status
 * Return: Risk level
 */
const char* get_risk_level(temp_status_t status) {
    switch (status) {
        case TEMP_STATUS_CRITICAL: return "critical";
        case TEMP_STATUS_NORMAL:   return "low";
        default:                   return "low";
    }
}

/*
 * Write CPU temperature log
 * temperature: Temperature value
 * status: Temperature status
 */
void write_temperature_log(float temperature, temp_status_t status) {
    char content[256];
    char hostname[64] = "localhost";
    
    // Try to get hostname
    // if (gethostname(hostname, sizeof(hostname)) != 0) {
    //     strcpy(hostname, "CRSC");
    // }
    
    snprintf(content, sizeof(content), 
             "CPU 温度过高: 当前温度 %.1fC, 阈值 %dC", 
             temperature, TEMP_CRITICAL_THRESHOLD);
    
    // Write system log
    write_crsc_log(CRSC_DEFAULT_LOG_PATH,
                   12,                    // PRI: local0.info
                   "CRSC",              // hostname
                   "IFW",                // device type
                   "system",             // module type
                   1,                    // severity
                   NULL,                 // MAC address
                   "SYSLOG(1)",         // log type
                   content,             // log content
                   NULL);               // timestamp (auto-generated)
}

/*
 * Send CPU temperature alert
 * temperature: Temperature value
 * status: Temperature status
 */
void send_temperature_alert(float temperature, temp_status_t status) {
    char alert_content[256];
    
    snprintf(alert_content, sizeof(alert_content),
             "CPU 温度过高: 当前温度 %.1fC, 阈值 %dC",
             temperature, TEMP_CRITICAL_THRESHOLD);
    
    // Send alert
    add_alert(alert_content,
              "critical",
              "CPU过温告警",
              NULL);  // Use current time
}

/*
 * Check CPU temperature status
 */
void check_cpu_temperature() {
    float temperature = get_cpu_temperature();
    
    if (temperature < 0) {
        printf("Unable to get CPU temperature\n");
        return;
    }
    
    // Update temperature record
    cpu_record.last_status = cpu_record.status;
    cpu_record.temperature = temperature;
    cpu_record.status = get_temperature_status(temperature);
    
    printf("CPU temperature: %.1fC, Status: %s\n", 
           temperature, get_status_string(cpu_record.status));
    
    // Only write alert and log when temperature exceeds 90C
    if (cpu_record.status == TEMP_STATUS_CRITICAL) {
        time_t current_time = time(NULL);
        
        // Check if need to send alert and write log (10 minute interval limit)
        if (cpu_record.last_alert_time == 0 || 
            (current_time - cpu_record.last_alert_time) >= ALERT_INTERVAL) {
            
            // Write log
            write_temperature_log(temperature, cpu_record.status);
            
            // Send alert
            send_temperature_alert(temperature, cpu_record.status);
            
            cpu_record.last_alert_time = current_time;
            printf("CPU temperature exceeds %.1fC, alert and log written\n", TEMP_CRITICAL_THRESHOLD);
        } else {
            printf("CPU temperature exceeds %.1fC, but less than 10 minutes since last alert, skipping\n", TEMP_CRITICAL_THRESHOLD);
        }
    }
    
    // If temperature returns to normal, record recovery
    if (cpu_record.status == TEMP_STATUS_NORMAL && 
        cpu_record.last_status == TEMP_STATUS_CRITICAL) {
        printf("CPU temperature has returned to normal\n");
    }
}

/*
 * Main function
 */
int main(int argc, char *argv[]) {
    printf("CPU temperature monitor started\n");
    printf("Monitor interval: %d seconds\n", MONITOR_INTERVAL);
    printf("Alert threshold: >%.1fC\n", TEMP_CRITICAL_THRESHOLD);
    printf("Alert interval: %d minutes\n", ALERT_INTERVAL/60);
    
    // Initialize CPU record
    cpu_record.last_status = TEMP_STATUS_UNKNOWN;
    cpu_record.status = TEMP_STATUS_UNKNOWN;
    cpu_record.last_alert_time = 0;
    
    // Main monitoring loop
    while (1) {
        check_cpu_temperature();
        sleep(MONITOR_INTERVAL);
    }
    
    return 0;
}