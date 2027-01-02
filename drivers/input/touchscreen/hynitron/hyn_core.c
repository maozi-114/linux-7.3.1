/* Adapted from user supplied Hynitron V2.23 (hyn_core.c: GPL v2).
 * Normal CST9217 input only; no firmware loader or raw access interfaces.
 */
#include "hyn_core.h"
#include <linux/delay.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/property.h>

int hyn_wr_reg(struct hyn_ts_data *ts, u32 reg, unsigned int reglen,
               u8 *buf, unsigned int len)
{
 u8 cmd[3];
 int ret, i;
 if (!reglen || reglen > sizeof(cmd) || (len && !buf)) return -EINVAL;
 for (i = reglen - 1; i >= 0; i--) { cmd[i] = reg; reg >>= 8; }
 /* Vendor uses separate transfers: STOP after command, then read. */
 ret = i2c_master_send(ts->client, cmd, reglen);
 if (ret != reglen) return ret < 0 ? ret : -EIO;
 if (!len) return 0;
 ret = i2c_master_recv(ts->client, buf, len);
 return ret == len ? 0 : ret < 0 ? ret : -EIO;
}

void hyn_release(struct hyn_ts_data *ts)
{
 unsigned int i;
 for (i = 0; i < HYN_SLOTS; i++) {
  input_mt_slot(ts->input, i);
  input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
 }
 input_mt_sync_frame(ts->input);
 input_sync(ts->input);
}

static void hyn_recover(struct work_struct *work)
{
 struct hyn_ts_data *ts = container_of(to_delayed_work(work),
                                       struct hyn_ts_data, recover);
 mutex_lock(&ts->lock);
 if (ts->frame_lost) {
  ts->frame_lost = false;
  hyn_release(ts);
 }
 mutex_unlock(&ts->lock);
}

static irqreturn_t hyn_irq(int irq, void *data)
{
 struct hyn_ts_data *ts = data;
 struct hyn_point p[HYN_FINGERS];
 int n, i;
 mutex_lock(&ts->lock);
 n = cst92xx_report(ts, p);
 /* A gesture or key-only packet carries no contact state. */
 if (n == -ENOMSG) goto out;
 if (n < 0) {
  /* A missed sample is not a lift. Bound recovery if the lost frame
   * was the final release and the controller goes idle. */
  if (!ts->frame_lost) {
   ts->frame_lost = true;
   mod_delayed_work(system_wq, &ts->recover, msecs_to_jiffies(100));
  }
  dev_err_ratelimited(&ts->client->dev, "touch frame failed: %d\n", n);
  goto out;
 }
 ts->frame_lost = false;
 cancel_delayed_work(&ts->recover);
 if (n == HYN_PALM) {
  /* Stock maps F11 in userspace. Generic.kl maps KEY_SLEEP directly;
   * unlike POWER it cannot wake the display on a repeated palm report. */
  hyn_release(ts);
  input_report_key(ts->input, KEY_SLEEP, 1);
  input_sync(ts->input);
  input_report_key(ts->input, KEY_SLEEP, 0);
  input_sync(ts->input);
  goto out;
 }
 for (i = 0; i < n; i++) {
  u16 x = p[i].x, y = p[i].y;
  u8 pressure = p[i].pressure;
  input_mt_slot(ts->input, p[i].id);
  input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, p[i].down);
  if (!p[i].down) continue;
  if (ts->swap) swap(x, y);
  if (ts->reverse_x) x = ts->xmax - x;
  if (ts->reverse_y) y = ts->ymax - y;
  input_report_abs(ts->input, ABS_MT_POSITION_X, x);
  input_report_abs(ts->input, ABS_MT_POSITION_Y, y);
  /* CST9217 can wrap to zero during a drag. Match the vendor's
   * contact-only pressure correction and independent size scale. */
  if (pressure < 10) pressure += 10 + (x & 3);
  input_report_abs(ts->input, ABS_MT_PRESSURE, pressure);
  input_report_abs(ts->input, ABS_MT_TOUCH_MAJOR, pressure >> 3);
  input_report_abs(ts->input, ABS_MT_WIDTH_MAJOR, pressure >> 3);
 }
 input_mt_sync_frame(ts->input);
 input_sync(ts->input);
