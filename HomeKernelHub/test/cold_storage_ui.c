#include "cold_storage_ui.h" // 冷库页面的声明头文件
#include "tcp_client.h" // 引入 TCP 客户端模块声明，用于提交 JSON 数据
#include "led_test.h" // 引入 LED 控制模块
#include "buz_test.h" // 引入 蜂鸣器 控制模块
#include "forecast.h" // 引入天气预报模块声明，用于获取天气信息
static lv_obj_t *g_cold_storage_ui = NULL; // 冷库页面根对象
static lv_obj_t *g_front_temperature_value = NULL; // front_temperature 的值标签
static lv_obj_t *g_rear_temperature_value = NULL; // rear_temperature 的值标签
static lv_obj_t *g_humidity_value = NULL; // humidity 的值标签
static lv_obj_t *g_alarm_threshold_value = NULL; // alarm_threshold 的值标签
static lv_obj_t *g_alarm_status_value = NULL; // alarm_status 的值标签
static lv_obj_t *g_ntp_time_label = NULL; // NTP 时间显示标签
static lv_obj_t *g_weather_text = NULL; // 天气显示标签
static lv_obj_t *g_weather_temperature = NULL; // 气温显示标签
static lv_obj_t *g_weather_city = NULL; // 城市显示标签
static lv_obj_t *g_led_switch = NULL; // LED 控制开关
static lv_obj_t *g_buzzer_btn = NULL; // 蜂鸣器开关按钮对象
static lv_obj_t *g_buzzer_label = NULL; // 蜂鸣器按钮上的文字标签
static lv_obj_t *g_led_btn = NULL; // LED 开关按钮对象
static lv_obj_t *g_led_label = NULL; // LED 按钮上的文字标签
static lv_obj_t *g_img_panel = NULL; // 右侧图片容器对象
static lv_obj_t *g_img_obj = NULL; // 图片对象
static lv_timer_t *g_simulation_timer = NULL; // 模拟数据定时器
static float g_alarm_threshold = -10.0f; // 【新增】全局报警阈值变量，保存从服务器收到的阈值，初始默认-10.0f
static float g_front_temperature = -10.0f; // 全局前区温度变量
static float g_rear_temperature = -10.0f; // 全局后区温度变量
static float g_humidity = 60.0f; // 全局湿度变量
static bool g_buzzer_on = false; // 蜂鸣器当前状态
static bool g_led_on = false; // LED 当前状态

static void set_label_bold_font(lv_obj_t * label); // 声明统一设置标签字体的辅助函数
static void seed_random_once(void); // 声明随机种子初始化函数
static float random_float(float min_value, float max_value); // 声明随机浮点数生成函数
static float keep_one_decimal(float value); // 声明保留 1 位小数的函数
static void create_right_image_panel(lv_obj_t * parent); // 声明右侧图片面板创建函数
char * cold_storage_ui_build_json(float front_temperature, float rear_temperature, float humidity, float alarm_threshold, bool alarm_status); // 声明 JSON 打包函数
void cold_storage_ui_set_values(float front_temperature, float rear_temperature, float humidity, float alarm_threshold, bool alarm_status); // 声明 UI 数据刷新函数

static void set_label_bold_font(lv_obj_t * label) // 统一设置标签字体为中文粗体字体
{
	lv_obj_set_style_text_font(label, &chinese_ziku, 0); // 给标签设置统一字体
}

static void seed_random_once(void) // 只初始化一次随机种子
{
	static bool seeded = false; // 标记随机种子是否已经初始化

	if (!seeded) // 如果随机种子还没有初始化
	{
		srand((unsigned int)time(NULL)); // 使用当前时间初始化随机种子
		seeded = true; // 标记随机种子已经初始化
	}
}

static float random_float(float min_value, float max_value) // 生成指定范围内的随机浮点数
{
	float scale = (float)rand() / (float)RAND_MAX; // 生成 0 到 1 之间的随机比例
	return min_value + (max_value - min_value) * scale; // 将随机比例映射到目标区间
}

