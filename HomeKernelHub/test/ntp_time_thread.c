#include "ntp_time_thread.h"
#include "ntp_client.h"
#include "cold_storage_ui.h"
#include "../lvgl/lvgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>

static pthread_t g_ntp_thread_id;
static bool g_ntp_thread_running = false;
static volatile time_t g_ntp_base_time = 0;
static volatile long g_local_seconds = 0;
static lv_timer_t *g_time_display_timer = NULL;

static void time_display_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    
    if (g_ntp_base_time == 0)
    {
        cold_storage_ui_update_time("获取中...");
        return;
    }
    
    time_t current_time = g_ntp_base_time + g_local_seconds;
    time_t beijing_time = current_time + 8 * 3600;
    struct tm *tm_info = gmtime(&beijing_time);
    if (tm_info != NULL)
    {
        char time_buf[64];
        strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", tm_info);
        cold_storage_ui_update_time(time_buf);
    }
    
    g_local_seconds++;
}

static void *ntp_time_thread(void *arg)
{
    (void)arg;
    printf("NTP time thread started\n");
    fflush(stdout);

    while (g_ntp_thread_running)
    {
        time_t ntp_time = get_ntp_time("182.92.12.11");
        
        if (ntp_time != (time_t)-1)
        {
            g_ntp_base_time = ntp_time;
            g_local_seconds = 0;
            printf("NTP sync: %ld\n", (long)ntp_time);
            fflush(stdout);
        }
        else
        {
            printf("Failed to get NTP time\n");
            fflush(stdout);
        }
        
        sleep(30);
    }

    return NULL;
}

void ntp_time_thread_start(void)
{
    if (g_ntp_thread_running)
    {
        return;
    }

    g_ntp_thread_running = true;
    if (pthread_create(&g_ntp_thread_id, NULL, ntp_time_thread, NULL) != 0)
    {
        g_ntp_thread_running = false;
        printf("create NTP thread fail\n");
        fflush(stdout);
        return;
    }

    if (g_time_display_timer == NULL)
    {
        g_time_display_timer = lv_timer_create(time_display_timer_cb, 1000, NULL);
    }
}

void ntp_time_thread_stop(void)
{
    if (!g_ntp_thread_running)
    {
        return;
    }

    g_ntp_thread_running = false;
    pthread_join(g_ntp_thread_id, NULL);

    if (g_time_display_timer != NULL)
    {
        lv_timer_del(g_time_display_timer);
        g_time_display_timer = NULL;
    }
}