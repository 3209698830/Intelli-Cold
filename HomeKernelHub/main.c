#include "lvgl/lvgl.h"
#include "lvgl/demos/lv_demos.h"
#include "lv_drivers/display/fbdev.h"
#include "lv_drivers/indev/evdev.h"
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>

#define DISP_BUF_SIZE (480 * 1024)

#include "lvgl/examples/lv_examples.h"
#include "lv_conf.h"
#include <stdio.h>

#include "test/cold_storage_ui.h"
#include "test/tcp_client.h"
#include "test/ntp_time_thread.h"
#include "test/led_test.h"

int main(void)
{
    /*lvgl初始化*/
    lv_init();


    /*输出设备初始化及注册*/
    fbdev_init();
    /*A small buffer for LittlevGL to draw the screen's content*/
    static lv_color_t buf[DISP_BUF_SIZE];
    /*Initialize a descriptor for the buffer*/
    static lv_disp_draw_buf_t disp_buf;
    lv_disp_draw_buf_init(&disp_buf, buf, NULL, DISP_BUF_SIZE);
    /*Initialize and register a display driver*/
    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.draw_buf   = &disp_buf;
    disp_drv.flush_cb   = fbdev_flush;
    disp_drv.hor_res    = 800;
    disp_drv.ver_res    = 480;
    lv_disp_drv_register(&disp_drv);

    //输入设备初始化及注册
    evdev_init();
    static lv_indev_drv_t indev_drv_1;
    lv_indev_drv_init(&indev_drv_1); /*Basic initialization*/
    indev_drv_1.type = LV_INDEV_TYPE_POINTER;
    /*This function will be called periodically (by the library) to get the mouse position and state*/
    indev_drv_1.read_cb = evdev_read;
    //lv_indev_t *mouse_indev = “未使用的变量”
    lv_indev_drv_register(&indev_drv_1);

    

    
    



    cold_storage_ui_init(); // 初始化冷库页面
    tcp_json_client_start(); // 启动 TCP 客户端线程并连接服务器
    ntp_time_thread_start(); // 启动 NTP 时间获取线程
    forecast();
    



    /*事物处理及告知lvgl节拍数*/
    while(1) {
        lv_timer_handler();//事务处理
        lv_tick_inc(5);//节拍累计
        usleep(5000);
    }

    ntp_time_thread_stop(); // 停止 NTP 时间获取线程
    tcp_json_client_stop(); // 停止 TCP 客户端线程并释放资源
    
    return 0; // 返回程序结束状态
}


/*用户节拍获取*/
uint32_t custom_tick_get(void)
{
    static uint64_t start_ms = 0;
    if(start_ms == 0) {
        struct timeval tv_start;
        gettimeofday(&tv_start, NULL);
        start_ms = (tv_start.tv_sec * 1000000 + tv_start.tv_usec) / 1000;
    }

    struct timeval tv_now;
    gettimeofday(&tv_now, NULL);
    uint64_t now_ms;
    now_ms = (tv_now.tv_sec * 1000000 + tv_now.tv_usec) / 1000;

    uint32_t time_ms = now_ms - start_ms;
    return time_ms;
}