static float keep_one_decimal(float value) // 将浮点数四舍五入保留 1 位小数
{
	return roundf(value * 10.0f) / 10.0f; // 先放大 10 倍再四舍五入，最后缩小回去
}

/*
 * 函数名：cold_storage_ui_update_alarm_threshold
 * 作用：用于更新全局报警阈值。当TCP客户端收到包含新阈值的JSON数据时，
 *       解析出数值后调用此函数将新阈值保存到全局变量中。
 */
void cold_storage_ui_update_alarm_threshold(float new_threshold) // 更新报警阈值的对外接口函数
{
	g_alarm_threshold = new_threshold; // 将传入的新阈值赋给全局变量
	
	// 【新增】立即重新判断报警状态
	bool alarm_status = (g_front_temperature > g_alarm_threshold) || (g_rear_temperature > g_alarm_threshold); // 根据温度是否超阈值计算报警状态
	if (alarm_status) // 如果报警状态为 true
	{
		led_test_on(); // 打开 LED 灯
		buz_test_on(); // 打开蜂鸣器
	}
	else 
	{
		led_test_off(); // 关闭 LED 灯
		buz_test_off(); // 关闭蜂鸣器
	}

	// 【新增】立即刷新UI上的报警阈值显示，无需等待定时器
	if (g_alarm_threshold_value != NULL)
	{
		char text[32];
		snprintf(text, sizeof(text), "%.2f", keep_one_decimal(new_threshold));
		lv_label_set_text(g_alarm_threshold_value, text);
	}

	// 【新增】立即刷新UI上的报警状态显示
	if (g_alarm_status_value != NULL)
	{
		lv_label_set_text(g_alarm_status_value, alarm_status ? "true" : "false"); // 刷新布尔型状态显示
	}
}

void cold_storage_ui_update_time(const char *time_str) // 更新时间显示的对外接口函数
{
	if (g_ntp_time_label != NULL && time_str != NULL)
	{
		lv_label_set_text(g_ntp_time_label, time_str);
	}
}

static void refresh_simulated_values(void) // 刷新模拟冷库数据
{
	g_front_temperature = random_float(-18.0f, -8.0f); // 模拟前区温度
	g_rear_temperature = random_float(-18.0f, -8.0f); // 模拟后区温度
	g_humidity = random_float(55.0f, 90.0f); // 模拟湿度
	float alarm_threshold = g_alarm_threshold; // 【修改】从全局变量获取最新的报警阈值，不再使用固定值
	bool alarm_status = (g_front_temperature > alarm_threshold) || (g_rear_temperature > alarm_threshold); // 根据温度是否超阈值计算报警状态
	if (alarm_status) // 如果报警状态为 true 且 LED 处于自动模式
	{
		led_test_on(); // 打开 LED 灯
		buz_test_on(); // 打开蜂鸣器
	}
	else 
	{
		led_test_off(); // 关闭 LED 灯
		buz_test_off(); // 关闭蜂鸣器
	}
	g_front_temperature = keep_one_decimal(g_front_temperature); // 将前区温度保留 1 位小数
	g_rear_temperature = keep_one_decimal(g_rear_temperature); // 将后区温度保留 1 位小数
	g_humidity = keep_one_decimal(g_humidity); // 将湿度保留 1 位小数
	alarm_threshold = keep_one_decimal(alarm_threshold); // 将报警阈值保留 1 位小数
	char *json_payload = cold_storage_ui_build_json(g_front_temperature, g_rear_temperature, g_humidity, alarm_threshold, alarm_status); // 将当前 5 个值打包成 JSON
	if (json_payload != NULL) // 如果 JSON 字符串生成成功
	{
		printf("JSON payload: %s\n", json_payload); // 打印 JSON，方便确认打包结果
		tcp_json_client_submit(json_payload); // 将 JSON 提交给 TCP 线程发送到服务器端
		free(json_payload); // 释放 JSON 字符串内存
	}
	cold_storage_ui_set_values(g_front_temperature, g_rear_temperature, g_humidity, alarm_threshold, alarm_status); // 刷新页面上的模拟数据
}

