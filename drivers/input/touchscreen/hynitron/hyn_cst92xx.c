/* Adapted from hyn_chips/hyn_cst92xx.c in user supplied V2.23.
 * Original file starts with includes and has no license/copyright header.
 * Only normal-mode identification and coordinate protocol are retained.
 */
#include "hyn_core.h"
#include <linux/delay.h>
#include <linux/unaligned.h>

int cst92xx_init(struct hyn_ts_data *ts)
{
 u8 buf[28], state[2];
 int ret, retry;
 /* Vendor sequence: stop work, check state, select information mode. */
 for (retry = 0; retry < 3; retry++) {
  ret = hyn_wr_reg(ts, 0xd11e, 2, NULL, 0);
  if (ret) return ret;
  usleep_range(200, 300);
  ret = hyn_wr_reg(ts, 0x0002, 2, state, 2);
  if (!ret && state[1] == 0x1e) break;
 }
 if (retry == 3) return ret ? ret : -ENODEV;
 ret = hyn_wr_reg(ts, 0xd101, 2, NULL, 0);
 if (ret) return ret;
 ret = hyn_wr_reg(ts, 0xd1f4, 2, buf, sizeof(buf));
 /* Always attempt normal mode, including a failed identification. */
 retry = hyn_wr_reg(ts, 0xd109, 2, NULL, 0);
 if (ret) return ret;
 if (retry) return retry;
 if (get_unaligned_le16(buf + 18) != 0x9217) return -ENODEV;
 dev_info(&ts->client->dev,
  "CST9217 normal input: project=%04x fw=%08x checksum=%08x sensor=%ux%u\n",
  get_unaligned_le16(buf + 16), get_unaligned_le32(buf + 20),
  get_unaligned_le32(buf + 24), get_unaligned_le16(buf + 4),
  get_unaligned_le16(buf + 6));
 return 0;
}

int cst92xx_report(struct hyn_ts_data *ts, struct hyn_point *points)
{
 /* Seven-byte header includes finger 0; allow an extra key record. */
 u8 buf[7 + HYN_FINGERS * 5] = {0};
 unsigned int n, keys, extra, i, seen;
 int ret = -EIO, ack, retry;
 for (retry = 0; retry < 2; retry++) {
  /* Wake is best effort. A sleeping chip may NACK the wake write. */
  hyn_wr_reg(ts, 0xd000, 2, NULL, 0);
  usleep_range(200, 300);
  ret = hyn_wr_reg(ts, 0xd000, 2, buf, 7);
  if (ret) continue;
  if (buf[6] != 0xab || buf[0] == 0xab) { ret = -EPROTO; continue; }
  n = buf[5] & 0x7f;
  keys = buf[5] >> 7;
  if (n > HYN_FINGERS) { ret = -EPROTO; continue; }
  extra = ((n > 1 ? n - 1 : 0) + keys) * 5;
  if (extra) {
   ret = hyn_wr_reg(ts, 0xd007, 2, buf + 7, extra);
   if (ret) continue;
  }
  /* CST92xx V2.23: bit 7 selects the dedicated palm report (IDX_F11). */
  if (buf[4] & BIT(7)) { ret = HYN_PALM; break; }
  if ((buf[4] >> 4) || (!n && keys)) { ret = -ENOMSG; break; }
  seen = 0;
  for (i = 0; i < n; i++) {
   u8 *p = buf + (i ? 7 + (i - 1) * 5 : 0);
   struct hyn_point *pt = &points[i];
   pt->id = p[0] >> 4;
   if (pt->id >= HYN_SLOTS || (seen & BIT(pt->id))) break;
   seen |= BIT(pt->id);
   pt->down = !!(p[0] & 0x0f);
   pt->x = (p[1] << 4) | (p[3] >> 4);
   pt->y = (p[2] << 4) | (p[3] & 0x0f);
   pt->pressure = p[4] & 0x7f;
   pt->x = min_t(u16, pt->x, ts->swap ? ts->ymax : ts->xmax);
   pt->y = min_t(u16, pt->y, ts->swap ? ts->xmax : ts->ymax);
  }
  ret = i == n ? n : -EPROTO;
  break;
 }
 ack = hyn_wr_reg(ts, 0xd000ab, 3, NULL, 0);
 if (ack) {
  usleep_range(200, 300);
  ack = hyn_wr_reg(ts, 0xd000ab, 3, NULL, 0);
  if (ack) dev_warn_ratelimited(&ts->client->dev, "touch ack failed: %d\n", ack);
 }
 return ret;
}
