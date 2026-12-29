# product p38 原始文本日志候选

最终方案是将独立 p38 直接用作 raw 文本日志，不挂载、不建文件系统。早先 ext4 方案属于实现理解偏差，已废弃。尚未刷入、重启或写入 p38；原 100MiB 完整备份保留。

内核基线 7015f4265c03e44196efd41975a092fa012efcc4；normal MMC RW 修复在 fbe6ca15149d9606fe5f7e16e577d10f2e8cef8a 完整 Actions 构建成功。新 DT sprd,legacy-mmc-rw 解除 host get_ro、请求 CMD 白名单及 core diagnostic 强制 RO，恢复标准 MMC 初始化；旧 diagnostic DT 保持 RO 分支。保留 ADMA32/V4/8-byte descriptor/32bit DMA、一位25MHz、boot电源/pin、无高速/无PIO fallback，不改供电。

rec-logd 是静态 ELF64 AArch64。根 init.rc 首行 import /init.rec-logs.rc，early-init start disabled/oneshot service。Android9参考解析器支持 import/service/seclabel；原 init 二进制及原 sepolicy 完全不改，未执行目标原 init parser 或实机服务启动，仍需启动证据。原 product fstab 行注释以免 TWRP 挂载原始日志区；不改 misc/vendor。

采集主进程仅写有界 /dev/rec-log-ram：初始ring最多8MiB，dmesg两份各2MiB，recovery快照2MiB，其余固定小文件，总约15MiB。kmsg非阻塞、每批256条，overrun明确记录。单一工作进程承担块IO、recovery.log采样与fdatasync，15秒无心跳主进程SIGKILL且不重启；D状态可能留下至多一个待终止进程，不能保证内核IO可取消，但不阻塞kmsg采集。身份重试最多30次每2秒。无额外自动写测试。

写前要求7.3内核、CID 13014e53304a394e3810168b749dc600、整盘122142720扇区、p38序号38/PARTNAME=product/起始9793536/长度204800扇区、节点为块设备且rdev与sysfs一致、整盘与分区ro=0、mountinfo无该设备的别名挂载。BLKGETSIZE64必须104857600，pread头4096字节成功；不输出原内容、不要求ext4 UUID/magic。打开RW fd后重新核对rdev、容量及未挂载。仅凭一次pread和身份匹配不是完整实机ADMA读取链证明；需新7.3启动日志另行确认。

布局是两个50MiB槽，槽起始0和52428800；每槽头4096字节，后面有界ASCII文本。头含 RECLOG-RAW v1、sequence、slot_offset、text_offset、valid_length、真实uname版本、boot_id及策略。新启动选择序号较小槽；无有效头时选槽0；先清零并同步所选头，再写payload。每5秒将有界RAM快照以uptime/source分隔追加，可能重复，不能当作无损连续流。payload fdatasync成功后再发布长度/序号并fdatasync，断电或torn write仍可能破坏头。满槽停止而不环绕，未发布尾巴不计入valid_length。上一槽保留；不触及分区外/GPT。raw区原ext4内容会在未来实际部署运行时被覆盖，当前未执行。

手动脚本仅--identity读取检查；--write-verify明确拒绝。普通稀疏文件测试验证头解析、槽位隔离、100MiB上界，不访问块设备。

派生工具仅修改init.rc、etc/recovery.fstab，新增init.rec-logs.rc、sbin/rec-logd、sbin/rec-log-check.sh；3531原条目中3529逐项payload/元数据一致，候选3534项。原init与sepolicy哈希一致。XZ CRC32/LZMA2 8MiB字典，解压SHA256比对通过。小源码/配置/工具提交，55MiB原ramdisk、派生压缩件、备份、对象和凭据不上传。

最终工件：rec-logd 508240字节 SHA256 a1de12437d607b6708fddd636c837b66a85c8ca236b3e9149ad12a96d5182206；cpio 55659008字节 SHA256 8a746e567ea8a39a5d0cfccfbaca07200193e51cac40497f8763df02bc926cd9；ramdisk.product-logs.cpio.xz 11770572字节 SHA256 417508b89a111d512a9f28e43fe2903ec17bf5d1278eb86eace52b06db8451aa。

成功内核工件仍带已构建的EXT4能力，但raw服务不使用；后续源码配置与CI移除EXT4必要依赖，不无谓再跑完整编译。保留DTB生命周期、ADMA、SELinux permissive、panic5和max-reason4断言。