static void simulation_timer_cb(lv_timer_t * timer) // 模拟数据定时器回调
{
	(void)timer; // 显式忽略定时器参数
	refresh_simulated_values(); // 定时刷新模拟数据
}

char * cold_storage_ui_build_json(float front_temperature, float rear_temperature, float humidity, float alarm_threshold, bool alarm_status) // 将 5 个数据打包成 JSON 字符串
{
	int json_size = snprintf(NULL, 0, "{\"front_temperature\":%.1f,\"rear_temperature\":%.1f,\"humidity\":%.1f,\"alarm_threshold\":%.1f,\"alarm_status\":%s}", front_temperature, rear_temperature, humidity, alarm_threshold, alarm_status ? "true" : "false"); // 计算 JSON 字符串所需长度
	if (json_size <= 0) // 如果长度计算失败
	{
		return NULL; // 直接返回空指针
	}

	char *json_text = (char *)malloc((size_t)json_size + 1); // 为 JSON 字符串分配内存
	if (json_text == NULL) // 如果内存分配失败
	{
		return NULL; // 直接返回空指针
	}

	snprintf(json_text, (size_t)json_size + 1, "{\"front_temperature\":%.1f,\"rear_temperature\":%.1f,\"humidity\":%.1f,\"alarm_threshold\":%.1f,\"alarm_status\":%s}", front_temperature, rear_temperature, humidity, alarm_threshold, alarm_status ? "true" : "false"); // 按固定 1 位小数格式生成 JSON 文本
	return json_text; // 返回 JSON 字符串，调用者负责 free
}

static void create_value_row(lv_obj_t * parent, const char * title, int row_index, lv_obj_t ** value_label) // 创建一行数据展示控件
{
	lv_obj_t * row = lv_obj_create(parent); // 创建行容器
	lv_obj_set_size(row, 360, 52); // 将显示行宽度从 720 缩小到 360（缩小一半）
	lv_obj_set_pos(row, 40, 90 + row_index * 70); // 设置行容器位置
	lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE); // 关闭行容器滚动
	lv_obj_set_style_radius(row, 8, 0); // 设置行容器圆角
	lv_obj_set_style_pad_all(row, 8, 0); // 设置行容器内边距
	lv_obj_set_style_border_width(row, 1, 0); // 设置行容器边框宽度
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0); // 设置行容器背景不透明
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW); // 设置行容器为横向布局
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER); // 设置子控件对齐方式

	lv_obj_t * name_label = lv_label_create(row); // 创建名称标签
	lv_label_set_text(name_label, title); // 设置名称文本
	set_label_bold_font(name_label); // 设置名称标签字体
	lv_obj_set_style_text_color(name_label, lv_color_hex(0x1F1F1F), 0); // 设置名称颜色

	*value_label = lv_label_create(row); // 创建值标签
	lv_label_set_text(*value_label, "--"); // 设置默认显示文本
	set_label_bold_font(*value_label); // 设置值标签字体
	lv_obj_set_style_text_color(*value_label, lv_color_hex(0x0057B7), 0); // 设置值颜色
}

