/* Adapted from user supplied Hynitron V2.23 core and CST92xx path.
 * Original files carry no copyright/license header; hyn_core.c declares GPL v2.
 * See TOUCH-PORT.md for provenance and the intentionally removed interfaces.
 */
#ifndef HYN_RECOVERY_CORE_H
#define HYN_RECOVERY_CORE_H
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/gpio/consumer.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#define HYN_SLOTS 5
#define HYN_FINGERS 2
#define HYN_PALM (HYN_FINGERS + 1)
struct hyn_point { u16 x, y; u8 id, pressure; bool down; };
struct hyn_ts_data {
 struct i2c_client *client;
 struct input_dev *input;
 struct gpio_desc *reset;
 struct mutex lock;
 struct delayed_work recover;
 bool frame_lost;
 u32 xmax, ymax;
 bool reverse_x, reverse_y, swap;
};
int hyn_wr_reg(struct hyn_ts_data *ts, u32 reg, unsigned int reglen,
               u8 *buf, unsigned int len);
int cst92xx_init(struct hyn_ts_data *ts);
int cst92xx_report(struct hyn_ts_data *ts, struct hyn_point *points);
void hyn_release(struct hyn_ts_data *ts);
#endif
