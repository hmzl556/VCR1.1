/*
 * 按键扫描码表与功能名表 —— 全工程唯一副本。
 *
 * 单独成文件的原因：app_keyscan.h 被 6 个 .c 包含，若把表放在头文件里会被
 * 复制多份（原先 keyscan_map 在 Flash 里有 3 份，共 744 B）。本文件不依赖
 * 任何其它模块，主机测试也可以直接编译它来校验键位表。
 */
#include <stdint.h>   /* 不 include app_keyscan.h：避免把板级头文件拖进主机测试 */
#define KEYSCAN_INFO_CHECK_L 2u

/*
 * 扫描码表：index == 原理图丝印号 == 逻辑键号，三者恒等。
 * 每项 [PA 位掩码, PB 位掩码]，矩阵单键只有一个非零位。
 */
const uint32_t keyscan_map[][KEYSCAN_INFO_CHECK_L] =
{
    {0x00000000u, 0x00000000u},   /* K0  未用（无键） */
    {0x00000000u, 0x00000001u},   /* K1  电视机电源（右红）   PA0-PA2  */
    {0x00000000u, 0x00000002u},   /* K2  机顶盒电源（左黑）   PA1-PA0  */
    {0x00000000u, 0x00000004u},   /* K3  确定                PA1-PA2  */
    {0x00000000u, 0x00000008u},   /* K4  频道-               PA0-PA3  */
    {0x00000000u, 0x00000010u},   /* K5  上                  PA1-PA3  */
    {0x00000000u, 0x00000020u},   /* K6  下                  PA2-PA3  */
    {0x00000000u, 0x00000040u},   /* K7  音量-               PA0-PA6  */
    {0x00000000u, 0x00000080u},   /* K8  左                  PA1-PA6  */
    {0x00000000u, 0x00000100u},   /* K9  右                  PA2-PA6  */
    {0x00000000u, 0x00000200u},   /* K10 音量+               PA3-PA6  */
    {0x00000000u, 0x00000400u},   /* K11 回看                PA0-PB10 */
    {0x00000000u, 0x00000800u},   /* K12 电视机业务（OTT 黑）  PA1-PB10 */
    {0x00000000u, 0x00001000u},   /* K13 主页                PA2-PB10 */
    {0x00000000u, 0x00002000u},   /* K14 静音（丝印误写点播） PA3-PB10 */
    {0x00000000u, 0x00004000u},   /* K15 数字1               PA6-PB10 */
    {0x00000000u, 0x00010000u},   /* K16 语音                PA0-PB8  */
    {0x00000000u, 0x00020000u},   /* K17 频道+               PA1-PB8  */
    {0x00000000u, 0x00040000u},   /* K18 菜单                PA2-PB8  */
    {0x00000000u, 0x00080000u},   /* K19 返回                PA3-PB8  */
    {0x00000000u, 0x00100000u},   /* K20 数字2               PA6-PB8  */
    {0x00000000u, 0x00200000u},   /* K21 数字3               PB8-PB10 */
    {0x00000000u, 0x00400000u},   /* K22 数字4               PA0-PB9  */
    {0x00000000u, 0x00800000u},   /* K23 机顶盒业务（绿/看电视）PA1-PB9  */
    {0x00000000u, 0x01000000u},   /* K24 数字5               PA2-PB9  */
    {0x00000000u, 0x02000000u},   /* K25 数字6               PA3-PB9  */
    {0x00000000u, 0x04000000u},   /* K26 数字7               PA6-PB9  */
    {0x00000000u, 0x08000000u},   /* K27 数字8               PB10-PB9 */
    {0x00000000u, 0x10000000u},   /* K28 数字9               PB8-PB9  */
    {0x00000001u, 0x00000000u},   /* K29 数字0（独立键）      PA0-GND  */
};

const char *const keyscan_key_name[30] =
{
    "K0_UNKNOWN",
    "K1_TV_PWR",   "K2_STB_PWR",  "K3_OK",      "K4_CH_DN",   "K5_UP",
    "K6_DOWN",     "K7_VOL_DN",   "K8_LEFT",    "K9_RIGHT",   "K10_VOL_UP",
    "K11_REPLAY",  "K12_TV_BIZ",  "K13_HOME",   "K14_MUTE",   "K15_NUM1",
    "K16_VOICE",   "K17_CH_UP",   "K18_MENU",   "K19_BACK",   "K20_NUM2",
    "K21_NUM3",    "K22_NUM4",    "K23_STB_BIZ","K24_NUM5",   "K25_NUM6",
    "K26_NUM7",    "K27_NUM8",    "K28_NUM9",   "K29_NUM0"
};

/* 编译期自检：表项数与名字表长度都必须等于 KEYSCAN_KEY_MAX */
typedef char keyscan_map_count_check[
    (sizeof(keyscan_map) / sizeof(keyscan_map[0]) == 30u) ? 1 : -1];
typedef char keyscan_key_name_count_check[
    (sizeof(keyscan_key_name) / sizeof(keyscan_key_name[0]) == 30u) ? 1 : -1];