void cold_storage_ui_set_values(float front_temperature, float rear_temperature, float humidity, float alarm_threshold, bool alarm_status) // 更新页面上的 5 个数据值
{
	char text[32]; // 数值文本缓冲区

	if (g_front_temperature_value != NULL) // 如果前温度标签已创建
	{
		snprintf(text, sizeof(text), "%.1f", front_temperature); // 将前温度格式化为字符串
		lv_label_set_text(g_front_temperature_value, text); // 刷新前温度显示
	}

	if (g_rear_temperature_value != NULL) // 如果后温度标签已创建
	{
		snprintf(text, sizeof(text), "%.1f", rear_temperature); // 将后温度格式化为字符串
		lv_label_set_text(g_rear_temperature_value, text); // 刷新后温度显示
	}

	if (g_humidity_value != NULL) // 如果湿度标签已创建
	{
		snprintf(text, sizeof(text), "%.1f", humidity); // 将湿度格式化为字符串
		lv_label_set_text(g_humidity_value, text); // 刷新湿度显示
	}

	if (g_alarm_threshold_value != NULL) // 如果报警阈值标签已创建
	{
		snprintf(text, sizeof(text), "%.2f", alarm_threshold); // 将报警阈值格式化为字符串
		lv_label_set_text(g_alarm_threshold_value, text); // 刷新报警阈值显示
	}

	if (g_alarm_status_value != NULL) // 如果报警状态标签已创建
	{
		lv_label_set_text(g_alarm_status_value, alarm_status ? "true" : "false"); // 刷新布尔型状态显示
	}
}

void lv_liqi_btn_video(lv_obj_t * parent) // 创建 front_temperature 显示行
{
	create_value_row(parent, "front_temperature", 0, &g_front_temperature_value); // 创建前温度展示行
}

void lv_liqi_btn_music(lv_obj_t * parent) // 创建 rear_temperature 显示行
{
	create_value_row(parent, "rear_temperature", 1, &g_rear_temperature_value); // 创建后温度展示行
}

void lv_liqi_btn_curtain(lv_obj_t * parent) // 创建 humidity 显示行
{
	create_value_row(parent, "humidity", 2, &g_humidity_value); // 创建湿度展示行
}

void lv_liqi_btn_light(lv_obj_t * parent) // 创建 alarm_threshold 显示行
{
	create_value_row(parent, "alarm_threshold", 3, &g_alarm_threshold_value); // 创建报警阈值展示行
}

void lv_liqi_btn_admin(lv_obj_t * parent) // 创建 alarm_status 显示行
{
	create_value_row(parent, "alarm_status", 4, &g_alarm_status_value); // 创建报警状态展示行
}

static void buzzer_btn_event_cb(lv_event_t * e)
{
	(void)e;
	g_buzzer_on = !g_buzzer_on;
	if (g_buzzer_on)
	{
		buz_test_on();
		if (g_buzzer_label) lv_label_set_text(g_buzzer_label, "Buzzer On");
	}
	else
	{
		buz_test_off();
		if (g_buzzer_label) lv_label_set_text(g_buzzer_label, "Buzzer Off");
	}
}

static void led_btn_event_cb(lv_event_t * e)
{
	(void)e;
	g_led_on = !g_led_on;
	if (g_led_on)
	{
		led_test_on();
		if (g_led_label) lv_label_set_text(g_led_label, "LED On");
	}
	else
	{
		led_test_off();
		if (g_led_label) lv_label_set_text(g_led_label, "LED Off");
	}
}


void lv_liqi_btn_buzzer(lv_obj_t * parent) // 创建右上角蜂鸣器按钮
{
	g_buzzer_btn = lv_btn_create(parent);
	lv_obj_set_size(g_buzzer_btn, 120, 50);
	lv_obj_set_pos(g_buzzer_btn, 150, 16); // 左上角按钮
	lv_obj_set_style_radius(g_buzzer_btn, 6, 0);
	lv_obj_set_style_bg_color(g_buzzer_btn, lv_color_hex(0xE9F2FF), 0);
	lv_obj_set_style_border_width(g_buzzer_btn, 1, 0);
	lv_obj_set_style_border_color(g_buzzer_btn, lv_color_hex(0x0057B7), 0);

	g_buzzer_label = lv_label_create(g_buzzer_btn);
	lv_label_set_text(g_buzzer_label, "Buzzer Off");
	set_label_bold_font(g_buzzer_label);
	lv_obj_set_style_text_color(g_buzzer_label, lv_color_hex(0x0057B7), 0);
	lv_obj_center(g_buzzer_label);

	lv_obj_add_event_cb(g_buzzer_btn, buzzer_btn_event_cb, LV_EVENT_CLICKED, NULL);
}