out:
 mutex_unlock(&ts->lock);
 return IRQ_HANDLED;
}

static int hyn_probe(struct i2c_client *client)
{
 struct device *dev = &client->dev;
 struct hyn_ts_data *ts;
 int ret;
 if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) return -EOPNOTSUPP;
 if (client->irq <= 0) return -EINVAL;
 ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
 if (!ts) return -ENOMEM;
 ts->client = client;
 mutex_init(&ts->lock);
 INIT_DELAYED_WORK(&ts->recover, hyn_recover);
 ret = device_property_read_u32(dev, "touchscreen-size-x", &ts->xmax);
 if (ret) return ret;
 ret = device_property_read_u32(dev, "touchscreen-size-y", &ts->ymax);
 if (ret) return ret;
 if (ts->xmax < 2 || ts->ymax < 2 || ts->xmax > 4096 || ts->ymax > 4096)
  return -EINVAL;
 ts->xmax--; ts->ymax--;
 ts->reverse_x = device_property_read_bool(dev, "touchscreen-inverted-x");
 ts->reverse_y = device_property_read_bool(dev, "touchscreen-inverted-y");
 ts->swap = device_property_read_bool(dev, "touchscreen-swapped-x-y");
 ts->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
 if (IS_ERR(ts->reset)) return dev_err_probe(dev, PTR_ERR(ts->reset), "reset GPIO\n");
 msleep(5);
 gpiod_set_value_cansleep(ts->reset, 0);
 msleep(50);
 ret = cst92xx_init(ts);
 if (ret) return dev_err_probe(dev, ret, "CST9217 identification\n");
 ts->input = devm_input_allocate_device(dev);
 if (!ts->input) return -ENOMEM;
 ts->input->name = "hyn_ts";
 ts->input->id.bustype = BUS_I2C;
 input_set_capability(ts->input, EV_KEY, KEY_SLEEP);
 input_set_abs_params(ts->input, ABS_MT_POSITION_X, 0, ts->xmax, 0, 0);
 input_set_abs_params(ts->input, ABS_MT_POSITION_Y, 0, ts->ymax, 0, 0);
 input_set_abs_params(ts->input, ABS_MT_PRESSURE, 0, 255, 0, 0);
 input_set_abs_params(ts->input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
 input_set_abs_params(ts->input, ABS_MT_WIDTH_MAJOR, 0, 200, 0, 0);
 ret = input_mt_init_slots(ts->input, HYN_SLOTS, INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
 if (ret) return ret;
 ret = input_register_device(ts->input);
 if (ret) return ret;
 i2c_set_clientdata(client, ts);
 ret = devm_request_threaded_irq(dev, client->irq, NULL, hyn_irq,
                                IRQF_ONESHOT, dev_name(dev), ts);
 if (ret) return dev_err_probe(dev, ret, "touch IRQ\n");
 return 0;
}

static void hyn_remove(struct i2c_client *client)
{
 struct hyn_ts_data *ts = i2c_get_clientdata(client);
 disable_irq(client->irq);
 cancel_delayed_work_sync(&ts->recover);
 mutex_lock(&ts->lock);
 hyn_release(ts);
 mutex_unlock(&ts->lock);
}
static const struct of_device_id hyn_of_match[] = {
 { .compatible = "hyn,cst9217" }, { }
};
MODULE_DEVICE_TABLE(of, hyn_of_match);
static struct i2c_driver hyn_driver = {
 .driver = { .name = "hyn-cst9217", .of_match_table = hyn_of_match },
 .probe = hyn_probe, .remove = hyn_remove,
};
module_i2c_driver(hyn_driver);
MODULE_DESCRIPTION("Hynitron CST9217 normal input driver");
MODULE_LICENSE("GPL v2");
