#ifndef __COLD_STORAGE_UI_H // 防止头文件重复包含
#define __COLD_STORAGE_UI_H // 防止头文件重复包含

#include <math.h> // 提供 roundf，用于保留 1 位小数
#include <stdio.h> // 提供 printf、snprintf 和 malloc 相关使用场景的基础声明
#include <stdlib.h> // 提供 rand、srand、malloc 和 free 的声明
#include <string.h> // 提供 strlen 和 memcpy 的声明
#include <time.h> // 提供 time 的声明
#include "../lvgl/lvgl.h" // 引入 LVGL 基础类型与接口
#include <stdbool.h> // 引入 bool 类型，便于表示 alarm_status

#include "lv_font_source_han_sans_bold.h" // 引入中文字体头文件

void cold_storage_ui_init(void); // 初始化冷库页面

lv_obj_t * get_cold_storage_ui(void); // 获取冷库页面句柄，供外部切换显示

char * cold_storage_ui_build_json(float front_temperature, float rear_temperature, float humidity, float alarm_threshold, bool alarm_status); // 将 5 个数据打包成 JSON 字符串

void cold_storage_ui_set_values(float front_temperature, float rear_temperature, float humidity, float alarm_threshold, bool alarm_status); // 更新页面上的 5 个数据值

void lv_liqi_btn_video(lv_obj_t * parent); // 创建 front_temperature 显示行
void lv_liqi_btn_music(lv_obj_t * parent); // 创建 rear_temperature 显示行
void lv_liqi_btn_curtain(lv_obj_t * parent); // 创建 humidity 显示行
void lv_liqi_btn_light(lv_obj_t * parent); // 创建 alarm_threshold 显示行
void lv_liqi_btn_admin(lv_obj_t * parent); // 创建 alarm_status 显示行
void lv_liqi_btn_buzzer(lv_obj_t * parent); // 创建右上角 buzzer 按钮
void lv_liqi_btn_led(lv_obj_t * parent); // 创建 LED 按钮
void cold_storage_ui_update_alarm_threshold(float new_threshold);
void cold_storage_ui_update_time(const char *time_str);
#endif // __COLD_STORAGE_UI_H // 结束头文件保护