void lv_liqi_btn_led(lv_obj_t * parent) // 创建右上角LED按钮
{
	g_led_btn = lv_btn_create(parent);
	lv_obj_set_size(g_led_btn, 120, 50);
	lv_obj_set_pos(g_led_btn, 10, 16); // 左上角按钮
	lv_obj_set_style_radius(g_led_btn, 6, 0);
	lv_obj_set_style_bg_color(g_led_btn, lv_color_hex(0xE9F2FF), 0);
	lv_obj_set_style_border_width(g_led_btn, 1, 0);
	lv_obj_set_style_border_color(g_led_btn, lv_color_hex(0x0057B7), 0);

	g_led_label = lv_label_create(g_led_btn);
	lv_label_set_text(g_led_label, "LED Off");
	set_label_bold_font(g_led_label);
	lv_obj_set_style_text_color(g_led_label, lv_color_hex(0x0057B7), 0);
	lv_obj_center(g_led_label);

	lv_obj_add_event_cb(g_led_btn, led_btn_event_cb, LV_EVENT_CLICKED, NULL);
}

static void create_right_image_panel(lv_obj_t * parent) // 创建屏幕中央偏右的弹性图片布局
{
	g_img_panel = lv_obj_create(parent); // 创建图片容器
	lv_obj_set_size(g_img_panel, 220, 220); // 设置图片容器大小
	lv_obj_set_pos(g_img_panel, 500, 150); // 放在屏幕中央偏右的位置
	lv_obj_clear_flag(g_img_panel, LV_OBJ_FLAG_SCROLLABLE); // 关闭容器滚动
	lv_obj_set_style_radius(g_img_panel, 12, 0); // 设置圆角
	lv_obj_set_style_pad_all(g_img_panel, 10, 0); // 设置容器内边距
	lv_obj_set_style_border_width(g_img_panel, 1, 0); // 设置边框宽度
	lv_obj_set_style_border_color(g_img_panel, lv_color_hex(0x0057B7), 0); // 设置边框颜色
	lv_obj_set_style_bg_color(g_img_panel, lv_color_hex(0xFFFFFF), 0); // 设置背景色
	lv_obj_set_style_bg_opa(g_img_panel, LV_OPA_COVER, 0); // 设置背景不透明
	lv_obj_set_flex_flow(g_img_panel, LV_FLEX_FLOW_COLUMN); // 采用竖向弹性布局
	lv_obj_set_flex_align(g_img_panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER); // 子对象居中对齐

	g_img_obj = lv_img_create(g_img_panel); // 创建图片对象
	lv_img_set_src(g_img_obj, "S:/liqi/project/project2/lightpage.jpg"); // 从图片目录加载 JPG 图片
	lv_obj_center(g_img_obj); // 将图片居中显示在容器中
}

void cold_storage_ui_init(void) // 初始化冷库页面
{
	if (g_cold_storage_ui != NULL) // 如果页面已经创建过
	{
		return; // 直接返回，避免重复创建
	}

	seed_random_once(); // 初始化随机种子，保证后续随机数可用
	g_cold_storage_ui = lv_obj_create(NULL); // 创建独立页面对象
	lv_obj_set_size(g_cold_storage_ui, 800, 480); // 设置页面尺寸
	lv_obj_clear_flag(g_cold_storage_ui, LV_OBJ_FLAG_SCROLLABLE); // 关闭页面滚动
	lv_obj_set_style_bg_color(g_cold_storage_ui, lv_color_hex(0xF5F7FA), 0); // 设置页面背景色

	lv_obj_t * title = lv_label_create(g_cold_storage_ui); // 创建标题标签
	lv_label_set_text(title, "冷库数据面板"); // 设置标题文本
	set_label_bold_font(title); // 设置标题字体
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20); // 将标题居中放在顶部

	lv_liqi_btn_video(g_cold_storage_ui); // 创建前温度显示行
	lv_liqi_btn_music(g_cold_storage_ui); // 创建后温度显示行
	lv_liqi_btn_curtain(g_cold_storage_ui); // 创建湿度显示行
	lv_liqi_btn_light(g_cold_storage_ui); // 创建报警阈值显示行
	lv_liqi_btn_admin(g_cold_storage_ui); // 创建报警状态显示行
	lv_liqi_btn_buzzer(g_cold_storage_ui); // 创建蜂鸣器控制行
	lv_liqi_btn_led(g_cold_storage_ui); // 创建LED控制行
	create_right_image_panel(g_cold_storage_ui); // 创建屏幕中央偏右的图片面板

	// 创建右上角时间显示标签
	g_ntp_time_label = lv_label_create(g_cold_storage_ui);
	lv_label_set_text(g_ntp_time_label, "获取中...");
	set_label_bold_font(g_ntp_time_label);
	lv_obj_set_style_text_color(g_ntp_time_label, lv_color_hex(0x0057B7), 0);
	lv_obj_set_pos(g_ntp_time_label, 520, 20); // 右上角位置，不遮挡原有数据
	
	forecast_result *weather_result = forecast();
	g_weather_text = lv_label_create(g_cold_storage_ui);
	char weather_buf_text[64];
	snprintf(weather_buf_text, sizeof(weather_buf_text), "天气情况: %s", weather_result->text);
	lv_label_set_text(g_weather_text, weather_buf_text);
	set_label_bold_font(g_weather_text);
	lv_obj_set_style_text_color(g_weather_text, lv_color_hex(0x0057B7), 0);
	lv_obj_set_pos(g_weather_text, 520, 60); // 右上角位置，不遮挡原有数据

	g_weather_temperature = lv_label_create(g_cold_storage_ui);
	char weather_buf_weather_temperature[64];
	snprintf(weather_buf_weather_temperature, sizeof(weather_buf_weather_temperature), "气温: %s", weather_result->temperature);
	lv_label_set_text(g_weather_temperature, weather_buf_weather_temperature);
	set_label_bold_font(g_weather_temperature);
	lv_obj_set_style_text_color(g_weather_temperature, lv_color_hex(0x0057B7), 0);
	lv_obj_set_pos(g_weather_temperature, 520, 80); // 右上角位置，不遮挡原有数据

	g_weather_city = lv_label_create(g_cold_storage_ui);
	char weather_buf_weather_city[64];
	snprintf(weather_buf_weather_city, sizeof(weather_buf_weather_city), "城市: %s", weather_result->city);
	lv_label_set_text(g_weather_city, weather_buf_weather_city);
	set_label_bold_font(g_weather_city);
	lv_obj_set_style_text_color(g_weather_city, lv_color_hex(0x0057B7), 0);
	lv_obj_set_pos(g_weather_city, 520, 100); // 右上角位置，不遮挡原有数据

	refresh_simulated_values(); // 先显示一组随机模拟值
	if (g_simulation_timer == NULL) // 如果定时器还没有创建
	{
		g_simulation_timer = lv_timer_create(simulation_timer_cb, 10000, NULL); // 创建 10 秒刷新一次的模拟定时器
	}
	lv_scr_load(g_cold_storage_ui); // 将冷库页面加载为当前显示页面，否则只创建不会显示
}

lv_obj_t * get_cold_storage_ui(void) // 获取冷库页面句柄
{
	return g_cold_storage_ui; // 返回页面根对象
}




